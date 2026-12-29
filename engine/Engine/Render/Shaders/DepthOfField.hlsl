// What is nearer or farther away than the lens is focused on is blurred: a point of it covers a circle, the larger the
// farther it is from there. In half the size of the picture each pixel gathers what is in the circles that reach it, once
// behind what is sharp and once in front of it; after "Next Generation Post Processing in Call of Duty: Advanced Warfare"
// (Jimenez 2014).
#include "Common.hlsli"

[[vk::push_constant]] ConstantBuffer<FocusPush> g_Push;
Texture2D<float4> g_Light : register(t0, space0);
Texture2D<float> g_Distances : register(t1, space0);
Texture2D<float4> g_Half : register(t2, space0); // Alpha: the radius of the circle in its pixels, less than 0 in front.
Texture2D<float> g_Tiles : register(t3, space0); // The largest radius of what is in front, in groups of these pixels.
Texture2D<float4> g_Behind : register(t4, space0);
Texture2D<float4> g_Before : register(t5, space0); // Times its opacity.
SamplerState g_Smooth : register(s0, space0);
[[vk::image_format("rgba16f")]] RWTexture2D<float4> g_Out : register(u0, space0);
[[vk::image_format("rgba16f")]] RWTexture2D<float4> g_OutBefore : register(u1, space0);
[[vk::image_format("r16f")]] RWTexture2D<float> g_OutTile : register(u2, space0);

static const float Least = 0.5; // A smaller circle is as good as none.

// Of the circle in pixels of the whole picture. In front of what is sharp it is less than 0.
float RadiusAt(float distance)
{
	const float sharp = clamp(distance, g_Push.SharpFrom, g_Push.SharpTo);
	return clamp(g_Push.FarRadius * (distance - sharp) / max(distance, 1e-3), -g_Push.MostRadius, g_Push.MostRadius);
}

// --- to half the size and less ---

// Where one of them is in front, all are spread as it is, so that it gets neither lost nor larger. Otherwise the edge of
// something sharp must not get into what is behind.
float4 JoinFour(float4 colors[4])
{
	const float4 radii = float4(colors[0].a, colors[1].a, colors[2].a, colors[3].a);
	const float least = min(min(radii.x, radii.y), min(radii.z, radii.w));
	const bool isBefore = least < -Least;
	const float4 weights = isBefore ? 1 : saturate(radii) + 1e-4;
	float4 sum = 0;
	for (uint i = 0; i < 4; i++)
		sum += colors[i] * weights[i];
	sum /= dot(weights, 1);
	return float4(sum.rgb, isBefore ? least : sum.a);
}

[numthreads(8, 8, 1)] void HalveMain(uint3 at : SV_DispatchThreadID)
{
	if (any(at.xy >= g_Push.Size))
		return;
	float4 colors[4];
	for (uint i = 0; i < 4; i++)
	{
		const int3 from = int3(min(at.xy * 2 + uint2(i & 1, i >> 1), g_Push.WholeSize - 1), 0);
		colors[i] = float4(g_Light.Load(from).rgb, RadiusAt(g_Distances.Load(from)) * 0.5);
	}
	g_Out[at.xy] = JoinFour(colors);
}

[numthreads(8, 8, 1)] void ShrinkMain(uint3 at : SV_DispatchThreadID)
{
	const uint2 size = max(g_Push.Size >> g_Push.Mip, 1), finer = max(g_Push.Size >> (g_Push.Mip - 1), 1);
	if (any(at.xy >= size))
		return;
	float4 colors[4];
	for (uint i = 0; i < 4; i++)
		colors[i] = g_Half.Load(int3(min(at.xy * 2 + uint2(i & 1, i >> 1), finer - 1), 0));
	g_Out[at.xy] = JoinFour(colors);
}

// --- how far something in front reaches ---

[numthreads(8, 8, 1)] void TileMain(uint3 at : SV_DispatchThreadID)
{
	const uint2 first = at.xy * g_Push.TileSize;
	if (any(first >= g_Push.Size))
		return;
	const uint2 end = min(first + g_Push.TileSize, g_Push.Size);
	float most = 0;
	for (uint y = first.y; y < end.y; y++)
		for (uint x = first.x; x < end.x; x++)
			most = max(most, -g_Half.Load(int3(x, y, 0)).a);
	g_OutTile[at.xy] = most;
}

[numthreads(8, 8, 1)] void SpreadMain(uint3 at : SV_DispatchThreadID)
{
	const int2 count = (g_Push.Size + g_Push.TileSize - 1) / g_Push.TileSize;
	if (any(int2(at.xy) >= count))
		return;
	float most = 0;
	for (int y = -FocusReach; y <= FocusReach; y++)
		for (int x = -FocusReach; x <= FocusReach; x++)
		{
			const int2 there = int2(at.xy) + int2(x, y);
			if (any(there < 0) || any(there >= count))
				continue;
			const float radius = g_Tiles.Load(int3(there, 0));
			if (radius > length(max(abs(float2(x, y)) - 1, 0)) * g_Push.TileSize)
				most = max(most, radius);
		}
	g_OutTile[at.xy] = most;
}

// --- the circles ---

static const uint Rings = 3;
static const float RingWidth = 1 / (Rings + 0.5); // Of the radius. So each place stands for as large a part as any other.
static const float PlaceCount = 1 + 4 * Rings * (Rings + 1);

float2 PlaceOnRing(uint ring, uint place)
{
	float2 at;
	sincos((place + (ring & 1) * 0.5) * 2 * Pi / (8 * ring), at.y, at.x);
	return at * ring * RingWidth;
}

