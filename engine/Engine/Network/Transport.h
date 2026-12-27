#pragma once
// How messages get from one program to another: over UDP, through Steam, or within one process. It knows connections
// and bytes, and nothing of games or players: that is a NetworkSession's.
#include "Engine/Core/Result.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace Engine
{

// Of the transport that gave it, and never given again. 0: none.
using ConnectionId = uint32_t;

enum class Delivery : uint8_t
{
	Reliable,   // Arrives once, and in the order in which it was sent on its channel.
	Unreliable, // At once or never. May also arrive twice, or after one that was sent later.
};

struct TransportEvent
{
	enum class Kind : uint8_t
	{
		Connected,
		Message,
		Closed, // By the other side, or because it cannot be reached (any more). Nothing comes after it.
	};
	Kind What = Kind::Message;
	ConnectionId Connection = 0;
	bool IsIncoming = false; // Of Connected: the other side began it.
	uint8_t Channel = 0;     // Of a message.
	Delivery Way = Delivery::Reliable;
	std::vector<std::byte> Bytes;
	std::string Reason; // Of Closed, as far as the transport knows it: "nobody answers at udp:192.168.0.5:7777".
};

struct ConnectionNumbers
{
	float Loss = 0;          // Of what was sent of late, from 0 to 1.
	size_t BytesWaiting = 0; // Were sent, but did not leave yet.
};

// Everything happens in Update and in the calls themselves, on one thread.
//
// Every kind of transport keeps to this, and the tests hold each to it:
// - What was sent reliably before Close arrives before the other side hears of the end.
// - After Close nothing comes from that connection any more, also not that it is closed.
// - Sending on a connection that is gone does nothing. That it is gone is told by the next Update.
// - One whose program ends or falls silent is closed in the end.
class Transport
{
public:
	static constexpr uint8_t Channels = 9;
	static constexpr size_t MostBytes = 512 * 1024; // Of one message.

	virtual ~Transport() = default;

	// From now on others can connect. An address is a text with the kind in front, "memory:host" or
	// "udp:192.168.0.5:7777". Address() is what others connect to; it can say more than was asked for.
	virtual Result<void> Listen(const std::string& address) = 0;
	virtual std::string Address() const = 0; // Empty: it does not listen.
	virtual void StopListening() = 0;        // Those who are connected stay so.

	// Whether it worked is told by Update: Connected or Closed.
	virtual Result<ConnectionId> Connect(const std::string& address) = 0;
	virtual void Close(ConnectionId connection) = 0;
	// An error only when it cannot take any more, because the connection is slower than what is sent.
	virtual Result<void> Send(
		ConnectionId connection, uint8_t channel, Delivery way, std::span<const std::byte> bytes) = 0;
	virtual void Flush() = 0; // What was sent leaves now, not when there is enough for a packet.

	// `seconds` have gone by since the last call. Adds what has happened to `events`.
	virtual void Update(double seconds, std::vector<TransportEvent>& events) = 0;
	virtual ConnectionNumbers Numbers(ConnectionId connection) const = 0;
};

} // namespace Engine
