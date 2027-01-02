// Light that air sends to the eye wherever it is lit: beams through windows, between trees and from lamps. And the shadows that
// thick clouds cast through the haze of an atmosphere. Followed along a ray for each group of 2 x 2 pixels, evened out, and
// added to what is there.
#include "SharedTypes.hlsli"

ConstantBuffer<FrameConstants> g_Frame : register(b0, space0);
ConstantBuffer<SkyMoment> g_Moment : register(b1, space0);
ConstantBuffer<CloudShadow> g_CloudShadow : register(b2, space0);
[[vk::push_constant]] ConstantBuffer<ShaftPush> g_Push;
StructuredBuffer<LightData> g_Lights : register(t0, space0);
StructuredBuffer<ShaftLight> g_Shafts : register(t1, space0);
StructuredBuffer<ShadowView> g_ShadowViews : register(t2, space0); // First the cascades of the sun.
Texture2DArray<float> g_SunShadows : register(t3, space0);
Texture2DArray<float> g_LampShadows : register(t4, space0);
Texture2DArray<float> g_CloudShadows : register(t5, space0);
Texture2D<float> g_Distances : register(t6, space0);
Texture2D<float4> g_Through : register(t7, space0);
Texture2D<float4> g_Scattered : register(t8, space0);
Texture2D<float4> g_Clouds : register(t9, space0);	 // What was drawn of them, and how much is seen through them.
Texture2D<float4> g_CloudsAt : register(t10, space0); // How far away that is, as the second number.
Texture2D<float4> g_Seen : register(t11, space0);
Texture2D<float> g_Reaches : register(t12, space0);
StructuredBuffer<ExposureState> g_Exposure : register(t13, space0);
StructuredBuffer<PlacedCloud> g_PlacedClouds : register(t14, space0);
StructuredBuffer<uint4> g_PlacedCells : register(t15, space0);
Texture3D<float4> g_PlacedLight : register(t16, space0);
SamplerComparisonState g_Compare : register(s0, space0);
SamplerState g_Clamp : register(s1, space0);
SamplerState g_Wrap : register(s2, space0);
[[vk::image_format("rgba16f")]] RWTexture2D<float4> g_Out : register(u0, space0);
[[vk::image_format("r32f")]] RWTexture2D<float> g_ReachOut : register(u1, space0); // How far each ray goes.
#include "AirRay.hlsli"
#include "CloudShadow.hlsli"
#include "Fog.hlsli"
#include "PlacedShadow.hlsli"

static const float DustGlow = 0.3; // How far forward it scatters light. With more, beams would hardly be seen from the side.

// Sixteen numbers between 0 and 1, spread over groups of 4 x 4 pixels. The average over any such group has all of them.
float Chance(uint2 at)
{
	const uint2 near = at & 1, far = at >> 1 & 1;
	return (((near.x ^ near.y) << 3 | near.y << 2 | (far.x ^ far.y) << 1 | far.y) + 0.5) / 16;
}

float LitBySun(float3 place)
{
	for (uint cascade = 0; cascade < CascadeCount; cascade++)
	{
		const float3 at = mul(g_ShadowViews[cascade].ShadowFromWorld, float4(place, 1)).xyz;
		if (all(abs(at - 0.5) < 0.5 - float3(g_Frame.SunShadowTexel.xx, 0)))
			return g_SunShadows.SampleCmpLevelZero(g_Compare, float3(at.xy, cascade), at.z);
	}
	return 1;
}

float LitByLamp(LightData lamp, float3 place)
{
	if (lamp.FirstShadow < 0)
		return 1;
	uint slice = lamp.FirstShadow;
	if (lamp.Kind == LightIsPoint) // The side of a cube: +X, -X, +Y, -Y, +Z, -Z.
	{
		const float3 from = place - lamp.Position, size = abs(from);
		const uint axis = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
		slice += axis * 2 + (from[axis] < 0 ? 1 : 0);
	}
	const float4 at = mul(g_ShadowViews[slice].ShadowFromWorld, float4(place, 1));
	if (at.w <= 0)
		return 1;
	return g_LampShadows.SampleCmpLevelZero(g_Compare, float3(at.xy / at.w, slice - CascadeCount), at.z / at.w);
}

