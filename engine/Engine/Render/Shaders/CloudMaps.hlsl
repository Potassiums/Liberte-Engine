// Makes what thick clouds are looked up in: where they stand, what they are made of, and how much light gets how deep into
// them. What they are made of is the same for every sky.
#include "SharedTypes.hlsli"

ConstantBuffer<CloudSky> g_CloudSky : register(b0, space0);
[[vk::push_constant]] ConstantBuffer<CloudPush> g_Push;
Texture2DArray<float4> g_CloudMaps : register(t0, space0);
Texture3D<float4> g_CloudShapes : register(t1, space0);
Texture3D<float> g_Coarse : register(t2, space0);
SamplerState g_Wrap : register(s0, space0);
SamplerState g_WrapAcross : register(s1, space0); // Not up.
[[vk::image_format("rgba16f")]] RWTexture2DArray<float4> g_MapOut : register(u0, space0);
[[vk::image_format("rgba8")]] RWTexture3D<float4> g_ShapesOut : register(u1, space0);
[[vk::image_format("r8")]] RWTexture3D<float> g_CoarseOut : register(u2, space0);
[[vk::image_format("rgba16f")]] RWTexture3D<float4> g_LightOut : register(u3, space0);
[[vk::image_format("r8")]] RWTexture2DArray<float> g_ShadowOut : register(u4, space0);
RWStructuredBuffer<uint> g_Bins : register(u5, space0);
#include "CloudField.hlsli"
#include "CloudShadow.hlsli"

float Mixed(uint value)
{
	value = (value ^ (value >> 13)) * 1274126177u;
	return ((value ^ (value >> 16)) & 0xffff) / 65535.0;
}

float NumberOf(uint2 cell, uint seed)
{
	return Mixed(cell.x * 374761393u + cell.y * 668265263u + seed * 2246822519u);
}

// --- where they stand ---

// Around 0. `uv` may lie beside the map, by no more than its size: there it repeats.
float Waves(float2 uv, uint cells, uint octaves, uint seed)
{
	float sum = 0, all = 0, weight = 1;
	for (uint i = 0; i < octaves; i++)
	{
		const float2 at = uv * cells;
		const float2 low = floor(at);
		const uint2 first = uint2(int2(low) + int(cells)) % cells, next = (first + 1) % cells;
		const float2 inside = at - low, share = inside * inside * inside * (inside * (inside * 6 - 15) + 10);
		sum += weight * lerp(lerp(NumberOf(first, seed), NumberOf(uint2(next.x, first.y), seed), share.x),
							lerp(NumberOf(uint2(first.x, next.y), seed), NumberOf(next, seed), share.x), share.y);
		all += weight;
		weight *= 0.5;
		cells *= 2;
		seed += 7;
	}
	return sum / all - 0.5;
}

// Warm air rises here and there. Each such place makes a heap, some large and most small.
float Heaps(float2 uv, uint cells, float smallest, uint seed)
{
	const float2 at = uv * cells;
	const int2 middle = int2(floor(at));
	float highest = 0;
	for (int y = -1; y <= 1; y++)
		for (int x = -1; x <= 1; x++)
		{
			const int2 cell = middle + int2(x, y);
			const uint2 key = uint2(cell + int(cells)) % cells;
			const float2 place = cell + 0.5 + 0.8 * (float2(NumberOf(key, seed), NumberOf(key, seed + 1)) - 0.5);
			const float radius = lerp(smallest, 1, pow(NumberOf(key, seed + 2), 1.5));
			const float2 away = (at - place) / radius;
			highest = max(highest, saturate(1 - dot(away, away)) * (0.45 + 0.55 * radius));
		}
	return highest;
}

// How far apart the two nearest of the points are that are strewn over such cells: 0 at the borders between their surroundings.
float Borders(float2 uv, uint cells, uint seed)
{
	const float2 at = uv * cells;
	const int2 middle = int2(floor(at));
	float nearest = 9, second = 9;
	for (int y = -1; y <= 1; y++)
		for (int x = -1; x <= 1; x++)
		{
			const int2 cell = middle + int2(x, y);
			const uint2 key = uint2(cell + int(cells)) % cells;
			const float far =
				length(at - cell - 0.5 - 0.7 * (float2(NumberOf(key, seed), NumberOf(key, seed + 1)) - 0.5));
			second = min(second, max(far, nearest));
			nearest = min(nearest, far);
		}
	return second - nearest;
}

// Smooth ones, twice as wide across the wind as along it.
float Lenses(float2 uv, uint cells, uint seed)
{
	const uint2 count = uint2(cells, max(cells / 2, 1));
	const float2 at = uv * count;
	const int2 middle = int2(floor(at));
	float highest = 0;
	for (int y = -1; y <= 1; y++)
		for (int x = -1; x <= 1; x++)
		{
			const int2 cell = middle + int2(x, y);
			const uint2 key = uint2(cell + int2(count)) % count;
			const float2 place = cell + 0.5 + 0.7 * (float2(NumberOf(key, seed), NumberOf(key, seed + 1)) - 0.5);
			const float2 away = (at - place) / lerp(0.45, 1, NumberOf(key, seed + 2));
			highest = max(highest, 1 - dot(away, away));
		}
	return highest;
}

