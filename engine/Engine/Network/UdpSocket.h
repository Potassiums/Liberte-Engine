#pragma once
// Single packets over UDP, for what is no connection. Connections are a UdpTransport's.
#include "Engine/Core/Result.h"
#include "Engine/Network/OnlyThisComputer.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Engine
{

struct UdpAddress // IPv4.
{
	uint32_t Host = 0; // In the order in which it goes over the network. 0: any.
	uint16_t Port = 0; // 0: any.

	static UdpAddress ThisComputer(uint16_t port); // 127.0.0.1
	static UdpAddress Everybody(uint16_t port);    // In the local network.
	// "192.168.0.5", or the name of a computer. To find a name can take seconds.
	static std::optional<UdpAddress> Find(const std::string& host, uint16_t port);

	bool IsThisComputer() const; // 127.0.0.1 and its like, that no other computer can mean.
	std::string HostText() const;
	std::string ToText() const; // "192.168.0.5:7777"
	bool operator==(const UdpAddress&) const = default;
};

// Of this computer, in the networks that it is in. The one that leads to the others comes first.
std::vector<UdpAddress> OwnAddresses();

// Has to be there for as long as anything of the network is used.
class UdpUse
{
public:
	UdpUse();
	~UdpUse();
	UdpUse(const UdpUse&) = delete;
	UdpUse& operator=(const UdpUse&) = delete;
	bool IsGood() const { return m_IsGood; }

private:
	bool m_IsGood = false;
};

// When nobody is at a port, Windows says so with the next packet that is received, in its place. Who cares hears of
// it otherwise. For a socket that is not a UdpSocket.
void IgnoreUnreachable(uint64_t socket);

class UdpSocket
{
public:
	static constexpr size_t MostBytes = 1200; // Of one packet. Larger ones do not get through everywhere.

	UdpSocket() = default;
	~UdpSocket() { Close(); }
	UdpSocket(UdpSocket&& other) noexcept;
	UdpSocket& operator=(UdpSocket&& other) noexcept;

	// An error if the port is taken.
	static Result<UdpSocket> Open(const UdpAddress& at);
	void Close();
	bool Send(const UdpAddress& to, std::span<const std::byte> bytes);
	// What has come, or nothing. Never waits.
	std::optional<std::vector<std::byte>> Receive(UdpAddress& from);

private:
	std::optional<uint64_t> m_Socket;
};

} // namespace Engine
