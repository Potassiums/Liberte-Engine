#include "Render/PathTracer.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <random>
#include <thread>
#include <vector>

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

// --- wide lights and metal ---

// In place of random numbers: those of all rays of a pixel lie evenly over what each of them decides, so that a few
// hundred rays leave no noise that one could take for a mistake of the picture's.
struct Spread
{
	static constexpr std::array<int, 16> Primes{2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53};
	std::array<double, 16> Shift; // Of this pixel.
	uint32_t Ray = 0;
	size_t Asked = 0;
	float operator()()
	{
		const size_t which = Asked++ % Primes.size();
		const double at = Shift[which] + Ray * std::sqrt(double(Primes[which]));
		return std::min(static_cast<float>(at - std::floor(at)), 0.999999f);
	}
};

vec3 Beside(vec3 toward, Spread& random) // Any way that is upright on that one.
{
	const vec3 side = glm::normalize(glm::cross(toward, std::abs(toward.x) > 0.5f ? vec3(0, 1, 0) : vec3(1, 0, 0)));
	const float turn = 2 * s_Pi * random();
	return side * std::cos(turn) + glm::cross(toward, side) * std::sin(turn);
}

vec3 OnDisc(vec3 toward, float radius, Spread& random) // Around the end of a way of length 1.
{
	const float away = radius * std::sqrt(random());
	return toward + Beside(toward, random) * away;
}

float HidesEachOther(
	float in, float away, float alpha) // Smith's share of the facets that light finds and that are seen.
{
	const float a = alpha * alpha;
	return 2 * in * away / (away * std::sqrt(a + (1 - a) * in * in) + in * std::sqrt(a + (1 - a) * away * away));
}

vec3 SentBackByMetal(const TracedBox& box, vec3 normal, vec3 toward, vec3 eye)
{
	const float alpha = std::max(box.Metal * box.Metal, 1e-3f), a = alpha * alpha;
	const vec3 half = glm::normalize(toward + eye);
	const float in = std::max(glm::dot(normal, toward), 1e-4f), away = std::max(glm::dot(normal, eye), 1e-4f);
	const float tilt = std::min(glm::dot(glm::cross(normal, half), glm::cross(normal, half)), 1.0f);
	const float spread = a * (1 - tilt) + tilt; // Not 1 less nearly 1, which may be 0.
	const vec3 mirrored = box.Color + (1.0f - box.Color) * std::pow(1 - std::max(glm::dot(eye, half), 0.0f), 5.0f);
	return mirrored * (a / (s_Pi * spread * spread) * HidesEachOther(in, away, alpha) / (4 * in * away));
}

vec3 FromWideLamps(const TracedRoom& room, const TracedBox& box, vec3 at, vec3 normal, vec3 eye, Spread& random)
{
	vec3 light(0);
	const auto add = [&](vec3 toward, float distance, float radius, vec3 arriving)
	{
		const float cosine = glm::dot(normal, toward);
		if (cosine <= 0 || arriving == vec3(0))
			return;
		const vec3 way = OnDisc(toward, radius, random);
		if (!Nearest(room, at, glm::normalize(way), distance * glm::length(way)).Box)
			light +=
				arriving * cosine *
				(box.Metal >= 0 ? SentBackByMetal(box, normal, toward, eye) : SentBack(box.Color, normal, toward, eye));
	};
	for (const TracedLamp& lamp : room.Lamps)
	{
		const vec3 way = lamp.Position - at;
		const float distance = glm::length(way);
		add(way / distance, distance, lamp.Width / 2 / distance, lamp.Color / (distance * distance));
	}
	add(glm::normalize(room.ToSun), s_Far, std::tan(room.SunWidth / 2), room.Sun);
	return light;
}

vec3 Straight(const TracedRoom& room, vec3 from, vec3 direction, Spread& random)
{
	vec3 light(0), share(1);
	for (int bounce = 0; bounce < 2; bounce++)
	{
		const Found found = Nearest(room, from, direction, s_Far);
		if (!found.Box)
			return light + share * room.Sky;
		const TracedBox& box = *found.Box;
		const vec3 at = from + direction * found.Distance + found.Normal * 1e-4f, eye = -direction;
		light += share * (box.Emission + FromWideLamps(room, box, at, found.Normal, eye, random));
		if (box.Metal < 0)
			return light;
		// One of the facets, as many as there are of each.
		const float alpha = std::max(box.Metal * box.Metal, 1e-3f), chance = random();
		const float up = std::sqrt((1 - chance) / (1 + (alpha * alpha - 1) * chance));
		const vec3 facet =
			glm::normalize(found.Normal * up + Beside(found.Normal, random) * std::sqrt(std::max(1 - up * up, 0.0f)));
		const float seen = glm::dot(eye, facet);
		const vec3 next = 2 * seen * facet - eye;
		const float in = glm::dot(found.Normal, next), away = std::max(glm::dot(found.Normal, eye), 1e-4f);
		if (seen <= 0 || in <= 0)
			return light;
		share *= (box.Color + (1.0f - box.Color) * std::pow(1 - seen, 5.0f)) *
				 (HidesEachOther(in, away, alpha) * seen / (away * up));
		from = at;
		direction = next;
	}
	return light;
}

template <class Trace>
void ForAll(size_t count, Trace&& trace) // On a few threads, and always the same.
{
	std::atomic<size_t> next = 0;
	std::vector<std::jthread> threads;
	for (int i = 0; i < 4; i++)
		threads.emplace_back(
			[&]
			{
				for (size_t number = next++; number < count; number = next++)
				{
					Random random{std::mt19937(static_cast<uint32_t>(number) + 1)};
					trace(number, random);
				}
			});
}

} // namespace

std::vector<vec3> TraceStraight(const TracedRoom& room, vec3 eye, const std::vector<vec3>& directions, uint32_t rays)
{
	std::vector<vec3> out(directions.size());
	ForAll(directions.size(),
		[&](size_t i, Random& random)
		{
			glm::dvec3 sum(0);
			Spread spread;
			for (double& shift : spread.Shift)
				shift = random();
			for (spread.Ray = 0; spread.Ray < rays; spread.Ray++)
			{
				spread.Asked = 0;
				sum += Straight(room, eye, directions[i], spread);
			}
			out[i] = vec3(sum / double(rays));
		});
	return out;
}

std::vector<TracedLight> TracePaths(
	const TracedRoom& room, vec3 eye, const std::vector<vec3>& directions, uint32_t paths)
{
	std::vector<TracedLight> out(directions.size());
	ForAll(directions.size(),
		[&](size_t i, Random& random)
		{
			glm::dvec3 straight(0), bounced(0);
			for (uint32_t path = 0; path < paths; path++)
			{
				const TracedLight light = Path(room, eye, directions[i], random);
				straight += light.Straight;
				bounced += light.Bounced;
			}
			out[i] = {vec3(straight / double(paths)), vec3(bounced / double(paths))};
		});
	return out;
}

} // namespace Tests
