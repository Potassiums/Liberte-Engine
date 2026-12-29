#pragma once
// Where thick clouds are and how dense. Whoever includes this has declared before where g_CloudSky, g_CloudMaps, g_CloudShapes
// and g_Wrap are bound. All of it looks along the wind: +x is where it blows to. Places in a layer are in metres from where
// the wind has carried it: x, the height above its bottom, z, and as if it stood upright.
#include "Common.hlsli"

static const float EarthRadius = 6360000;

static CloudLayer g_Clouds; // The layer that everything below is about,
static uint s_Layer;		// and which one that is.

void ChooseClouds(uint layer)
{
	g_Clouds = g_CloudSky.Layers[layer];
	s_Layer = layer;
}

float3 TurnToWind(float3 way)
{
	const float2 along = g_CloudSky.Along;
	return float3(dot(way.xz, along), way.y, along.x * way.z - along.y * way.x);
}

// As if the clouds did not lean.
float3 Upright(float3 way)
{
	return float3(way.x - g_Clouds.Shear * way.y, way.y, way.z);
}

float CloudShapePeriod()
{
	return g_Clouds.Period / g_Clouds.Bumps;
}

// Where to look for a place in the tables, in which the layers lie one above the other.
float3 InTables(CloudLayer clouds, uint layer, float3 place)
{
	const float height = clamp(place.y / clouds.Thickness * CloudLightSize.y, 0.5, CloudLightSize.y - 0.5);
	return float3(place.x / clouds.Period, (height + layer * CloudLightSize.y) / (CloudLightSize.y * CloudLayers),
		place.z / clouds.Period);
}

float3 InTables(float3 place)
{
	return InTables(g_Clouds, s_Layer, place);
}

// 0: heaps a mile wide. 1: the towers of a storm.
float Towering()
{
	return smoothstep(2500, 6500, g_Clouds.Thickness);
}

// How many metres bumps add at most to the outline of a cloud. A thin layer has small ones.
float MostAdded(float towering)
{
	return min(lerp(420, 1500, towering), 0.4 * g_Clouds.Thickness) * g_Clouds.Detail;
}

float SmoothMin(float a, float b, float over)
{
	const float both = saturate(0.5 + 0.5 * (b - a) / over);
	return lerp(b, a, both) - over * both * (1 - both);
}

float4 CloudMapAt(float3 place)
{
	return g_CloudMaps.SampleLevel(g_Wrap, float3(place.xz / g_Clouds.Period, s_Layer), 0);
}

// The tops of storms cannot rise into the warmer air above them, so the wind draws them out to a sheet. About how many metres
// a place lies inside one.
float InsideAnvil(float4 map, float height, float limit)
{
	const float over = map.a - lerp(limit, 1, 0.5); // Only the highest towers have one.
	const float half = 0.10 * g_Clouds.Thickness * g_Clouds.Anvil * saturate(0.3 + over * 5);
	return SmoothMin(over * 0.078 * g_Clouds.Period, half - abs(height - 0.86 * g_Clouds.Thickness), 200);
}

// About how many metres a place lies inside a cloud of which only the outline is known, below 0: outside. `sheet`: how much
// that is an anvil, from 0 to 1.
float InsideHeap(float4 map, float height, float towering, float most, out float sheet)
{
	const float up = height / g_Clouds.Thickness, cover = g_Clouds.Cover;
	const float wide = lerp(0.84 * g_Clouds.Period / g_Clouds.Cells, 0.078 * g_Clouds.Period, towering);
	// The numbers of the map are spread evenly, so as many lie above this as are to be clouds, less what the bumps add to
	// their width: that much was measured. When it is overcast all do.
	const float bumps = most / wide, closed = smoothstep(0.75, 1, cover);
	const bool isLens = g_Clouds.Pattern == CloudLenses;
	const float edges = bumps * (isLens ? 0.5 : g_Clouds.Pattern <= CloudRows ? 0.8 : 1.0); // The more there are.
	const float added = lerp((isLens ? -0.04 : -0.01) + (0.25 * edges + 2.2 * Square(edges)) * (0.36 + 0.8 * cover),
		0.36 * bumps, towering);
	const float limit = 1 - cover + added * (1 - closed) - 0.3 * closed, part = max(1 - limit, 0.02);
	// A storm's towers get a little narrower on their way up.
	float over = lerp(map.r, map.g, towering) - limit - towering * 0.2 * part * up;
	if (isLens) // They look like a pile of plates.
		over += 0.04 * (1 - towering) * cos(8 * Pi * up);
	const float highest = (g_Clouds.Thickness - lerp(0.7, 1.5, towering) * most) *
						  lerp(lerp(0.55, 0.85, towering * g_Clouds.Anvil), 1, map.b);
	// The fewer heaps there are the lower they are, but some towers always reach the top.
	const float shape = pow(saturate(over * lerp(2.4, max(4, 2 / part), towering)), 0.7);
	// Its sides are steep, and so nearer than the way down.
	const float down = (highest * shape - height) * lerp(0.55, 0.3, towering);
	// Heaps stand on a flat bottom, and what floats high up is round on both sides.
	const float upward = height - g_Clouds.Lift * highest * (1 - shape);
	float inside = SmoothMin(over * wide, down, 0.06 * g_Clouds.Thickness);
	if (g_Clouds.Lift > 0)
		inside = SmoothMin(inside, upward, 0.06 * g_Clouds.Thickness);
	sheet = 0;
	if (g_Clouds.Anvil * towering > 0)
	{
		const float anvil = lerp(-2 * most, InsideAnvil(map, height, limit), towering);
		sheet = saturate(0.5 + (anvil - inside) / 800);
		inside = -SmoothMin(-inside, -anvil, 400);
	}
	return inside;
}

