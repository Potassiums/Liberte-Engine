#pragma once
// Heights in rows and columns: how whole landscapes come in and go out as numbers.
//
// They lie over an upright rectangle of the world, however the terrain lies in it. The first row is that at -Z, and the
// first number of each that at -X. The outer ones lie right on the edges.
#include "Engine/Terrain/Terrain.h"

namespace Engine
{

struct HeightGrid
{
	static constexpr int Most = 65'536; // Numbers in one of a script or a command, so that nobody waits long for it.

	int Columns = 0;
	std::vector<float> Heights; // Row by row. No number (NaN): nothing is known there.

	int Rows() const { return Columns > 0 ? static_cast<int>(Heights.size() / static_cast<size_t>(Columns)) : 0; }
	// Smooth, but never higher or lower than the heights around it, so what is level stays level. The first one is at
	// 0, 0 and the last one at Columns - 1, Rows - 1. Beyond the edge: as at the edge. No number: one of the four
	// around is missing.
	float At(vec2 place) const;
};

// How high the ground is there, straight below or above. A single row or column lies in the middle.
HeightGrid ReadHeights(const PlacedGround& ground, vec2 from, vec2 to, int columns, int rows);
// The ground with those heights in the world. Where the grid has no number it stays as it is, and so does all of one
// that stands like a wall.
Ground PutHeights(const PlacedGround& ground, const HeightGrid& heights, vec2 from, vec2 to);
// The same from edge to edge of the ground, along its own sides.
Ground PutHeights(const PlacedGround& ground, const HeightGrid& heights);

} // namespace Engine
