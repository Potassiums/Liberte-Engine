#pragma once
// What a material without nodes makes of a place on something.
#include "Scene.hlsli"
#include "Surface.hlsli"

// How textures are read. Who lays them on something else than their own mesh has said another way before.
#ifndef SampleOnSurface
#define SampleOnSurface(texture, uv) SampleTexture(texture, uv)
#endif

// `color`: the material's own with all that it is multiplied with, but for its texture.
Surface SurfaceOf(MaterialData material, float4 color, float3 normal, float4 tangent, float2 uv, float2 secondUv, bool isFront)
{
	Surface surface;
	if (material.ColorTexture != NoTexture)
		color *= SampleOnSurface(material.ColorTexture, uv);
	surface.Color = color.rgb;
	surface.Opacity = color.a;

	surface.FlatNormal = normalize(isFront ? normal : -normal);
	surface.Normal = surface.FlatNormal;
	if (material.NormalTexture != NoTexture)
	{
		float3 bent;
		bent.xy = (SampleOnSurface(material.NormalTexture, uv).xy * 2 - 1) * material.NormalStrength;
		bent.z = sqrt(saturate(1 - dot(bent.xy, bent.xy)));
		const float side = isFront ? 1 : -1;
		const float3 along = tangent.xyz * side;
		const float3 up = cross(normal, tangent.xyz) * tangent.w * side;
		surface.Normal = normalize(along * bent.x + up * bent.y + surface.FlatNormal * max(bent.z, 0.05));
	}

	surface.Metalness = material.Metalness;
	surface.Roughness = material.Roughness;
	if (material.MetalRoughTexture != NoTexture)
	{
		const float2 values = SampleOnSurface(material.MetalRoughTexture, uv).bg;
		surface.Metalness *= values.x;
		surface.Roughness *= values.y;
	}

	surface.Occlusion = 1;
	if (material.OcclusionTexture != NoTexture)
	{
		const float2 own = material.Flags & MaterialUsesSecondUv ? secondUv : uv;
		surface.Occlusion = 1 + material.OcclusionStrength * (SampleOnSurface(material.OcclusionTexture, own).r - 1);
	}
	surface.Emission = material.Emission;
	if (material.EmissionTexture != NoTexture)
		surface.Emission *= SampleOnSurface(material.EmissionTexture, uv).rgb;
	return surface;
}
