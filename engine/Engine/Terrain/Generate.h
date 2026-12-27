#pragma once
// Hills out of nothing but a number, and the noise they are made of. The same number gives the same hills on every
// computer: nothing here uses a function that one of them may round in another way.
#include "Engine/Terrain/Terrain.h"

namespace Engine
{

// Hills everywhere, in place of what is there or on top of it.
struct GroundHills
{
	int Seed = 1;
	float Height = 60;      // Metres in the world, from the lowest valley to the highest hill.
	float Scale = 250;      // How wide the largest of them are, in metres.
	float Roughness = 0.5f; // 0: as if made of dunes. 1: full of rocks.
	float Ridges = 0.3f;    // 0: round hills. 1: crests.
	bool Adds = false;      // On top of what is there.
};
Ground Generate(const PlacedGround& ground, const GroundHills& hills);

struct NoisePoint
{
	float Height = 0; // At most 1 up and down, and mostly far less. 0 in the mean.
	vec2 Slope{0.0f};
};
// Smooth bumps, each about as wide as 1. They depend on the place alone.
NoisePoint NoiseAt(vec2 place, uint32_t seed);
// Smaller ones on top of larger ones, down to `finest` in width: mostly between -1 and 1.
float BumpsAt(vec2 place, uint32_t seed, float finest);
// A number that looks like chance, but is always the same for a cell.
uint32_t HashCell(ivec2 cell, uint32_t seed);

} // namespace Engine
