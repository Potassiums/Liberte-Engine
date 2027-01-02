// Tables for clouds that somebody has put somewhere, a cube of each kind for every cloud: its shape without bumps, how dense it
// is about there, and how much of it lies toward the light, the sky and the ground. They only change when the cloud is turned,
// stretched or changed otherwise, or when the light turns, and not when it is moved.
#include "Common.hlsli"

[[vk::push_constant]] ConstantBuffer<PlacedCloudPush> g_Push : register(b1);
ConstantBuffer<CloudSky> g_CloudSky : register(b0);
StructuredBuffer<PlacedCloud> g_PlacedClouds : register(t0);
Texture3D<float4> g_CloudShapes : register(t1);
Texture3D<float> g_PlacedShapes : register(t2);
Texture3D<float> g_Coarse : register(t3);
Texture3D<float4> g_PlacedLight : register(t4);
Texture2DArray<float> g_CloudShadows : register(t5);
SamplerState g_Wrap : register(s0);
SamplerState g_Clamp : register(s1);
[[vk::image_format("r16f")]] RWTexture3D<float> g_ShapeOut : register(u0);
[[vk::image_format("r8")]] RWTexture3D<float> g_CoarseOut : register(u1);
[[vk::image_format("rgba16f")]] RWTexture3D<float4> g_LightOut : register(u2);
[[vk::image_format("r16f")]] RWTexture3D<float> g_OthersOut : register(u3);
#include "CloudShadow.hlsli"
#include "PlacedCloud.hlsli"

static PlacedCloud s_Cloud;

// The place in its box that a texel of its table stands for.
float3 PlaceOfTexel(uint3 at, float texels)
{
	return (at + 0.5) / texels * 2 - 1;
}

uint3 TexelInAll(uint3 at, float texels)
{
	return at + uint3(round(s_Cloud.Slot * float3(PlacedSlotsAcross.xx, 1 / s_Cloud.SlotDeep) * texels));
}

// --- its shape ---

float Mixed(uint number) // From 0 to 1, and always the same for one number.
{
	number = (number ^ (number >> 16)) * 0x45d9f3b;
	number = (number ^ (number >> 16)) * 0x45d9f3b;
	return ((number ^ (number >> 16)) & 0xffffff) / 16777216.0;
}

float NumberOf(int3 cell, uint which)
{
	return Mixed(uint(cell.x) * 374761393u + uint(cell.y) * 668265263u + uint(cell.z) * 2246822519u +
				 (s_Cloud.Seed * 8 + which) * 3266489917u);
}

float SmoothMax(float a, float b, float over)
{
	const float both = saturate(0.5 + 0.5 * (a - b) / over);
	return lerp(b, a, both) + over * both * (1 - both);
}

// How far a place lies inside an ellipsoid, right close to its surface and about right elsewhere.
float InsideEllipsoid(float3 place, float3 middle, float3 radii)
{
	const float3 at = (place - middle) / radii;
	const float far = length(at);
	return far < 1e-3 ? min(radii.x, min(radii.y, radii.z)) : far * (1 - far) / length(at / radii);
}

static const uint Heaps = 8;
static float3 s_Middles[Heaps], s_Radii[Heaps];

// A cloud is a few heaps beside each other, the first the largest, all of them within its box.
void MakeHeaps()
{
	const float3 half = s_Cloud.Half;
	const float bottom = BottomOf(s_Cloud), aside = MostOutside(s_Cloud);
	const float3 room = max(half - aside, 0.1);
	for (uint i = 0; i < Heaps; i++)
	{
		const float3 one = float3(NumberOf(int3(i, 0, 0), 0), NumberOf(int3(i, 0, 0), 1), NumberOf(int3(i, 0, 0), 2));
		const float3 more = float3(NumberOf(int3(i, 1, 0), 0), NumberOf(int3(i, 1, 0), 1), NumberOf(int3(i, 1, 0), 2));
		const float share = float(i) / (Heaps - 1);
		const float angle = 2 * Pi * (i * 0.381966 + 0.25 * one.x + NumberOf(int3(0, 2, 0), 0)); // All around, but not evenly.
		float away, wide, high = 1; // As shares of the box.
		switch (s_Cloud.Type)
		{
		case CloudIsCumulus:
			away = lerp(0.10, 0.62, sqrt(share)) * lerp(0.8, 1.1, one.y);
			wide = lerp(0.62, 0.36, share) * lerp(0.85, 1.1, one.z);
			high = lerp(1, 0.32, share) * (i == 0 ? 1 : lerp(0.75, 1.15, more.x));
			break;
		case CloudIsStorm:
			away = lerp(0, 0.5, sqrt(share)) * lerp(0.8, 1.1, one.y);
			wide = lerp(0.60, 0.32, share);
			high = lerp(0.95, 0.2, pow(share, 0.6)) * (i == 0 ? 1 : lerp(0.8, 1.2, more.x));
			break;
		case CloudIsFlat:
			away = lerp(0.15, 0.66, sqrt(share)) * lerp(0.8, 1.1, one.y);
			wide = lerp(0.52, 0.34, share) * lerp(0.9, 1.15, one.z);
			break;
		default:
			away = lerp(0.12, 0.52, sqrt(share)) * lerp(0.8, 1.1, one.y);
			wide = lerp(0.64, 0.42, share) * lerp(0.9, 1.1, one.z);
			break;
		}
		away = min(away, 1 - wide);
		s_Middles[i] = float3(cos(angle) * away * room.x, 0, sin(angle) * away * room.z);
		s_Radii[i] = max(wide * room, 0.15);
		if (s_Cloud.Type == CloudIsCumulus || s_Cloud.Type == CloudIsStorm)
		{
			s_Middles[i].y = bottom + 0.1;
			s_Radii[i].y = max((room.y - s_Middles[i].y) * min(high, 1), 0.3);
		}
		else
		{
			const float up = (more.y * 2 - 1) * (s_Cloud.Type == CloudIsFlat ? 0.12 : 0.45);
			s_Middles[i].y = up * room.y;
			s_Radii[i].y = max(room.y * (1 - abs(up)) * lerp(s_Cloud.Type == CloudIsFlat && i > 0 ? 0.4 : 0.75, 1, more.z), 0.15);
		}
	}
}

