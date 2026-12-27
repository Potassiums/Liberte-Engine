// Shadows of suns and lamps, by rays from each place that is seen to places all over the light. docs/RAYTRACING.md tells how
// all of it works together.
#include "SharedTypes.hlsli"
Texture2D<float2> g_Normals : register(t9, space0);
#include "RayStart.hlsli"
#include "Clusters.hlsli"

[[vk::push_constant]] ConstantBuffer<RayShadowPush> g_Push;
StructuredBuffer<LightData> g_Lights : register(t5, space0); // As in Lighting.hlsli, also the next two.
StructuredBuffer<ClusterRange> g_Clusters : register(t6, space0);
StructuredBuffer<uint> g_ClusterLights : register(t7, space0);
// For each light: of a sun the tangent of half the angle that it spans, of a lamp half its width in metres.
StructuredBuffer<float> g_LightRadii : register(t8, space0);
Texture2D<float> g_Distances : register(t10, space0);
Texture2D<uint2> g_Known : register(t11, space0); // Of the first four lights,
Texture2D<uint2> g_MoreKnown : register(t12, space0); // and of the others, if there are any.
[[vk::image_format("rg32ui")]] RWTexture2D<uint2> g_KnownOut : register(u0, space0);
[[vk::image_format("rg32ui")]] RWTexture2D<uint2> g_MoreKnownOut : register(u1, space0);
[[vk::image_format("rgba8")]] RWTexture2D<float4> g_Out : register(u2, space0);
[[vk::image_format("rgba8")]] RWTexture2D<float4> g_MoreOut : register(u3, space0);

// While it is worked on, what is known of a shadow takes 16 bits: ten for how much of the light arrives, and above them six
// for how many pixels its edge is wide there, in steps of a fourth of a doubling. There 0 stands for nothing that is in the
// way, and the largest number for a light that does not shine on this side of the surface at all.
static const uint NothingInTheWay = 0;
static const uint NotAsked = 63;
static const uint ArrivingBits = 0x03ff03ff; // Of two shadows in one number.

uint PackShadow(float arrives, uint edge)
{
	return uint(round(saturate(arrives) * 1023)) | edge << 10;
}

uint EdgeCode(float logOfWidth)
{
	return uint(clamp(round(8 + 4 * logOfWidth), 1, NotAsked - 1));
}

// How many rays go to a light, first for each pixel, and then where its neighbours do not agree.
static const uint FirstRays = 1;
static const uint MoreRays = 5;

struct Beam // From a place to a light.
{
	float3 Toward;
	float3 Right;
	float3 Up;
	float Radius; // Of the light, a metre away.
	float Length; // Up to the light.
	bool IsSun;
};

// False: it does not shine there.
bool GetBeam(uint number, float3 from, float3 normal, out Beam beam)
{
	const LightData light = g_Lights[number];
	beam = (Beam)0;
	beam.IsSun = light.Kind == LightIsSun;
	beam.Toward = -light.Direction;
	beam.Length = Farthest;
	beam.Radius = g_LightRadii[number];
	if (!beam.IsSun)
	{
		const float3 between = light.Position - from;
		const float squared = max(dot(between, between), 1e-6);
		if (squared * light.InverseRangeSquared >= 1)
			return false;
		beam.Length = sqrt(squared);
		beam.Toward = between / beam.Length;
		if (light.Kind == LightIsSpot && dot(-beam.Toward, light.Direction) * light.ConeScale + light.ConeOffset <= 0)
			return false;
		beam.Radius = min(beam.Radius / beam.Length, 1);
	}
	MakeBasis(beam.Toward, beam.Right, beam.Up);
	return dot(normal, beam.Toward) > 0;
}

struct Shadow
{
	float Rays;	   // That were sent,
	float Arrived; // and how many of them met nothing.
	float Widths;  // The sum of the logarithms of how wide the edge is, by the others.
};

void SendRays(inout Shadow shadow, Beam beam, float3 from, uint2 pixel, float pixelsPerMetre, uint first, uint count)
{
	for (uint ray = first; ray < first + count; ray++)
	{
		const float2 at = SpreadOver(pixel, ray);
		const float angle = 2 * Pi * at.x, away = sqrt(at.y) * beam.Radius;
		const float3 way = beam.Toward + (beam.Right * cos(angle) + beam.Up * sin(angle)) * away;
		const float stretch = length(way);
		// Not quite to a lamp: it may stand right on a floor, and shadow maps do not begin at its middle either.
		const float end = beam.IsSun ? Farthest : max(beam.Length * stretch - min(0.05, 0.1 * beam.Length), 0);
		const float stop = WayToObstacle(from, way / stretch, end);
		shadow.Rays++;
		if (stop < 0)
			shadow.Arrived++;
		else
		{
			const float width = 2 * beam.Radius * stop / (beam.IsSun ? 1 : max(1 - stop / beam.Length, 0.01));
			shadow.Widths += log2(max(width * pixelsPerMetre, 1e-3));
		}
	}
}

