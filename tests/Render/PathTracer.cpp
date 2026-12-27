#include "Render/PathTracer.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <random>
#include <thread>

namespace Tests
{

using Engine::vec3;

namespace
{

constexpr float s_Pi = 3.14159265358979f;
constexpr float s_Far = std::numeric_limits<float>::infinity();

struct Found
{
	const TracedBox* Box = nullptr;
	float Distance = s_Far;
	vec3 Normal{0.0f};
};

Found Nearest(const TracedRoom& room, vec3 from, vec3 direction, float longest)
{
	Found found;
	found.Distance = longest;
	for (const TracedBox& box : room.Boxes)
	{
		float in = -s_Far, out = s_Far;
		int side = 0;
		bool misses = false;
		for (int axis = 0; axis < 3 && !misses; axis++)
		{
			if (direction[axis] == 0)
			{
				misses = from[axis] < box.Min[axis] || from[axis] > box.Max[axis];
				continue;
			}
			float first = (box.Min[axis] - from[axis]) / direction[axis];
			float second = (box.Max[axis] - from[axis]) / direction[axis];
			if (first > second)
				std::swap(first, second);
			if (first > in)
			{
				in = first;
				side = axis;
			}
			out = std::min(out, second);
		}
		if (misses || in > out || in <= 1e-5f || in >= found.Distance)
			continue;
		found = {&box, in, vec3(0)};
		found.Normal[side] = direction[side] > 0 ? -1.0f : 1.0f;
	}
	return found;
}

// Of light from `toward` how much goes to `eye`, for each unit that arrives: a matt ground under a rough, clear surface
// that mirrors 4 % of what falls straight on it.
vec3 SentBack(vec3 color, vec3 normal, vec3 toward, vec3 eye)
{
	const vec3 half = glm::normalize(toward + eye);
	const float grazing = 1 - std::max(glm::dot(eye, half), 0.0f);
	const float mirrored = 0.04f + 0.96f * grazing * grazing * grazing * grazing * grazing;
	// Of roughness 1 the small facets face everywhere alike, and hide each other as Smith says.
	const float in = std::max(glm::dot(normal, toward), 1e-4f), away = std::max(glm::dot(normal, eye), 1e-4f);
	const float facets = 1 / s_Pi / (2 * (in + away));
	return color / s_Pi * (1 - mirrored) + vec3(mirrored * facets);
}

struct Random
{
	std::mt19937 Engine;
	float operator()() { return std::uniform_real_distribution<float>(0, 1)(Engine); }
};

vec3 AroundNormal(vec3 normal, Random& random) // The more straight up, the likelier.
{
	const float turn = 2 * s_Pi * random(), squared = random();
	const vec3 side = std::abs(normal.x) > 0.5f ? vec3(0, 1, 0) : vec3(1, 0, 0);
	const vec3 other = glm::cross(normal, side);
	return glm::normalize(side * (std::sqrt(squared) * std::cos(turn)) + other * (std::sqrt(squared) * std::sin(turn)) +
						  normal * std::sqrt(1 - squared));
}

vec3 FromLamps(const TracedRoom& room, const TracedBox& box, vec3 at, vec3 normal, vec3 eye)
{
	vec3 light(0);
	const auto add = [&](vec3 toward, float distance, vec3 arriving)
	{
		const float cosine = glm::dot(normal, toward);
		if (cosine > 0 && arriving != vec3(0) && !Nearest(room, at, toward, distance).Box)
			light += arriving * cosine * SentBack(box.Color, normal, toward, eye);
	};
	for (const TracedLamp& lamp : room.Lamps)
	{
		const vec3 way = lamp.Position - at;
		const float distance = glm::length(way);
		add(way / distance, distance, lamp.Color / (distance * distance));
	}
	add(glm::normalize(room.ToSun), s_Far, room.Sun);
	return light;
}

TracedLight Path(const TracedRoom& room, vec3 from, vec3 direction, Random& random)
{
	TracedLight light;
	vec3 share(1);
	for (int bounce = 0; bounce < 64; bounce++)
	{
		const Found found = Nearest(room, from, direction, s_Far);
		vec3& into = bounce == 0 ? light.Straight : light.Bounced;
		if (!found.Box)
		{
			into += share * room.Sky;
			break;
		}
		const vec3 at = from + direction * found.Distance + found.Normal * 1e-4f;
		into += share * (found.Box->Emission + FromLamps(room, *found.Box, at, found.Normal, -direction));
		const vec3 next = AroundNormal(found.Normal, random);
		share *= SentBack(found.Box->Color, found.Normal, next, -direction) * s_Pi;
		if (bounce > 3) // Paths that hardly matter any more end by chance, and those that go on count for them.
		{
			const float goesOn = std::min(std::max({share.x, share.y, share.z}), 0.95f);
			if (random() >= goesOn)
				break;
			share /= goesOn;
		}
		from = at;
		direction = next;
	}
	return light;
}

} // namespace

std::vector<TracedLight> TracePaths(
	const TracedRoom& room, vec3 eye, const std::vector<vec3>& directions, uint32_t paths)
{
	std::vector<TracedLight> out(directions.size());
	std::atomic<size_t> next = 0;
	const auto work = [&]
	{
		for (size_t i = next++; i < directions.size(); i = next++)
		{
			Random random{std::mt19937(static_cast<uint32_t>(i) + 1)};
			glm::dvec3 straight(0), bounced(0);
			for (uint32_t path = 0; path < paths; path++)
			{
				const TracedLight light = Path(room, eye, directions[i], random);
				straight += light.Straight;
				bounced += light.Bounced;
			}
			out[i] = {vec3(straight / double(paths)), vec3(bounced / double(paths))};
		}
	};
	std::vector<std::jthread> threads;
	for (int i = 0; i < 4; i++)
		threads.emplace_back(work);
	threads.clear();
	return out;
}

} // namespace Tests