float InsideHeaps(float3 at)
{
	float inside = -1e6;
	for (uint i = 0; i < Heaps; i++)
		inside = SmoothMax(inside, InsideEllipsoid(at, s_Middles[i], s_Radii[i]), 0.12);
	return inside;
}

// Balls in and on the heaps: they are what one takes for the towers of a cloud.
float InsideBalls(float3 at, float heaps)
{
	const bool isFlat = s_Cloud.Type == CloudIsFlat;
	const float apart = isFlat ? 0.95 : 0.85, most = 0.72 * apart, least = isFlat ? 0.3 : 0.65;
	const float over = (isFlat ? 0.2 : 0.05) * apart; // It is not rising air that makes one that is flat.
	const float3 place = at / apart;
	const int3 middle = int3(floor(place));
	// What is not among the 27 cells around it is at least that far away, and none stands far outside of the heaps.
	float inside = min(-0.35 * apart, heaps + 0.3 * apart);
	for (int n = 0; n < 27; n++)
	{
		const int3 cell = middle + int3(n % 3, n / 3 % 3, n / 9) - 1;
		const float3 center =
			(cell + 0.5 + 0.6 * (float3(NumberOf(cell, 3), NumberOf(cell, 4), NumberOf(cell, 5)) - 0.5)) * apart;
		const float within = InsideHeaps(center);
		if (within < -0.1 * apart) // It would only hang on by a thread.
			continue;
		const float radius = min(most * lerp(least, 1, NumberOf(cell, 6)), 1.3 * (within + 0.3 * apart));
		inside = SmoothMax(inside, radius - length(at - center), over);
	}
	return inside;
}

// Plates, one upon the other.
float InsidePlates(float3 at, float3 room)
{
	const float lean = NumberOf(int3(0, 0, 0), 0) - 0.5;
	float inside = InsideEllipsoid(at, 0, room * float3(1, 0.36, 1));
	inside = SmoothMax(inside, InsideEllipsoid(at, room * float3(lean * 0.2, 0.42, 0), room * float3(0.74, 0.32, 0.74)), 0.03);
	inside = SmoothMax(inside, InsideEllipsoid(at, room * float3(lean * 0.35, 0.76, 0), room * float3(0.42, 0.24, 0.42)), 0.03);
	return SmoothMax(inside, InsideEllipsoid(at, room * float3(-lean * 0.2, -0.5, 0), room * float3(0.72, 0.36, 0.72)), 0.03);
}

// What a storm spreads into where it can rise no further: thick over its middle and thin at its uneven edge.
float InsideSheet(float3 at, float3 room)
{
	const float3 share = at / room;
	const float angle = atan2(share.z, share.x), turn = 2 * Pi * NumberOf(int3(0, 0, 0), 0);
	const float edge = 0.86 + 0.07 * sin(2 * angle + turn) + 0.04 * sin(3 * angle + 5 * turn) + 0.03 * sin(7 * angle + 9 * turn);
	const float far = length(share.xz) / edge;
	const float low = lerp(0.35, 0.86, pow(saturate((far - 0.35) / 0.65), 0.6));
	return min(min((0.97 - share.y) * room.y, (share.y - low) * room.y * 0.7), (1 - far) * edge * min(room.x, room.z));
}

