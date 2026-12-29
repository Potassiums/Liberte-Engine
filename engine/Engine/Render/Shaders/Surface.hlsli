#pragma once
// What a surface is like at one place, whoever says so: a material's own values, or the nodes of a shader. Lighting.hlsli
// makes light of it.
struct Surface
{
	float3 Color;
	float Opacity;
	float3 Normal;
	float3 FlatNormal; // Of the triangle, without the normal map.
	float Metalness;
	float Roughness;
	float Occlusion;
	float3 Emission;
};

float3 MissingPattern(float2 pixel) // In place of a material that is not there.
{
	return select((uint(pixel.x) / 8 + uint(pixel.y) / 8) % 2 == 0, float3(1, 0, 1), float3(0.02, 0, 0.02));
}