// The heaps, in the order that the air is in. How far apart they stand decides the number of cells in a period.
float RawHeaps(float2 uv, uint cells)
{
	const uint many = cells * 4 / 3, some = max(cells / 4, 6);
	const float2 bend = float2(Waves(uv, many, 3, 91), Waves(uv, many, 3, 92)) * 0.9 / cells;
	const float wide = Waves(uv, 8, 3, 17);
	switch (g_Clouds.Pattern)
	{
	case CloudRows: // Air that rolls along the wind lifts them in rows.
	{
		const float row = 0.5 + 0.5 * cos(2 * Pi * (uv.y * round(cells * 0.6) + 1.6 * Waves(uv, some, 2, 131)));
		return Heaps(uv + bend, cells, 0.45, 5) * 0.5 + row * 0.75 + wide * 0.4 + Waves(uv, 2 * cells, 3, 33) * 0.2;
	}
	case CloudWaves: // Two winds, one above the other, make waves across them.
	{
		const float wave = 0.5 + 0.5 * cos(2 * Pi * (uv.x * round(cells * 1.2) + 2.4 * Waves(uv, some, 3, 141)));
		return wave * 0.75 + wide * 0.9 + Waves(uv + bend, 2 * cells, 3, 33) * 0.45;
	}
	case CloudCells:
		return saturate(Borders(uv + bend * 0.5, cells, 151) * 1.3) * 0.7 + wide * 0.7 + Waves(uv, 2 * cells, 3, 33) * 0.2;
	case CloudLenses:
		return Lenses(uv + bend * 0.15, max(cells / 3, 2), 161) + wide * 0.35;
	default:
		return Heaps(uv + bend, cells, 0.35, 5) * 0.55 + wide * 0.7 + Waves(uv, 2 * cells, 3, 33) * 0.25;
	}
}

float RawTowers(float2 uv)
{
	const float2 bend = float2(Waves(uv, 12, 4, 51), Waves(uv, 12, 4, 52)) * 0.8 / 7;
	return Heaps(uv + bend, 7, 0.5, 61) * 0.8 + Waves(uv, 3, 2, 71) * 0.5 + Waves(uv, 24, 4, 81) * 0.3;
}

// Of raw numbers, which lie between -2 and 2.
float BinOf(float raw)
{
	return clamp((raw + 2) * 0.25, 0, 1) * (CloudBins - 1);
}

// How many of all places lie below such a number. `kind`: 0: heaps. 1: towers.
float Evened(float raw, uint kind)
{
	const float bin = BinOf(raw);
	const uint first = min(uint(bin), CloudBins - 2), start = kind * CloudBins;
	const float all = max(g_Bins[start + CloudBins - 1], 1);
	return lerp(g_Bins[start + first], g_Bins[start + first + 1], bin - first) / all;
}

float2 PlaceInMap(uint2 at)
{
	uint3 size;
	g_MapOut.GetDimensions(size.x, size.y, size.z);
	return (at + 0.5) / size.x;
}

// The numbers of a map are to be spread evenly from 0 to 1, whatever the pattern: then as many places lie above 0.7 as are to
// be covered when the sky is to be covered by three tenths. For that all of them are counted, added up and looked up.
[numthreads(8, 8, 1)] void CountMain(uint3 at : SV_DispatchThreadID)
{
	ChooseClouds(g_Push.Layer);
	const float2 uv = PlaceInMap(at.xy);
	InterlockedAdd(g_Bins[uint(BinOf(RawHeaps(uv, g_Clouds.Cells)))], 1);
	InterlockedAdd(g_Bins[CloudBins + uint(BinOf(RawTowers(uv)))], 1);
}

[numthreads(1, 1, 1)] void SumMain()
{
	for (uint kind = 0; kind < 2; kind++)
		for (uint i = 1; i < CloudBins; i++)
			g_Bins[kind * CloudBins + i] += g_Bins[kind * CloudBins + i - 1];
}

[numthreads(8, 8, 1)] void MapMain(uint3 at : SV_DispatchThreadID)
{
	ChooseClouds(g_Push.Layer);
	const float2 uv = PlaceInMap(at.xy);
	// The wind blows the tops of storms for miles, thinner and thinner.
	float blown = 0;
	for (int i = -1; i < 12; i++)
		blown = max(blown, Evened(RawTowers(frac(uv - float2(i * 800.0 / CloudPeriod, 0))), 1) - 0.007 * abs(i));
	g_MapOut[uint3(at.xy, g_Push.Layer)] = float4(Evened(RawHeaps(uv, g_Clouds.Cells), 0), Evened(RawTowers(uv), 1),
		saturate(Waves(uv, max(g_Clouds.Cells * 5 / 6, 1), 2, 111) * 1.6 + 0.5), blown);
}

