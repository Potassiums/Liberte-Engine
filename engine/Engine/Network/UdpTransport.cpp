#include "Engine/Network/UdpTransport.h"

#include "Engine/Core/Log.h"
#include "Engine/Network/UdpSocket.h"

#include <enet/enet.h>

#include <algorithm>
#include <cassert>
#include <charconv>
#include <chrono>
#include <format>
#include <iterator>
#include <optional>
#include <thread>
#include <utility>

namespace Engine
{

namespace
{

constexpr const char* s_Start = "udp:";
constexpr uint32_t s_Hello = 0x4C557031; // Says that it is a UdpTransport that connects, and none of another kind.
constexpr uint32_t s_Goodbye = 1;        // Without it the connection was lost.
constexpr size_t s_MostPeers = 1024;     // Of one that listens. A session has at most 1000 members.
constexpr double s_SecondsToConnect = 5;
constexpr double s_LongestStep = 0.25; // What this program stood still is not the fault of the other side.
// How long the other side may say nothing. Longer than a session waits, because that knows better.
constexpr uint32_t s_LeastSilence = 20'000;
constexpr uint32_t s_MostSilence = 30'000;
constexpr size_t s_MostWaiting = 4 * 1024 * 1024; // Of one connection, in either direction.
constexpr int s_MostEventsAtOnce = 20'000;
constexpr auto s_LongestGoodbye = std::chrono::milliseconds(250);
constexpr double s_SecondsForGoodbye = 1; // Who has not heard of the end by then is not waited for.

struct Wanted
{
	std::string Host; // Empty: none was named.
	uint16_t Port = 0;
};

Result<Wanted> ReadAddress(const std::string& address, bool isToListen, uint16_t port)
{
	const std::string like =
		isToListen ? "It has to look like 'udp:' or 'udp:7777'" : "It has to look like 'udp:192.168.0.5:7777'";
	const Error wrong{std::format("'{}' is not the address of a computer. {}", address, like)};
	if (!address.starts_with(s_Start))
		return wrong;
	std::string rest = address.substr(std::string_view(s_Start).size());
	Wanted out{.Port = port};
	const size_t colon = rest.rfind(':');
	const bool isPortAlone = colon == std::string::npos && !rest.empty() &&
							 std::ranges::all_of(rest, [](char c) { return c >= '0' && c <= '9'; });
	if (colon != std::string::npos || isPortAlone)
	{
		const std::string_view digits = std::string_view(rest).substr(isPortAlone ? 0 : colon + 1);
		const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), out.Port);
		if (error != std::errc() || end != digits.data() + digits.size())
			return Error{std::format("'{}' has no valid port. Ports are 1 to 65535", address)};
		if (!isPortAlone && colon == 0)
			return wrong;
		rest.resize(isPortAlone ? 0 : colon);
	}
	out.Host = std::move(rest);
	if (!isToListen && out.Host.empty())
		return wrong;
	if (!isToListen && out.Port == 0)
		return Error{std::format("'{}' has no valid port. Ports are 1 to 65535", address)};
	return out;
}

} // namespace

// --- the sockets of this program -------------------------------------------------------------------------------------

class UdpNetwork
{
public:
	struct Link // Between two sockets.
	{
		ENetPeer* Peer = nullptr;
		const UdpTransport* Of = nullptr; // Whose it was, also after it was closed.
		UdpTransport* Owner = nullptr;    // Null: it is closed, and only says goodbye.
		ConnectionId Id = 0;
		bool IsConnected = false;
		double Age = 0; // Until it is connected, and from when it is closed.
		std::string Address;
		size_t BytesWaiting = 0;
	};
	struct Socket
	{
		ENetHost* Host = nullptr;
		UdpAddress At; // As it was asked for. Of one that connects: nothing.
		UdpTransport* Listener = nullptr;
		std::vector<std::unique_ptr<Link>> Links;
	};

	UdpNetwork() = default;
	~UdpNetwork();
	UdpNetwork(const UdpNetwork&) = delete;
	UdpNetwork& operator=(const UdpNetwork&) = delete;

