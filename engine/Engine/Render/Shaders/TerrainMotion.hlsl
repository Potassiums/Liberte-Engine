// How far terrain has got that moves by itself, as Motion.hlsl for things.
#define TerrainSpace space3
#include "Motion.hlsli"
#include "Terrain.hlsli"

struct Drawn
{
	precise float4 Position : SV_Position;
	float4 Now : NOW;
	float4 Before : BEFORE;
};

Drawn MotionVertex(uint vertex : SV_VertexID, uint index : SV_InstanceID)
{
	const TerrainPatch square = g_Patches[index];
	const TerrainData terrain = g_Terrains[square.Terrain];
	precise const float3 place = PlaceOnTerrain(terrain, square, vertex);
	const float4 from = float4(place, 1);
	Drawn output;
	output.Position = mul(g_Frame.ClipFromWorld, float4(TerrainToWorld(terrain, place), 1));
	output.Now = output.Position;
	output.Before = mul(g_Motion.ClipBefore,
		float4(dot(terrain.BeforeRow0, from), dot(terrain.BeforeRow1, from), dot(terrain.BeforeRow2, from), 1));
	return output;
}

float2 MotionPixel(Drawn input) : SV_Target
{
	return HalfWay(input.Now.xy / input.Now.w, input.Before);
}
