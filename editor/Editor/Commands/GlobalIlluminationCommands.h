#pragma once

namespace Engine::Editor
{

class CommandRegistry;
class Session;

void AddGlobalIlluminationCommands(CommandRegistry& commands, Session& session);

} // namespace Engine::Editor
