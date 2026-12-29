// Streaks behind what moves while a picture is taken. Each pixel looks along the longest way near it, to both sides, for
// what came past it meanwhile; after "A Reconstruction Filter for Plausible Motion Blur" (McGuire and others 2012) and
// "Next Generation Post Processing in Call of Duty: Advanced Warfare" (Jimenez 2014).
#define MotionSpace space0
#include "Common.hlsli"
#include "Motion.hlsli"

Texture2D<float4> g_Light : register(t0, space0);
Texture2D<float> g_Depth : register(t1, space0);
Texture2D<float> g_Distances : register(t2, space0);
Texture2D<float2> g_Moved : register(t3, space0);  // Half ways of what moves by itself. Elsewhere NotMoved.
Texture2D<float4> g_Ways : register(t4, space0);   // Of all, and how far away it is.
Texture2D<float2> g_Longest : register(t5, space0); // Of them, in groups of pixels.
[[vk::image_format("rgba16f")]] RWTexture2D<float4> g_Out : register(u0, space0);
[[vk::image_format("rg16f")]] RWTexture2D<float2> g_OutLongest : register(u1, space0);

static const float Least = 0.5; // Pixels. A shorter way is as good as none.
static const float Farthest = 60000; // As far as these numbers go.

float2 Longer(float2 a, float2 b)
{
	return dot(b, b) > dot(a, a) ? b : a;
}

// What does not move by itself moves in the picture only because the camera does.
[numthreads(8, 8, 1)] void WayMain(uint3 at : SV_DispatchThreadID)
{
	if (any(at.xy >= g_Motion.PixelCount))
		return;
	float2 way = g_Moved.Load(int3(at.xy, 0));
	if (way.x >= NotMoved)
	{
		const float2 clip = (at.xy + 0.5) / g_Motion.Size * float2(2, -2) + float2(-1, 1);
		way = HalfWay(clip, mul(g_Motion.ClipBeforeFromClip, float4(clip, g_Depth.Load(int3(at.xy, 0)), 1)));
	}
	g_Out[at.xy] = float4(way, min(g_Distances.Load(int3(at.xy, 0)), Farthest), 0);
}

[numthreads(8, 8, 1)] void TileMain(uint3 at : SV_DispatchThreadID)
{
	const uint2 first = at.xy * g_Motion.TileSize;
	if (any(first >= g_Motion.PixelCount))
		return;
	const uint2 end = min(first + g_Motion.TileSize, g_Motion.PixelCount);
	float2 longest = 0;
	for (uint y = first.y; y < end.y; y++)
		for (uint x = first.x; x < end.x; x++)
			longest = Longer(longest, g_Ways.Load(int3(x, y, 0)).xy);
	g_OutLongest[at.xy] = longest;
}

int2 TileCount()
{
	return int2((g_Motion.PixelCount + g_Motion.TileSize - 1) / g_Motion.TileSize);
}

// None goes farther than into the next group.
[numthreads(8, 8, 1)] void SpreadMain(uint3 at : SV_DispatchThreadID)
{
	const int2 count = TileCount();
	if (any(int2(at.xy) >= count))
		return;
	float2 longest = 0;
	for (int y = -1; y <= 1; y++)
		for (int x = -1; x <= 1; x++)
			longest = Longer(longest, g_Longest.Load(int3(clamp(int2(at.xy) + int2(x, y), 0, count - 1), 0)));
	g_OutLongest[at.xy] = longest;
}

// How much of the time what is there covers this pixel, or this one's own streak covers what is there. `direction` has
// length 1, and it is `away` pixels along it.
float ShareOf(float3 there, float3 own, float2 direction, float away)
{
	const float apart = (own.z - there.z) / (0.05 * min(own.z, there.z) + 0.01);
	const float inFront = saturate(0.5 + apart), behind = saturate(0.5 - apart);
	return inFront * saturate(abs(dot(there.xy, direction)) - away + 0.5) +
		   behind * saturate(abs(dot(own.xy, direction)) - away + 0.5);
}

// Another number for each pixel, evenly spread among neighbours (Jimenez 2014).
float NoiseAt(float2 pixel)
{
	return frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
}

[numthreads(8, 8, 1)] void BlurMain(uint3 at : SV_DispatchThreadID)
{
	if (any(at.xy >= g_Motion.PixelCount))
		return;
	const float4 light = g_Light.Load(int3(at.xy, 0));
	const float2 pixel = at.xy + 0.5;
	const float noise = NoiseAt(pixel);
	// Not all from their own group, or one would see where the groups end.
	const float2 moved = pixel + (float2(noise, NoiseAt(pixel.yx + 17)) - 0.5) * (0.5 * g_Motion.TileSize);
	const float2 longest = g_Longest.Load(int3(clamp(int2(moved / g_Motion.TileSize), 0, TileCount() - 1), 0));
	const float length = sqrt(dot(longest, longest));
	if (length < Least)
	{
		g_Out[at.xy] = light;
		return;
	}
	const float3 own = g_Ways.Load(int3(at.xy, 0)).xyz;
	// Along the longest way, and along its own: where something turns they are not the same. What is still looks across,
	// for something else that goes another way than the fastest.
	const float2 ways[2] = {longest, dot(own.xy, own.xy) > Least * Least ? own.xy : float2(-longest.y, longest.x)};
	const uint pairs = clamp(uint(ceil(length * 0.5)), 2, MostMotionPairs);
	const int2 last = int2(g_Motion.PixelCount) - 1;
	float4 sum = 0; // Alpha: how much of the time this pixel was covered.
	for (uint i = 0; i < 2 * pairs; i++)
	{
		const float2 way = ways[i & 1];
		const float wayLength = sqrt(dot(way, way)), part = (i / 2 + frac(noise + 0.5 * (i & 1))) / pairs;
		const int2 places[2] = {
			clamp(int2(pixel + way * part), 0, last), clamp(int2(pixel - way * part), 0, last)};
		float3 found[2];
		float shares[2];
		for (uint side = 0; side < 2; side++)
		{
			found[side] = g_Ways.Load(int3(places[side], 0)).xyz;
			shares[side] = ShareOf(found[side], own, way / wayLength, part * wayLength);
		}
		// Behind the edge of what moves nobody knows what one would see. What is on the other side stands in for it.
		const bool isFirstNearer = found[0].z < found[1].z;
		const bool isFirstFaster = dot(found[0].xy, found[0].xy) > dot(found[1].xy, found[1].xy);
		if (isFirstNearer == isFirstFaster)
			shares[isFirstNearer ? 1 : 0] = shares[isFirstNearer ? 0 : 1];
		for (uint one = 0; one < 2; one++)
			// Of just the pixel whose way it was, or the edge of what is sharp would get into what goes by behind it.
			sum += float4(g_Light.Load(int3(places[one], 0)).rgb, 1) * shares[one];
	}
	sum /= 2 * pairs;
	g_Out[at.xy] = float4((sum.rgb + light.rgb * saturate(1 - sum.a)) / max(sum.a, 1), light.a);
}
