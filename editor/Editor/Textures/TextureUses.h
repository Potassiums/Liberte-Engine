#pragma once
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Render/CompressedTexture.h"

#include <set>

namespace Engine::Editor
{

// Scenes and prefabs supply the sprites. Materials, effects and shader graphs can also be loaded directly by a script.
std::set<TextureCopy> TextureUses(AssetDatabase& assets, const std::set<AssetId>& sprites);

} // namespace Engine::Editor
