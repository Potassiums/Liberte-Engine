#pragma once
// The second layer of color that a material may have.
#include "Common.hlsli"

// Puts one color over another as an image editor does: with the numbers that a screen gets, not with amounts of light.
float3 BlendDetail(uint how, float3 below, float3 above, float share)
{
	const float3 a = ToSrgb(saturate(below)), b = ToSrgb(saturate(above));
	float3 blended = b;
	switch (how)
	{
	case DetailIsMultiplied: blended = a * b; break;
	case DetailIsMultipliedTwice: blended = 2 * a * b; break;
	case DetailIsAdded: blended = a + b; break;
	case DetailIsSubtracted: blended = max(a - b, 0); break;
	case DetailIsSoftLight: blended = a * (a + 2 * b * (1 - a)); break;
	}
	return FromSrgb(saturate(lerp(a, blended, saturate(share))));
}

float2 PlaceDetail(MaterialData material, float2 uv, float2 secondUv)
{
	return (material.Flags & DetailOnSecondUv ? secondUv : uv) * material.DetailTiling;
}

// `detail` and `mask` are what the textures say, `painted` the opacity that is painted on the mesh.
float3 AddDetail(MaterialData material, float3 color, float4 detail, float mask, float painted)
{
	const float share = detail.a * mask * material.DetailStrength * (material.Flags & DetailUsesVertexAlpha ? painted : 1);
	return BlendDetail(material.Detail, color, detail.rgb, share);
}
