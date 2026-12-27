#pragma once
// Which places there are where sessions are found. Plugins add to them.
#include "Engine/Network/LobbyService.h"

#include <functional>
#include <memory>

namespace Engine
{

struct LobbyKind
{
	std::string Name;  // "local"
	std::string Owner; // The id of a plugin, or empty for the engine's own.
	std::string Note;
	std::function<Result<std::unique_ptr<LobbyService>>()> Open;
	bool ConnectsAtStart = false; // See PluginLobbies.
};

std::vector<LobbyKind> MakeEngineLobbies(); // What needs no plugin: "local".
// It says which there are if there is none of this name.
Result<std::unique_ptr<LobbyService>> OpenLobbies(const std::vector<LobbyKind>& kinds, const std::string& name);

} // namespace Engine
