#pragma once
// Fog that is equally dense up to a height and gets thinner above it. How much of it a ray passes through has an exact
// answer, so nothing is sampled. Whoever includes it has bound g_Frame.

static const float FogToSky = 1e5; // Metres. The sky has no distance of its own.

// How much fog there is below a height, in metres of the dense one. Heights are counted from where that ends.
float FogBelow(float height)
{
	const float falloff = g_Frame.FogFalloff;
	if (height <= 0 || falloff <= 0)
		return height;
	return (1 - exp(-falloff * height)) / falloff;
}

// The share of what lies that far away that fog hides. `start`: how far there is none.
float FogBefore(float3 from, float3 direction, float distance, float start)
{
	const float way = distance - start;
	if (g_Frame.FogDensity <= 0 || way <= 0)
		return 0;
	const float low = from.y + direction.y * start - g_Frame.FogHeight, high = low + direction.y * way;
	// On a level way the two heights are the same, and the difference between the sums says nothing any more.
	const float dense = abs(high - low) > 1e-2 * max(1, abs(low) * 1e-3)
							? (FogBelow(high) - FogBelow(low)) / (high - low)
							: exp(-g_Frame.FogFalloff * max((low + high) / 2, 0));
	return min(1 - exp(-g_Frame.FogDensity * way * dense), g_Frame.FogMost);
}

// `light` of the sky there, not yet multiplied with the exposure.
float3 SkyThroughFog(float3 light, float3 from, float3 direction, float start)
{
	return lerp(light, g_Frame.FogLight, FogBefore(from, direction, start + FogToSky, start) * g_Frame.FogOnSky);
}
