#include "Engine/Network/NetworkSession.h"

#include "Engine/Core/Log.h"
#include "Engine/Core/Text.h"
#include "Engine/Network/Packet.h"

#include <algorithm>
#include <cassert>
#include <format>
#include <utility>

namespace Engine
{

namespace
{

constexpr uint8_t s_OwnChannel = 0;      // Those of the game come after it.
constexpr uint64_t s_Magic = 0x4C4E4554; // So that something else on the same port is not taken for a player.
constexpr uint64_t s_Protocol = 1;       // Goes up whenever a packet of the session itself is written in another way.
constexpr size_t s_LongestGame = 256;
constexpr size_t s_LongestName = 64;
constexpr size_t s_LongestText = 200;
constexpr size_t s_MostStrangers = 16; // That have connected and not said yet who they are.
constexpr size_t s_MostEarlyBytes = 4 * 1024 * 1024;
constexpr double s_SecondsBetweenPings = 0.5;
constexpr size_t s_MostPings = 32; // That are waited for.
// How long a bad connection may hold up all that a guest says, until it comes at once, without that being too much.
constexpr double s_SecondsSavedUp = 10;
// A program that stood still for long did not hear anything meanwhile, so that time is no silence of the others.
constexpr double s_LongestStep = 1;

} // namespace

// Bits of a packet that say what it is.
enum class NetworkSession::PacketKind : uint8_t
{
	Hello,    // Guest: who they are and what they play.
	Welcome,  // Host: they are in, and who else is.
	Joined,   // Host: somebody else is in.
	Left,     // Host: somebody else is gone.
	Farewell, // Why the connection is closed right after.
	Message,  // Of the game.
	Ping,
	Pong,
	Last = Pong,
};

static constexpr int s_KindBits = 4;

NetworkSession::NetworkSession(std::unique_ptr<Transport> transport, SessionSettings settings)
	: m_Transport(std::move(transport)),
	  m_Settings(std::move(settings))
{
	assert(m_Transport && m_Settings.MostMembers > 0 && m_Settings.MostBytes <= LargestMessage);
	m_Settings.Game = CleanLine(m_Settings.Game, s_LongestGame);
	m_Settings.Name = CleanLine(m_Settings.Name, s_LongestName);
}

Result<void> NetworkSession::StartHosting(const std::string& address)
{
	if (m_State != SessionState::Idle)
		return Error{"this session has already been started. Each one can only be used once"};
	if (const Result<void> good = m_Transport->Listen(address); !good)
		return good;
	m_State = SessionState::Running;
	m_IsHost = true;
	m_Me = Host;
	AddMember({Host, m_Settings.Name});
	Log::Info("Network", "Hosting at {}", m_Transport->Address());
	return {};
}

Result<void> NetworkSession::Join(const std::string& address)
{
	if (m_State != SessionState::Idle)
		return Error{"this session has already been started. Each one can only be used once"};
	const Result<ConnectionId> connection = m_Transport->Connect(address);
	if (!connection)
		return connection.GetError();
	m_State = SessionState::Joining;
	m_Links[*connection] = {};
	Log::Info("Network", "Joining {}", address);
	return {};
}

void NetworkSession::Leave()
{
	if (m_State != SessionState::Running && m_State != SessionState::Joining)
		return;
	for (const auto& [connection, link] : m_Links)
		SayFarewell(connection, m_IsHost ? EndCause::HostLeft : EndCause::Left, {});
	m_Events.clear();
	End(EndCause::Left, {});
}

// --- sending ---------------------------------------------------------------------------------------------------------

Result<void> NetworkSession::CheckMessage(std::span<const std::byte> bytes, uint8_t channel) const
{
	if (!HasSession())
		return Error{"messages can only be sent in a session"};
	if (channel >= Channels)
		return Error{std::format("there is no channel {}. The channels are 0 to {}", channel, Channels - 1)};
	if (bytes.size() > m_Settings.MostBytes)
		return Error{std::format(
			"a message of {} bytes is too large. At most {} are allowed", bytes.size(), m_Settings.MostBytes)};
	return {};
}

Result<void> NetworkSession::Send(PeerId to, SendWay way, std::span<const std::byte> bytes, uint8_t channel)
{
	if (const Result<void> good = CheckMessage(bytes, channel); !good)
		return good;
	if (to == m_Me)
		return Error{std::format("the peer {} is this player", to)};
	if (!FindMember(to))
		return Error{std::format("no player in the session has the number {}", to)};
	const uint32_t number = way == SendWay::Newest ? ++m_Sent[channel] : 0;
	if (m_IsHost)
		SendMessage(ConnectionOf(to), Host, way, channel, number, bytes);
	else
		SendMessage(ConnectionOf(Host), to, way, channel, number, bytes);
	return {};
}

Result<void> NetworkSession::SendToAll(SendWay way, std::span<const std::byte> bytes, uint8_t channel)
{
	if (const Result<void> good = CheckMessage(bytes, channel); !good)
		return good;
	const uint32_t number = way == SendWay::Newest ? ++m_Sent[channel] : 0;
	if (!m_IsHost)
	{
		SendMessage(ConnectionOf(Host), 0, way, channel, number, bytes);
		return {};
	}
	const std::vector<SessionMember> members = m_Members; // One that can take no more is gone right away.
	for (const SessionMember& member : members)
		if (const ConnectionId connection = ConnectionOf(member.Id))
			SendMessage(connection, Host, way, channel, number, bytes);
	return {};
}

// `name` is who it is for when a guest sends it, 0 for all, and who it is from when the host does.
void NetworkSession::SendMessage(
	ConnectionId to, PeerId name, SendWay way, uint8_t channel, uint32_t number, std::span<const std::byte> bytes)
{
	PacketWriter packet;
	packet.Bits(static_cast<uint64_t>(PacketKind::Message), s_KindBits);
	packet.Bits(static_cast<uint64_t>(way), 2);
	packet.Unsigned(name);
	if (way == SendWay::Newest)
		packet.Unsigned(number);
	packet.Rest(bytes);
	SendPacket(to, static_cast<uint8_t>(channel + 1),
		way == SendWay::Reliable ? Delivery::Reliable : Delivery::Unreliable, packet.Written());
}

void NetworkSession::SendOwn(ConnectionId to, PacketWriter& packet)
{
	SendPacket(to, s_OwnChannel, Delivery::Reliable, packet.Written());
}

void NetworkSession::SendPacket(ConnectionId to, uint8_t channel, Delivery way, std::span<const std::byte> bytes)
{
	const auto link = m_Links.find(to);
	if (link == m_Links.end())
		return;
	link->second.Counts.BytesSent += bytes.size();
	const Result<void> good = m_Transport->Send(to, channel, way, bytes);
	if (good || way == Delivery::Unreliable)
		return;
	// A gap in what is reliable would be worse than an end.
	const std::string text = "the connection is too slow: " + good.GetError().Message;
	if (m_IsHost)
		Part(to, EndCause::Lost, text);
	else
		End(EndCause::Lost, text);
}

void NetworkSession::SayFarewell(ConnectionId connection, EndCause cause, const std::string& text)
{
	PacketWriter packet;
	packet.Bits(static_cast<uint64_t>(PacketKind::Farewell), s_KindBits);
	packet.Ranged(static_cast<int64_t>(cause), 0, static_cast<int64_t>(EndCause::Broken));
	packet.Text(CleanLine(text, s_LongestText));
	// Not SendOwn: if this cannot be sent either, it is over all the same.
	static_cast<void>(m_Transport->Send(connection, s_OwnChannel, Delivery::Reliable, packet.Written()));
}

// --- who is there ----------------------------------------------------------------------------------------------------

const SessionMember* NetworkSession::FindMember(PeerId peer) const
{
	const auto found = std::ranges::find(m_Members, peer, &SessionMember::Id);
	return found == m_Members.end() ? nullptr : &*found;
}

ConnectionId NetworkSession::ConnectionOf(PeerId peer) const
{
	for (const auto& [connection, link] : m_Links)
		if (link.Peer == peer)
			return connection;
	return 0;
}

std::optional<PeerNumbers> NetworkSession::Numbers(PeerId peer) const
{
	const ConnectionId connection = peer ? ConnectionOf(peer) : 0;
	if (!connection)
		return {};
	PeerNumbers numbers = m_Links.at(connection).Counts;
	const ConnectionNumbers below = m_Transport->Numbers(connection);
	numbers.Loss = below.Loss;
	numbers.BytesWaiting = below.BytesWaiting;
	return numbers;
}

void NetworkSession::AddMember(SessionMember member)
{
	const PeerId peer = member.Id;
	m_LastPeer = std::max(m_LastPeer, peer);
	m_Members.push_back(std::move(member));
	m_Newest[peer] = {};
	m_Events.push_back({.What = SessionEvent::Kind::Joined, .Peer = peer, .IsMe = peer == m_Me});
	if (const auto early = m_Early.find(peer); early != m_Early.end())
	{
		for (SessionEvent& event : early->second)
		{
			m_EarlyBytes -= sizeof(event) + event.Bytes.size();
			m_Events.push_back(std::move(event));
		}
		m_Early.erase(early);
	}
}

void NetworkSession::RemoveMember(PeerId peer, EndCause cause, const std::string& text)
{
	if (std::erase_if(m_Members, [&](const SessionMember& member) { return member.Id == peer; }) == 0)
		return;
	m_Newest.erase(peer);
	m_Events.push_back({.What = SessionEvent::Kind::Left, .Peer = peer, .Cause = cause, .Text = text});
	if (!m_IsHost)
		return;
	Log::Info("Network", "The peer {} has left{}{}", peer, text.empty() ? "" : ": ", text);
	PacketWriter packet;
	packet.Bits(static_cast<uint64_t>(PacketKind::Left), s_KindBits);
	packet.Unsigned(peer);
	packet.Ranged(static_cast<int64_t>(cause), 0, static_cast<int64_t>(EndCause::Broken));
	packet.Text(CleanLine(text, s_LongestText));
	const std::vector<SessionMember> members = m_Members;
	for (const SessionMember& member : members)
		if (const ConnectionId connection = ConnectionOf(member.Id))
			SendOwn(connection, packet);
}

Result<void> NetworkSession::Remove(PeerId peer, const std::string& text)
{
	if (!HasSession() || !m_IsHost)
		return Error{"only the host of a session can remove a player"};
	const ConnectionId connection = peer ? ConnectionOf(peer) : 0;
	if (!connection)
		return Error{std::format("no client in the session has the number {}", peer)};
	Part(connection, EndCause::Removed, text);
	return {};
}

void NetworkSession::Part(ConnectionId connection, EndCause cause, const std::string& text)
{
	const auto link = m_Links.find(connection);
	if (link == m_Links.end())
		return;
	const PeerId peer = link->second.Peer;
	SayFarewell(connection, cause, text);
	m_Transport->Close(connection);
	m_Links.erase(link);
	if (peer)
		RemoveMember(peer, cause, text);
	else
		Log::Debug("Network", "A player could not join: {}", text);
}

void NetworkSession::Break(ConnectionId connection, const std::string& what)
{
	const PeerId peer = m_Links.at(connection).Peer;
	if (peer) // A stranger is told of by Part.
		Log::Warning("Network", "The peer {} sent invalid data: {}", peer, what);
	if (m_IsHost)
	{
		Part(connection, EndCause::Broken, what);
		return;
	}
	SayFarewell(connection, EndCause::Left, {});
	End(EndCause::Broken, what);
}

void NetworkSession::End(EndCause cause, const std::string& text)
{
	for (const auto& [connection, link] : m_Links)
		m_Transport->Close(connection);
	m_Transport->StopListening();
	m_Links.clear();
	m_Members.clear();
	m_Newest.clear();
	m_Early.clear();
	m_EarlyBytes = 0;
	m_State = SessionState::Ended;
	m_IsHost = false;
	m_Me = 0;
	m_Events.push_back({.What = SessionEvent::Kind::Ended, .Cause = cause, .Text = text});
	Log::Info("Network", "The session has ended{}{}", text.empty() ? "" : ": ", text);
}

// --- receiving -------------------------------------------------------------------------------------------------------

std::vector<SessionEvent> NetworkSession::Receive(double seconds)
{
	m_Now += seconds;
	for (auto& [connection, link] : m_Links)
	{
		// What came while this program stood still comes all at once, and is not too much for that.
		const auto refill = [&](double& left, double aSecond)
		{ left = std::min(left, aSecond * s_SecondsSavedUp) + aSecond * seconds; };
		refill(link.MessagesLeft, m_Settings.MostMessagesASecond);
		refill(link.BytesLeft, m_Settings.MostBytesASecond);
	}
	std::vector<TransportEvent> events;
	m_Transport->Update(seconds, events);
	for (TransportEvent& event : events)
		Handle(event);
	WatchTime(seconds);
	return std::exchange(m_Events, {});
}

void NetworkSession::WatchTime(double seconds)
{
	seconds = std::min(seconds, s_LongestStep);
	std::vector<ConnectionId> connections; // Some may go.
	for (const auto& [connection, link] : m_Links)
		connections.push_back(connection);
	for (const ConnectionId connection : connections)
	{
		const auto found = m_Links.find(connection);
		if (found == m_Links.end())
			continue;
		Link& link = found->second;
		link.Silence = std::exchange(link.WasHeard, false) ? 0 : link.Silence + seconds;
		if (link.Peer == 0)
			link.Age += seconds;
		if (link.Peer == 0 && link.Age > m_Settings.SecondsToJoin)
		{
			if (m_IsHost)
				Part(connection, EndCause::Unreachable, "there was no answer");
			else
				End(EndCause::Unreachable,
					std::format("the host did not answer within {} seconds", m_Settings.SecondsToJoin));
			continue;
		}
		if (link.Peer != 0 && link.Silence > m_Settings.SecondsOfSilence)
		{
			const std::string text = std::format("there was no message for {} seconds", m_Settings.SecondsOfSilence);
			if (m_IsHost)
				Part(connection, EndCause::Lost, text);
			else
				End(EndCause::Lost, text);
			continue;
		}
		link.UntilPing -= seconds;
		if (link.Peer == 0 || link.UntilPing > 0)
			continue;
		link.UntilPing = s_SecondsBetweenPings;
		link.Pings.emplace_back(++link.LastPing, m_Now);
		if (link.Pings.size() > s_MostPings)
			link.Pings.pop_front();
		PacketWriter packet;
		packet.Bits(static_cast<uint64_t>(PacketKind::Ping), s_KindBits);
		packet.Unsigned(link.LastPing);
		SendPacket(connection, s_OwnChannel, Delivery::Unreliable, packet.Written());
	}
}

void NetworkSession::Handle(TransportEvent& event)
{
	const ConnectionId connection = event.Connection;
	auto found = m_Links.find(connection);
	if (event.What == TransportEvent::Kind::Connected && event.IsIncoming)
	{
		// One that comes while the session ends, or to a guest, has no business here.
		if (!HasSession() || !m_IsHost ||
			std::ranges::count(m_Links, PeerId{0}, [](const auto& entry) { return entry.second.Peer; }) >=
				static_cast<ptrdiff_t>(s_MostStrangers))
		{
			m_Transport->Close(connection);
			return;
		}
		Link link;
		link.WasReached = true;
		link.MessagesLeft = s_SecondsSavedUp * m_Settings.MostMessagesASecond;
		link.BytesLeft = s_SecondsSavedUp * m_Settings.MostBytesASecond;
		m_Links[connection] = std::move(link);
		return;
	}
	if (found == m_Links.end())
		return;
	Link& link = found->second;
	link.WasHeard = true;
	switch (event.What)
	{
	case TransportEvent::Kind::Connected:
	{
		link.WasReached = true;
		PacketWriter packet;
		packet.Bits(static_cast<uint64_t>(PacketKind::Hello), s_KindBits);
		packet.Bits(s_Magic, 32);
		packet.Unsigned(s_Protocol);
		packet.Text(m_Settings.Game);
		packet.Unsigned(m_Settings.Version);
		packet.Bits(m_Settings.Content, 64);
		packet.Text(m_Settings.Name);
		SendOwn(connection, packet);
		return;
	}
	case TransportEvent::Kind::Closed:
		HandleClosed(connection, event.Reason);
		return;
	case TransportEvent::Kind::Message:
		HandlePacket(connection, link, event);
		return;
	}
}

void NetworkSession::HandleClosed(ConnectionId connection, const std::string& reason)
{
	const Link link = std::move(m_Links.at(connection));
	m_Links.erase(connection);
	const bool saidWhy = link.Farewell != EndCause::None;
	const EndCause cause = saidWhy ? link.Farewell : link.WasReached ? EndCause::Lost : EndCause::Unreachable;
	const std::string& text = saidWhy ? link.FarewellText : reason;
	if (!m_IsHost)
		End(cause, text);
	else if (link.Peer)
		RemoveMember(link.Peer, cause, text);
}

void NetworkSession::HandlePacket(ConnectionId connection, Link& link, const TransportEvent& event)
{
	link.Counts.BytesReceived += event.Bytes.size();
	link.MessagesLeft -= 1;
	link.BytesLeft -= static_cast<double>(event.Bytes.size());
	// Only guests are held to it: the host passes on what all others send, and a guest can go.
	if (m_IsHost && (link.MessagesLeft < 0 || link.BytesLeft < 0))
	{
		Break(connection, "too many messages");
		return;
	}

	PacketReader packet(event.Bytes);
	const uint64_t bits = packet.Bits(s_KindBits);
	const auto kind = static_cast<PacketKind>(bits);
	if (bits > static_cast<uint64_t>(PacketKind::Last))
		packet.Fail("it has an unknown type");
	else if ((kind == PacketKind::Message) != (event.Channel != s_OwnChannel))
		packet.Fail("it arrived on the wrong channel");
	else if (m_IsHost && link.Peer == 0 && kind != PacketKind::Hello && kind != PacketKind::Farewell)
		packet.Fail("it arrived before the player was identified");
	else
		switch (kind)
		{
		case PacketKind::Hello:
			if (!m_IsHost || link.Peer != 0)
			{
				packet.Fail("an unexpected identification");
				break;
			}
			// It may end this connection, and has said so itself then.
			HandleHello(connection, link, packet);
			if (!m_Links.contains(connection))
				return;
			break;
		case PacketKind::Welcome:
			if (m_IsHost || m_State != SessionState::Joining)
				packet.Fail("an unexpected request to join");
			else
				HandleWelcome(packet);
			break;
		case PacketKind::Joined:
			if (!HasSession() || m_IsHost)
				packet.Fail("only the host can announce new players");
			else
				HandleJoined(packet);
			break;
		case PacketKind::Left:
		{
			const uint64_t peer = packet.Unsigned();
			const auto cause = static_cast<EndCause>(packet.Ranged(0, static_cast<int64_t>(EndCause::Broken)));
			const std::string text = packet.Text(s_LongestText);
			if (!HasSession() || m_IsHost || peer == m_Me || peer == Host || peer > UINT32_MAX)
				packet.Fail("only the host can announce that a player has left");
			if (packet.Finish())
				RemoveMember(static_cast<PeerId>(peer), cause, CleanLine(text, s_LongestText));
			break;
		}
		case PacketKind::Farewell:
		{
			const auto cause = static_cast<EndCause>(packet.Ranged(0, static_cast<int64_t>(EndCause::Broken)));
			const std::string text = packet.Text(s_LongestText);
			if (!packet.Finish())
				break;
			// What was sent before it may still come on other channels, so the end is when the connection is closed. A
			// guest can only say of themself that they leave.
			link.Farewell = m_IsHost || cause == EndCause::None ? EndCause::Left : cause;
			link.FarewellText = m_IsHost ? std::string() : CleanLine(text, s_LongestText);
			break;
		}
		case PacketKind::Message:
			HandleMessage(link, event, packet);
			break;
		case PacketKind::Ping:
		{
			const uint64_t number = packet.Unsigned();
			if (!packet.Finish())
				break;
			PacketWriter answer;
			answer.Bits(static_cast<uint64_t>(PacketKind::Pong), s_KindBits);
			answer.Unsigned(number);
			SendPacket(connection, s_OwnChannel, Delivery::Unreliable, answer.Written());
			break;
		}
		case PacketKind::Pong:
		{
			const uint64_t number = packet.Unsigned();
			if (!packet.Finish())
				break;
			// One that nobody waits for is no mistake: it may have come twice.
			const auto sent =
				std::ranges::find(link.Pings, number, [](const auto& ping) { return uint64_t{ping.first}; });
			if (sent == link.Pings.end())
				break;
			const double took = m_Now - sent->second;
			link.Counts.Ping = link.Counts.Ping ? *link.Counts.Ping * 0.8 + took * 0.2 : took;
			link.Pings.erase(sent);
			break;
		}
		}
	if (const Result<void> good = packet.Finish(); !good && m_Links.contains(connection))
		Break(connection, good.GetError().Message);
}

void NetworkSession::HandleHello(ConnectionId connection, Link& link, PacketReader& packet)
{
	const bool isKnown = packet.Bits(32) == s_Magic && packet.Unsigned() == s_Protocol;
	if (packet.IsGood() && !isKnown)
	{
		// Whatever comes after that may be written in another way.
		Part(connection, EndCause::OtherVersion, "the host uses another version of the engine");
		return;
	}
	const std::string game = packet.Text(s_LongestGame);
	const uint64_t version = packet.Unsigned();
	const uint64_t content = packet.Bits(64);
	const std::string name = packet.Text(s_LongestName);
	if (!packet.Finish())
		return;
	if (game != m_Settings.Game)
		return Part(connection, EndCause::OtherGame, "the host plays another game");
	if (version != m_Settings.Version)
		return Part(connection, EndCause::OtherVersion,
			std::format("the host has version {} of the game, and this is version {}", m_Settings.Version, version));
	if (content != m_Settings.Content)
		return Part(connection, EndCause::OtherContent, "the host has different game files");
	if (m_Members.size() >= m_Settings.MostMembers)
		return Part(connection, EndCause::Full, std::format("all {} places are taken", m_Settings.MostMembers));

	const SessionMember member{m_LastPeer + 1, CleanLine(name, s_LongestName)};
	PacketWriter welcome;
	welcome.Bits(static_cast<uint64_t>(PacketKind::Welcome), s_KindBits);
	welcome.Unsigned(member.Id);
	welcome.Unsigned(m_Members.size());
	for (const SessionMember& other : m_Members)
	{
		welcome.Unsigned(other.Id);
		welcome.Text(other.Name);
	}
	PacketWriter joined;
	joined.Bits(static_cast<uint64_t>(PacketKind::Joined), s_KindBits);
	joined.Unsigned(member.Id);
	joined.Text(member.Name);
	const std::vector<SessionMember> others = m_Members;
	link.Peer = member.Id;
	Log::Info("Network", "The peer {} has joined, '{}'", member.Id, member.Name);
	AddMember(member);
	SendOwn(connection, welcome); // Before the others are told: one of them may turn out to be gone.
	for (const SessionMember& other : others)
		if (const ConnectionId to = ConnectionOf(other.Id))
			SendOwn(to, joined);
}

void NetworkSession::HandleWelcome(PacketReader& packet)
{
	const auto readPeer = [&]
	{
		const uint64_t peer = packet.Unsigned();
		if (peer == 0 || peer > UINT32_MAX)
			packet.Fail("a member has an invalid number");
		return static_cast<PeerId>(peer);
	};
	const PeerId me = readPeer();
	const uint64_t count = packet.Unsigned();
	std::vector<SessionMember> members;
	for (uint64_t i = 0; i < count && packet.IsGood(); i++)
	{
		const PeerId peer = readPeer();
		members.push_back({peer, CleanLine(packet.Text(s_LongestName), s_LongestName)});
		// As they came, and all before this one.
		if (peer >= me || (i == 0 ? peer != Host : peer <= members[i - 1].Id))
			packet.Fail("the members are in the wrong order");
	}
	if (members.empty())
		packet.Fail("the host is not among the members");
	if (!packet.Finish())
		return;
	m_State = SessionState::Running;
	m_Me = me;
	m_Links.begin()->second.Peer = Host;
	// Oneself first, so that a game knows who it is when it hears of the others.
	AddMember({me, m_Settings.Name});
	for (SessionMember& member : members)
		AddMember(std::move(member));
	std::ranges::sort(m_Members, {}, &SessionMember::Id);
}

void NetworkSession::HandleJoined(PacketReader& packet)
{
	const uint64_t peer = packet.Unsigned();
	std::string name = CleanLine(packet.Text(s_LongestName), s_LongestName);
	if (peer <= m_LastPeer || peer > UINT32_MAX)
		packet.Fail("a new member has a number that is already used");
	if (packet.Finish())
		AddMember({static_cast<PeerId>(peer), std::move(name)});
}

void NetworkSession::HandleMessage(Link& link, const TransportEvent& event, PacketReader& packet)
{
	const uint64_t wayBits = packet.Bits(2);
	const uint64_t name = packet.Unsigned();
	const auto way = static_cast<SendWay>(wayBits);
	const uint64_t number = way == SendWay::Newest ? packet.Unsigned() : 0;
	const std::span<const std::byte> bytes = packet.Rest();
	if (wayBits > static_cast<uint64_t>(SendWay::Newest) || name > UINT32_MAX || number > UINT32_MAX)
		packet.Fail("a message has an invalid recipient");
	else if ((way == SendWay::Reliable) != (event.Way == Delivery::Reliable))
		packet.Fail("a message arrived with the wrong type of delivery");
	else if (bytes.size() > m_Settings.MostBytes)
		packet.Fail(std::format("a message is larger than {} bytes", m_Settings.MostBytes));
	if (!packet.Finish())
		return;
	const auto channel = static_cast<uint8_t>(event.Channel - 1);
	const auto count = static_cast<uint32_t>(number);
	const auto peer = static_cast<PeerId>(name);
	if (!m_IsHost)
	{
		if (peer != m_Me)
			Deliver(peer, way, channel, count, bytes);
		return;
	}
	// Who it is from says the connection.
	const PeerId from = link.Peer;
	if (peer == Host || peer == 0)
		Deliver(from, way, channel, count, bytes);
	if (peer == Host)
		return;
	const std::vector<SessionMember> members = m_Members;
	for (const SessionMember& member : members)
		if (member.Id != from && (peer == 0 || member.Id == peer))
			if (const ConnectionId connection = ConnectionOf(member.Id))
				SendMessage(connection, from, way, channel, count, bytes);
}

void NetworkSession::Deliver(
	PeerId from, SendWay way, uint8_t channel, uint32_t number, std::span<const std::byte> bytes)
{
	SessionEvent event{
		.What = SessionEvent::Kind::Message, .Peer = from, .Channel = channel, .Bytes = {bytes.begin(), bytes.end()}};
	if (!FindMember(from))
	{
		// Either they are gone already, or it was faster than the word that they have come.
		if (from <= m_LastPeer || way != SendWay::Reliable)
			return;
		m_EarlyBytes += sizeof(event) + bytes.size();
		if (m_EarlyBytes > s_MostEarlyBytes)
			return End(EndCause::Broken, "the host sent messages from an unknown player");
		m_Early[from].push_back(std::move(event));
		return;
	}
	if (way == SendWay::Newest)
	{
		uint32_t& last = m_Newest[from][channel];
		if (number <= last)
			return;
		last = number;
	}
	m_Events.push_back(std::move(event));
}

} // namespace Engine
