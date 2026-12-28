#include "Engine/Network/UdpSocket.h"

#include <enet/enet.h>

#include <algorithm>
#include <array>
#include <format>
#include <utility>

#ifdef _WIN32
#include <ws2tcpip.h>
#else
#include <netdb.h>
#include <unistd.h>
#endif

namespace Engine
{

// --- addresses -------------------------------------------------------------------------------------------------------

UdpAddress UdpAddress::ThisComputer(uint16_t port)
{
	return {ENET_HOST_TO_NET_32(0x7F000001), port};
}

UdpAddress UdpAddress::Everybody(uint16_t port)
{
	return {ENET_HOST_BROADCAST, port};
}

std::optional<UdpAddress> UdpAddress::Find(const std::string& host, uint16_t port)
{
	ENetAddress address{};
	// The numbers first: the search for a name also takes "7777" for a number, and an empty one for this computer.
	if (enet_address_set_host_ip(&address, host.c_str()) == 0)
		return UdpAddress{address.host, port};
	const bool isNumber = std::ranges::all_of(host, [](char c) { return (c >= '0' && c <= '9') || c == '.'; });
	if (isNumber || enet_address_set_host(&address, host.c_str()) != 0)
		return {};
	return UdpAddress{address.host, port};
}

bool UdpAddress::IsThisComputer() const
{
	return ENET_NET_TO_HOST_32(Host) >> 24 == 127;
}

std::string UdpAddress::HostText() const
{
	const ENetAddress address{Host, Port};
	std::array<char, 32> text{};
	return enet_address_get_host_ip(&address, text.data(), text.size()) == 0 ? text.data() : std::string();
}

std::string UdpAddress::ToText() const
{
	return std::format("{}:{}", HostText(), Port);
}

std::vector<UdpAddress> OwnAddresses()
{
	std::vector<UdpAddress> all;
	const auto add = [&](const UdpAddress& address)
	{
		if (address.Host && !address.IsThisComputer() && std::ranges::find(all, address) == all.end())
			all.push_back(address);
	};
	// Which one leads away from here the system says when it is asked for a way to somewhere. Nothing is sent for that,
	// and the address is one that belongs to nobody.
	const ENetSocket socket = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
	if (socket != ENET_SOCKET_NULL)
	{
		const ENetAddress away{ENET_HOST_TO_NET_32(0xC0000201), 9}; // 192.0.2.1
		ENetAddress own{};
		if (enet_socket_connect(socket, &away) == 0 && enet_socket_get_address(socket, &own) == 0)
			add({own.host, 0});
		enet_socket_destroy(socket);
	}
	std::array<char, 256> name{};
	addrinfo wanted{};
	wanted.ai_family = AF_INET;
	wanted.ai_socktype = SOCK_DGRAM;
	addrinfo* found = nullptr;
	if (gethostname(name.data(), static_cast<int>(name.size() - 1)) == 0 &&
		getaddrinfo(name.data(), nullptr, &wanted, &found) == 0)
	{
		for (const addrinfo* one = found; one; one = one->ai_next)
			add({reinterpret_cast<const sockaddr_in*>(one->ai_addr)->sin_addr.s_addr, 0});
		freeaddrinfo(found);
	}
	return all;
}

// --- the socket ------------------------------------------------------------------------------------------------------

UdpUse::UdpUse()
	: m_IsGood(enet_initialize() == 0)
{
}

UdpUse::~UdpUse()
{
	if (m_IsGood)
		enet_deinitialize();
}

void IgnoreUnreachable([[maybe_unused]] uint64_t socket)
{
#ifdef _WIN32
	constexpr DWORD tellUnreachable = _WSAIOW(IOC_VENDOR, 12); // SIO_UDP_CONNRESET, which not every header has.
	BOOL isTold = FALSE;
	DWORD unused = 0;
	WSAIoctl(
		static_cast<SOCKET>(socket), tellUnreachable, &isTold, sizeof(isTold), nullptr, 0, &unused, nullptr, nullptr);
#endif
}

UdpSocket::UdpSocket(UdpSocket&& other) noexcept
	: m_Socket(std::exchange(other.m_Socket, {}))
{
}

UdpSocket& UdpSocket::operator=(UdpSocket&& other) noexcept
{
	Close();
	m_Socket = std::exchange(other.m_Socket, {});
	return *this;
}

Result<UdpSocket> UdpSocket::Open(const UdpAddress& at)
{
	const ENetSocket socket = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
	if (socket == ENET_SOCKET_NULL)
		return Error{"the system does not provide a network socket"};
	UdpSocket made;
	made.m_Socket = static_cast<uint64_t>(socket);
	const ENetAddress address{at.Host, at.Port};
	if (enet_socket_bind(socket, &address) != 0)
		return Error{std::format("{} is used by another program, or is not an address of this computer", at.ToText())};
	enet_socket_set_option(socket, ENET_SOCKOPT_NONBLOCK, 1);
	enet_socket_set_option(socket, ENET_SOCKOPT_BROADCAST, 1);
	IgnoreUnreachable(*made.m_Socket);
	return made;
}

void UdpSocket::Close()
{
	if (m_Socket)
		enet_socket_destroy(static_cast<ENetSocket>(*std::exchange(m_Socket, {})));
}

bool UdpSocket::Send(const UdpAddress& to, std::span<const std::byte> bytes)
{
	if (!m_Socket)
		return false;
	const ENetAddress address{to.Host, to.Port};
	ENetBuffer buffer{};
	buffer.data = const_cast<std::byte*>(bytes.data()); // Is only read.
	buffer.dataLength = bytes.size();
	return enet_socket_send(static_cast<ENetSocket>(*m_Socket), &address, &buffer, 1) == static_cast<int>(bytes.size());
}

std::optional<std::vector<std::byte>> UdpSocket::Receive(UdpAddress& from)
{
	if (!m_Socket)
		return {};
	std::vector<std::byte> bytes(MostBytes);
	ENetBuffer buffer{};
	buffer.data = bytes.data();
	buffer.dataLength = bytes.size();
	ENetAddress address{};
	// -2: something came that is too large, or a signal. What is behind it may be good.
	int length = -2;
	for (int i = 0; i < 100 && length == -2; i++)
		length = enet_socket_receive(static_cast<ENetSocket>(*m_Socket), &address, &buffer, 1);
	if (length <= 0)
		return {};
	from = {address.host, address.port};
	bytes.resize(static_cast<size_t>(length));
	return bytes;
}

} // namespace Engine
