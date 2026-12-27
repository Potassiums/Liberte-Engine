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
	ivec2 Origin(const Ground& ground) const { return ground.Origin() + ivec2(West, North) * Ground::BlockCells; }
};
// What is new goes on as the edge is. Blocks that stay are the same ones, and lie where they were for whatever shows
// the ground. There has to be something left, no more than a ground can have, and an origin that it may have.
Ground Resized(const Ground& ground, const GroundMargins& margins);

} // namespace Engine::Editor
