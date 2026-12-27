#pragma once
// What a brush does to a ground: for the tools of the editor and for scripts that dig while a game is played.
//
// Each of these makes another ground and leaves the one it is given as it is. Lengths and heights are metres in the
// world, however the terrain lies there.
#include "Engine/Terrain/Terrain.h"

#include <optional>
#include <vector>

namespace Engine
{

// Where a brush goes. It is round, seen from above on the ground, and weaker towards its edge.
struct BrushWay
{
	std::vector<vec3> Points; // In the world. Only where they are over the ground counts, not how high.
	float Radius = 10;
	float Falloff = 0.5f; // From the edge inwards, over so much of the radius, it grows to its full strength.
	// False: it goes along the line through the points, and each place changes once, by how near the line comes to it.
	// True: it stands for the same time at each of the points, and a place changes by how long it is under it.
	bool IsSpray = false;

	// How strong it is at a place: 0 to 1. From its centre in lengths of the radius.
	float StrengthAt(float distance) const;
};

enum class TerrainTool
{
	Raise,
	Lower,
	Smooth,
	Flatten,
	Noise,
	Ramp
};
void Describe(EnumBuilder<TerrainTool>& type);

struct SculptStroke
{
	TerrainTool Tool = TerrainTool::Raise;
	BrushWay Way;
	float Amount = 1;            // Metres for Raise, Lower and Noise. For the others a share of the way there, 0 to 1.
	std::optional<float> Height; // Of Flatten, in the world. None: that of the ground at the first point.
	float Scale = 20;            // How wide the bumps of Noise are. Smooth takes away those that are narrower.
	int Seed = 0;                // Of Noise. The same bumps in the same places, however often one goes over them.
};
Ground Sculpt(const PlacedGround& ground, const SculptStroke& stroke);

// Where a layer is put, whatever does it.
struct GroundFilter
{
	float SlopeFrom = 0, SlopeTo = 90;         // Degrees.
	std::optional<float> HeightFrom, HeightTo; // In the world.

	bool operator==(const GroundFilter&) const = default;
};

struct PaintStroke
{
	BrushWay Way;
	int Layer = 0;       // From 0.
	float Amount = 1;    // 1: nothing but this layer afterwards.
	bool Erases = false; // Takes the layer away instead, and what was beneath it comes out.
	GroundFilter Where;
	int Seed = 0; // For rounding: see MixLayer. Another one for each step of a stroke.
};
Ground Paint(const PlacedGround& ground, const PaintStroke& stroke);
// Everywhere at once.
Ground FillLayer(const PlacedGround& ground, int layer, float amount, const GroundFilter& where);

} // namespace Engine
