#pragma once
// What the program hands to the shaders of terrain. Included by both sides, as SharedTypes.
#include "SharedTypes.hlsli"

#ifdef __cplusplus
#include <cmath>

namespace Engine::Shaders
{
using int2 = ivec2;
using std::sqrt;
#define precise // Only shaders need it.
#endif

static const uint TerrainPatchCells = 32; // To each side of what is drawn at once, however large its cells are.
static const uint TerrainPatchCorners = TerrainPatchCells + 1;
static const uint TerrainLayers = 4;
static const uint NoMaterial = 0xffffffff;

struct TerrainPatch // A square of a terrain. Its cells are as wide as 1 << Level of the terrain's.
{
	uint Terrain;
	uint Level;
	int2 Corner; // The lowest one, in cells. What would lie beyond the terrain's edge is folded back onto it.
};

struct TerrainLayerData
{
	float3 Color; // Without a material.
	float Roughness;
	uint Material;
	float Repeats; // Of its textures over one cell.
	uint Unused0;
	uint Unused1;
};

struct TerrainData
{
	float4 WorldRow0; // From places on it, x and z in cells and y in metres, to the world.
	float4 WorldRow1;
	float4 WorldRow2;
	float4 BeforeRow0; // The same some time before, if it moves: see RenderMotion.
	float4 BeforeRow1;
	float4 BeforeRow2;
	float3 Eye;     // x and z in cells. y is how far above all of the terrain it is, in cells as well.
	float Reach;    // As in TerrainMorph. 0: all is of the same level.
	float2 Stretch; // How long a cell is along x and z, as a share of the longer one.
	int2 Cells;
	uint LastLevel;   // There is none after it to go over to.
	uint Outline;     // As InstanceOutline.
	float CellSize;   // In the world, along the longer side.
	float HeightSize; // In the world, of a metre up.
	int2 Origin;      // The corner at which the pictures of the layers begin.
	uint Unused0;
	uint Unused1;
	TerrainLayerData Layers[TerrainLayers];
};

// How far away a place is, in cells. The program chooses levels by it and the shaders move corners by it, so both have
// to come to the same. It never grows by more than one from a cell to the next: that keeps two squares beside each other
// from being more than one level apart.
// Every pass has to come to the very same corners, or their depths would not be equal: so the card may not put these sums
// together in another way in one of them. `precise` does not reach into a function from where it is called.
inline float TerrainDistance(float2 place, float3 eye, float2 stretch)
{
	precise const float2 way = (place - float2(eye.x, eye.z)) * stretch;
	precise const float squares = way.x * way.x + way.y * way.y + eye.y * eye.y;
	return sqrt(squares);
}

// Squares `width` cells wide are drawn up to `reach` widths away; there those of the next level begin, twice as wide.
// How far a corner that the next level does not have has gone to one that it has, there: 0 or less where squares of the
// level before can be beside it, 1 or more, a little before it has to be, where those of the next one can.
inline float TerrainMorph(float distance, float width, float reach)
{
	precise const float begin = (0.5f * reach + 1.5f) * width, end = 0.98f * reach * width;
	precise const float moved = (distance - begin) / (end - begin);
	return moved;
}

#ifdef __cplusplus
#undef precise
} // namespace Engine::Shaders
#endif