	bool IsGood() const { return m_Use.IsGood(); }
	Result<void> Listen(UdpTransport& transport, const UdpAddress& at);
	void StopListening(const UdpTransport& transport);
	Result<ConnectionId> Connect(UdpTransport& transport, const UdpAddress& to, const std::string& address);
	Link* Find(const UdpTransport& transport, ConnectionId connection);
	void Close(Link& link);
	void Flush(const UdpTransport& transport);
	void Update(const UdpTransport& transport, double seconds);
	void Leave(UdpTransport& transport);

private:
	void Serve(Socket& socket);
	static void Handle(Socket& socket, ENetEvent& event);
	static void Tell(Link& link, TransportEvent event);
	static void Drop(Socket& socket, const Link* link) // Its peer is reset already.
	{
		std::erase_if(socket.Links, [&](const auto& one) { return one.get() == link; });
	}
	void CloseUnused();
	static void Destroy(Socket& socket);

	UdpUse m_Use;
	std::vector<std::unique_ptr<Socket>> m_Sockets;
};

// Nobody may come in while nobody listens. Then it is as if there was nothing at this port.
static int ENET_CALLBACK LeaveOutNewOnes(ENetHost* host, ENetEvent*)
{
	constexpr int nobodyYet = 0x0FFF; // What a packet has in place of a number before there is a connection.
	if (host->receivedDataLength < 2)
		return 1;
	const int peer = (host->receivedData[0] << 8 | host->receivedData[1]) & 0x0FFF;
	return peer == nobodyYet ? 1 : 0;
}

UdpNetwork::~UdpNetwork()
{
	for (const auto& socket : m_Sockets)
		Destroy(*socket);
}

void UdpNetwork::Destroy(Socket& socket)
{
	// Before the links: what still waits to be sent counts itself off there.
	enet_host_destroy(socket.Host);
	socket.Links.clear();
}

static ENetHost* MakeHost(const std::optional<UdpAddress>& at, size_t mostPeers)
{
	ENetAddress address{};
	if (at)
		address = {at->Host, at->Port};
	ENetHost* host = enet_host_create(at ? &address : nullptr, mostPeers, Transport::Channels, 0, 0);
	if (host)
	{
		host->maximumPacketSize = Transport::MostBytes;
		host->maximumWaitingData = s_MostWaiting;
		IgnoreUnreachable(static_cast<uint64_t>(host->socket));
	}
	return host;
}

Result<void> UdpNetwork::Listen(UdpTransport& transport, const UdpAddress& at)
{
	Socket* socket = nullptr;
	for (const auto& one : m_Sockets)
		if (at.Port != 0 && one->At == at)
			socket = one.get();
	if (socket && socket->Listener)
		return Error{std::format("another one is already listening at udp:{}", at.ToText())};
	if (!socket)
	{
		ENetHost* host = MakeHost(at, s_MostPeers);
		if (!host)
			return Error{std::format("it cannot listen on port {}. Another program uses it, or {} is not an address of "
									 "this computer. Port 0 uses any free port",
				at.Port, at.HostText())};
		socket = m_Sockets.emplace_back(std::make_unique<Socket>()).get();
		socket->Host = host;
		socket->At = {at.Host, host->address.port};
	}
	socket->Listener = &transport;
	socket->Host->intercept = nullptr;
	UdpAddress others = socket->At;
	if (others.Host == ENET_HOST_ANY)
	{
		const std::vector<UdpAddress> own = OwnAddresses();
		others.Host = own.empty() ? UdpAddress::ThisComputer(0).Host : own.front().Host;
	}
	transport.m_Address = s_Start + others.ToText();
	return {};
}

void UdpNetwork::StopListening(const UdpTransport& transport)
{
	for (const auto& socket : m_Sockets)
		if (socket->Listener == &transport)
		{
			socket->Listener = nullptr;
			socket->Host->intercept = LeaveOutNewOnes;
		}
	CloseUnused();
}

