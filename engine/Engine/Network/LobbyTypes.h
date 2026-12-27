#pragma once
// How a session is found by those who are not in it. A lobby is a notice of it: where to join, how many are in it, and
// some texts of the game's own, such as a code or a map. Who is in the session is in the lobby, nobody else.
#include "Engine/Core/Result.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace Engine
{

using LobbyData = std::map<std::string, std::string>;

struct Lobby
{
	std::string Address;  // Where to join.
	std::string Name;     // Of the host, as they wrote it.
	uint32_t Members = 0; // With the host.
	uint32_t Most = 0;
	LobbyData Data;

	bool operator==(const Lobby&) const = default;
};

struct LobbyAnswer // To the last search.
{
	std::vector<Lobby> Lobbies;
	std::string Problem; // Why nobody could be asked. That none was found is no problem.

	bool operator==(const LobbyAnswer&) const = default;
};

struct LobbyFriend // Of the user, where a service knows such people.
{
	std::string Id; // The service's own. It means nothing elsewhere.
	std::string Name;
	bool IsOnline = false;
	bool IsPlaying = false; // This very game.

	bool operator==(const LobbyFriend&) const = default;
};

} // namespace Engine
