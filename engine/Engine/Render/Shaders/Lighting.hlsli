#pragma once
// Light that falls on a surface: suns and lamps with their shadows, and what comes from the sky.
#include "ProbeTypes.hlsli"
#include "Scene.hlsli"
#include "Surface.hlsli"

// The numbers go on where Scene.hlsli ends: NVRHI wants none twice in a pipeline, whatever the space.
StructuredBuffer<LightData> g_Lights : register(t3, space2); // First the suns.
StructuredBuffer<ClusterRange> g_Clusters : register(t4, space2);
StructuredBuffer<uint> g_ClusterLights : register(t5, space2);
StructuredBuffer<ShadowView> g_ShadowViews : register(t6, space2); // First the cascades of the sun.
Texture2DArray<float> g_SunShadows : register(t7, space2);
Texture2DArray<float> g_LampShadows : register(t8, space2);
Texture2D<float> g_Occlusion : register(t9, space2);
TextureCube<float4> g_SkyReflection : register(t10, space2);
TextureCube<float4> g_SkyDiffuse : register(t11, space2);
Texture2D<float2> g_ReflectionTable : register(t12, space2);
StructuredBuffer<ExposureState> g_Exposure : register(t13, space2);
TextureCube<float4> g_SkyPicture : register(t14, space2);
Texture3D<float4> g_AirLight : register(t15, space2); // What the haze before the camera adds,
Texture3D<float4> g_AirLeft : register(t16, space2);  // and how much comes through it.
StructuredBuffer<ProbeVolume> g_ProbeVolumes : register(t17, space2); // Light that bounces. The finest first.
StructuredBuffer<float4> g_ProbePlaces : register(t18, space2);
Texture2D<float4> g_ProbeLight : register(t19, space2);
Texture3D<float> g_ProbeSight : register(t34, space2); // No set of what is drawn may use the same number.
SamplerComparisonState g_ShadowSampler : register(s18, space2);
SamplerState g_Smooth : register(s19, space2);
Texture2D<float4> g_RayShadows : register(t35, space2); // How much of each light arrives, where that was traced,
Texture2D<float4> g_MoreRayShadows : register(t36, space2); // and of four more.
ConstantBuffer<CloudShadow> g_CloudShadow : register(b3, space2);
Texture2DArray<float> g_CloudShadows : register(t42, space2);
SamplerState g_CloudWrap : register(s20, space2);
StructuredBuffer<PlacedCloud> g_PlacedClouds : register(t43, space2); // Clouds that somebody has put somewhere.
StructuredBuffer<uint4> g_PlacedCells : register(t44, space2);
Texture3D<float4> g_PlacedLight : register(t45, space2);
Texture2D<float4> g_CloudsSeen : register(t46, space2); // In this picture, once what is solid in it has been drawn.
Texture2D<float4> g_CloudReaches : register(t47, space2);
// What a smooth surface mirrors is found by rays afterwards. For that it says how much it mirrors and how rough it is,
// which way it looks, and how far that turns from one pixel to the next.
[[vk::image_format("rgba16f")]] RWTexture2D<float4> g_MirroredOut : register(u0, space2);
[[vk::image_format("rgba16snorm")]] RWTexture2D<float4> g_MirrorNormalOut : register(u1, space2);
#include "CloudShadow.hlsli"
#include "Clusters.hlsli"
#include "Fog.hlsli"
#include "PlacedShadow.hlsli"
#include "Reflect.hlsli"
#include "SeenClouds.hlsli"

// 32 points spread evenly over a disk.
static const float2 DiskPoints[32] = {
	{0.12500, 0.00000}, {-0.15965, 0.14625}, {0.02444, -0.27844}, {0.20122, 0.26246},
	{-0.36927, -0.06532}, {0.34980, -0.22252}, {-0.11700, 0.43524}, {-0.22314, -0.42963},
	{0.48412, 0.17680}, {-0.50364, 0.20790}, {0.24279, -0.51882}, {0.17941, 0.57200},
	{-0.54076, -0.31338}, {0.63437, -0.13946}, {-0.38715, 0.55068}, {-0.08944, -0.69020},
	{0.54907, 0.46276}, {-0.73888, 0.03055}, {0.53896, -0.53633}, {-0.03606, 0.77979},
	{-0.51282, -0.61453}, {0.81236, 0.10930}, {-0.68831, 0.47891}, {0.18809, -0.83606},
	{0.43503, 0.75919}, {-0.85045, -0.27132}, {0.82610, -0.38168}, {-0.35789, 0.85516},
	{-0.31941, -0.88803}, {0.84991, 0.44669}, {-0.94403, 0.24884}, {0.53660, -0.83453}};