Result<ConnectionId> UdpNetwork::Connect(UdpTransport& transport, const UdpAddress& to, const std::string& address)
{
	// To this computer it goes from this computer alone: nothing else could be meant.
	const std::optional<UdpAddress> from =
		to.IsThisComputer() ? std::optional(UdpAddress::ThisComputer(0)) : std::nullopt;
	ENetHost* host = MakeHost(from, 1);
	const ENetAddress there{to.Host, to.Port};
	ENetPeer* peer = host ? enet_host_connect(host, &there, Transport::Channels, s_Hello) : nullptr;
	if (!peer)
	{
		if (host)
			enet_host_destroy(host);
		return Error{"the system does not provide a network socket"};
	}
	Socket& socket = *m_Sockets.emplace_back(std::make_unique<Socket>());
	socket.Host = host;
	Link& link = *socket.Links.emplace_back(std::make_unique<Link>());
	link.Peer = peer;
	link.Of = link.Owner = &transport;
	link.Id = ++transport.m_Last;
	link.Address = address;
	return link.Id;
}

UdpNetwork::Link* UdpNetwork::Find(const UdpTransport& transport, ConnectionId connection)
{
	for (const auto& socket : m_Sockets)
		for (const auto& link : socket->Links)
			if (link->Owner == &transport && link->Id == connection)
				return link.get();
	return nullptr;
}

void UdpNetwork::Close(Link& link)
{
	std::erase_if(link.Owner->m_Arrived, [&](const TransportEvent& event) { return event.Connection == link.Id; });
	link.Owner = nullptr;
	link.Age = 0;
	if (link.IsConnected)
	{
		// After all that was sent before has arrived.
		enet_peer_disconnect_later(link.Peer, s_Goodbye);
		return;
	}
	enet_peer_disconnect_now(link.Peer, s_Goodbye);
	for (const auto& socket : m_Sockets)
		Drop(*socket, &link);
	CloseUnused();
}

void UdpNetwork::Flush(const UdpTransport& transport)
{
	for (const auto& socket : m_Sockets)
		if (std::ranges::any_of(socket->Links, [&](const auto& link) { return link->Of == &transport; }))
			enet_host_flush(socket->Host);
}

void UdpNetwork::Tell(Link& link, TransportEvent event)
{
	if (!link.Owner)
		return;
	event.Connection = link.Id;
	link.Owner->m_Arrived.push_back(std::move(event));
}

void UdpNetwork::Handle(Socket& socket, ENetEvent& event)
{
	const auto found = std::ranges::find_if(socket.Links, [&](const auto& link) { return link->Peer == event.peer; });
	Link* link = found == socket.Links.end() ? nullptr : found->get();
	switch (event.type)
	{
	case ENET_EVENT_TYPE_CONNECT:
	{
		const bool isIncoming = !link;
		if (event.peer->channelCount < Transport::Channels ||
			(isIncoming && (!socket.Listener || event.data != s_Hello)))
		{
			if (link)
				Tell(*link,
					{.What = TransportEvent::Kind::Closed, .Reason = "another program answers at " + link->Address});
			enet_peer_disconnect_now(event.peer, 0);
			Drop(socket, link);
			return;
		}
		// ENet would leave out what is unreliable when the way takes longer than it did, and a game sends that because
		// it is needed now.
		enet_peer_throttle_configure(
			event.peer, ENET_PEER_PACKET_THROTTLE_INTERVAL, ENET_PEER_PACKET_THROTTLE_SCALE, 0);
		enet_peer_timeout(event.peer, ENET_PEER_TIMEOUT_LIMIT, s_LeastSilence, s_MostSilence);
		if (isIncoming)
		{
			link = socket.Links.emplace_back(std::make_unique<Link>()).get();
			link->Peer = event.peer;
			link->Of = link->Owner = socket.Listener;
			link->Id = ++socket.Listener->m_Last;
		}
		link->IsConnected = true;
		Tell(*link, {.What = TransportEvent::Kind::Connected, .IsIncoming = isIncoming});
		return;
	}
	case ENET_EVENT_TYPE_DISCONNECT:
		if (!link)
			return;
		Tell(*link, {.What = TransportEvent::Kind::Closed,
						.Reason = !link->IsConnected        ? "there is no answer from " + link->Address
								  : event.data == s_Goodbye ? "the other side closed the connection"
															: "the connection was lost"});
		Drop(socket, link);
		return;
	case ENET_EVENT_TYPE_RECEIVE:
	{
		const auto* bytes = reinterpret_cast<const std::byte*>(event.packet->data);
		if (link && event.channelID < Transport::Channels)
			Tell(*link,
				{.What = TransportEvent::Kind::Message,
					.Channel = event.channelID,
					.Way = event.packet->flags & ENET_PACKET_FLAG_RELIABLE ? Delivery::Reliable : Delivery::Unreliable,
					.Bytes = {bytes, bytes + event.packet->dataLength}});
		enet_packet_destroy(event.packet);
		return;
	}
	case ENET_EVENT_TYPE_NONE:
		return;
	}
}