// How much light that air sends from there comes through the fog before it.
float LeftByFog(float3 from, float3 direction, float way)
{
	return 1 - FogBefore(from, direction, way, g_Frame.FogStart);
}

struct Hidden // What clouds hide of a ray.
{
	float From; // Where on it they are, on average.
	float Left; // How much is seen past them.
};

// As in CloudsBefore of SeenClouds.hlsli: not all at once, as that would be seen as an edge.
float LeftByHidden(Hidden clouds, float way)
{
	return lerp(1, clouds.Left, saturate((way - clouds.From) / (0.1 * way) + 0.5));
}

// Dust is only there as far as it is known what lies in shadow. `along`: metres along the view for each metre of the ray.
float3 FromSun(
	LightData sun, ShaftLight shaft, float3 from, float3 direction, float end, float along, float chance, Hidden clouds)
{
	const float reach = shaft.Reach / along, dust = shaft.Dust;
	const bool isShadowed = int(shaft.Light) == g_Frame.ShadowedSun, isClouded = int(shaft.Light) == g_CloudShadow.Sun;
	end = min(end, reach);
	// The maps begin at the near plane. What is before it counts as if it were there, or it would be lit in the dark.
	const float nearest = max(g_Frame.Near, 0.05) / along;
	const uint steps = 32;
	float sum = 0, last = 0;
	for (uint i = 0; i < steps; i++)
	{
		const float share = float(i + 1) / steps, next = end * share * sqrt(share), way = lerp(last, next, chance);
		const float3 place = from + direction * max(way, nearest);
		sum += (next - last) * exp(-dust * way) * LeftByFog(from, direction, way) * saturate((reach - way) / (0.4 * reach)) *
			   LeftByHidden(clouds, way) * (isShadowed ? LitBySun(place) : 1) *
			   (isClouded ? LeftByPlaced(g_Clamp, place, -sun.Direction) : 1);
		last = next;
	}
	return sun.Color * (sum * dust * HazePhase(dot(sun.Direction, -direction), DustGlow));
}

// The part of a ray inside a cone that opens from a lamp, looked at from the lamp. False: there is none.
bool ClipByCone(float3 from, float3 direction, float3 axis, float cosine, inout float first, inout float last)
{
	if (cosine <= 0)
		return true;
	const float up = dot(direction, axis), begin = dot(from, axis), squared = cosine * cosine;
	const float side = up * up - squared, a = abs(side) < 1e-9 ? 1e-9 : side, b = begin * up - squared * dot(from, direction);
	const float c = begin * begin - squared * dot(from, from), root = b * b - a * c;
	if (root > 0)
	{
		// Both ends of a square equation, each the way that loses no digits.
		const float sum = -(b + (b < 0 ? -1 : 1) * sqrt(root)), one = sum / a, other = c / sum;
		const float2 ways = float2(min(one, other), max(one, other));
		// Along the axis a ray stays inside from where it comes in, and across it it leaves again.
		if (a < 0)
		{
			first = max(first, ways.x);
			last = min(last, ways.y);
		}
		else if (up > 0)
			first = max(first, ways.y);
		else
			last = min(last, ways.x);
	}
	else if (a < 0)
		return false;
	return first < last && begin + up * (first + last) * 0.5 > 0; // The other half of the cone lies behind the lamp.
}

