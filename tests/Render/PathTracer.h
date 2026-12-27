#pragma once
// A slow and simple path tracer that says what light does in a room of boxes. What the engine draws is checked against
// it, so it shares nothing with the engine but the numbers that describe the scene.
#include "Engine/Math/Math.h"

#include <cstdint>
#include <vector>

namespace Tests
{

struct TracedBox // Solid, with its sides along the axes.
{
	Engine::vec3 Min{0.0f};
	Engine::vec3 Max{1.0f};
	Engine::vec3 Color{0.75f}; // Of a rough material that is no metal.
	Engine::vec3 Emission{0.0f};
};

struct TracedLamp // Shines in all directions, from a point.
{
	Engine::vec3 Position{0.0f};
	Engine::vec3 Color{1.0f}; // Candela.
};

struct TracedRoom
{
	std::vector<TracedBox> Boxes;
	std::vector<TracedLamp> Lamps;
	Engine::vec3 ToSun{0.0f, 1.0f, 0.0f};
	Engine::vec3 Sun{0.0f}; // Lux.
	Engine::vec3 Sky{0.0f}; // The same from everywhere.
};

struct TracedLight
{
	Engine::vec3 Straight{0.0f}; // From lamps, sun and what glows itself, sent back once.
	Engine::vec3 Bounced{0.0f};  // All other light, that of the sky included.
};

// What an eye at this place sees in each of these directions: the average of so many paths.
std::vector<TracedLight> TracePaths(
	const TracedRoom& room, Engine::vec3 eye, const std::vector<Engine::vec3>& directions, uint32_t paths);

} // namespace Tests
