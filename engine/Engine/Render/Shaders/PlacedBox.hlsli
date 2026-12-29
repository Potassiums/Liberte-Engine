#pragma once
// The boxes of clouds that somebody has put somewhere, and where the tables of each are. Places in a box are from -1 to 1 on each
// axis.
#include "SharedTypes.hlsli"

float3 InBox(PlacedCloud cloud, float3 place)
{
	return float3(dot(cloud.BoxRow0, float4(place, 1)), dot(cloud.BoxRow1, float4(place, 1)),
		dot(cloud.BoxRow2, float4(place, 1)));
}

float3 TurnToBox(PlacedCloud cloud, float3 way)
{
	return float3(dot(cloud.BoxRow0.xyz, way), dot(cloud.BoxRow1.xyz, way), dot(cloud.BoxRow2.xyz, way));
}

// How far along a ray its box begins and ends. The ray misses it: the second is less than the first.
float2 WayThroughBox(float3 from, float3 direction)
{
	const float3 slow = select(abs(direction) < 1e-9, 1e-9, direction);
	const float3 one = (-1 - from) / slow, other = (1 - from) / slow, low = min(one, other), high = max(one, other);
	return float2(max(low.x, max(low.y, low.z)), min(high.x, min(high.y, high.z)));
}

// Where to look for a place in tables with so many texels on each side.
float3 InSlot(PlacedCloud cloud, float3 inBox, float texels)
{
	const float3 at = clamp(inBox * 0.5 + 0.5, 0.5 / texels, 1 - 0.5 / texels);
	return cloud.Slot + at * float3((1.0 / PlacedSlotsAcross).xx, cloud.SlotDeep);
}

// Takes the next one out of a set in which each cloud has a bit.
uint NextOf(inout uint4 clouds)
{
	const uint part = clouds.x != 0 ? 0 : clouds.y != 0 ? 1 : clouds.z != 0 ? 2 : 3;
	const uint bit = firstbitlow(clouds[part]);
	clouds[part] &= clouds[part] - 1;
	return part * 32 + bit;
}