// How much of the light arrives, 0 to 1: the average of a disk around the place, whose radius is in texture coordinates.
float SampleShadow(Texture2DArray<float> map, float3 at, uint slice, float radius)
{
	float sum = 0;
	[unroll] for (uint i = 0; i < 32; i++)
		sum += map.SampleCmpLevelZero(g_ShadowSampler, float3(at.xy + DiskPoints[i] * radius, slice), at.z);
	return sum / 32;
}

// Which part of a surface is lit is only known as exactly as a texel is large. So the place that is asked about is moved off
// the surface by as much, the more the flatter the light falls.
float3 LiftOffSurface(float3 position, float3 normal, float3 towardLight, float texel, float radiusInTexels)
{
	const float cosine = saturate(dot(normal, towardLight));
	const float sine = sqrt(saturate(1 - cosine * cosine));
	return position + (normal * sine * (radiusInTexels + 1) + towardLight * 1.5) * texel;
}

float RadiusInTexels(float softness, float texel)
{
	return clamp(softness / texel, 1.5, 8.0); // More would show the single points.
}

float SunShadow(LightData light, float3 position, float3 normal, float depth)
{
	const float3 toward = -light.Direction;
	float shadow = 1;
	float weight = 1; // What is left for the next cascade.
	for (uint cascade = 0; cascade < CascadeCount && weight > 0; cascade++)
	{
		const ShadowView view = g_ShadowViews[cascade];
		const float radius = RadiusInTexels(light.ShadowSoftness, view.TexelSize);
		const float3 lifted = LiftOffSurface(position, normal, toward, view.TexelSize, radius);
		const float3 at = mul(view.ShadowFromWorld, float4(lifted, 1)).xyz;
		const float3 fromMiddle = abs(at - 0.5) * 2 + float3(radius.xx * 2 * g_Frame.SunShadowTexel, 0);
		const float edge = max(max(fromMiddle.x, fromMiddle.y), fromMiddle.z);
		if (edge >= 1)
			continue;
		// Near its edge a cascade fades into the next one, so that no line is seen where they meet.
		const float part = cascade + 1 == CascadeCount ? 1.0 : saturate((1 - edge) * 10);
		shadow -= weight * part * (1 - SampleShadow(g_SunShadows, at, cascade, radius * g_Frame.SunShadowTexel));
		weight *= 1 - part;
	}
	const float fade = saturate((depth / g_Frame.ShadowDistance - 0.9) * 10);
	return lerp(shadow, 1, fade);
}

float LampShadow(LightData light, float3 position, float3 normal, float3 toward, float distance)
{
	uint slice = light.FirstShadow;
	float along = distance;
	if (light.Kind == LightIsPoint) // The side of a cube: +X, -X, +Y, -Y, +Z, -Z.
	{
		const float3 from = -toward * distance, size = abs(from);
		const uint axis = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
		slice += axis * 2 + (from[axis] < 0 ? 1 : 0);
		along = size[axis];
	}
	const ShadowView view = g_ShadowViews[slice];
	const float texel = view.TexelSize * along;
	const float radius = RadiusInTexels(light.ShadowSoftness, texel);
	const float4 at = mul(view.ShadowFromWorld, float4(LiftOffSurface(position, normal, toward, texel, radius), 1));
	if (at.w <= 0)
		return 1;
	return SampleShadow(g_LampShadows, at.xyz / at.w, slice - CascadeCount, radius * g_Frame.LampShadowTexel);
}

// How much of a light arrives, for those whose shadows were traced.
float TracedShadow(LightData light, float2 pixel)
{
	const uint which = light.RayShadow - 1;
	const int3 at = int3(pixel, 0);
	return which < 4 ? g_RayShadows.Load(at)[which] : g_MoreRayShadows.Load(at)[which - 4];
}

float3 LightFrom(LightData light, Surface surface, Reflection reflection, float3 position, float2 pixel, bool isSolid)
{
	const float3 between = light.Position - position;
	const float squared = max(dot(between, between), 1e-4);
	const float distance = sqrt(squared);
	const float3 toward = between / distance;
	const float end = saturate(1 - Square(squared * light.InverseRangeSquared));
	float strength = end / squared;
	if (light.Kind == LightIsSpot)
		strength *= Square(saturate(dot(-toward, light.Direction) * light.ConeScale + light.ConeOffset));
	if (strength <= 0 || dot(surface.Normal, toward) <= 0)
		return 0;
	if (isSolid && light.RayShadow > 0)
		strength *= TracedShadow(light, pixel);
	else if (light.FirstShadow >= 0)
		strength *= LampShadow(light, position, surface.FlatNormal, toward, distance);
	return light.Color * strength * Reflect(surface, reflection, toward);
}

