#pragma once
// What is said about a session: who is in it, what comes from them, and why it ends. Games, their plugins and their
// scripts all speak of it in these words; NetworkSession.h is what makes it work.
#include "Engine/Reflect/Type.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Engine
{

// Of one member of one session, given in the order in which they came and never given again. 0: none.
using PeerId = uint32_t;

enum class SendWay : uint8_t
{
	Reliable,   // Arrives once, and in the order in which it was sent on its channel.
	Unreliable, // At once or never, and in any order. Best below 1200 bytes: larger ones are lost more easily.
	Newest,     // The same, but what is older than something that has come on its channel already is left out.
};
inline void Describe(EnumBuilder<SendWay>& type)
{
	type.Name("SendWay");
	type.Value("Reliable", SendWay::Reliable, "Arrives once, and in the order in which it was sent");
	type.Value("Unreliable", SendWay::Unreliable, "At once or never, and in any order");
	type.Value("Newest", SendWay::Newest, "The same, but one that is older than what has come already is left out");
}

enum class EndCause : uint8_t
{
	None,
	Left, // Of their own will. Of a guest's session: the guest themself did.
	HostLeft,
	Removed, // By the host.
	Full,
	OtherGame,
	OtherVersion, // Of the game, or of the engine as far as it matters here.
	OtherContent,
	Unreachable, // The host does not answer.
	Lost,        // The connection was there, and is no more.
	Broken,      // They sent what makes no sense, or too much.
};
inline void Describe(EnumBuilder<EndCause>& type)
{
	type.Name("EndCause");
	type.Value("None", EndCause::None);
	type.Value("Left", EndCause::Left);
	type.Value("HostLeft", EndCause::HostLeft);
	type.Value("Removed", EndCause::Removed);
	type.Value("Full", EndCause::Full);
	type.Value("OtherGame", EndCause::OtherGame);
	type.Value("OtherVersion", EndCause::OtherVersion);
	type.Value("OtherContent", EndCause::OtherContent);
	type.Value("Unreachable", EndCause::Unreachable);
	type.Value("Lost", EndCause::Lost);
	type.Value("Broken", EndCause::Broken);
}

struct SessionEvent
{
	enum class Kind : uint8_t
	{
		Joined, // Somebody is in the session. The first one is oneself.
		Left,
		Message,
		Ended, // The session is over. Nothing comes after it.
	};
	Kind What = Kind::Message;
	PeerId Peer = 0;   // Who joined, left or sent it.
	bool IsMe = false; // Of Joined: it is oneself.
	uint8_t Channel = 0;
	std::vector<std::byte> Bytes;
	EndCause Cause = EndCause::None; // Of Left and Ended, and `Text` for people: "all 4 places are taken".
	std::string Text;

	bool operator==(const SessionEvent&) const = default;
};

struct SessionMember
{
	PeerId Id = 0;
	std::string Name; // As they wrote it: may be empty, or the same as another's.

	bool operator==(const SessionMember&) const = default;
};

enum class SessionState : uint8_t
{
	Idle,    // Neither Host nor Join was called.
	Joining, // The host has not answered yet.
	Running,
	Ended,
};
inline void Describe(EnumBuilder<SessionState>& type)
{
	type.Name("SessionState");
	type.Value("Idle", SessionState::Idle);
	type.Value("Joining", SessionState::Joining);
	type.Value("Running", SessionState::Running);
	type.Value("Ended", SessionState::Ended);
}

} // namespace Engine
