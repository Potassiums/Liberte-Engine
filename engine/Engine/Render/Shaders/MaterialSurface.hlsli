#pragma once
// What a material without nodes makes of a place on something.
#include "Detail.hlsli"
#include "Scene.hlsli"
#include "Surface.hlsli"

// How textures are read. Who lays them on something else than their own mesh has said another way before.
#ifndef SampleOnSurface
#define SampleOnSurface(texture, uv) SampleTexture(texture, uv)
#define SampleDetail(texture, uv, tiling) SampleTexture(texture, uv)
#endif

// `tint`: the material's own color with all that it is multiplied with, but for its textures. `painted`: the opacity that is
// painted on the mesh alone.
Surface SurfaceOf(MaterialData material, float4 tint, float painted, float3 normal, float4 tangent, float2 uv, float2 secondUv,
	bool isFront)
{
	Surface surface;
	float4 color = material.ColorTexture == NoTexture ? 1 : SampleOnSurface(material.ColorTexture, uv);
	if (material.Detail != DetailIsNone)
	{
		const float4 detail =
			SampleDetail(material.DetailTexture, PlaceDetail(material, uv, secondUv), material.DetailTiling);
		const float mask = material.DetailMask == NoTexture ? 1 : SampleOnSurface(material.DetailMask, uv).a;
		color.rgb = AddDetail(material, color.rgb, detail, mask, painted);
	}
	color *= tint;
	surface.Color = color.rgb;
	surface.Opacity = color.a;

	surface.FlatNormal = normalize(isFront ? normal : -normal);
	surface.Normal = surface.FlatNormal;
	if (material.NormalTexture != NoTexture)
	{
		const float3 bent = UnpackNormal(SampleOnSurface(material.NormalTexture, uv).xy, material.NormalStrength);
		const float side = isFront ? 1 : -1;
		const float3 along = tangent.xyz * side;
		const float3 up = cross(normal, tangent.xyz) * tangent.w * side;
		surface.Normal = normalize(along * bent.x + up * bent.y + surface.FlatNormal * bent.z);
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
