#pragma once
// What decals change on a solid surface before light falls on it. DecalBox.hlsli says how they got into these pictures.
#include "Lighting.hlsli"
#include "Scene.hlsli"
#include "Surface.hlsli"

// Of all that lie on each other there, each times its opacity. The last number says how much of the surface is left.
Texture2D<float4> g_DecalColor : register(t37, space2);
Texture2D<float4> g_DecalNormal : register(t38, space2); // Only of those that have bumps of their own.
Texture2D<float4> g_DecalFinish : register(t39, space2); // Metalness, roughness, and how much shade they bring along.
Texture2D<float4> g_DecalEmission : register(t40, space2);

void LayDecals(inout Surface surface, MaterialData material, uint instanceFlags, float2 pixel)
{
	if (!g_Frame.HasDecals || instanceFlags & InstanceTakesNoDecals || material.Flags & MaterialIsTransparent)
		return;
	const int3 at = int3(pixel, 0);
	const float4 color = g_DecalColor.Load(at);
	if (color.a >= 1)
		return;
	const float4 normal = g_DecalNormal.Load(at), finish = g_DecalFinish.Load(at);
	surface.Color = surface.Color * color.a + color.rgb;
	if (normal.a < 1)
		surface.Normal = NormalOr(surface.Normal * normal.a + normal.rgb, surface.FlatNormal);
	surface.Metalness = surface.Metalness * finish.a + finish.r;
	surface.Roughness = surface.Roughness * finish.a + finish.g;
	surface.Occlusion *= 1 - finish.b;
	const float exposure = material.Flags & MaterialIsUnlit ? g_Exposure[0].Used : 1; // ShowSurface gives it none.
	surface.Emission = surface.Emission * color.a + g_DecalEmission.Load(at).rgb * exposure;
}
