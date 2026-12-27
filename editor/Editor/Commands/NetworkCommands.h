#pragma once
#include "Editor/Commands/CommandRegistry.h"

namespace Engine::Editor
{

class Session;

// Network.Read, Host, Join, Leave, OpenLobby, CloseLobby, FindLobbies, SetConditions. The session has to outlive the
// registry.
void AddNetworkCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
