#include "Engine/Network/LobbyKinds.h"

#include "Engine/Core/Text.h"
#include "Engine/Network/LocalLobbies.h"

#include <algorithm>
#include <format>

namespace Engine
{

std::vector<LobbyKind> MakeEngineLobbies()
{
	return {{.Name = "local",
		.Note = "In the local network, and on this computer",
		.Open = [] { return Result(std::unique_ptr<LobbyService>(std::make_unique<LocalLobbies>())); }}};
}

Result<std::unique_ptr<LobbyService>> OpenLobbies(const std::vector<LobbyKind>& kinds, const std::string& name)
{
	const auto found = std::ranges::find(kinds, name, &LobbyKind::Name);
	if (found != kinds.end())
		return found->Open();
	std::vector<std::string> names;
	for (const LobbyKind& kind : kinds)
		names.push_back("'" + kind.Name + "'");
	return Error{std::format("nothing here has lobbies called '{}'. {}", name,
		names.empty() ? "There are none at all" : "There is " + JoinWords(names, "and"))};
}

} // namespace Engine