// With what InsideHeap says of the place. `mip`: of the noise. `isFine`: with the smallest shapes as well. `soft`: over how
// many metres an edge fades out, and `spread` more to both sides of it. `open`: from 0 deep between two bumps to 1 on top of one.
float DensityWithin(float outline, float sheet, float towering, float most, float3 place, float mip, bool isFine, float soft,
	float spread, out float open, out float within, out float edge)
{
	open = 1;
	within = edge = outline;
	// Whoever calls this looked at the height. Asked here once more, the driver of a Radeon let CloudDensity return 0 everywhere.
	if (outline < -most - spread) // A wide edge begins farther out.
		return 0;
	const float3 at = place - float3(0, g_Clouds.Risen, 0);
	const float4 balls = g_CloudShapes.SampleLevel(g_Wrap, at / CloudShapePeriod(), mip);
	float round = dot(balls, float4(0.46, 0.27, 0.17, 0.10)) - 0.62;
	if (towering > 0)
		round = lerp(round,
			0.55 * (g_CloudShapes.SampleLevel(g_Wrap, at / (3 * CloudShapePeriod()), mip).r - 0.62) + 0.55 * round, towering);
	const float smooth = 1 - 0.75 * sheet; // Of ice, and drawn out by the wind.
	round *= smooth;
	// What rises beyond the layer is rounded off, not cut.
	float inside = min(outline + round * 2.6 * most, 0.4 * (g_Clouds.Thickness - place.y) - spread);
	open = 0.5 + 1.5 * round;
	float above = place.y + min(round, 0) * 0.6 * most;
	const float finest = min(420 * g_Clouds.Detail, 1.2 * most) * smooth, low = min(400, 0.5 * g_Clouds.Thickness);
	within = inside + min(0.38 * finest, 150); // As far as the smallest shapes can stick out.
	if (isFine && ((inside < 300 && inside > -150) || place.y < low))
	{
		const float4 small = g_CloudShapes.SampleLevel(g_Wrap, at * 7 / CloudShapePeriod(), mip + 2.8);
		// Round above, and torn into shreds at a flat bottom.
		const float turned = g_Clouds.Lift > 0 ? 1 : lerp(-0.6, 1, smoothstep(0.15 * low, low, place.y));
		const float fine = (dot(small, float4(0.44, 0.28, 0.17, 0.11)) - 0.62) * turned;
		inside += fine * finest * saturate(1 - inside / 300);
		above += fine * 0.5 * finest;
		open += 0.9 * fine;
	}
	open = saturate(open);
	edge = min(inside, above);
	// All clouds of a day begin at about the same height, where the air gets cold enough.
	const float base = min(600, 0.6 * g_Clouds.Thickness);
	return smoothstep(-spread, soft + spread, inside) * smoothstep(0, 70, above) * lerp(0.5, 1, smoothstep(0, base, above));
}

float CloudDensity(float3 place, float mip, bool isFine, float soft, float spread, out float open)
{
	open = 1;
	if (place.y <= 0 || place.y >= g_Clouds.Thickness)
		return 0;
	const float towering = Towering(), most = MostAdded(towering);
	float sheet;
	const float outline = InsideHeap(CloudMapAt(place), place.y, towering, most, sheet);
	float within, edge;
	return DensityWithin(outline, sheet, towering, most, place, mip, isFine, soft, spread, open, within, edge);
}
