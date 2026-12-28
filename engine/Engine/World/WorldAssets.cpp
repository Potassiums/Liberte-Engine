#include "Engine/World/WorldAssets.h"

#include "Engine/Reflect/Value.h"

#include <format>
#include <unordered_set>

namespace Engine
{

void EachAssetIn(const World& world,
	const std::function<void(AssetId id, const std::string& kind, Entity entity, const ComponentType& component)>& run)
{
	for (const Entity entity : world.InOrder())
		for (const ComponentType* type : world.Registry().All())
			if (const void* component = world.TryGet(entity, *type))
				static_cast<void>(CheckAssets(
					type->Description, component,
					[&](AssetId id, const std::string& kind) -> Result<void>
					{
						run(id, kind, entity, *type);
						return {};
					},
					type->Name));
}

std::vector<Error> FindMissingAssets(const World& world, const AssetDatabase& assets, const std::string& file)
{
	std::vector<Error> problems;
	std::unordered_set<AssetId> told;
	EachAssetIn(world,
		[&](AssetId id, const std::string& kind, Entity entity, const ComponentType& component)
		{
			if (const Result<const AssetEntry*> found = assets.Expect(id, kind); !found && told.insert(id).second)
				problems.push_back({std::format("\"{}\" and possibly others: {}: {}", world.NameOf(entity),
										component.Name, found.GetError().Message),
					file});
		});
	return problems;
}

} // namespace Engine
