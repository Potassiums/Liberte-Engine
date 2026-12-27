#pragma once
// The session that a game is in with others, as its plugins and its scripts use it. Both share the same one.
//
// Whatever this answers stays the same during a whole step, and is noted when a game is recorded: so a step that is
// taken again, from the same input, comes out the same without any network.
#include "Engine/Core/Hash.h"
#include "Engine/Network/LobbyTypes.h"
#include "Engine/Network/Packet.h"
#include "Engine/Network/SessionTypes.h"

#include <format>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Engine
{

struct SessionOptions
{
	std::string Name;
	uint32_t Max = 0;
};
inline void Describe(StructBuilder<SessionOptions>& type)
{
	type.Name("SessionOptions").Note("How a game joins a session");
	type.Field("Name", &SessionOptions::Name, {.Note = "The name that the others see. At most 64 bytes of it"});
	type.Field("Max", &SessionOptions::Max,
		{.Note = "For a host: the maximum number of players, including the host. 0: as set in the project's Network "
				 "settings",
			.Min = 0,
			.Max = 1000,
			.FormerName = "Most"});
}

class NetworkAccess
{
public:
	static constexpr PeerId Host = 1;
	static constexpr PeerId All = 0; // But oneself.
	static constexpr uint8_t ScriptChannel = 0, FirstChannel = 1, LastChannel = 7;

	virtual ~NetworkAccess() = default;

	// Where others can join, or where to: "steam:76561197960287930". What it begins with says what connects them. An
	// error is for players too: there may be no Steam. Joining takes a while, and Arrived tells how it went.
	virtual Result<void> StartHosting(const std::string& address, const SessionOptions& options = {}) = 0;
	virtual Result<void> Join(const std::string& address, const SessionOptions& options = {}) = 0;
	virtual void Leave() = 0;

	virtual SessionState State() const = 0;
	virtual bool IsHost() const = 0;
	virtual PeerId Me() const = 0;                                 // 0 while there is no session.
	virtual const std::string& Address() const = 0;                // Of the host: where to join.
	virtual const std::vector<SessionMember>& Members() const = 0; // As they came, with oneself.
	// Seconds there and back. Empty: not known, as that of one guest is to another.
	virtual std::optional<double> Ping(PeerId peer) const = 0;

	// What has come since the last step, in its order. Messages on the ScriptChannel are for scripts alone.
	virtual const std::vector<SessionEvent>& Arrived() const = 0;
	// Leaves at the end of the step. What is sent on one channel does not wait for another. An error is a mistake of
	// the caller, or says that this peer is gone; whether an unreliable message arrives nobody is told.
	virtual Result<void> Send(
		PeerId to, SendWay way, std::span<const std::byte> bytes, uint8_t channel = FirstChannel) = 0;
	virtual Result<void> Remove(PeerId peer, const std::string& text) = 0; // Only the host can. They get to read it.

	// The same for a described struct, whose name goes with it.
	template <class T>
	Result<void> SendValue(PeerId to, SendWay way, const T& value, uint8_t channel = FirstChannel)
	{
		PacketWriter packet;
		packet.Bits(MarkOf<T>(), 32);
		packet.Value(value);
		return Send(to, way, packet.Written(), channel);
	}
	// Of what was sent with SendValue. An error if it is something else, or damaged.
	template <class T>
	static bool Holds(const SessionEvent& event)
	{
		return event.What == SessionEvent::Kind::Message && PacketReader(event.Bytes).Bits(32) == MarkOf<T>();
	}
	template <class T>
	static Result<T> ReadValue(const SessionEvent& event)
	{
		if (!Holds<T>(event))
			return Error{std::format("this message contains no {}", TypeOf<T>().Name)};
		PacketReader packet(event.Bytes);
		packet.Bits(32);
		T value = packet.Value<T>();
		if (const Result<void> good = packet.Finish(); !good)
			return good.GetError();
		return value;
	}

	// --- lobbies: how others find the session ---
	// `service` says where: "local" is the local network. A lobby has the session's address and tells how many are in
	// it. Only a host can have one, and it is gone with the session. Called again, it gets other texts.
	virtual Result<void> OpenLobby(const std::string& service, const LobbyData& data) = 0;
	virtual void CloseLobby() = 0; // Who is in the session stays there.
	// Looks for those of the same game and version whose texts have all of `where`. FoundLobbies has the answer after a
	// while, in one step only. A new search replaces the last.
	virtual Result<void> FindLobbies(const std::string& service, const LobbyData& where) = 0;
	virtual const LobbyAnswer* FoundLobbies() const = 0;
	virtual std::string MakeCode() = 0; // Another one each time, whatever the seed of the game: "K7QX2M".

	// --- friends, where a service knows people: "steam" does, "local" does not ---
	// From now on InvitedTo hears of invitations. OpenLobby and FindLobbies do the same, but a game that waits to be
	// asked in does neither. Steam shows the user as playing from then on.
	virtual Result<void> ConnectLobbies(const std::string& service) = 0;
	virtual std::string MyName(const std::string& service) = 0; // Empty: it is not connected, or knows none.
	virtual std::vector<LobbyFriend> Friends(const std::string& service) = 0;
	// Into the lobby that is open there. `id` is a friend's.
	virtual Result<void> InviteFriend(const std::string& service, const std::string& id) = 0;
	// The lobby of a friend that the user has said yes to, outside of the game. In one step only.
	virtual const Lobby* InvitedTo() const = 0;

private:
	template <class T>
	static uint32_t MarkOf()
	{
		return static_cast<uint32_t>(HashText(TypeOf<T>().Name));
	}
};

} // namespace Engine
