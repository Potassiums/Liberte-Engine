#pragma once
// How much of the light of a sun comes through the clouds that somebody has put somewhere. Whoever includes this has declared
// before where g_CloudShadow, g_PlacedClouds, g_PlacedCells and g_PlacedLight are bound.
#include "PlacedBox.hlsli"

// How much of it there is toward the light is in the table of each cloud, also for the places on the sides of its box. So all
// that is to be known is where the way to the light meets that.
float LeftByPlaced(SamplerState clamped, float3 place, float3 toLight)
{
	if (g_CloudShadow.PlacedCount == 0)
		return 1;
	const int2 cell = int2(floor(float2(dot(g_CloudShadow.CellsX, place) + g_CloudShadow.CellsFromX,
		dot(g_CloudShadow.CellsY, place) + g_CloudShadow.CellsFromY)));
	if (any(cell < 0) || any(cell >= int(PlacedCellsAcross)))
		return 1;
	uint4 clouds = g_PlacedCells[cell.y * PlacedCellsAcross + cell.x];
	float depth = 0;
	while (any(clouds != 0))
	{
		const PlacedCloud cloud = g_PlacedClouds[NextOf(clouds)];
		const float3 from = InBox(cloud, place), way = TurnToBox(cloud, toLight);
		const float2 ways = WayThroughBox(from, way);
		if (ways.y > max(ways.x, 0))
			depth += g_PlacedLight.SampleLevel(
				clamped, InSlot(cloud, from + way * max(ways.x, 0), PlacedLightTexels), 0).r;
	}
	return exp(-0.5 * depth); // As through those of the sky: what bounces forward in them comes through as well.
}
