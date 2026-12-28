#include "Editor/Tiles/LayerOrder.h"

#include "Engine/Render/SpriteComponents.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <tuple>

namespace Engine::Editor
{

// Which of two in the same Layer covers the other.
static bool CoversInLayer(const TileLayer& a, const TileLayer& b)
{
	return std::tie(a.Nearness, a.Place) > std::tie(b.Nearness, b.Place);
}

std::vector<TileLayer> LayersOf(const World& world)
{
	std::vector<TileLayer> layers;
	int place = 0;
	for (const World::OutlineEntry& entry : world.Outline())
	{
		place++;
		if (const auto* map = world.TryGet<TileMap>(entry.At))
			layers.push_back({world.IdOf(entry.At), map->Layer, WorldMatrix(world, entry.At)[3].z, place});
	}
	std::ranges::sort(layers, [](const TileLayer& a, const TileLayer& b)
		{ return a.Layer != b.Layer ? a.Layer > b.Layer : CoversInLayer(a, b); });
	return layers;
}

std::vector<TileLayer> MoveLayer(std::vector<TileLayer> layers, size_t from, size_t to)
{
	const TileLayer moved = layers[from];
	layers.erase(layers.begin() + static_cast<ptrdiff_t>(from));
	layers.insert(layers.begin() + static_cast<ptrdiff_t>(to), moved);
	std::vector<TileLayer> changed;
	const auto lowestOver = [](const TileLayer& one, const TileLayer& below)
	{ return CoversInLayer(one, below) ? below.Layer : below.Layer + 1; };
	for (size_t i = to + 1; i-- > 0;)
	{
		TileLayer& one = layers[i];
		const int before = one.Layer;
		if (i == to && i > 0) // No higher than it has to be,
			one.Layer =
				std::min(one.Layer, CoversInLayer(layers[i - 1], one) ? layers[i - 1].Layer : layers[i - 1].Layer - 1);
		if (i + 1 < layers.size()) // and what is above it gives way where there is no room.
			one.Layer = std::max(one.Layer, lowestOver(one, layers[i + 1]));
		if (one.Layer != before)
			changed.push_back(one);
	}
	return changed;
}

} // namespace Engine::Editor
