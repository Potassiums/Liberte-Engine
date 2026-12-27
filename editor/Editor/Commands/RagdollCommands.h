#pragma once
// The commands around characters that fall: asking what parts one has, and changing those that were found badly.
#include "Editor/Commands/CommandRegistry.h"

namespace Engine::Editor
{

class Session;

void AddRagdollCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
