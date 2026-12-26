#pragma once
// What makes a game of a project that is played without the editor.
#include "Editor/Commands/CommandRegistry.h"

namespace Engine::Editor
{

class Session;

void AddExportCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
