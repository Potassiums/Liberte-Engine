#pragma once
// Assets that take the place of others. Whatever names the original gets the other one, so a texture that a hundred
// materials use is exchanged in one place. This is how a project changes what comes from outside of it.
#include "Engine/Assets/Asset.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Assets/Model.h"
#include "Engine/Reflect/Type.h"

#include <optional>

namespace Engine
{

struct AssetReplacement
{
	AssetId Asset;
	AssetId By;
	bool operator==(const AssetReplacement&) const = default;
};
void Describe(StructBuilder<AssetReplacement>& type);

// Nothing: it can. Else what is wrong. Each takes the place of its own kind, and a model that of a mesh as well.
std::optional<std::string> WhyNotReplace(const AssetEntry& asset, const AssetEntry& by);

// All meshes of a model as they stand in it. With a skeleton, what only hangs on a joint follows that one.
Result<std::shared_ptr<const Mesh>> ToOneMesh(AssetView& assets, const Model& model);

} // namespace Engine
