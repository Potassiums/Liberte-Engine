#pragma once
// Which cell of the view a pixel is in: each has a list of the lamps that reach it. Whoever includes this has declared
// g_Frame before.
#include "SharedTypes.hlsli"

uint ClusterAt(float2 pixel, float depth)
{
	const uint2 tile = min(uint2(pixel * g_Frame.PixelSize * float2(ClusterColumns, ClusterRows)),
		uint2(ClusterColumns, ClusterRows) - 1);
	const uint slice =
		clamp(log2(max(depth, 1e-4)) * g_Frame.SliceScale + g_Frame.SliceOffset, 0, ClusterSlices - 1);
	return (slice * ClusterRows + tile.y) * ClusterColumns + tile.x;
}
