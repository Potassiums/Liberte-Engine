#pragma once
// Bumps of materials whose pictures are turned or mirrored: they have to be lit as they lie.
#include "SharedTypes.hlsli"

// How the pictures of a material are turned and mirrored, without how large they are: two rows, as UvTurn.
float4 TurnOfUv(MaterialData material)
{
	const float4 rows = material.UvTurn;
	return rows / max(float2(length(rows.xz), length(rows.yw)), 1e-6).xyxy;
}

// The way along which U of the turned pictures grows, from that along which U of the corners does.
float4 TurnTangent(MaterialData material, float3 normal, float4 tangent)
{
	const float4 turn = TurnOfUv(material);
	const float3 up = cross(normal, tangent.xyz) * tangent.w;
	return float4(tangent.xyz * turn.x - up * turn.y, turn.x * turn.w < turn.y * turn.z ? -tangent.w : tangent.w);
}