uint Pack(Shadow shadow)
{
	const float stopped = shadow.Rays - shadow.Arrived;
	return PackShadow(
		shadow.Arrived / shadow.Rays, stopped > 0 ? EdgeCode(shadow.Widths / stopped) : NothingInTheWay);
}

uint HalfOf(uint4 known, uint which)
{
	return known[which / 2] >> (which & 1) * 16 & 0xffff;
}

void SetHalf(inout uint4 known, uint which, uint half)
{
	const uint shift = (which & 1) * 16;
	known[which / 2] = (known[which / 2] & ~(0xffffu << shift)) | half << shift;
}

static const uint4 NothingAsked = NotAsked << 10 | NotAsked << 26;

uint4 KnownAt(int2 pixel)
{
	uint4 known = NothingAsked;
	known.xy = g_Known.Load(int3(pixel, 0));
	if (g_Push.HasMore)
		known.zw = g_MoreKnown.Load(int3(pixel, 0));
	return known;
}

void Keep(uint2 pixel, uint4 known)
{
	g_KnownOut[pixel] = known.xy;
	if (g_Push.HasMore)
		g_MoreKnownOut[pixel] = known.zw;
}

// For each of the eight shadows whether some neighbour has found something else. All that the sixteen next to each other have
// asked is needed for that: where nearly all of a light is hidden, only one of them may have seen the rest. Were the others
// left as they are, wide edges would become narrower.
uint FindMixed(uint2 pixel, uint4 own)
{
	uint mixed = 0;
	for (int i = 0; i < Square(2 * CleanReach + 1); i++)
	{
		const int2 there = int2(pixel) + int2(i % (2 * CleanReach + 1), i / (2 * CleanReach + 1)) - CleanReach;
		if (any(there < 0) || any(there >= int2(g_Frame.ScreenSize)))
			continue;
		const uint4 known = KnownAt(there);
		if (!any((known ^ own) & ArrivingBits)) // As nearly everywhere.
			continue;
		for (uint which = 0; which < (g_Push.HasMore ? 8 : 4); which++)
		{
			const uint half = HalfOf(known, which);
			if (half >> 10 != NotAsked && (half & 1023) != (HalfOf(own, which) & 1023))
				mixed |= 1u << which;
		}
	}
	return mixed;
}

void AskLight(inout uint4 known, uint number, SeenPoint seen, float3 from, uint2 pixel, bool isFirst, uint mixed)
{
	const uint which = g_Lights[number].RayShadow - 1;
	Beam beam;
	if (!GetBeam(number, from, seen.Normal, beam) || (!isFirst && !(mixed >> which & 1)))
		return;
	const float pixels = PixelsPerMetre(seen.Distance);
	Shadow shadow = (Shadow)0;
	SendRays(shadow, beam, from, pixel, pixels, 0, isFirst ? FirstRays : FirstRays + MoreRays);
	SetHalf(known, which, Pack(shadow));
}

void AskLights(uint2 pixel, bool isFirst)
{
	const SeenPoint seen = PointAt(pixel, g_Distances.Load(int3(pixel, 0)));
	uint4 known = NothingAsked;
	uint mixed = 0;
	if (!isFirst)
	{
		known = KnownAt(pixel);
		mixed = FindMixed(pixel, known);
	}
	if (seen.IsThere && (isFirst || mixed != 0))
	{
		const float3 from = StartOfRays(seen, g_Push.HasGround);
		for (uint i = 0; i < g_Frame.SunCount; i++)
			if (g_Lights[i].RayShadow > 0)
				AskLight(known, i, seen, from, pixel, isFirst, mixed);
		const ClusterRange range = g_Clusters[ClusterAt(pixel + 0.5, seen.Distance)];
		for (uint j = 0; j < range.Count; j++)
		{
			const uint number = g_ClusterLights[range.First + j];
			if (g_Lights[number].RayShadow > 0)
				AskLight(known, number, seen, from, pixel, isFirst, mixed);
		}
	}
	Keep(pixel, known);
}

[numthreads(8, 8, 1)] void FirstMain(uint3 at : SV_DispatchThreadID)
{
	AskLights(at.xy, true);
}

[numthreads(8, 8, 1)] void MoreMain(uint3 at : SV_DispatchThreadID)
{
	AskLights(at.xy, false);
}

// --- cleaning ---

struct Four // Shadows.
{
	float4 Arrives;
	uint4 Edge;
};

