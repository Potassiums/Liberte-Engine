#pragma once
// Connects games within one process, for tests and for trying things out. Nothing is lost and nothing takes time; a
// BadNetwork around it changes that.
#include "Engine/Network/Transport.h"

#include <map>
#include <memory>

namespace Engine
{

class MemoryTransport;

// What those that can reach each other have in common.
class MemoryNetwork
{
	friend class MemoryTransport;
	std::map<std::string, MemoryTransport*> m_Listening; // By their addresses.
};

class MemoryTransport final : public Transport
{
public:
	// `kind` is what its addresses begin with.
	explicit MemoryTransport(std::shared_ptr<MemoryNetwork> network, std::string kind = "memory")
		: m_Network(std::move(network)),
		  m_Kind(std::move(kind))
	{
	}
	~MemoryTransport() override;

	Result<void> Listen(const std::string& address) override;
	std::string Address() const override { return m_Address; }
	void StopListening() override;
	Result<ConnectionId> Connect(const std::string& address) override;
	void Close(ConnectionId connection) override;
	Result<void> Send(
		ConnectionId connection, uint8_t channel, Delivery way, std::span<const std::byte> bytes) override;
	void Flush() override {}
	void Update(double seconds, std::vector<TransportEvent>& events) override;
	ConnectionNumbers Numbers(ConnectionId) const override { return {}; }

private:
	struct Other
	{
		MemoryTransport* Transport = nullptr;
		ConnectionId Connection = 0; // What it calls this one.
	};
	Result<void> CheckAddress(const std::string& address) const;
	void Part(ConnectionId connection, std::string reason); // Tells the other side.

	std::shared_ptr<MemoryNetwork> m_Network;
	std::string m_Kind;
	std::string m_Address;
	std::map<ConnectionId, Other> m_Connections;
	std::vector<TransportEvent> m_Arrived;
	ConnectionId m_Last = 0;
};

} // namespace Engine
