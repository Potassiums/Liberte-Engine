#include "Engine/Terrain/Generate.h"

#include "Engine/Core/Parallel.h"
#include "Engine/Terrain/Brush.h"

#include <algorithm>
#include <cmath>

namespace Engine
{

namespace
{

// Each octave is turned against the one before, so that the squares they are made on never lie on each other. A turn
// by about 37 degrees, in numbers that need no rounding by the maker of some library.
constexpr float s_TurnAlong = 0.8f, s_TurnAcross = 0.6f;
vec2 TurnedAndHalved(vec2 place)
{
	return {2 * (s_TurnAlong * place.x + s_TurnAcross * place.y), 2 * (s_TurnAlong * place.y - s_TurnAcross * place.x)};
}

uint32_t HashCorner(uint32_t x, uint32_t z, uint32_t seed)
{
	uint32_t hash = x * 0x8da6b343u ^ z * 0xd8163841u ^ seed * 0xcb1ab31fu;
	hash = (hash ^ hash >> 16) * 0x7feb352du;
	hash = (hash ^ hash >> 15) * 0x846ca68bu;
	return hash ^ hash >> 16;
}

// Which way the ground rises at a corner of the noise's squares.
vec2 RiseAt(uint32_t x, uint32_t z, uint32_t seed)
{
	const uint32_t hash = HashCorner(x, z, seed);
	const auto part = [](uint32_t bits) { return static_cast<float>(static_cast<int>(bits) - 32768) * (1.0f / 32768); };
	return {part(hash & 0xffffu), part(hash >> 16)};
}

// Its noise mostly stays below this, so with it hills reach about 1.
constexpr float s_NoiseHeight = 1.6f;

// The land of GroundHills at a place in lengths of its Scale. `octaves`: how many times it gets smaller hills.
float HillsAt(vec2 place, const GroundHills& hills, int octaves)
{
	const uint32_t seed = static_cast<uint32_t>(hills.Seed) * 64;
	// Shifting the places by noise bends the hills, which would all look alike otherwise.
	constexpr float Bend = 0.7f;
	const vec2 calm = place * 0.7f;
	place.x += Bend * NoiseAt(calm + vec2(3.1f, 7.7f), seed + 62).Height;
	place.y += Bend * NoiseAt(calm + vec2(5.3f, 1.9f), seed + 63).Height;

	const float gain = 0.25f + 0.35f * hills.Roughness;
	float sum = 0, height = 1, steepness = 1, share = 1;
	vec2 slope(0), turn(1, 0); // How the present octave is turned against the first.
	for (int octave = 0; octave < octaves; octave++)
	{
		NoisePoint noise = NoiseAt(place, seed + static_cast<uint32_t>(octave));
		noise.Height *= s_NoiseHeight;
		noise.Slope *= s_NoiseHeight;
		slope.x += steepness * (turn.x * noise.Slope.x - turn.y * noise.Slope.y);
		slope.y += steepness * (turn.y * noise.Slope.x + turn.x * noise.Slope.y);
		// Crests lie where the noise goes through 0. They are rounded a little: a cell cannot show an edge anyway.
		constexpr float Edge = 0.02f;
		const float crest = 1 - 2.2f * (std::sqrt(noise.Height * noise.Height + Edge * Edge) - Edge);
		const float land = noise.Height + (crest - noise.Height) * hills.Ridges;
		// Slopes carry fewer small bumps than what is flat or on top, as if rain had run down there.
		sum += height * share * land / (1 + 0.35f * (slope.x * slope.x + slope.y * slope.y));
		if (octave == 1) // From here on it is about details, of which valleys have hardly any.
		{
			const float level = std::clamp(sum * 0.5f + 0.5f, 0.0f, 1.0f);
			share = 0.1f + 0.9f * (level * level * (3 - 2 * level));
		}
		place = TurnedAndHalved(place);
		turn = {turn.x * s_TurnAlong - turn.y * s_TurnAcross, turn.y * s_TurnAlong + turn.x * s_TurnAcross};
		height *= gain;
		steepness *= 2 * gain;
	}
	return sum;
}

} // namespace

uint32_t HashCell(ivec2 cell, uint32_t seed)
{
	return HashCorner(static_cast<uint32_t>(cell.x), static_cast<uint32_t>(cell.y), seed);
}

NoisePoint NoiseAt(vec2 place, uint32_t seed)
{
	const vec2 corner = glm::floor(place), at = place - corner;
	// By way of 64 bits, because a place may be anywhere.
	const auto x = static_cast<uint32_t>(static_cast<int64_t>(corner.x));
	const auto z = static_cast<uint32_t>(static_cast<int64_t>(corner.y));
	const vec2 r00 = RiseAt(x, z, seed), r10 = RiseAt(x + 1, z, seed), r01 = RiseAt(x, z + 1, seed),
			   r11 = RiseAt(x + 1, z + 1, seed);
	const float h00 = r00.x * at.x + r00.y * at.y, h10 = r10.x * (at.x - 1) + r10.y * at.y,
				h01 = r01.x * at.x + r01.y * (at.y - 1), h11 = r11.x * (at.x - 1) + r11.y * (at.y - 1);
	const vec2 mix = at * at * at * (at * (at * 6.0f - 15.0f) + 10.0f);
	const vec2 mixSlope = 30.0f * at * at * (at * (at - 2.0f) + 1.0f);
	const float alongX = h10 - h00, alongZ = h01 - h00, both = h00 - h10 - h01 + h11;
	NoisePoint point;
	point.Height = h00 + mix.x * alongX + mix.y * alongZ + mix.x * mix.y * both;
	point.Slope = r00 + mix.x * (r10 - r00) + mix.y * (r01 - r00) + mix.x * mix.y * (r00 - r10 - r01 + r11) +
				  mixSlope * vec2(alongX + mix.y * both, alongZ + mix.x * both);
	return point;
}

float BumpsAt(vec2 place, uint32_t seed, float finest)
{
	constexpr int Most = 4;
	float sum = 0, height = s_NoiseHeight, width = 1;
	for (uint32_t octave = 0; octave == 0 || (octave < Most && width >= finest); octave++)
	{
		sum += height * NoiseAt(place, seed * 64 + octave).Height;
		place = TurnedAndHalved(place);
		height *= 0.5f;
		width *= 0.5f;
	}
	return sum;
}

Ground Generate(const PlacedGround& ground, const GroundHills& hills)
{
	const ivec2 last = ground.Cells->Cells();
	const GroundScale scale(ground);
	if (!(hills.Scale > 0) || !std::isfinite(hills.Scale) || !std::isfinite(hills.Height))
		return *ground.Cells;
	// What is narrower than two cells could not be shown.
	const float cell = std::max(scale.CellSize().x, scale.CellSize().y);
	int octaves = 1;
	for (float width = hills.Scale * 0.5f; width > 2 * cell && octaves < 12; width *= 0.5f)
		octaves++;

	// Around the entity: so it does not matter where that stands, nor what was added at the sides.
	const vec2 middle(ground.Cells->Origin());
	const auto across = static_cast<size_t>(last.x) + 1;
	std::vector<float> land(across * (static_cast<size_t>(last.y) + 1));
	std::vector<HeightSpan> spans(static_cast<size_t>(last.y) + 1);
	ForEachInParallel(spans.size(),
		[&](size_t z)
		{
			for (size_t x = 0; x < across; x++)
			{
				const vec2 place = scale.ToMetres(vec2(x, z) - middle) / hills.Scale;
				const float height = HillsAt(place, hills, octaves);
				land[z * across + x] = height;
				spans[z].Add(height);
			}
		});
	HeightSpan whole;
	for (const HeightSpan& span : spans)
		whole.Add(span);
	const float range = whole.Highest - whole.Lowest;

	return ground.Cells->WithHeights(ivec2(0), last,
		[&](ivec2 corner, float before)
		{
			const float at = land[static_cast<size_t>(corner.y) * across + static_cast<size_t>(corner.x)];
			const float share = range > 0 ? (at - whole.Lowest) / range : 0;
			// Wide valleys and steep tops, instead of as much of the one as of the other.
			const float height = scale.ToHeight(share * (0.3f + 0.7f * share) * hills.Height);
			return hills.Adds ? before + height : height;
		});
}

} // namespace Engine
