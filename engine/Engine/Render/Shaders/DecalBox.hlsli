#pragma once
// Decals: pictures that are laid on whatever is solid in a box, along its -Z. The box is drawn from the inside, and each
// pixel looks up whether the place that it shows lies in it. What comes out is kept until the surfaces are drawn, so that
// all light falls on it as on them (Decals.hlsli).
#include "Scene.hlsli"
#include "Surface.hlsli"
#include "UvTurn.hlsli"

StructuredBuffer<DecalData> g_Decals : register(t3, space2);
Texture2D<float2> g_Normals : register(t4, space2);
Texture2D<float> g_Distances : register(t5, space2); // How far away along the view what is solid is.
StructuredBuffer<ExposureState> g_Exposure : register(t6, space2);
#include "SeenPlace.hlsli"

struct DecalDrawn
{
	float4 Position : SV_Position;
	nointerpolation uint Decal : DECAL;
};

struct DecalPlace // What a pixel shows, as the decal sees it.
{
	float3 World;
	float3 InBox; // From -0.5 to 0.5.
	float3 Normal;
	float4 Tangent; // As ShaderPoint's.
	float2 Uv;
	float2 AcrossX; // How far it is in the texture to the next pixels.
	float2 AcrossY;
	float Opacity; // 0: it does not lie there.
};

DecalPlace PlaceUnder(DecalData decal, Instance instance, MaterialData material, float2 pixel)
{
	const float distance = g_Distances.Load(int3(pixel, 0));
	const float3 seen = PlaceAt(pixel, distance);
	DecalPlace at;
	at.World = FromView(seen);
	const float4 world = float4(at.World, 1);
	at.InBox = float3(dot(decal.BoxRow0, world), dot(decal.BoxRow1, world), dot(decal.BoxRow2, world));
	at.Normal = UnpackNormal(g_Normals.Load(int3(pixel, 0)));
	const float facing = dot(at.Normal, normalize(decal.BoxRow2.xyz));
	at.Opacity = all(abs(at.InBox) <= 0.5) ? decal.Opacity * saturate(facing * decal.FacingScale + decal.FacingOffset) : 0;
	at.Uv = PlaceUv(material, float2(at.InBox.x + 0.5, 0.5 - at.InBox.y));

	// The next pixel may show something far behind this. What counts is where it would be on the same flat surface.
	const float3 normal = NormalAt(uint2(pixel)), ray = g_Frame.IsOrthographic ? float3(0, 0, 1) : seen / distance;
	const float2 step = 2 * g_Frame.PixelSize * g_Frame.ViewScale * (g_Frame.IsOrthographic ? 1.0 : distance);
	const float against = min(dot(normal, ray), -0.05 * length(ray));
	const float3 besides = TurnFromView(float3(step.x, 0, 0) - ray * (normal.x * step.x / against));
	const float3 below = TurnFromView(float3(0, step.y, 0) - ray * (normal.y * step.y / against));
	const float3 u = decal.BoxRow0.xyz, v = -decal.BoxRow1.xyz;
	at.AcrossX = PlaceUv(material, float2(dot(u, besides), dot(v, besides))) - material.UvOffset;
	at.AcrossY = PlaceUv(material, float2(dot(u, below), dot(v, below))) - material.UvOffset;

	const float3 right = float3(instance.WorldRow0.x, instance.WorldRow1.x, instance.WorldRow2.x);
	const float3 up = float3(instance.WorldRow0.y, instance.WorldRow1.y, instance.WorldRow2.y);
	const float3 along = normalize(right) - at.Normal * dot(at.Normal, normalize(right));
	at.Tangent.xyz = NormalOr(along, NormalOr(cross(up, at.Normal), float3(1, 0, 0)));
	at.Tangent.w = dot(cross(at.Normal, at.Tangent.xyz), up) < 0 ? -1 : 1;
	at.Tangent = TurnTangent(material, at.Normal, at.Tangent);
	return at;
}

struct DecalLaid // As Decals.hlsli reads it.
{
	float4 Color : SV_Target0;
	float4 Normal : SV_Target1;
	float4 Finish : SV_Target2;
	float4 Emission : SV_Target3;
};

DecalLaid LayDown(Surface surface, MaterialData material, float opacity, bool hasBumps, float2 pixel)
{
	if (material.Flags & MaterialIsCutout)
		surface.Opacity = surface.Opacity < material.CutoutLevel ? 0 : 1;
	if (material.Flags & MaterialIsMissing)
		surface.Color = MissingPattern(pixel);
	if (material.Flags & (MaterialIsUnlit | MaterialIsMissing))
	{
		// Light comes from it that is as bright on the screen as its colour, and rough black metal sends none back.
		surface.Emission = (surface.Color + surface.Emission) / g_Exposure[0].Used;
		surface.Color = 0;
		surface.Metalness = 1;
		surface.Roughness = 1;
	}
	opacity *= saturate(surface.Opacity);
	DecalLaid laid;
	laid.Color = float4(saturate(surface.Color) * opacity, opacity);
	laid.Normal = hasBumps ? float4(surface.Normal * opacity, opacity) : 0;
	laid.Finish = float4(float3(saturate(surface.Metalness), saturate(surface.Roughness), saturate(1 - surface.Occlusion)) *
							 opacity, opacity);
	laid.Emission = float4(clamp(surface.Emission, 0, 60000) * opacity, opacity);
	return laid;
}