Four GetFour(uint4 known, bool isMore)
{
	const uint2 words = isMore ? known.zw : known.xy;
	const uint4 halves = uint4(words.x & 0xffff, words.x >> 16, words.y & 0xffff, words.y >> 16);
	Four four;
	four.Arrives = (halves & 1023) / 1023.0;
	four.Edge = halves >> 10;
	return four;
}

static const uint Neighbours = (2 * CleanReach + 1) * (2 * CleanReach + 1);
static uint4 s_Known[Neighbours];
static float s_Alike[Neighbours];

int2 AwayOf(uint neighbour)
{
	return int2(neighbour % (2 * CleanReach + 1), neighbour / (2 * CleanReach + 1)) - CleanReach;
}

// The average of neighbours that look at other places of the light, over a small part of how wide the edge of the shadow is
// there, or it would become wider. The sixteen next to each other know nearly all, so the second round is for wide edges.
Four Clean(uint4 known, bool isMore)
{
	Four own = GetFour(known, isMore);
	float4 edges = 0, stopped = 0;
	for (uint i = 0; i < Neighbours; i++)
	{
		const Four other = GetFour(s_Known[i], isMore);
		const float4 weight = select(and(other.Edge != NothingInTheWay, other.Edge != NotAsked), s_Alike[i], 0.0);
		edges += weight * other.Edge;
		stopped += weight;
	}
	const float4 edge = select(stopped > 0, edges / max(stopped, 1e-6), 0.0);
	const float4 reach = select(stopped > 0, clamp(exp2((edge - 8) / 4) / (g_Push.Round == 0 ? 6 : 16), 0, CleanReach), 0.0);
	float4 sum = 0, weights = 0;
	for (uint j = 0; j < Neighbours; j++)
	{
		const Four other = GetFour(s_Known[j], isMore);
		const int2 away = abs(AwayOf(j));
		const float4 weight =
			select(other.Edge != NotAsked, saturate(reach + 0.5 - away.x) * saturate(reach + 0.5 - away.y), 0.0) *
			s_Alike[j];
		sum += weight * other.Arrives;
		weights += weight;
	}
	const bool4 isAsked = own.Edge != NotAsked;
	own.Arrives = select(and(isAsked, weights > 0), sum / max(weights, 1e-6), own.Arrives);
	own.Edge = select(isAsked, uint4(round(edge)), own.Edge);
	return own;
}

// False: there is nothing to average. Most places lie in full light or in full shadow, and so does all around them.
bool LookAround(uint2 pixel, uint4 own)
{
	uint4 differs = 0;
	for (uint i = 0; i < Neighbours; i++)
	{
		const int2 there = int2(pixel) + AwayOf(i);
		s_Known[i] = any(there < 0) || any(there >= int2(g_Frame.ScreenSize)) ? NothingAsked : KnownAt(there);
		differs |= s_Known[i] ^ own;
	}
	if (!any(differs & ArrivingBits))
		return false;
	const SeenPoint seen = PointAt(pixel, g_Distances.Load(int3(pixel, 0)));
	if (!seen.IsThere)
		return false;
	for (uint j = 0; j < Neighbours; j++)
	{
		const int2 there = clamp(int2(pixel) + AwayOf(j), 0, int2(g_Frame.ScreenSize) - 1);
		s_Alike[j] = IsAlike(seen, FromView(PlaceAt(there + 0.5, g_Distances.Load(int3(there, 0)))), there);
	}
	return true;
}

uint2 PackFour(Four four)
{
	uint4 halves;
	for (uint i = 0; i < 4; i++)
		halves[i] = PackShadow(four.Arrives[i], four.Edge[i]);
	return uint2(halves.x | halves.y << 16, halves.z | halves.w << 16);
}

[numthreads(8, 8, 1)] void CleanMain(uint3 at : SV_DispatchThreadID)
{
	uint4 known = KnownAt(at.xy);
	if (LookAround(at.xy, known))
	{
		known.xy = PackFour(Clean(known, false));
		if (g_Push.HasMore)
			known.zw = PackFour(Clean(known, true));
	}
	Keep(at.xy, known);
}

[numthreads(8, 8, 1)] void FinishMain(uint3 at : SV_DispatchThreadID)
{
	const uint4 known = KnownAt(at.xy);
	Four first = GetFour(known, false), more = GetFour(known, true);
	if (LookAround(at.xy, known))
	{
		first = Clean(known, false);
		if (g_Push.HasMore)
			more = Clean(known, true);
	}
	g_Out[at.xy] = first.Arrives;
	if (g_Push.HasMore)
		g_MoreOut[at.xy] = more.Arrives;
}
