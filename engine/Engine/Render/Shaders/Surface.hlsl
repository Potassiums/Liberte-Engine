// Draws things with their materials and all light.
#include "MaterialSurface.hlsli"
#include "ShownSurface.hlsli"
#include "UvTurn.hlsli"

struct Drawn
{
	precise float4 Position : SV_Position;
	float3 World : WORLD;
	float3 Normal : NORMAL;
	float4 Tangent : TANGENT;
	float2 Uv : TEXCOORD0;
	float2 SecondUv : TEXCOORD1;
	float4 Color : COLOR;
	float Painted : PAINTED; // The opacity that is painted on the mesh alone.
	nointerpolation uint Material : MATERIAL;
	nointerpolation uint Flags : FLAGS;
};

Drawn SurfaceVertex(VertexInput input, uint index : SV_InstanceID)
{
	const Instance instance = g_Instances[g_Drawn[index]];
	const MaterialData material = g_Materials[instance.Material];
	Drawn output;
	output.World = ToWorld(instance, input.Position);
	output.Position = mul(g_Frame.ClipFromWorld, float4(ToWorld(instance, input.Position), 1));
	output.Normal = normalize(TurnNormalToWorld(instance, input.Normal.xyz));
	output.Tangent.xyz = normalize(TurnToWorld(instance, input.Tangent.xyz));
	const bool isMirrored =
		dot(instance.WorldRow0.xyz, cross(instance.WorldRow1.xyz, instance.WorldRow2.xyz)) < 0;
	output.Tangent.w = (input.Tangent.w < 0) != isMirrored ? -1 : 1;
	output.Tangent = TurnTangent(material, output.Normal, output.Tangent);
	output.Uv = PlaceUv(material, input.Uv);
	output.SecondUv = PlaceUv(material, input.SecondUv);
	output.Color =
		float4(input.Color.rgb, PaintedOpacity(material, input.Color.a)) * material.Color * TintOf(instance);
	output.Painted = input.Color.a;
	output.Material = instance.Material;
	output.Flags = instance.Flags;
	return output;
}

[earlydepthstencil] // What is hidden writes nothing, also not beside the picture (Lighting.hlsli).
float4 SurfacePixel(Drawn input, bool isFront : SV_IsFrontFace) : SV_Target
{
	const MaterialData material = g_Materials[input.Material];
	Surface surface =
		SurfaceOf(material, input.Color, input.Painted, input.Normal, input.Tangent, input.Uv, input.SecondUv, isFront);
	LayDecals(surface, material, input.Flags, input.Position.xy);
	surface.Roughness = RoughnessAcrossPixel(surface);
	return ShowSurface(surface, material, input.World, input.Position.xy);
}

// --- the sky behind everything ---

ScreenVertex SkyVertex(uint index : SV_VertexID)
{
	ScreenVertex output;
	output.Uv = float2((index << 1) & 2, index & 2);
	output.Position = float4(output.Uv * float2(2, -2) + float2(-1, 1), 0, 1); // Infinitely far away.
	return output;
}

float4 SkyPixel(ScreenVertex input) : SV_Target
{
	const float3 direction = DirectionThrough(g_Frame, input.Uv);
	const float3 light = SkyThroughFog(g_SkyPicture.SampleLevel(g_Smooth, TurnToSky(direction), 0).rgb * g_Frame.SkyLight,
		g_Frame.CameraPosition, direction, g_Frame.FogStart);
	return float4(clamp(light * g_Exposure[0].Used, 0, 60000), 1);
}
