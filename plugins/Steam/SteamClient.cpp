#include "SteamClient.h"

#include "SteamLobbies.h"

#include <algorithm>
#include <cassert>
#include <charconv>
#include <format>
#include <map>
#include <utility>

namespace Steam
{

using namespace Engine;

std::string AddressOf(uint64_t account)
{
	return std::format("{}{}", s_AddressStart, account);
}

std::optional<uint64_t> ReadAccount(std::string_view digits)
{
	uint64_t id = 0;
	const char* end = digits.data() + digits.size();
	const auto [stop, error] = std::from_chars(digits.data(), end, id);
	// The upper half is the same for all people. Lobbies, groups and servers have others.
	if (error == std::errc() && stop == end && id >> 32 == 0x01100001 && static_cast<uint32_t>(id) != 0)
		return id;
	return {};
}

Result<uint64_t> ReadAddress(const std::string& address)
{
	if (address.starts_with(s_AddressStart))
		if (const std::optional<uint64_t> id = ReadAccount(std::string_view(address).substr(s_AddressStart.size())))
			return *id;
	return Error{std::format("'{}' is not a Steam address. It has to be '{}' and the 17 digits of a player's Steam ID, "
							 "which start with 7656119",
		address, s_AddressStart)};
}

std::string DescribeEnd(int why, bool wasOpen, const std::string& other)
{
	switch (why)
	{
	case Cause::NobodyHosts:
		return std::format("no game is hosted at {}", other);
	case Cause::Offline:
		return "Steam is in offline mode on this computer";
	case Cause::NoRights:
		return "Steam does not allow this account to connect to others in this game";
	case Cause::OtherIsSilent:
	case Cause::NoAnswer:
		return wasOpen ? "the other side no longer answers" : std::format("there is no answer from {}", other);
	case Cause::NoSteam:
		return "this computer is not connected to Steam";
	default:
		break;
	}
	if (why <= Cause::LastOfPrograms)
		return wasOpen ? "the other side closed the connection" : std::format("{} refused the connection", other);
	if (why >= Cause::NoRelay && why <= Cause::LastOfOurSide)
		return std::format("this computer cannot reach Steam's network (Steam error {})", why);
	return std::format("the connection to {} failed (Steam error {})", other, why);
}

std::string DescribeNoLobby(int why)
{
	switch (why)
	{
	case LobbyCause::Offline:
		return "this computer is not connected to Steam";
	case LobbyCause::NoRights:
		return "Steam does not allow this account to have lobbies in this game";
	case LobbyCause::NoAnswer:
		return "Steam does not answer";
	case LobbyCause::TooMany:
	case LobbyCause::TooOften:
		return "this account has asked Steam for lobbies too often. Wait a few minutes and try again";
	default:
		return std::format("Steam has a problem with lobbies (Steam error {})", why);
	}
}

class SteamTransport final : public Transport
{
public:
	explicit SteamTransport(std::shared_ptr<SteamClient> client)
		: m_Client(std::move(client))
	{
		m_Client->m_Transports.push_back(this);
	}
	~SteamTransport() override
	{
		StopListening();
		while (!m_Lines.empty())
			Close(m_Lines.begin()->first);
		std::erase(m_Client->m_Transports, this);
	}

	Result<void> Listen(const std::string& address) override
	{
		if (const Result<void> good = CheckIsStarted(); !good)
			return good;
		const uint64_t me = Port().Me();
		if (address != s_AddressStart)
		{
			const Result<uint64_t> id = ReadAddress(address);
			if (!id)
				return id.GetError();
			if (*id != me)
				return Error{std::format("others reach this computer at {}, the account that is signed in to Steam "
										 "here, and not at {}. '{}' alone is enough",
					AddressOf(me), address, s_AddressStart)};
		}
		if (m_Client->m_Listener)
			return Error{std::format(
				"{} is already listening at {}", m_Client->m_Listener == this ? "it" : "another one", AddressOf(me))};
		if (!Port().Listen())
			return Error{"Steam does not allow others to connect to this program"};
		m_Client->m_Listener = this;
		return {};
	}
	std::string Address() const override
	{
		return m_Client->m_Listener == this ? AddressOf(m_Client->m_Port->Me()) : "";
	}
	void StopListening() override
	{
		// Steam goes on listening: it would cut off everybody who came in that way. Who comes now is sent away.
		if (m_Client->m_Listener == this)
			m_Client->m_Listener = nullptr;
	}

