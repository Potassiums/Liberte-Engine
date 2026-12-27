// Draws only where terrain is: for the shadow maps, for the camera together with the normals, and as lines.
#define TerrainSpace space2
#include "Terrain.hlsli"
#include "Wires.hlsli"

[[vk::push_constant]] ConstantBuffer<ShadowPush> g_Push;

struct Drawn
{
	precise float4 Position : SV_Position;
	float2 Place : PLACE; // In cells.
	nointerpolation uint Terrain : TERRAIN;
};

float4 ShadowVertex(uint vertex : SV_VertexID, uint index : SV_InstanceID) : SV_Position
{
	const TerrainPatch square = g_Patches[index];
	const TerrainData terrain = g_Terrains[square.Terrain];
	return mul(g_Push.ClipFromWorld, float4(TerrainToWorld(terrain, PlaceOnTerrain(terrain, square, vertex)), 1));
}

Drawn PrepassVertex(uint vertex : SV_VertexID, uint index : SV_InstanceID)
{
	const TerrainPatch square = g_Patches[index];
	const TerrainData terrain = g_Terrains[square.Terrain];
	precise const float3 place = PlaceOnTerrain(terrain, square, vertex);
	Drawn output;
	output.Position = mul(g_Frame.ClipFromWorld, float4(TerrainToWorld(terrain, place), 1));
	output.Place = place.xz;
	output.Terrain = square.Terrain;
	return output;
}

float2 PrepassPixel(Drawn input) : SV_Target
{
	const TerrainData terrain = g_Terrains[input.Terrain];
	return PackNormal(TerrainNormal(terrain, SlopesAt(terrain, input.Place)));
}

Wire WireVertex(uint vertex : SV_VertexID, uint index : SV_InstanceID)
{
	const TerrainPatch square = g_Patches[index];
	const TerrainData terrain = g_Terrains[square.Terrain];
	return WireAt(TerrainToWorld(terrain, PlaceOnTerrain(terrain, square, vertex)), terrain.Outline,
		terrain.CellSize * float(1u << square.Level));
}
