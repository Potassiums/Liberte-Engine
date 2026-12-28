#include "Engine/Network/MemoryTransport.h"

#include <cassert>
#include <format>
#include <iterator>
#include <utility>

namespace Engine
{

Result<void> MemoryTransport::CheckAddress(const std::string& address) const
{
	const std::string start = m_Kind + ":";
	if (address.starts_with(start) && address.size() > start.size())
		return {};
	return Error{std::format("'{}' is not an address within a process. It has to look like '{}host'", address, start)};
}

MemoryTransport::~MemoryTransport()
{
	StopListening();
	while (!m_Connections.empty())
		Part(m_Connections.begin()->first, "the connection was lost");
}

Result<void> MemoryTransport::Listen(const std::string& address)
{
	if (const Result<void> good = CheckAddress(address); !good)
		return good;
	if (!m_Address.empty())
		return Error{std::format("it is already listening at {}", m_Address)};
	if (!m_Network->m_Listening.emplace(address, this).second)
		return Error{std::format("another one is already listening at {}", address)};
	m_Address = address;
	return {};
}

void MemoryTransport::StopListening()
{
	m_Network->m_Listening.erase(std::exchange(m_Address, {}));
}

Result<ConnectionId> MemoryTransport::Connect(const std::string& address)
{
	if (const Result<void> good = CheckAddress(address); !good)
		return good.GetError();
	const ConnectionId mine = ++m_Last;
	const auto found = m_Network->m_Listening.find(address);
	if (found == m_Network->m_Listening.end())
	{
		m_Arrived.push_back({.What = TransportEvent::Kind::Closed,
			.Connection = mine,
			.Reason = std::format("there is no answer from {}", address)});
		return mine;
	}
	MemoryTransport& other = *found->second;
	const ConnectionId theirs = ++other.m_Last;
	m_Connections[mine] = {&other, theirs};
	other.m_Connections[theirs] = {this, mine};
	m_Arrived.push_back({.What = TransportEvent::Kind::Connected, .Connection = mine});
	other.m_Arrived.push_back({.What = TransportEvent::Kind::Connected, .Connection = theirs, .IsIncoming = true});
	return mine;
}

void MemoryTransport::Part(ConnectionId connection, std::string reason)
{
	const auto found = m_Connections.find(connection);
	if (found == m_Connections.end())
		return;
	const Other other = found->second;
	m_Connections.erase(found);
	other.Transport->m_Connections.erase(other.Connection);
	other.Transport->m_Arrived.push_back(
		{.What = TransportEvent::Kind::Closed, .Connection = other.Connection, .Reason = std::move(reason)});
}

void MemoryTransport::Close(ConnectionId connection)
{
	Part(connection, "the other side closed the connection");
	std::erase_if(m_Arrived, [&](const TransportEvent& event) { return event.Connection == connection; });
}

Result<void> MemoryTransport::Send(
	ConnectionId connection, uint8_t channel, Delivery way, std::span<const std::byte> bytes)
{
	assert(channel < Channels && bytes.size() <= MostBytes);
	if (const auto found = m_Connections.find(connection); found != m_Connections.end())
		found->second.Transport->m_Arrived.push_back({.What = TransportEvent::Kind::Message,
			.Connection = found->second.Connection,
			.Channel = channel,
			.Way = way,
			.Bytes = {bytes.begin(), bytes.end()}});
	return {};
}

void MemoryTransport::Update(double, std::vector<TransportEvent>& events)
{
	std::vector<TransportEvent> arrived = std::exchange(m_Arrived, {});
	events.insert(events.end(), std::move_iterator(arrived.begin()), std::move_iterator(arrived.end()));
}

} // namespace Engine
