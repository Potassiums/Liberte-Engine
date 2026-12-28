#pragma once
// Where sessions are shown and found: in the local network, or by a service such as Steam. It is apart from the
// Transport, which only knows how to get to an address once somebody has it.
#include "Engine/Network/LobbyTypes.h"

#include <optional>

namespace Engine
{

struct LobbyGame // Only those with the same one find each other.
{
	std::string Id;
	uint32_t Version = 1;

	bool operator==(const LobbyGame&) const = default;
};

class LobbyService
{
public:
	static constexpr size_t MostTexts = 16, LongestKey = 32, LongestText = 128;
	static constexpr size_t MostDataBytes = 700; // Of all keys and texts together.

	virtual ~LobbyService() = default;

	// Others can find it from now on, one for each service. Called again, it changes.
	virtual Result<void> Open(const LobbyGame& game, const Lobby& lobby) = 0;
	virtual void Close() = 0;
	// Those whose Data has all of `where`. The answer comes from Update, after a while. A second search replaces the
	// first.
	virtual Result<void> Find(const LobbyGame& game, const LobbyData& where) = 0;
	virtual std::optional<LobbyAnswer> Update(double seconds) = 0;

	// --- people. A service that knows none leaves these as they are ---
	// Begins, for one that has to be there before it is heard of somebody's invitation. Open and Find do so themselves.
	virtual Result<void> Connect() { return {}; }
	virtual std::string MyName() { return {}; } // Of the user, as their friends know them. Empty: nobody knows.
	virtual std::vector<LobbyFriend> Friends() { return {}; }
	// Asks a friend into the lobby that is open. They may be in no game yet.
	virtual Result<void> Invite(const std::string&)
	{
		return Error{"this service has no friends list, so it cannot send invitations"};
	}
	// The lobby of a friend that the user has said yes to outside of the game, once.
	virtual std::optional<Lobby> TakeInvitation(const LobbyGame&) { return {}; }
	// What the program was started with, after Connect. Who says yes to an invitation while the game does not run may
	// have it started that way.
	virtual void TakeArguments(const std::vector<std::string>&) {}
};

// What every service takes.
Result<void> CheckLobbyData(const LobbyData& data);
bool HasAll(const LobbyData& data, const LobbyData& where);
// Six letters and digits that nobody confuses when they are read aloud. Another one each time.
std::string MakeLobbyCode();

} // namespace Engine