// The farther apart the places are, the more pixels each stands for.
uint MipFor(float radius)
{
	return min(uint(max(log2(max(radius * RingWidth, 1)), 0)), FocusMips - 1);
}

float4 HalfAt(float2 place, uint mip)
{
	return g_Half.Load(int3(clamp(int2(floor(place)) >> mip, 0, int2(max(g_Push.Size >> mip, 1)) - 1), mip));
}

// Behind what is sharp. A circle that lies nearer hides those behind it, so none of them reaches farther than its own.
// One that is smaller holds the same light on less room.
float4 GatherBehind(float2 pixel, float4 own)
{
	float4 sum = float4(own.rgb, 1);
	const uint mip = MipFor(own.a);
	for (uint ring = 1; ring <= Rings; ring++)
	{
		for (uint i = 0; i < 8 * ring; i++)
		{
			const float2 place = pixel + PlaceOnRing(ring, i) * own.a;
			const float4 found = HalfAt(place, mip);
			// Not to the place, but to the middle of what was found there: the edge of a disk shows the difference.
			const float away = distance((floor(place / (1u << mip)) + 0.5) * (1u << mip), pixel);
			const float reach = min(max(found.a, 0) + 0.5, own.a);
			sum += float4(found.rgb, 1) * saturate(reach - away + 0.5) * saturate(found.a * 2) * Square(own.a / reach);
		}
	}
	return float4(sum.rgb / sum.a, own.a);
}

// Beside what is behind, but itself not of it: what the pixels between the two will mix in.
float4 TakeFromBeside(uint2 at, float4 own)
{
	float4 sum = 0;
	for (int y = -1; y <= 1; y++)
		for (int x = -1; x <= 1; x++)
		{
			const float4 found = HalfAt(int2(at) + int2(x, y) + 0.5, 0);
			sum += float4(found.rgb, 1) * saturate(found.a * 2 - 1);
		}
	return float4(sum.a > 0 ? sum.rgb / sum.a : own.rgb, 0);
}

[numthreads(8, 8, 1)] void GatherMain(uint3 at : SV_DispatchThreadID)
{
	if (any(at.xy >= g_Push.Size))
		return;
	const float2 pixel = at.xy + 0.5;
	const float4 own = g_Half.Load(int3(at.xy, 0));
	float4 behind = own.a > Least ? GatherBehind(pixel, own) : TakeFromBeside(at.xy, own);

	const float reach = g_Tiles.Load(int3(at.xy / g_Push.TileSize, 0));
	float4 before = 0;
	if (reach > Least)
	{
		float4 sum = 0, hidden = 0;
		const uint mip = MipFor(reach);
		for (uint ring = 0; ring <= Rings; ring++)
		{
			const float away = ring * RingWidth * reach;
			for (uint i = 0; i < max(8 * ring, 1); i++)
			{
				const float4 found = ring == 0 ? own : HalfAt(pixel + PlaceOnRing(ring, i) * reach, mip);
				const float radius = -found.a;
				// What is spread over a larger circle covers less of each place in it.
				const float share = saturate(radius - away + 1) * saturate(radius * 2 - 1) *
									Square(reach / max(radius, Least));
				sum += float4(found.rgb, 1) * share;
				hidden += float4(found.rgb, 1) * saturate(1 - radius * 2);
			}
		}
		before.a = saturate(sum.a / PlaceCount);
		before.rgb = sum.rgb / max(sum.a, 1e-5) * before.a;
		// Behind the edge of what is in front: nobody saw it, so it looks as what is beside it.
		if (own.a < -Least && hidden.a > 0)
			behind = float4(hidden.rgb / hidden.a, 0);
	}
	g_Out[at.xy] = behind;
	g_OutBefore[at.xy] = before;
}

// What lies between the places, so that a small bright light becomes a disk and not a ring of dots.
[numthreads(8, 8, 1)] void FillMain(uint3 at : SV_DispatchThreadID)
{
	if (any(at.xy >= g_Push.Size))
		return;
	const float4 own = g_Behind.Load(int3(at.xy, 0));
	const float reach = g_Tiles.Load(int3(at.xy / g_Push.TileSize, 0));
	float4 behind = float4(own.rgb, 1), before = g_Before.Load(int3(at.xy, 0));
	const int2 last = g_Push.Size - 1;
	for (uint i = 0; i < 8; i++)
	{
		const float2 way = PlaceOnRing(1, i) * 0.6;
		if (own.a > 1)
		{
			const float4 found = g_Behind.Load(int3(clamp(int2(at.xy + 0.5 + way * own.a), 0, last), 0));
			behind += float4(found.rgb, 1) * saturate(found.a);
		}
		if (reach > 1)
			before += g_Before.Load(int3(clamp(int2(at.xy + 0.5 + way * reach), 0, last), 0));
	}
	g_Out[at.xy] = float4(behind.rgb / behind.a, 1);
	g_OutBefore[at.xy] = reach > 1 ? before / 9 : before;
}

// --- over the picture ---

float4 LayerPixel(float4 position : SV_Position) : SV_Target // Alpha: how much is left of what is there.
{
	const float radius = abs(RadiusAt(g_Distances.Load(int3(position.xy, 0))));
	const float2 uv = position.xy * 0.5 / g_Push.Size;
	const float4 before = g_Before.SampleLevel(g_Smooth, uv, 0);
	const float blurred = smoothstep(0.5, 2.5, radius);
	const float3 behind = g_Behind.SampleLevel(g_Smooth, uv, 0).rgb;
	return float4(before.rgb + behind * blurred * (1 - before.a), (1 - blurred) * (1 - before.a));
}
