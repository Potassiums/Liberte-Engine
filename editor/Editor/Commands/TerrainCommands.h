#pragma once
// The commands for terrains: making them, shaping their hills and painting them.
#include "Editor/Commands/CommandRegistry.h"

namespace Engine::Editor
{

class Session;

void AddTerrainCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
