#pragma once
// Connects games by their addresses, in the local network or wherever a port can be reached. ENet does the work.
// Nothing is encrypted: who sits in between can read it and change it.
//
//     udp:192.168.0.5:7777   where to connect
//     udp:192.168.0.5        the same, at the port that the project says
//     udp:                   to listen, for everybody
//     udp:7777               the same at another port, or at any that is free with 0
//     udp:127.0.0.1:7777     to listen for this computer alone
#include "Engine/Network/Transport.h"

#include <cstdint>
#include <memory>

namespace Engine
{

// The sockets of this program. A transport that listens where another one of the same program has just stopped goes on
// with its socket, while that still says goodbye: so a game can host its next match right after the last one.
class UdpNetwork;
Result<std::shared_ptr<UdpNetwork>> OpenUdp();

class UdpTransport final : public Transport
{
public:
	static constexpr uint16_t DefaultPort = 7777;

	// `port` is for addresses that name none.
	explicit UdpTransport(std::shared_ptr<UdpNetwork> network, uint16_t port = DefaultPort);
	// Waits a moment for the others to hear of the end, if they do not know of it yet.
	~UdpTransport() override;
	UdpTransport(const UdpTransport&) = delete;
	UdpTransport& operator=(const UdpTransport&) = delete;

	Result<void> Listen(const std::string& address) override;
	std::string Address() const override { return m_Address; }
	void StopListening() override;
	Result<ConnectionId> Connect(const std::string& address) override;
	void Close(ConnectionId connection) override;
	Result<void> Send(
		ConnectionId connection, uint8_t channel, Delivery way, std::span<const std::byte> bytes) override;
	void Flush() override;
	void Update(double seconds, std::vector<TransportEvent>& events) override;
	ConnectionNumbers Numbers(ConnectionId connection) const override;

private:
	friend class UdpNetwork;

	std::shared_ptr<UdpNetwork> m_Network;
	uint16_t m_Port;
	std::string m_Address;
	std::vector<TransportEvent> m_Arrived;
	ConnectionId m_Last = 0;
};

} // namespace Engine
