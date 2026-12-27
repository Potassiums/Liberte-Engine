#pragma once
// Heights in rows and columns over an upright rectangle of the world, however the terrain lies in it: how whole
// landscapes come in and go out as numbers.
#include "Engine/Terrain/Terrain.h"

namespace Engine
{

struct HeightGrid
{
	static constexpr int Most = 65'536; // Numbers in one, so that nobody waits long for it.

	// The corners at -X -Z and at +X +Z: the first and the last number lie right on them. Low is less than High.
	vec2 Low{0.0f}, High{1.0f};
	ivec2 Size{2};              // How many along +X and along +Z. At least 2 each.
	std::vector<float> Heights; // Row by row. No number (NaN): nothing is known there.

	vec2 PlaceOf(ivec2 at) const { return glm::mix(Low, High, vec2(at) / vec2(Size - 1)); }
	// On a smooth surface through all of them. None beside the rectangle, and where one of the four around is missing.
	std::optional<float> HeightAt(vec2 place) const;
};

// Fills in how high the ground is there, straight below or above.
void ReadHeights(HeightGrid& grid, const PlacedGround& ground);
// The ground with those heights. What the grid says nothing about stays as it is.
Ground WithHeightsOf(const PlacedGround& ground, const HeightGrid& grid);

} // namespace Engine
