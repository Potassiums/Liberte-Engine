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

// --- all of it ---
Ground Level(const PlacedGround& ground, float height);    // Flat, at a height in the world.
Ground SmoothAll(const PlacedGround& ground, float scale); // As SculptStroke's Scale.

// Heights at evenly spaced places, row by row, and what lies between them.
struct HeightGrid
{
	int Columns = 0;
	std::vector<float> Heights;

	int Rows() const { return Columns > 0 ? static_cast<int>(Heights.size() / static_cast<size_t>(Columns)) : 0; }
	// Smooth, but never higher or lower than the heights around it, so what is level stays level. The first one is at
	// 0, 0 and the last one at Columns - 1, Rows - 1. Beyond the edge: as at the edge.
	float At(vec2 place) const;
};
// Heights in the world, stretched over an upright rectangle from one place in the world to another. The first row is
// that at -Z, and the first column that at -X.
Ground PutHeights(const PlacedGround& ground, const HeightGrid& heights, vec2 from, vec2 to);
// The same from edge to edge of the ground, along its own sides.
Ground PutHeights(const PlacedGround& ground, const HeightGrid& heights);

// How cells and metres go together where a ground lies turned, tilted, mirrored or stretched. Only for as long as the
// ground it is made for.
class GroundScale
{
public:
	explicit GroundScale(const PlacedGround& ground);

	// From one place on the ground to another, along its own plane. As long as it is in the world.
	vec2 ToMetres(vec2 cells) const { return {m_XX * cells.x + m_XZ * cells.y, m_ZZ * cells.y}; }
	// The same from where the world has its middle: another one for each place, wherever the ground begins.
	vec2 FromMiddleOfWorld(vec2 cells) const { return m_Origin + ToMetres(cells); }
	vec2 CellSize() const; // Metres along x and along z.
	// By how many cells along x and along z a place can be away that is so many metres away.
	vec2 Reach(float metres) const;
	// What has to be added to a height of the ground so that it lies so many metres higher.
	float ToHeight(float metres) const { return metres * m_HeightPerMetre; }
	// How high a height of the ground at a place in cells is in the world, and the other way round. No number if the
	// ground stands like a wall.
	float InWorld(vec2 cells, float height) const { return Plane(cells) + m_Up * height; }
	float FromWorld(vec2 cells, float height) const { return (height - Plane(cells)) / m_Up; }
	bool IsLevel() const { return m_IsLevel; } // Not tilted.
	// Degrees where the ground rises by so many of its metres over a cell along x and along z.
	float Steepness(vec2 slope) const;
	// Over or below which place in cells one in the world is. It may be beside the edge.
	vec2 CellsAt(vec3 world) const;

private:
	float Plane(vec2 cells) const { return m_XUp * cells.x + m_ZUp * cells.y + m_Base; }

	const PlacedGround& m_Ground;
	float m_XX, m_XZ, m_ZZ;
	vec2 m_Origin;
	float m_HeightPerMetre;
	float m_XUp, m_ZUp, m_Up, m_Base; // What a height in the world is made of.
	bool m_IsLevel;
	mat3 m_Normals;
};

} // namespace Engine
