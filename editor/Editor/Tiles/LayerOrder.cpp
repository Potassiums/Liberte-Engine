#include "Editor/Tiles/LayerOrder.h"

#include "Engine/Render/SpriteComponents.h"
#include "Engine/Render/SpriteShape.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <cmath>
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
			layers.push_back({world.IdOf(entry.At), std::clamp(map->Layer, s_LowestLayer, s_HighestLayer),
				std::round(WorldMatrix(world, entry.At)[3].z * 1000), place}); // As KeyOf does.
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
	const std::vector<TileLayer> before = layers;
	const auto lowestOver = [](const TileLayer& one, const TileLayer& below)
	{ return CoversInLayer(one, below) ? below.Layer : below.Layer + 1; };
	const auto highestUnder = [](const TileLayer& one, const TileLayer& above)
	{ return CoversInLayer(above, one) ? above.Layer : above.Layer - 1; };
	// No higher than it has to be, and what is above it gives way where there is no room. At the highest Layer there
	// is, what is below gives way instead.
	if (to > 0)
		layers[to].Layer =
			std::max(std::min(layers[to].Layer, highestUnder(layers[to], layers[to - 1])), s_LowestLayer);
	for (size_t i = std::min(to + 1, layers.size() - 1); i-- > 0;)
		layers[i].Layer = std::max(layers[i].Layer, lowestOver(layers[i], layers[i + 1]));
	layers[0].Layer = std::min(layers[0].Layer, s_HighestLayer);
	for (size_t i = 1; i < layers.size(); i++)
		layers[i].Layer = std::min(layers[i].Layer, highestUnder(layers[i], layers[i - 1]));
	std::vector<TileLayer> changed;
	for (size_t i = layers.size(); i-- > 0;)
		if (layers[i].Layer != before[i].Layer)
			changed.push_back(layers[i]);
	return changed;
}

} // namespace Engine::Editor
