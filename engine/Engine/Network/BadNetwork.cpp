#include "Engine/Network/BadNetwork.h"

#include <algorithm>
#include <cassert>
#include <iterator>

namespace Engine
{

// How much longer than one way there and back somebody waits before they send again what was not confirmed.
static constexpr double s_Patience = 0.03;
// How much later one arrives that others overtake.
static constexpr double s_Overtaken = 0.05;

double BadNetwork::Chance()
{
	// SplitMix64: every seed is as good as any other.
	uint64_t bits = m_Random += 0x9E3779B97F4A7C15;
	bits = (bits ^ (bits >> 30)) * 0xBF58476D1CE4E5B9;
	bits = (bits ^ (bits >> 27)) * 0x94D049BB133111EB;
	bits ^= bits >> 31;
	return static_cast<double>(bits >> 11) * 0x1p-53;
}

Result<ConnectionId> BadNetwork::Connect(const std::string& address)
{
	Result<ConnectionId> connection = m_Inner->Connect(address);
	if (connection)
		m_Connections[*connection] = {};
	return connection;
}

Result<void> BadNetwork::Send(ConnectionId connection, uint8_t channel, Delivery way, std::span<const std::byte> bytes)
{
	assert(channel < Channels && bytes.size() <= MostBytes);
	const auto found = m_Connections.find(connection);
	if (found == m_Connections.end() || found->second.IsClosing)
		return {};
	const double delay = m_Conditions.Delay * 0.001, jitter = m_Conditions.Jitter * 0.001;
	Item item{.To = connection, .Channel = channel, .Way = way, .Bytes = {bytes.begin(), bytes.end()}};
	double until = m_Now + delay + jitter * Chance();
	if (way == Delivery::Unreliable)
	{
		const bool isLost = Chance() < m_Conditions.Loss;
		const bool isDoubled = Chance() < m_Conditions.Doubled;
		if (Chance() < m_Conditions.Swapped)
			until += s_Overtaken;
		if (isDoubled)
			Hold(m_Now + delay + jitter * Chance(), item);
		if (!isLost)
			Hold(until, std::move(item));
		return {};
	}
	// Each time it is lost the other side first has to be missing it. All behind it on this channel wait as well.
	constexpr int mostTries = 100;
	for (int i = 0; i < mostTries && Chance() < m_Conditions.Loss; i++)
		until += 2 * delay + jitter * Chance() + s_Patience;
	double& last = found->second.Last[channel];
	last = std::max(last, until);
	Hold(last, std::move(item));
	return {};
}

void BadNetwork::Close(ConnectionId connection)
{
	const auto found = m_Connections.find(connection);
	if (found == m_Connections.end() || found->second.IsClosing)
		return;
	found->second.IsClosing = true;
	Hold(std::max(m_Now + m_Conditions.Delay * 0.001, std::ranges::max(found->second.Last)),
		{.To = connection, .IsEnd = true});
}

void BadNetwork::Forget(ConnectionId connection)
{
	m_Connections.erase(connection);
	std::erase_if(m_OnTheWay, [&](const auto& entry) { return entry.second.To == connection; });
}

void BadNetwork::LetThrough()
{
	while (!m_OnTheWay.empty() && m_OnTheWay.begin()->first.first <= m_Now)
	{
		const Item item = std::move(m_OnTheWay.extract(m_OnTheWay.begin()).mapped());
		if (item.IsEnd)
		{
			m_Inner->Close(item.To);
			Forget(item.To);
			continue;
		}
		const Result<void> good = m_Inner->Send(item.To, item.Channel, item.Way, item.Bytes);
		if (good || item.Way == Delivery::Unreliable)
			continue;
		// Whoever sent it was told long ago that it would arrive.
		m_Inner->Close(item.To);
		if (!m_Connections[item.To].IsClosing)
			m_Broken.push_back(
				{.What = TransportEvent::Kind::Closed, .Connection = item.To, .Reason = good.GetError().Message});
		Forget(item.To);
	}
}

void BadNetwork::Flush()
{
	LetThrough();
	m_Inner->Flush();
}

void BadNetwork::Update(double seconds, std::vector<TransportEvent>& events)
{
	m_Now += seconds;
	LetThrough();
	std::vector<TransportEvent> arrived = std::exchange(m_Broken, {});
	m_Inner->Update(seconds, arrived);
	for (TransportEvent& event : arrived)
	{
		if (event.What == TransportEvent::Kind::Connected)
			m_Connections.try_emplace(event.Connection);
		const auto found = m_Connections.find(event.Connection);
		const bool isClosing = found != m_Connections.end() && found->second.IsClosing;
		if (event.What == TransportEvent::Kind::Closed)
			Forget(event.Connection);
		if (!isClosing)
			events.push_back(std::move(event));
	}
}

ConnectionNumbers BadNetwork::Numbers(ConnectionId connection) const
{
	ConnectionNumbers numbers = m_Inner->Numbers(connection);
	numbers.Loss = 1 - (1 - numbers.Loss) * (1 - m_Conditions.Loss);
	for (const auto& [until, item] : m_OnTheWay)
		if (item.To == connection && item.Way == Delivery::Reliable)
			numbers.BytesWaiting += item.Bytes.size();
	return numbers;
}

} // namespace Engine
