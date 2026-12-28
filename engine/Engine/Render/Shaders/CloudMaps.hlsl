// Makes what thick clouds are looked up in: where they stand, what they are made of, and how much light gets how deep into
// them. The first two are the same for every sky.
#include "SharedTypes.hlsli"

ConstantBuffer<CloudLayer> g_Clouds : register(b0, space0);
Texture2D<float4> g_CloudMap : register(t0, space0);
Texture3D<float4> g_CloudShapes : register(t1, space0);
Texture3D<float> g_Coarse : register(t2, space0);
SamplerState g_Wrap : register(s0, space0);
SamplerState g_WrapAcross : register(s1, space0); // Not up.
[[vk::image_format("rgba16f")]] RWTexture2D<float4> g_MapOut : register(u0, space0);
[[vk::image_format("rgba8")]] RWTexture3D<float4> g_ShapesOut : register(u1, space0);
[[vk::image_format("r8")]] RWTexture3D<float> g_CoarseOut : register(u2, space0);
[[vk::image_format("rgba16f")]] RWTexture3D<float4> g_LightOut : register(u3, space0);
[[vk::image_format("r8")]] RWTexture2D<float> g_ShadowOut : register(u4, space0);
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

float Waves(float2 uv, uint cells, uint octaves, uint seed) // Around 0.
{
	float sum = 0, all = 0, weight = 1;
	for (uint i = 0; i < octaves; i++)
	{
		const float2 at = uv * cells;
		const uint2 first = uint2(at), next = (first + 1) % cells;
		const float2 inside = at - first, share = inside * inside * inside * (inside * (inside * 6 - 15) + 10);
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

// The numbers of both kinds are spread evenly from 0 to 1. So of all places as many lie above 0.7 as are to be covered when
// the sky is to be covered by three tenths.
[numthreads(8, 8, 1)] void MapMain(uint3 at : SV_DispatchThreadID)
{
	uint2 size;
	g_MapOut.GetDimensions(size.x, size.y);
	const float2 uv = (at.xy + 0.5) / size;
	const float2 bend = float2(Waves(uv, 48, 3, 91), Waves(uv, 48, 3, 92)) * 0.9 / 36;
	const float small =
		Heaps(uv + bend, 36, 0.35, 5) * 0.55 + Waves(uv, 8, 3, 17) * 0.7 + Waves(uv, 72, 3, 33) * 0.25;
	const float2 wideBend = float2(Waves(uv, 12, 4, 51), Waves(uv, 12, 4, 52)) * 0.8 / 7;
	const float large =
		Heaps(uv + wideBend, 7, 0.5, 61) * 0.8 + Waves(uv, 3, 2, 71) * 0.5 + Waves(uv, 24, 4, 81) * 0.3;
	g_MapOut[at.xy] = float4(smoothstep(-0.216, 0.660, small), smoothstep(0.051, 0.947, large),
		saturate(Waves(uv, 30, 2, 111) * 1.6 + 0.5), 1);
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

float3 PlaceOfTexel(float3 at)
{
	return (at + 0.5) / CloudLightSize * float3(CloudPeriod, g_Clouds.Thickness, CloudPeriod);
}

[numthreads(4, 4, 4)] void CoarseMain(uint3 at : SV_DispatchThreadID)
{
	float open;
	g_CoarseOut[at] = CloudDensity(PlaceOfTexel(at), 2, false, 90, open);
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
			sum += g_Coarse.SampleLevel(g_WrapAcross, place / float3(CloudPeriod, g_Clouds.Thickness, CloudPeriod), 0) *
				   (next - last);
		last = next;
	}
	return sum;
}

// Toward the light, straight up and straight down.
[numthreads(4, 4, 4)] void LightMain(uint3 at : SV_DispatchThreadID)
{
	const float3 from = PlaceOfTexel(at), toLight = g_Clouds.ToLight;
	const float toEnd = (toLight.y >= 0 ? g_Clouds.Thickness - from.y : from.y) / max(abs(toLight.y), 0.02);
	g_LightOut[at] = float4(Dense(from, toLight, min(toEnd, 30000), 16),
		Dense(from, float3(0, 1, 0), g_Clouds.Thickness - from.y, 6), Dense(from, float3(0, -1, 0), from.y, 6), 0);
}

// On a plane at the bottom of all clouds. What bounces forward in them comes through as well.
[numthreads(8, 8, 1)] void ShadowMain(uint3 at : SV_DispatchThreadID)
{
	uint2 size;
	g_ShadowOut.GetDimensions(size.x, size.y);
	const float2 from = (at.xy + 0.5) / size * CloudPeriod;
	const float3 toward = ThroughClouds(g_Clouds.ToLight);
	const uint steps = 24;
	const float length = g_Clouds.Thickness / toward.y / steps;
	float sum = 0, open;
	for (uint i = 0; i < steps; i++)
		sum += CloudDensity(float3(from.x, 0, from.y) + toward * length * (i + 0.5), 1.5, false, 60, open);
	g_ShadowOut[at.xy] = exp(-0.5 * sum * length * g_Clouds.Density);
}