// The haze of an atmosphere, as far as there is one.
float3 SeeThroughHaze(float3 light, float distance, float2 pixel, float exposure, out float3 left)
{
	left = 1;
	if (g_Frame.AirPerMetre <= 0)
		return light;
	// Slices lie farther and farther apart, and each has what there is up to its end.
	const float slice = sqrt(max(distance, 0) * g_Frame.AirPerMetre) * AirVolumeSize;
	const float3 at = float3(pixel * g_Frame.PixelSize, (slice - 0.5) / AirVolumeSize);
	left = g_AirLeft.SampleLevel(g_Smooth, at, 0).rgb;
	float3 added = g_AirLight.SampleLevel(g_Smooth, at, 0).rgb;
	if (slice < 1) // Before the end of the first: as much of it as fog gives on that way.
	{
		const float3 all = left;
		left = pow(all, slice * slice);
		added *= (1 - left) / max(1 - all, 1e-6);
	}
	return light * left + added * g_Frame.SkyLight * exposure;
}

// A surface as it is seen through the air before it. Both kinds of light are multiplied with the exposure already. `left`:
// how much comes through.
float3 SeeThroughAir(float3 light, float3 position, float2 pixel, float exposure, out float3 left)
{
	const float3 way = position - g_Frame.CameraPosition;
	const float distance = g_Frame.IsOrthographic ? dot(way, g_Frame.CameraForward) : length(way);
	light = SeeThroughHaze(light, distance, pixel, exposure, left);
	if (g_Frame.FogDensity <= 0)
		return light;
	const float3 direction = g_Frame.IsOrthographic ? g_Frame.CameraForward : way / max(distance, 1e-6);
	const float hidden = FogBefore(position - direction * distance, direction, distance, g_Frame.FogStart);
	left *= 1 - hidden;
	return lerp(light, g_Frame.FogLight * exposure, hidden);
}

float3 SeeThroughAir(float3 light, float3 position, float2 pixel, float exposure)
{
	float3 left;
	return SeeThroughAir(light, position, pixel, exposure, left);
}

// The pixel of something that one sees through, `position` in the world: thick clouds hide it, though they are in the picture
// before it is. As much as it covers of them there comes back with it.
float4 BehindClouds(float4 shown, float3 position, float2 pixel)
{
	if (g_Frame.CloudPixels == 0)
		return shown;
	const float3 way = position - g_Frame.CameraPosition;
	const float distance = dot(way, g_Frame.CameraForward);
	const float4 clouds = CloudsBefore(
		g_CloudsSeen, g_CloudReaches, g_Frame.CloudPixels, pixel, g_Frame.IsOrthographic ? distance : length(way), distance);
	return float4(shown.rgb * clouds.a + clouds.rgb * shown.a, shown.a);
}

// Everything that comes from the surface to the eye. `isSolid`: it is what the pixel shows, and nothing is seen through it:
// then its shadows may have been traced. `mirrored`: how much of the light that rays find where it looks belongs to that,
// and is not in it yet.
float3 Shade(Surface surface, float3 position, float2 pixel, float screenOcclusion, bool isSolid, out float3 mirrored)
{
	const float depth = dot(position - g_Frame.CameraPosition, g_Frame.CameraForward);
	const float3 toEye =
		g_Frame.IsOrthographic ? -g_Frame.CameraForward : normalize(g_Frame.CameraPosition - position);
	const Reflection reflection = GetReflection(surface, toEye);
	const float traced = isSolid && g_Frame.TracesMirrors ? ShareOfRays(surface.Roughness) : 0;
	float3 light =
		surface.Emission + LightFromSky(surface, reflection, position, screenOcclusion, traced, mirrored);

	for (uint i = 0; i < g_Frame.SunCount; i++)
	{
		const LightData sun = g_Lights[i];
		float3 strength = sun.Color;
		if (dot(surface.Normal, -sun.Direction) <= 0)
			continue;
		if (isSolid && sun.RayShadow > 0)
			strength *= TracedShadow(sun, pixel);
		else if (int(i) == g_Frame.ShadowedSun)
			strength *= SunShadow(sun, position, surface.FlatNormal, depth);
		if (int(i) == g_CloudShadow.Sun)
			strength *= LeftByClouds(g_CloudShadow, g_CloudShadows, g_CloudWrap, position, -sun.Direction) *
						LeftByPlaced(g_Smooth, position, -sun.Direction);
		light += strength * Reflect(surface, reflection, -sun.Direction);
	}

	const ClusterRange range = g_Clusters[ClusterAt(pixel, depth)];
	for (uint j = 0; j < range.Count; j++)
		light +=
			LightFrom(g_Lights[g_ClusterLights[range.First + j]], surface, reflection, position, pixel, isSolid);
	return light;
}

// Of what is not solid.
float3 Shade(Surface surface, float3 position, float2 pixel)
{
	float3 mirrored;
	return Shade(surface, position, pixel, 1, false, mirrored);
}
