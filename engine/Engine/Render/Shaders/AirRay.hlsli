#pragma once
// Follows a ray through the air. Whoever includes this has declared before where g_Moment, g_Through, g_Scattered and
// g_Clamp are bound.
#include "AirTables.hlsli"

// The light of sun and moon that is scattered along a ray, step by step.
struct AirRay
{
	float Radius; // Where it begins.
	float3 Direction;
	float CosineOfSun;
	float CosineOfMoon;
	float2 RayleighPhases; // Of the sun and of the moon.
	float2 HazePhases;
	float3 Light;
	float3 FromSun; // What the last step added of light that came straight from the sun, and from the moon.
	float3 FromMoon;
	float3 Left; // How much of what is behind comes through.
	float Way;
};

AirRay BeginRay(float height, float3 direction)
{
	AirRay ray;
	ray.Radius = GroundRadius + height;
	ray.Direction = direction;
	ray.CosineOfSun = dot(direction, g_Moment.ToSun);
	ray.CosineOfMoon = dot(direction, g_Moment.ToMoon);
	ray.RayleighPhases = float2(RayleighPhase(ray.CosineOfSun), RayleighPhase(ray.CosineOfMoon));
	const float glow = g_Moment.Air.HazeGlow;
	ray.HazePhases = float2(HazePhase(ray.CosineOfSun, glow), HazePhase(ray.CosineOfMoon, glow));
	ray.Light = ray.FromSun = ray.FromMoon = 0;
	ray.Left = 1;
	ray.Way = 0;
	return ray;
}

void GoOn(inout AirRay ray, float next)
{
	const float way = (ray.Way + next) * 0.5, there = RadiusAfter(ray.Radius, ray.Direction.y, way);
	const float height = max(there - GroundRadius, 0);
	const AirHere air = AirAt(g_Moment.Air, height);
	const float3 kept = exp(-air.Loss * (next - ray.Way)), all = air.Rayleigh + air.Haze;
	const float sunUp = (ray.Radius * g_Moment.ToSun.y + way * ray.CosineOfSun) / there;
	const float moonUp = (ray.Radius * g_Moment.ToMoon.y + way * ray.CosineOfMoon) / there;
	const float3 straightFromSun = LightThrough(g_Through, g_Clamp, height, sunUp) *
								   (air.Rayleigh * ray.RayleighPhases.x + air.Haze * ray.HazePhases.x);
	const float3 straightFromMoon = LightThrough(g_Through, g_Clamp, height, moonUp) *
									(air.Rayleigh * ray.RayleighPhases.y + air.Haze * ray.HazePhases.y);
	const float3 fromSun = straightFromSun + LightScattered(g_Scattered, g_Clamp, height, sunUp) * all;
	const float3 fromMoon = straightFromMoon + LightScattered(g_Scattered, g_Clamp, height, moonUp) * all;
	const float3 share = ray.Left * (1 - kept) / air.Loss;
	ray.Light += share * (g_Moment.SunLight * fromSun + g_Moment.MoonLight * fromMoon);
	ray.FromSun = share * g_Moment.SunLight * straightFromSun;
	ray.FromMoon = share * g_Moment.MoonLight * straightFromMoon;
	ray.Left *= kept;
	ray.Way = next;
}