// Steps are as close together as the light is strong: each spans the same angle, as seen from the lamp (Kulla and Fajardo
// 2012). Then the fall-off with the distance needs not be computed, and it does not flicker close to the lamp.
float3 FromLamp(LightData lamp, float dust, float3 from, float3 direction, float end, float chance, Hidden clouds)
{
	const float3 seen = from - lamp.Position;
	const float middle = -dot(seen, direction), range = rsqrt(lamp.InverseRangeSquared);
	const float beside = dot(seen, seen) - middle * middle, inside = range * range - beside;
	if (inside <= 0)
		return 0;
	float first = max(middle - sqrt(inside), 0), last = min(middle + sqrt(inside), end);
	if (first >= last)
		return 0;
	if (lamp.Kind == LightIsSpot &&
		!ClipByCone(seen, direction, lamp.Direction, -lamp.ConeOffset / lamp.ConeScale, first, last))
		return 0;
	const float nearest = max(sqrt(max(beside, 0)), 0.05); // A lamp is no point.
	const float begin = atan((first - middle) / nearest), all = atan((last - middle) / nearest) - begin;
	const uint steps = 16;
	float sum = 0;
	for (uint i = 0; i < steps; i++)
	{
		const float way = middle + nearest * tan(begin + all * (i + chance) / steps);
		const float3 place = from + direction * way, between = place - lamp.Position;
		const float squared = max(dot(between, between), 1e-4);
		const float3 away = between / sqrt(squared);
		float strength = saturate(1 - Square(squared * lamp.InverseRangeSquared));
		if (lamp.Kind == LightIsSpot)
			strength *= Square(saturate(dot(away, lamp.Direction) * lamp.ConeScale + lamp.ConeOffset));
		if (strength > 0)
			sum += strength * HazePhase(dot(away, -direction), DustGlow) * LitByLamp(lamp, place) *
				   LeftByFog(from, direction, way) * LeftByHidden(clouds, way);
	}
	return lamp.Color * (dust * sum * all / (steps * nearest));
}

float LeftByCloudsRoughly(float3 place, float3 toLight)
{
	const float2 along = g_CloudShadow.Along;
	const float3 there = float3(dot(place.xz, along), place.y, along.x * place.z - along.y * place.x);
	float left = 1;
	for (uint i = 0; i < CloudLayers; i++)
	{
		const CloudLayerShadow clouds = g_CloudShadow.Layers[i];
		if (clouds.Top > clouds.Bottom && there.y < clouds.Top)
			left *= LeftWithin(clouds,
				g_CloudShadows.SampleLevel(g_Wrap, float3(WhereThrough(clouds, there, toLight), i), 0), there.y);
	}
	return left;
}

// What is missing from the haze that the picture has already, because clouds stand between it and the light.
float3 HazeInShadow(float3 from, float3 direction, float end, float chance, Hidden clouds)
{
	const float3 light = -g_Lights[g_CloudShadow.Sun].Direction, along = float3(g_CloudShadow.Along, 0);
	const float3 toLight = float3(dot(light.xz, along.xy), light.y, along.x * light.z - along.y * light.x);
	float top = g_CloudShadow.PlacedCount > 0 ? g_CloudShadow.PlacedTop : 0;
	for (uint layer = 0; layer < CloudLayers; layer++)
		top = max(top, g_CloudShadow.Layers[layer].Top);
	if (from.y > top && direction.y >= 0)
		return 0;
	const float toTop = direction.y > 0.001 ? (top - from.y) / direction.y : 1e9;
	const float airPerMetre = g_Frame.AirPerMetre * AirVolumeReach; // Kilometres of it.
	end = min(min(end, toTop), 100000);
	AirRay ray = BeginRay(EyeHeight + clamp(from.y * 0.001, 0.0, 20.0), AsHazeIsSeen(direction));
	const uint steps = 32;
	float3 missing = 0, all = 0;
	float last = 0;
	for (uint i = 0; i < steps; i++)
	{
		const float next = end * Square(float(i + 1) / steps), way = lerp(last, next, chance);
		const float3 before = ray.Light;
		GoOn(ray, next * airPerMetre);
		const float share = LeftByHidden(clouds, way);
		all += (ray.Light - before) * share;
		const float3 place = from + direction * way;
		const float lit = LeftByCloudsRoughly(place, toLight) * LeftByPlaced(g_Clamp, place, light);
		missing += (g_Push.IsMoon ? ray.FromMoon : ray.FromSun) * (share * (1 - lit));
		last = next;
	}
	// Never all of it, however much is asked for: the picture has a little less haze than this in some places.
	const float3 most = max(0.85 * all, 1e-9);
	return most * (1 - exp(-missing * g_Push.CloudShare / most)) * Soften(all, g_Moment.Brightest) / max(all, 1e-9);
}

