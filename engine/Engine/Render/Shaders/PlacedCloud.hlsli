#pragma once
// Clouds that somebody has put somewhere: where they are and how dense. Whoever includes this has declared before where
// g_PlacedClouds, g_PlacedShapes, g_CloudShapes, g_Wrap and g_Clamp are bound. Places in a cloud are in its box, from -1 to 1 on
// each axis, or in units from its middle, in which its bumps are always of the same size.
#include "Common.hlsli"
#include "PlacedBox.hlsli"

static const float BumpPeriod = 2.4;  // After so many units the noise begins again.
static const float MostBump = 0.17;  // How far bumps stand out at most, in units.

// How far bumps and the smallest shapes stand out together.
float MostOutside(PlacedCloud cloud)
{
	return 0.05 + 1.1 * MostBump * cloud.Detail;
}

// Where its flat bottom is, in units from the middle. Those without one: none of them is below that.
float BottomOf(PlacedCloud cloud)
{
	return cloud.Type == CloudIsCumulus || cloud.Type == CloudIsStorm ? -cloud.Half.y + 0.12 : -1e6;
}

// How far bumps stand out there. The sheet above a storm is of ice, and drawn out by the wind.
float BumpsAt(PlacedCloud cloud, float height)
{
	return cloud.Type == CloudIsStorm
			   ? cloud.Detail * lerp(1, 0.3, smoothstep(0.55, 0.75, height / cloud.Half.y))
			   : cloud.Detail;
}

// About how many units a place lies inside its outline, without bumps. Below 0: outside.
float InsideOutline(PlacedCloud cloud, float3 inBox)
{
	return g_PlacedShapes.SampleLevel(g_Clamp, InSlot(cloud, inBox, PlacedShapeTexels), 0);
}

// With what InsideOutline says. `mip`: of the noise. `isFine`: with the smallest shapes as well. `soft`: over how many units an
// edge fades out, and `spread` more to both sides of it. `open`: from 0 deep between two bumps to 1 on top of one. `within`: how
// far inside the place is at most, whatever the smallest shapes do, and `edge`: how far it is.
float DensityInside(PlacedCloud cloud, float3 inBox, float outline, float mip, bool isFine, float soft, float spread, out float open,
	out float within, out float edge)
{
	const float3 at = inBox * cloud.Half;
	const float bumps = BumpsAt(cloud, at.y);
	open = 1;
	within = edge = outline;
	if (outline < -MostBump * bumps - spread)
		return 0;
	const float3 noise = at / BumpPeriod + cloud.Noise;
	const float round = dot(g_CloudShapes.SampleLevel(g_Wrap, noise, mip), float4(0.46, 0.27, 0.17, 0.10)) - 0.62;
	float inside = outline + round * (MostBump / 0.38) * bumps;
	open = 0.5 + 1.5 * round;
	const float height = at.y - BottomOf(cloud);
	float above = height + min(round, 0) * 0.6 * MostBump * bumps;
	const float finest = 0.17 * bumps;
	within = min(inside + 0.38 * finest, above + 0.25 * finest);
	if (isFine && ((inside < 0.13 && inside > -0.38 * finest) || height < 0.2))
	{
		const float4 small = g_CloudShapes.SampleLevel(g_Wrap, noise * 7, mip + 2.8);
		// Round above, and torn into shreds at a flat bottom.
		const float fine =
			(dot(small, float4(0.44, 0.28, 0.17, 0.11)) - 0.62) * lerp(-0.6, 1, smoothstep(0.03, 0.2, height));
		inside += fine * finest * saturate(1 - inside / 0.13);
		above += fine * 0.5 * finest;
		open += 0.9 * fine;
	}
	open = saturate(open);
	edge = min(inside, above);
	return smoothstep(-spread, soft + spread, inside) * smoothstep(0, 0.035, above) *
		   lerp(0.5, 1, smoothstep(0, 0.3, above));
}

float DensityAt(PlacedCloud cloud, float3 inBox, float mip, bool isFine, float soft, float spread)
{
	if (any(abs(inBox) >= 1))
		return 0;
	float open, within, edge;
	return DensityInside(
		cloud, inBox, InsideOutline(cloud, inBox), mip, isFine, soft, spread, open, within, edge);
}