// --- what they are made of ---

// Balls of four sizes, each half as large as the last. How far inside the nearest one a place lies.
[numthreads(4, 4, 4)] void ShapesMain(uint3 at : SV_DispatchThreadID)
{
	uint3 size;
	g_ShapesOut.GetDimensions(size.x, size.y, size.z);
	float4 inside = 0;
	for (uint i = 0; i < 4; i++)
	{
		const uint cells = 4u << i;
		const float3 place = (at + 0.5) / size * cells;
		const int3 middle = int3(floor(place));
		float nearest = 1;
		for (int n = 0; n < 27; n++)
		{
			const int3 cell = middle + int3(n % 3, n / 3 % 3, n / 9) - 1;
			const uint3 key = uint3(cell + int(cells)) % cells;
			const uint number = key.x * 374761393u + key.y * 668265263u + key.z * 2246822519u + (i + 1) * 3266489917u;
			const float3 away =
				place - cell - float3(Mixed(number), Mixed(number + 1013904223u), Mixed(number + 2027808446u));
			nearest = min(nearest, dot(away, away));
		}
		inside[i] = 1 - nearest;
	}
	g_ShapesOut[at] = inside;
}

// --- how much light gets into them ---

// The tables of all layers lie one above the other. Chooses the layer that a texel belongs to.
float3 PlaceOfTexel(uint3 at)
{
	ChooseClouds(at.y / CloudLightSize.y);
	at.y %= CloudLightSize.y;
	return (at + 0.5) / CloudLightSize * float3(g_Clouds.Period, g_Clouds.Thickness, g_Clouds.Period);
}

[numthreads(4, 4, 4)] void CoarseMain(uint3 at : SV_DispatchThreadID)
{
	const float3 place = PlaceOfTexel(at);
	const float texel = g_Clouds.Period / CloudLightSize.x;
	float open;
	g_CoarseOut[at] =
		g_Clouds.Cover > 0 ? CloudDensity(place, log2(texel / CloudShapePeriod() * 128) - 0.6, false, 0.36 * texel, 0, open) : 0;
}

// How dense all is along a way, in metres of the densest.
float Dense(float3 from, float3 direction, float end, uint steps)
{
	const float bend = (1 - Square(direction.y)) / (2 * EarthRadius);
	float sum = 0, last = 0;
	for (uint i = 1; i <= steps; i++)
	{
		const float next = end * Square(float(i) / steps), way = (last + next) * 0.5;
		float3 place = from + direction * way;
		place.y += bend * way * way;
		if (place.y > 0 && place.y < g_Clouds.Thickness)
			sum += g_Coarse.SampleLevel(g_WrapAcross, InTables(place), 0) *
				   (next - last);
		last = next;
	}
	return sum;
}

// Toward the light, straight up and straight down.
[numthreads(4, 4, 4)] void LightMain(uint3 at : SV_DispatchThreadID)
{
	const float3 from = PlaceOfTexel(at), toLight = g_CloudSky.ToLight;
	if (g_Clouds.Cover <= 0)
	{
		g_LightOut[at] = 0;
		return;
	}
	const float toEnd = (toLight.y >= 0 ? g_Clouds.Thickness - from.y : from.y) / max(abs(toLight.y), 0.02);
	g_LightOut[at] = float4(Dense(from, Upright(toLight), min(toEnd, 30000), 16),
		Dense(from, Upright(float3(0, 1, 0)), g_Clouds.Thickness - from.y, 6),
		Dense(from, Upright(float3(0, -1, 0)), from.y, 6), 0);
}

// On a plane at the bottom of all clouds. What bounces forward in them comes through as well.
[numthreads(8, 8, 1)] void ShadowMain(uint3 at : SV_DispatchThreadID)
{
	ChooseClouds(at.z);
	if (g_Clouds.Cover <= 0)
		return;
	uint3 size;
	g_ShadowOut.GetDimensions(size.x, size.y, size.z);
	const float2 from = (at.xy + 0.5) / size.xy * g_Clouds.Period;
	const float3 light = ThroughClouds(g_CloudSky.ToLight), toward = Upright(light);
	const uint steps = 24;
	const float length = g_Clouds.Thickness / light.y / steps;
	float sum = 0, open;
	for (uint i = 0; i < steps; i++)
		sum += CloudDensity(float3(from.x, 0, from.y) + toward * length * (i + 0.5), 1.5, false, 60, 0, open);
	g_ShadowOut[at] = exp(-0.5 * sum * length * g_Clouds.Density);
}
