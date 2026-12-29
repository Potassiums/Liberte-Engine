#pragma once
// Commands for what lies in the project's folder: models, materials, pictures.
#include "Engine/Core/Result.h"

namespace Engine
{
class AssetDatabase;
struct AssetEntry;
} // namespace Engine

namespace Engine::Editor
{

class CommandRegistry;
class Session;

void AddAssetCommands(CommandRegistry& commands, Session& session);

// Whether Asset.MakeEditable makes a file of the project from this, or why not.
Result<void> CanMakeEditable(const AssetDatabase& assets, const AssetEntry& entry);

} // namespace Engine::Editor
