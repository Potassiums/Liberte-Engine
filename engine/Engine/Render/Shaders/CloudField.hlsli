#pragma once
// Where thick clouds are and how dense. Whoever includes this has declared before where g_Clouds, g_CloudMap, g_CloudShapes
// and g_Wrap are bound. Places are in metres from where the wind has carried the clouds: x, the height above their bottom, z.
#include "Common.hlsli"

static const float EarthRadius = 6360000;

float CloudShapePeriod()
{
	return CloudPeriod / g_Clouds.Bumps;
}

// 0: heaps a mile wide. 1: the towers of a storm.
float Towering()
{
	return smoothstep(2000, 6500, g_Clouds.Thickness);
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

// About how many metres a place lies inside a cloud of which only the outline is known, below 0: outside.
float InsideHeap(float4 map, float height, float towering, float most)
{
	const float up = height / g_Clouds.Thickness, cover = g_Clouds.Cover;
	// The numbers of the map are spread evenly, so as many lie above this as are to be clouds, less what the bumps add to
	// their width. When it is overcast all do.
	const float over =
		lerp(map.r, map.g, towering) - (1 - cover + 0.4 * cover * (1 - cover) - 0.3 * smoothstep(0.75, 1, cover));
	// A storm's towers rise straight up and spread where they can rise no further.
	const float tower = towering * (0.10 * up - 0.18 * smoothstep(0.62, 0.86, up));
	const float highest = (g_Clouds.Thickness - 0.7 * most) * lerp(0.55, 1, map.b);
	const float crown = highest * pow(saturate(over * lerp(2.4, 4, towering)), 0.7);
	// Its sides are steep, and so nearer than the way down.
	return SmoothMin((over - tower) * lerp(1500, 5000, towering), (crown - height) * lerp(0.55, 0.3, towering),
		0.06 * g_Clouds.Thickness);
}

// `mip`: of the noise. `isFine`: with the smallest shapes as well. `soft`: over how many metres an edge fades out.
// `open`: from 0 deep between two bumps to 1 on top of one.
float CloudDensity(float3 place, float mip, bool isFine, float soft, out float open)
{
	open = 1;
	if (place.y <= 0 || place.y >= g_Clouds.Thickness)
		return 0;
	const float towering = Towering();
	const float4 map = g_CloudMap.SampleLevel(g_Wrap, place.xz / CloudPeriod, 0);
	const float most = MostAdded(towering), outline = InsideHeap(map, place.y, towering, most);
	if (outline < -most)
		return 0;
	const float3 at = place - float3(0, g_Clouds.Risen, 0);
	const float4 balls = g_CloudShapes.SampleLevel(g_Wrap, at / CloudShapePeriod(), mip);
	float round = dot(balls, float4(0.46, 0.27, 0.17, 0.10)) - 0.62;
	if (towering > 0)
		round = lerp(round,
			0.55 * (g_CloudShapes.SampleLevel(g_Wrap, at / (3 * CloudShapePeriod()), mip).r - 0.62) + 0.55 * round, towering);
	float inside = outline + round * 2.6 * most;
	open = 0.5 + 1.5 * round;
	float above = place.y + min(round, 0) * 0.6 * most;
	if (isFine && ((inside < 300 && inside > -150) || place.y < 400))
	{
		const float4 small = g_CloudShapes.SampleLevel(g_Wrap, at * 7 / CloudShapePeriod(), mip + 2.8);
		// Round above, and torn into shreds below.
		const float fine = (dot(small, float4(0.44, 0.28, 0.17, 0.11)) - 0.62) * lerp(-0.6, 1, smoothstep(60, 400, place.y));
		inside += fine * 420 * g_Clouds.Detail * saturate(1 - inside / 300);
		above += fine * 200 * g_Clouds.Detail;
		open += 0.9 * fine;
	}
	open = saturate(open);
	// All clouds of a day begin at about the same height, where the air gets cold enough.
	return smoothstep(0, soft, inside) * smoothstep(0, 70, above) * lerp(0.5, 1, smoothstep(0, 600, above));
}
