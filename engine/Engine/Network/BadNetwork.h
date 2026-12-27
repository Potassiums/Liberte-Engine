#pragma once
// Makes any transport as bad as the networks that players have: slow, uneven, and with losses. Only what is sent
// through it is held up, so for a bad way in both directions both sides need one.
//
// The same seed gives the same losses, so what went wrong in a test can be looked at again.
#include "Engine/Network/Transport.h"
#include "Engine/Reflect/Type.h"

#include <array>
#include <map>
#include <memory>
#include <utility>

namespace Engine
{

struct NetworkConditions
{
	float Delay = 0;
	float Jitter = 0;
	float Loss = 0;
	float Doubled = 0;
	float Swapped = 0;
};
inline void Describe(StructBuilder<NetworkConditions>& type)
{
	type.Name("NetworkConditions").Note("Simulated network problems, to test how a game copes with them");
	type.Field("Delay", &NetworkConditions::Delay,
		{.Note = "The delay of each message, in one direction", .Unit = "ms", .Min = 0, .Max = 5000});
	type.Field("Jitter", &NetworkConditions::Jitter,
		{.Note = "The maximum random extra delay of a message", .Unit = "ms", .Min = 0, .Max = 5000});
	type.Field("Loss", &NetworkConditions::Loss,
		{.Note = "The share of messages that are lost. A reliable message is sent again and arrives later",
			.Min = 0,
			.Max = 0.9});
	type.Field("Doubled", &NetworkConditions::Doubled,
		{.Note = "The share of unreliable messages that arrive twice", .Min = 0, .Max = 1});
	type.Field("Swapped", &NetworkConditions::Swapped,
		{.Note = "The share of unreliable messages that arrive after later ones", .Min = 0, .Max = 1});
}

class BadNetwork final : public Transport
{
public:
	BadNetwork(std::unique_ptr<Transport> inner, const NetworkConditions& conditions, uint64_t seed = 1)
		: m_Inner(std::move(inner)),
		  m_Conditions(conditions),
		  m_Random(seed)
	{
	}

	// For what is sent from now on.
	void SetConditions(const NetworkConditions& conditions) { m_Conditions = conditions; }
	const NetworkConditions& Conditions() const { return m_Conditions; }

	Result<void> Listen(const std::string& address) override { return m_Inner->Listen(address); }
	std::string Address() const override { return m_Inner->Address(); }
	void StopListening() override { m_Inner->StopListening(); }
	Result<ConnectionId> Connect(const std::string& address) override;
	void Close(ConnectionId connection) override;
	Result<void> Send(
		ConnectionId connection, uint8_t channel, Delivery way, std::span<const std::byte> bytes) override;
	void Flush() override;
	void Update(double seconds, std::vector<TransportEvent>& events) override;
	ConnectionNumbers Numbers(ConnectionId connection) const override;

private:
	struct Connection
	{
		std::array<double, Channels> Last{}; // When the last reliable message of each channel is through.
		bool IsClosing = false;              // Is closed as soon as those are through. Nobody hears of it any more.
	};
	struct Item
	{
		ConnectionId To = 0;
		uint8_t Channel = 0;
		Delivery Way = Delivery::Reliable;
		std::vector<std::byte> Bytes;
		bool IsEnd = false; // No message: the connection is closed.
	};
	double Chance(); // From 0 to 1, without 1.
	void Hold(double until, Item item) { m_OnTheWay.emplace(std::pair(until, ++m_Number), std::move(item)); }
	void LetThrough();
	void Forget(ConnectionId connection);

	std::unique_ptr<Transport> m_Inner;
	NetworkConditions m_Conditions;
	uint64_t m_Random;
	double m_Now = 0;
	uint64_t m_Number = 0;
	std::map<std::pair<double, uint64_t>, Item> m_OnTheWay; // By when they are through, then as they were sent.
	std::map<ConnectionId, Connection> m_Connections;
	std::vector<TransportEvent> m_Broken; // Those that could take no more.
};

} // namespace Engine
