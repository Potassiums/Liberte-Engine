#pragma once
// Which assets a world names.
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/World/World.h"

namespace Engine
{

// Every one that a component names, with the kind that is wanted there, as often as it is named.
void EachAssetIn(const World& world,
	const std::function<void(AssetId id, const std::string& kind, Entity entity, const ComponentType& component)>& run);

// What is not there, each once. `file`: the world's, for the messages.
std::vector<Error> FindMissingAssets(const World& world, const AssetDatabase& assets, const std::string& file);

} // namespace Engine