	Result<ConnectionId> Connect(const std::string& address) override
	{
		if (const Result<void> good = CheckIsStarted(); !good)
			return good.GetError();
		const Result<uint64_t> id = ReadAddress(address);
		if (!id)
			return id.GetError();
		const SteamConnection steam = Port().Connect(*id);
		if (steam == 0)
			return Error{std::format("Steam could not connect to {}", address)};
		m_Lines[++m_Last] = {.Steam = steam, .Other = address};
		return m_Last;
	}
	void Close(ConnectionId connection) override
	{
		if (const auto line = m_Lines.find(connection); line != m_Lines.end())
		{
			Port().Close(line->second.Steam, Cause::Closed);
			m_Lines.erase(line);
		}
		std::erase_if(m_Arrived, [&](const TransportEvent& event) { return event.Connection == connection; });
	}
	Result<void> Send(ConnectionId connection, uint8_t channel, Delivery way, std::span<const std::byte> bytes) override
	{
		assert(channel < Channels && bytes.size() <= MostBytes);
		const auto line = m_Lines.find(connection);
		if (line == m_Lines.end())
			return {};
		if (Port().Send(line->second.Steam, channel, way == Delivery::Reliable, bytes) == SendResult::Full)
			return Error{std::format(
				"the connection to {} is too slow for the amount of data that is sent", line->second.Other)};
		line->second.HasSent = true;
		return {};
	}
	void Flush() override
	{
		for (auto& [id, line] : m_Lines)
			if (std::exchange(line.HasSent, false))
				Port().Flush(line.Steam);
	}

	// Steam has a clock of its own.
	void Update(double, std::vector<TransportEvent>& events) override
	{
		m_Client->Update();
		std::vector<ConnectionId> open;
		for (const auto& [id, line] : m_Lines)
			if (line.IsOpen)
				open.push_back(id);
		for (const ConnectionId id : open)
			Receive(id);
		events.insert(events.end(), std::move_iterator(m_Arrived.begin()), std::move_iterator(m_Arrived.end()));
		m_Arrived.clear();
	}
	ConnectionNumbers Numbers(ConnectionId connection) const override
	{
		const auto line = m_Lines.find(connection);
		return line == m_Lines.end() ? ConnectionNumbers() : m_Client->m_Port->Numbers(line->second.Steam);
	}

	void Welcome(SteamConnection steam)
	{
		if (Port().Accept(steam))
			m_Lines[++m_Last] = {.Steam = steam, .Other = "who connected", .IsIncoming = true};
		else
			Port().Close(steam, Cause::Closed);
	}
	// False: it is not about one of these connections.
	bool Take(const SteamNews& news)
	{
		const auto found =
			std::ranges::find_if(m_Lines, [&](const auto& line) { return line.second.Steam == news.Connection; });
		if (found == m_Lines.end())
			return false;
		const ConnectionId id = found->first;
		Line& line = found->second;
		if (news.What == SteamNews::Kind::Opened && !std::exchange(line.IsOpen, true))
			m_Arrived.push_back(
				{.What = TransportEvent::Kind::Connected, .Connection = id, .IsIncoming = line.IsIncoming});
		if (news.What == SteamNews::Kind::Closed)
		{
			// What was sent before the end still counts.
			if (!line.IsOpen || Receive(id))
				End(id, DescribeEnd(news.Why, line.IsOpen, line.Other));
		}
		return true;
	}
	void EndAll(const std::string& reason)
	{
		while (!m_Lines.empty())
			End(m_Lines.begin()->first, reason);
	}

private:
	struct Line
	{
		SteamConnection Steam = 0;
		std::string Other;
		bool IsIncoming = false;
		bool IsOpen = false;
		bool HasSent = false; // Since the last Flush.
	};

	SteamPort& Port() { return *m_Client->m_Port; }
	Result<void> CheckIsStarted() const
	{
		return m_Client->m_IsStarted ? Result<void>() : Error{"Steam was closed on this computer"};
	}
	// False: what came is not to be borne, and it was closed.
	bool Receive(ConnectionId id)
	{
		std::vector<SteamMessage> messages;
		Port().Receive(m_Lines.at(id).Steam, messages);
		for (SteamMessage& message : messages)
		{
			if (message.Lane >= Channels || message.Bytes.size() > MostBytes)
			{
				End(id, "the other side sent data that does not come from a game of this engine");
				return false;
			}
			m_Arrived.push_back({.What = TransportEvent::Kind::Message,
				.Connection = id,
				.Channel = static_cast<uint8_t>(message.Lane),
				.Way = message.IsReliable ? Delivery::Reliable : Delivery::Unreliable,
				.Bytes = std::move(message.Bytes)});
		}
		return true;
	}
	void End(ConnectionId id, std::string reason)
	{
		const Line line = m_Lines.at(id);
		m_Lines.erase(id);
		Port().Close(line.Steam, Cause::Closed);
		// Somebody who came and gave up at once was never told of.
		if (line.IsOpen || !line.IsIncoming)
			m_Arrived.push_back({.What = TransportEvent::Kind::Closed, .Connection = id, .Reason = std::move(reason)});
	}