void UdpNetwork::Serve(Socket& socket)
{
	// An error is one of the system, such as a cable that was pulled. It may pass, and if not the time runs out.
	ENetEvent event{};
	for (int i = 0; i < s_MostEventsAtOnce && enet_host_service(socket.Host, &event, 0) > 0; i++)
		Handle(socket, event);
}

// Takes in what has come for all of them. Time goes by only for the connections of the one that is updated: each of the
// others is told of it too.
void UdpNetwork::Update(const UdpTransport& transport, double seconds)
{
	seconds = std::min(seconds, s_LongestStep);
	for (const auto& socket : m_Sockets)
	{
		Serve(*socket);
		std::vector<Link*> silent;
		for (const auto& link : socket->Links)
		{
			if (link->Of == &transport && (!link->IsConnected || !link->Owner))
				link->Age += seconds;
			if (!link->IsConnected && link->Age > s_SecondsToConnect)
				silent.push_back(link.get());
		}
		for (Link* link : silent)
		{
			Tell(*link, {.What = TransportEvent::Kind::Closed, .Reason = "there is no answer from " + link->Address});
			enet_peer_reset(link->Peer);
			Drop(*socket, link);
		}
	}
	CloseUnused();
}

void UdpNetwork::Leave(UdpTransport& transport)
{
	StopListening(transport);
	std::vector<Link*> open;
	for (const auto& socket : m_Sockets)
		for (const auto& link : socket->Links)
			if (link->Owner == &transport)
				open.push_back(link.get());
	for (Link* link : open)
		Close(*link);
	const auto isWaitedFor = [&](const auto& link)
	{ return link->Of == &transport && link->Age < s_SecondsForGoodbye; };
	const auto end = std::chrono::steady_clock::now() + s_LongestGoodbye;
	while (std::ranges::any_of(
			   m_Sockets, [&](const auto& socket) { return std::ranges::any_of(socket->Links, isWaitedFor); }) &&
		   std::chrono::steady_clock::now() < end)
	{
		for (const auto& socket : m_Sockets)
			Serve(*socket);
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	for (const auto& socket : m_Sockets)
		std::erase_if(socket->Links,
			[&](const auto& link)
			{
				if (link->Of != &transport)
					return false;
				enet_peer_disconnect_now(link->Peer, s_Goodbye);
				return true;
			});
	CloseUnused();
}

void UdpNetwork::CloseUnused()
{
	std::erase_if(m_Sockets,
		[](const auto& socket)
		{
			if (socket->Listener || !socket->Links.empty())
				return false;
			Destroy(*socket);
			return true;
		});
}

Result<std::shared_ptr<UdpNetwork>> OpenUdp()
{
	auto network = std::make_shared<UdpNetwork>();
	if (!network->IsGood())
		return Error{"the system does not provide a network socket"};
	return network;
}

// --- one transport ---------------------------------------------------------------------------------------------------

UdpTransport::UdpTransport(std::shared_ptr<UdpNetwork> network, uint16_t port)
	: m_Network(std::move(network)),
	  m_Port(port)
{
}

UdpTransport::~UdpTransport()
{
	m_Network->Leave(*this);
}

static Error OnlyHere(const std::string& address)
{
	return Error{
		std::format("the environment variable {} is set, so '{}' cannot be reached", s_OnlyHereVariable, address)};
}

Result<void> UdpTransport::Listen(const std::string& address)
{
	const Result<Wanted> wanted = ReadAddress(address, true, m_Port);
	if (!wanted)
		return wanted.GetError();
	if (!m_Address.empty())
		return Error{std::format("it is already listening at {}", m_Address)};
	UdpAddress at{ENET_HOST_ANY, wanted->Port};
	if (!wanted->Host.empty())
	{
		const std::optional<UdpAddress> found = UdpAddress::Find(wanted->Host, wanted->Port);
		if (!found)
			return Error{std::format("there is no computer with the name '{}'", wanted->Host)};
		at = *found;
	}
	if (IsOnlyThisComputer())
	{
		if (at.Host != ENET_HOST_ANY && !at.IsThisComputer())
			return OnlyHere(address);
		at = at.Host == ENET_HOST_ANY ? UdpAddress::ThisComputer(at.Port) : at;
	}
	return m_Network->Listen(*this, at);
}

void UdpTransport::StopListening()
{
	m_Network->StopListening(*this);
	m_Address.clear();
}

Result<ConnectionId> UdpTransport::Connect(const std::string& address)
{
	const Result<Wanted> wanted = ReadAddress(address, false, m_Port);
	if (!wanted)
		return wanted.GetError();
	const std::optional<UdpAddress> to = UdpAddress::Find(wanted->Host, wanted->Port);
	if (!to)
		return Error{std::format("there is no computer with the name '{}'", wanted->Host)};
	if (IsOnlyThisComputer() && !to->IsThisComputer())
		return OnlyHere(address);
	return m_Network->Connect(*this, *to, address);
}

void UdpTransport::Close(ConnectionId connection)
{
	if (UdpNetwork::Link* link = m_Network->Find(*this, connection))
		m_Network->Close(*link);
	else // It is over, and that waits to be told.
		std::erase_if(m_Arrived, [&](const TransportEvent& event) { return event.Connection == connection; });
}

Result<void> UdpTransport::Send(
	ConnectionId connection, uint8_t channel, Delivery way, std::span<const std::byte> bytes)
{
	assert(channel < Channels && bytes.size() <= MostBytes);
	UdpNetwork::Link* link = m_Network->Find(*this, connection);
	if (!link || !link->IsConnected || link->Peer->state != ENET_PEER_STATE_CONNECTED)
		return {};
	if (link->BytesWaiting + bytes.size() > s_MostWaiting)
		return Error{std::format("{} bytes are already waiting to be sent", link->BytesWaiting)};
	// One that is in no order does not wait for those that are lost.
	const uint32_t flags = way == Delivery::Reliable
							   ? ENET_PACKET_FLAG_RELIABLE
							   : ENET_PACKET_FLAG_UNSEQUENCED | ENET_PACKET_FLAG_UNRELIABLE_FRAGMENT;
	ENetPacket* packet = enet_packet_create(bytes.data(), bytes.size(), flags);
	if (!packet)
		return Error{"there is not enough memory for it"};
	link->BytesWaiting += bytes.size();
	packet->userData = &link->BytesWaiting;
	packet->freeCallback = [](ENetPacket* freed) { *static_cast<size_t*>(freed->userData) -= freed->dataLength; };
	if (enet_peer_send(link->Peer, channel, packet) != 0)
	{
		enet_packet_destroy(packet);
		return Error{"ENet did not accept it"};
	}
	return {};
}

void UdpTransport::Flush()
{
	m_Network->Flush(*this);
}

void UdpTransport::Update(double seconds, std::vector<TransportEvent>& events)
{
	m_Network->Update(*this, seconds);
	std::vector<TransportEvent> arrived = std::exchange(m_Arrived, {});
	events.insert(events.end(), std::move_iterator(arrived.begin()), std::move_iterator(arrived.end()));
}

ConnectionNumbers UdpTransport::Numbers(ConnectionId connection) const
{
	const UdpNetwork::Link* link = m_Network->Find(*this, connection);
	if (!link)
		return {};
	return {.Loss = static_cast<float>(link->Peer->packetLoss) / static_cast<float>(ENET_PEER_PACKET_LOSS_SCALE),
		.BytesWaiting = link->BytesWaiting};
}

} // namespace Engine