[numthreads(8, 8, 1)] void SeeMain(uint3 at : SV_DispatchThreadID)
{
	uint2 size;
	g_Out.GetDimensions(size.x, size.y);
	if (any(at.xy >= size))
		return;
	const float3 from = g_Frame.CameraPosition, direction = DirectionThrough(g_Frame, (at.xy + 0.5) / size);
	const uint2 first = at.xy * 2;
	float farthest = 0;
	for (uint i = 0; i < 4; i++)
		farthest = max(farthest, g_Distances.Load(int3(first + uint2(i & 1, i >> 1), 0)));
	g_ReachOut[at.xy] = farthest;
	const float along = max(dot(direction, g_Frame.CameraForward), 1e-3), end = farthest / along, chance = Chance(at.xy);
	Hidden clouds = {1e30, 1};
	if (g_Push.CloudPixels > 0)
	{
		const int3 cloud = int3(at.xy * 2 / g_Push.CloudPixels, 0);
		clouds.From = g_CloudsAt.Load(cloud).y;
		clouds.Left = g_Clouds.Load(cloud).a;
	}
	float3 light = 0;
	for (uint j = 0; j < g_Push.LightCount; j++)
	{
		const ShaftLight shaft = g_Shafts[j];
		const LightData data = g_Lights[shaft.Light];
		if (data.Kind != LightIsSun)
			light += FromLamp(data, shaft.Dust, from, direction, end, chance, clouds);
		else
		{
			// Those of the sky are so large that one look has to do for all of the ray.
			const float left = int(shaft.Light) == g_CloudShadow.Sun
								   ? LeftByClouds(g_CloudShadow, g_CloudShadows, g_Wrap, from, -data.Direction)
								   : 1;
			light += left * FromSun(data, shaft, from, direction, end, along, chance, clouds);
		}
	}
	if (g_Push.CloudShare > 0)
	{
		// Fog lies over all of the haze, and there may be less of it before the sky.
		const float fog = FogBefore(from, direction, min(end, FogToSky), g_Frame.FogStart);
		light -= HazeInShadow(from, direction, end, chance, clouds) * g_Frame.SkyLight *
				 (1 - fog * (farthest < Nothing ? 1 : g_Frame.FogOnSky));
	}
	g_Out[at.xy] = float4(light, 1);
}

// Over just the sixteen pixels that have different numbers, as far as their rays go about as far.
[numthreads(8, 8, 1)] void BlurMain(uint3 at : SV_DispatchThreadID)
{
	uint2 size;
	g_Out.GetDimensions(size.x, size.y);
	if (any(at.xy >= size))
		return;
	const float reach = g_Reaches.Load(int3(at.xy, 0));
	float4 sum = 0;
	for (int i = 0; i < 16; i++)
	{
		const int2 texel = int2(at.xy) + int2(i & 3, i >> 2) - 1;
		if (any(texel < 0) || any(texel >= int2(size)))
			continue;
		const float apart = abs(g_Reaches.Load(int3(texel, 0)) - reach) / reach;
		sum += float4(g_Seen.Load(int3(texel, 0)).rgb, 1) * saturate(1.5 - apart * 10);
	}
	g_Out[at.xy] = float4(sum.rgb / sum.a, 1);
}

float4 LayPixel(ScreenVertex input) : SV_Target
{
	const float distance = g_Distances.Load(int3(input.Position.xy, 0));
	uint2 size;
	g_Seen.GetDimensions(size.x, size.y);
	const float2 at = input.Position.xy * 0.5 - 0.5;
	const int2 first = int2(floor(at));
	const float2 share = at - first;
	float4 sum = 0;
	float3 near = 0;
	float closest = 1e30, reached = distance;
	for (int i = 0; i < 4; i++) // Those of the four around it whose rays went about as far.
	{
		const int2 corner = int2(i & 1, i >> 1), texel = clamp(first + corner, 0, int2(size) - 1);
		const float reach = g_Reaches.Load(int3(texel, 0)), apart = abs(reach - distance) / distance;
		const float3 seen = g_Seen.Load(int3(texel, 0)).rgb;
		const float2 weights = lerp(1 - share, share, corner);
		sum += float4(seen, 1) * (weights.x * weights.y * saturate(1.5 - apart * 10));
		if (apart < closest)
		{
			closest = apart;
			near = seen;
			reached = reach;
		}
	}
	// Where none did: that of the closest, or as much of it as belongs to a shorter way.
	const float3 light = sum.a > 1e-3 ? sum.rgb / sum.a : near * saturate(distance / reached);
	return float4(light * g_Exposure[0].Used, 1);
}