[numthreads(4, 4, 4)] void ShapeMain(uint3 at : SV_DispatchThreadID)
{
	s_Cloud = g_PlacedClouds[g_Push.Cloud];
	const float3 place = PlaceOfTexel(at, PlacedShapeTexels) * s_Cloud.Half, room = max(s_Cloud.Half - MostOutside(s_Cloud), 0.1);
	float inside;
	if (s_Cloud.Type == CloudIsLens)
		inside = InsidePlates(place, room);
	else
	{
		MakeHeaps();
		const float heaps = InsideHeaps(place);
		inside = SmoothMax(heaps - 0.3, InsideBalls(place, heaps), 0.1);
		if (s_Cloud.Type == CloudIsStorm)
			inside = SmoothMax(inside, InsideSheet(place, room), 0.3);
	}
	// Nothing is cut off by the box, whatever stands out.
	const float3 left = room - abs(place);
	g_ShapeOut[TexelInAll(at, PlacedShapeTexels)] = min(inside, min(left.x, min(left.y, left.z)));
}

// --- how much light gets into it ---

[numthreads(4, 4, 4)] void CoarseMain(uint3 at : SV_DispatchThreadID)
{
	s_Cloud = g_PlacedClouds[g_Push.Cloud];
	const float3 texel = 2 * s_Cloud.Half / PlacedLightTexels;
	const float wide = max(texel.x, max(texel.y, texel.z));
	g_CoarseOut[TexelInAll(at, PlacedLightTexels)] = DensityAt(s_Cloud, PlaceOfTexel(at, PlacedLightTexels),
		log2(wide / BumpPeriod * 128) - 0.6, false, 0.36 * wide, 0);
}

// How much of it is along a way through its box to the end.
float Dense(float3 from, float3 way, uint steps)
{
	const float end = max(WayThroughBox(from, way).y, 0);
	float sum = 0, last = 0;
	for (uint i = 1; i <= steps; i++)
	{
		const float next = end * Square(float(i) / steps);
		sum += g_Coarse.SampleLevel(g_Clamp, InSlot(s_Cloud, from + way * ((last + next) * 0.5), PlacedLightTexels), 0) *
			   (next - last);
		last = next;
	}
	return sum / s_Cloud.Unit * s_Cloud.Density;
}

// To what shines on it, in the world. The light of the sky is told as if the wind blew along +X.
float3 TowardLight()
{
	const float2 along = g_CloudSky.Along;
	const float3 toLight = g_CloudSky.ToLight;
	return float3(along.x * toLight.x - along.y * toLight.z, toLight.y, along.y * toLight.x + along.x * toLight.z);
}

[numthreads(4, 4, 4)] void LightMain(uint3 at : SV_DispatchThreadID)
{
	s_Cloud = g_PlacedClouds[g_Push.Cloud];
	const float3 from = PlaceOfTexel(at, PlacedLightTexels), up = TurnToBox(s_Cloud, float3(0, 1, 0));
	g_LightOut[TexelInAll(at, PlacedLightTexels)] =
		float4(Dense(from, TurnToBox(s_Cloud, TowardLight()), 16), Dense(from, up, 8), Dense(from, -up, 8), 0);
}

// What all others take away of the light before it gets here, also those of the sky.
[numthreads(4, 4, 4)] void OthersMain(uint3 at : SV_DispatchThreadID)
{
	s_Cloud = g_PlacedClouds[g_Push.Cloud];
	const float3 inBox = PlaceOfTexel(at, PlacedLightTexels), toLight = TowardLight();
	const float3x3 boxFromWorld = float3x3(s_Cloud.BoxRow0.xyz, s_Cloud.BoxRow1.xyz, s_Cloud.BoxRow2.xyz);
	// Its rows stand upright on two of the box's sides each, so those are what crosses of them lead to.
	const float3 across = cross(boxFromWorld[1], boxFromWorld[2]);
	const float space = dot(boxFromWorld[0], across);
	const float3 from = inBox - float3(s_Cloud.BoxRow0.w, s_Cloud.BoxRow1.w, s_Cloud.BoxRow2.w);
	const float3 place = (across * from.x + cross(boxFromWorld[2], boxFromWorld[0]) * from.y +
							 cross(boxFromWorld[0], boxFromWorld[1]) * from.z) / space;
	uint4 others = g_Push.Others;
	float depth = 0;
	while (any(others != 0))
	{
		const PlacedCloud other = g_PlacedClouds[NextOf(others)];
		const float3 there = InBox(other, place), way = TurnToBox(other, toLight);
		const float2 ways = WayThroughBox(there, way);
		if (ways.y > max(ways.x, 0))
			depth += g_PlacedLight.SampleLevel(
				g_Clamp, InSlot(other, there + way * max(ways.x, 0), PlacedLightTexels), 0).r;
	}
	const float2 along = g_CloudSky.Along;
	const float3 inWind = float3(dot(place.xz, along), place.y, along.x * place.z - along.y * place.x);
	for (uint layer = 0; layer < CloudLayers; layer++)
		if (g_CloudSky.Layers[layer].Cover > 0)
			depth -= log(max(LeftByLayer(g_CloudSky.Layers[layer], layer, g_CloudShadows, g_Wrap, inWind, g_CloudSky.ToLight), 1e-3));
	g_OthersOut[TexelInAll(at, PlacedLightTexels)] = depth;
}
