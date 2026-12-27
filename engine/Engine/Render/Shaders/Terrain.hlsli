#pragma once
// Where the corners of terrain are, for all that draws it. Every pass has to come to the very same places.
#include "Scene.hlsli"
#include "TerrainTypes.hlsli"

// TerrainSpace: which of the sets of resources is that of the terrain. It is the last one of each pass.
StructuredBuffer<TerrainData> g_Terrains : register(t29, TerrainSpace);
StructuredBuffer<TerrainPatch> g_Patches : register(t30, TerrainSpace);
Texture2D<float> g_Heights : register(t31, TerrainSpace); // At the corners of cells, in metres.
Texture2D<float2> g_Slopes : register(t32, TerrainSpace); // By how many metres it rises over a cell along x and z.
Texture2D<float4> g_Shares : register(t33, TerrainSpace); // Of the layers.

float3 PlaceOfCorner(int2 corner)
{
	return float3(corner.x, g_Heights.Load(int3(corner, 0)), corner.y);
}

// x and z in cells, y in metres.
float3 PlaceOnTerrain(TerrainData terrain, TerrainPatch square, uint vertex)
{
	const int cell = int(1u << square.Level);
	const int2 own = int2(vertex % TerrainPatchCorners, vertex / TerrainPatchCorners);
	const int2 corner = min(square.Corner + own * cell, terrain.Cells);
	const float3 place = PlaceOfCorner(corner);
	if (terrain.Reach <= 0 || square.Level >= terrain.LastLevel || all((own & 1) == 0))
		return place;
	const float moved = TerrainMorph(TerrainDistance(corner, terrain.Eye, terrain.Stretch),
		float(TerrainPatchCells * uint(cell)), terrain.Reach);
	if (moved <= 0)
		return place;
	// Onto the corner that the next level has in its place, and there exactly: else there would be holes between them.
	const float3 next = PlaceOfCorner(min(square.Corner + (own & ~1) * cell, terrain.Cells));
	precise const float3 between = place + (next - place) * moved;
	return moved >= 1 ? next : between;
}

float3 TerrainToWorld(TerrainData terrain, float3 place)
{
	const float4 at = float4(place, 1);
	precise const float3 world =
		float3(dot(terrain.WorldRow0, at), dot(terrain.WorldRow1, at), dot(terrain.WorldRow2, at));
	return world;
}

// Of ground that rises so much over a cell. Of length 1.
float3 TerrainNormal(TerrainData terrain, float2 slopes)
{
	Instance place = (Instance)0;
	place.WorldRow0 = terrain.WorldRow0;
	place.WorldRow1 = terrain.WorldRow1;
	place.WorldRow2 = terrain.WorldRow2;
	return normalize(TurnNormalToWorld(place, float3(-slopes.x, 1, -slopes.y)));
}

float2 SlopesAt(TerrainData terrain, float2 place)
{
	return g_Slopes.Sample(g_Samplers[SmoothClampedSampler], place / terrain.Cells);
}
