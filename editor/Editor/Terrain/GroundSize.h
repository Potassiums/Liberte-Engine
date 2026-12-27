#pragma once
// Making a ground larger or smaller at its sides.
#include "Engine/Terrain/Ground.h"

namespace Engine::Editor
{

// Blocks to add at each side of a ground, or with less than 0 to cut off.
struct GroundMargins
{
	int West = 0, East = 0;   // -X and +X.
	int North = 0, South = 0; // -Z and +Z.

	ivec2 Blocks(const Ground& ground) const { return ground.Blocks() + ivec2(West + East, North + South); }
	// How far its middle moves over the land, in cells.
	vec2 Shift() const { return vec2(East - West, South - North) * (Ground::BlockCells * 0.5f); }
};
// What is new goes on as the edge is. Blocks that stay are the same ones. There has to be something left, and no more
// than a ground can have.
Ground Resized(const Ground& ground, const GroundMargins& margins);

} // namespace Engine::Editor
