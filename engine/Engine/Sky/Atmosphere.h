#pragma once
// A sky from a place, a date and a time: sun, moon, stars, clouds and haze, and the light that comes from them.
// docs/ATMOSPHERE.md says how it is made.
#include "Engine/Math/Math.h"
#include "Engine/Reflect/Type.h"

namespace Engine
{

class World;

enum class CloudPattern : uint8_t // How thick clouds stand beside each other.
{
	Scattered,
	Rows,   // Along the wind.
	Waves,  // Across the wind.
	Cells,  // Close together, with thin gaps.
	Lenses, // Smooth ones, wide across the wind.
};
void Describe(EnumBuilder<CloudPattern>& type);

struct Atmosphere
{
	// When and where.
	double Time = 10;
	double Speed = 0;
	int Year = 2026;
	int Month = 6;
	int Day = 21;
	float Latitude = 45;
	float North = 0;

	// The air.
	float Air = 1;
	float Haze = 1;
	vec3 HazeColor{1.0f};
	float HazeGlow = 0.8f;
	float Ozone = 1;
	float Distance = 1;
	vec3 GroundColor{0.20f, 0.19f, 0.18f};

	// What stands in the sky.
	float SunIntensity = 4;
	float SunSize = 1;
	float MoonIntensity = 1;
	float MoonSize = 1;
	bool MoonFollowsDate = true;
	float MoonPhase = 0.5f;
	float MoonBehind = 180;
	float Stars = 1;
	float MilkyWay = 1;
	float HighClouds = 0.3f;

	// Thick clouds.
	float CloudCover = 0;
	float CloudHeight = 1200;
	float CloudThickness = 1400;
	float CloudDensity = 1;
	float CloudSize = 1;
	Engine::CloudPattern CloudPattern =
		Engine::CloudPattern::Scattered; // Its whole name, or GCC takes one for the other.
	float CloudDetail = 1;
	float CloudDetailSize = 1;
	float CloudAnvil = 0;
	// Others above them.
	float MidCloudCover = 0;
	float MidCloudHeight = 4000;
	float MidCloudThickness = 400;
	float MidCloudDensity = 1;
	float MidCloudSize = 1;
	Engine::CloudPattern MidCloudPattern = Engine::CloudPattern::Cells;
	float MidCloudDetail = 1;
	float WindSpeed = 8;
	float WindDirection = 0;
	float WindShear = 0;

	// The light on the scene.
	vec3 Color{1.0f};
	float Adaptation = 1;
	bool CastsShadows = true;
	float ShadowSoftness = 0.03f;
	float ShadowDistance = 100;
	float LightShafts = 0;

	bool operator==(const Atmosphere&) const = default;
};
void Describe(StructBuilder<Atmosphere>& type);

// Goes on by so many seconds of the game, at the atmosphere's speed. After midnight comes the next day.
void MoveClock(Atmosphere& atmosphere, double seconds);
void MoveClocks(World& world, double seconds); // Of all there are.

} // namespace Engine
