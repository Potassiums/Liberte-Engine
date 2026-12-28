#pragma once
// The tile maps of a scene as layers, and what has to be changed so that one of them lies between two others.
#include "Engine/Core/Id.h"
#include "Engine/World/World.h"

#include <vector>

namespace Engine::Editor
{

struct TileLayer
{
	EntityId Map;
	int Layer = 0;      // As it is drawn, within the limits there are.
	float Nearness = 0; // In whole millimeters along +Z, from where a flat scene is looked at.
	int Place = 0;      // In the outliner.
};

std::vector<TileLayer> LayersOf(const World& world); // What covers the others comes first.
// The one at `from` goes to where the one at `to` is now. Returns those whose Layer has to become another: as few as
// possible, and one that is below it only at the highest Layer there is, because sprites lie between them too.
std::vector<TileLayer> MoveLayer(std::vector<TileLayer> layers, size_t from, size_t to);

} // namespace Engine::Editor
