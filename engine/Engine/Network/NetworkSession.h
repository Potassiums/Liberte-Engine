#pragma once
// The players that are in a game together, whatever connects them: who is there, who may come in, and the messages
// between them. What the messages mean is up to the game, and so is what keeps it the same for all.
//
// One is the host and all others are connected to it. What one guest sends to another goes through the host, which says
// who it is from, so nobody can speak for somebody else.
//
// It never looks at a clock: Receive is told how much time has gone by. A session is for one time. Who has left makes a
// new one to come back.
#include "Engine/Network/SessionTypes.h"
#include "Engine/Network/Transport.h"

#include <array>
#include <deque>
#include <map>
#include <memory>
#include <optional>

namespace Engine
{

class PacketReader;
class PacketWriter;

struct SessionSettings
{
	std::string Game;     // Players of different games do not get together.
	uint32_t Version = 1; // Nor those whose messages are different ones,
	uint64_t Content = 0; // nor those with other data. What that is, is up to the game: a checksum, say.
	std::string Name;     // What the others see. At most 64 bytes of it.

	// Of the host.
	uint32_t MostMembers = 8;           // With the host.
	uint32_t MostMessagesASecond = 500; // From each guest, over ten seconds.
	uint32_t MostBytesASecond = 256 * 1024;

	size_t MostBytes = 64 * 1024; // Of one message. Up to NetworkSession::LargestMessage.
	double SecondsToJoin = 10;
	double SecondsOfSilence = 15; // After that somebody is taken for gone.
};

struct PeerNumbers
{
	std::optional<double> Ping; // Seconds there and back, with the time until both sides look. Empty: not known yet.
	float Loss = 0;
	size_t BytesWaiting = 0;
	uint64_t BytesSent = 0;
	uint64_t BytesReceived = 0;
};

class NetworkSession
{
public:
	static constexpr uint8_t Channels = Transport::Channels - 1; // One is the session's own.
	static constexpr size_t LargestMessage = Transport::MostBytes - 64;
	static constexpr PeerId Host = 1;

	NetworkSession(std::unique_ptr<Transport> transport, SessionSettings settings);

	Result<void> StartHosting(const std::string& address);
	Result<void> Join(const std::string& address);
	// Tells the others. Go on calling Receive for a moment, else they only notice that nobody is there any more.
	void Leave();

	// Once in each step, first of all. `seconds` have gone by since the last time.
	std::vector<SessionEvent> Receive(double seconds);
	// Once in each step, last of all: what was sent leaves now.
	void Flush() { m_Transport->Flush(); }

	// An error is a mistake of the caller. Whether an unreliable message arrives nobody is told.
	//
	// What is sent on one channel does not wait for another, so nothing says which of two on different ones comes
	// first.
	Result<void> Send(PeerId to, SendWay way, std::span<const std::byte> bytes, uint8_t channel = 0);
	Result<void> SendToAll(SendWay way, std::span<const std::byte> bytes, uint8_t channel = 0); // But oneself.
	// Only the host can. `text` is what they get to read.
	Result<void> Remove(PeerId peer, const std::string& text);

	SessionState State() const { return m_State; }
	bool IsHost() const { return m_IsHost; }
	uint32_t MostMembers() const { return m_Settings.MostMembers; }
	PeerId Me() const { return m_Me; }                                      // 0 while there is no session.
	const std::vector<SessionMember>& Members() const { return m_Members; } // As they came, with oneself.
	const SessionMember* FindMember(PeerId peer) const;                     // Null: is not there.
	std::string Address() const { return m_Transport->Address(); }          // Of the host: where to join.
	std::optional<PeerNumbers> Numbers(PeerId peer) const;                  // A guest knows only the host's.

private:
	// The other end of a connection.
	struct Link
	{
		PeerId Peer = 0; // 0: has not said yet who they are.
		bool WasReached = false;
		bool WasHeard = false; // Since the last Receive.
		double Age = 0;        // Until they are a member.
		double Silence = 0;
		double MessagesLeft = 0; // Until it is too much.
		double BytesLeft = 0;
		double UntilPing = 0;
		uint32_t LastPing = 0;
		std::deque<std::pair<uint32_t, double>> Pings; // Not answered yet, and when they were sent.
		PeerNumbers Counts;
		EndCause Farewell = EndCause::None; // What they said before they went.
		std::string FarewellText;
	};
	using NewestOf = std::array<uint32_t, Channels>; // Each counts from 1.
	enum class PacketKind : uint8_t;

	bool HasSession() const { return m_State == SessionState::Running; }
	Result<void> CheckMessage(std::span<const std::byte> bytes, uint8_t channel) const;
	void SendMessage(
		ConnectionId to, PeerId name, SendWay way, uint8_t channel, uint32_t number, std::span<const std::byte> bytes);
	void SendPacket(ConnectionId to, uint8_t channel, Delivery way, std::span<const std::byte> bytes);
	void SendOwn(ConnectionId to, PacketWriter& packet); // Reliable, on the session's own channel.

	void Handle(TransportEvent& event);
	void HandleClosed(ConnectionId connection, const std::string& reason);
	void HandlePacket(ConnectionId connection, Link& link, const TransportEvent& event);
	void HandleHello(ConnectionId connection, Link& link, PacketReader& packet);
	void HandleWelcome(PacketReader& packet);
	void HandleJoined(PacketReader& packet);
	void HandleMessage(Link& link, const TransportEvent& event, PacketReader& packet);
	void Deliver(PeerId from, SendWay way, uint8_t channel, uint32_t number, std::span<const std::byte> bytes);

	void AddMember(SessionMember member);
	void RemoveMember(PeerId peer, EndCause cause, const std::string& text);
	// Ends one connection of the host's, and with it their membership. Refusing is the same before that.
	void Part(ConnectionId connection, EndCause cause, const std::string& text);
	void SayFarewell(ConnectionId connection, EndCause cause, const std::string& text);
	void Break(ConnectionId connection, const std::string& what);
	void End(EndCause cause, const std::string& text);
	void WatchTime(double seconds);
	ConnectionId ConnectionOf(PeerId peer) const; // 0: there is none.

	std::unique_ptr<Transport> m_Transport;
	SessionSettings m_Settings;
	SessionState m_State = SessionState::Idle;
	bool m_IsHost = false;
	PeerId m_Me = 0;
	PeerId m_LastPeer = 0; // The last one that was given, as far as is known here.
	double m_Now = 0;
	std::map<ConnectionId, Link> m_Links;
	std::vector<SessionMember> m_Members;
	std::map<PeerId, NewestOf> m_Newest; // What came last from each.
	NewestOf m_Sent{};
	// Of those whose coming was not told yet: their message went another channel and was faster.
	std::map<PeerId, std::vector<SessionEvent>> m_Early;
	size_t m_EarlyBytes = 0;
	std::vector<SessionEvent> m_Events;
};

} // namespace Engine