	std::shared_ptr<SteamClient> m_Client;
	std::map<ConnectionId, Line> m_Lines;
	std::vector<TransportEvent> m_Arrived;
	ConnectionId m_Last = 0;
};

Result<std::unique_ptr<Transport>> SteamClient::Open(const std::shared_ptr<SteamClient>& client, uint32_t app)
{
	if (const Result<void> good = client->Start(app); !good)
		return good.GetError();
	return std::unique_ptr<Transport>(std::make_unique<SteamTransport>(client));
}

std::unique_ptr<LobbyService> SteamClient::OpenLobbies(const std::shared_ptr<SteamClient>& client, uint32_t app)
{
	return std::make_unique<SteamLobbies>(client, app);
}

Result<void> SteamClient::Start(uint32_t app)
{
	if (m_IsStarted && app != m_App)
		return Error{std::format("Steam runs with the App ID {} in this program, but the project now has {}. The "
								 "change takes effect after a restart of the program",
			m_App, app)};
	if (m_IsStarted)
		return {};
	if (const Result<void> good = m_Port->Start(app); !good)
		return good;
	m_IsStarted = true;
	m_App = app;
	m_Tell(std::format(
		"Steam was started with the App ID {}. It now shows that {} is being played", app, AddressOf(m_Port->Me())));
	return {};
}

void SteamClient::Update()
{
	if (!m_IsStarted)
		return;
	std::vector<SteamNews> all;
	const bool isRunning = m_Port->Update(all);
	for (const SteamNews& news : all)
		Hand(news);
	if (isRunning)
		return;
	End("Steam was closed on this computer");
	m_Tell("Steam was closed on this computer. When it is running again, it is used again as soon as a game wants to "
		   "connect to others");
}

void SteamClient::Hand(const SteamNews& news)
{
	if (news.What >= SteamNews::Kind::LobbyMade)
	{
		HandLobbies(news);
		return;
	}
	if (news.What != SteamNews::Kind::Asked)
	{
		// That nobody takes it is no mistake: it may have been closed here since.
		static_cast<void>(
			std::ranges::any_of(m_Transports, [&](SteamTransport* transport) { return transport->Take(news); }));
		return;
	}
	if (m_Listener)
		m_Listener->Welcome(news.Connection);
	else
		m_Port->Close(news.Connection, Cause::NobodyHosts);
}

void SteamClient::HandLobbies(const SteamNews& news)
{
	switch (news.What)
	{
	case SteamNews::Kind::LobbyMade:
		m_IsMaking = false;
		if (SteamLobbies* maker = std::exchange(m_Maker, nullptr))
			maker->TakeMade(news.Lobby, news.Why);
		else if (news.Lobby != 0)
			m_Port->LeaveLobby(news.Lobby);
		break;
	case SteamNews::Kind::LobbiesFound:
		if (SteamLobbies* seeker = std::exchange(m_Seeker, nullptr))
			seeker->TakeFound(news.Lobbies, news.Why);
		break;
	case SteamNews::Kind::LobbyRead:
		for (SteamLobbies* lobbies : m_Lobbies)
			lobbies->TakeRead(news.Lobby, news.Why);
		break;
	case SteamNews::Kind::LobbyLost:
		for (SteamLobbies* lobbies : m_Lobbies)
			lobbies->TakeLost(news.Lobby);
		break;
	case SteamNews::Kind::Invited:
		m_Invited = news.Lobby;
		break;
	default:
		break;
	}
}

void SteamClient::Stop()
{
	if (m_IsStarted)
		End("Steam was shut down in this program");
}

void SteamClient::End(const std::string& reason)
{
	for (SteamTransport* transport : m_Transports)
		transport->EndAll(reason);
	for (SteamLobbies* lobbies : m_Lobbies)
		lobbies->End(reason);
	m_Listener = nullptr;
	m_IsMaking = false;
	m_Maker = m_Seeker = nullptr;
	m_Invited = 0;
	m_IsStarted = false;
	m_Port->Stop();
}

} // namespace Steam
