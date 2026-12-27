#include "Engine/Terrain/HeightGrid.h"

#include <algorithm>
#include <cmath>

namespace Engine
{

namespace
{

constexpr float s_Unknown = std::numeric_limits<float>::quiet_NaN();

// What a height in the world is where a ground lies turned, tilted, mirrored or stretched.
struct Standing
{
	explicit Standing(const PlacedGround& ground)
		: World(ground.WorldFromCells),
		  Up(World[1])
	{
	}

	bool IsWall() const { return !(std::abs(Up.y) > 1e-4f * glm::length(Up)); }
	vec3 FootOf(ivec2 corner) const { return vec3(World * vec4(corner.x, 0, corner.y, 1)); }

	mat4 World;
	vec3 Up; // A metre on the ground, in the world. Of a tilted one it also goes sideways.
};

} // namespace

float HeightGrid::At(vec2 place) const
{
	const ivec2 last(Columns - 1, Rows() - 1);
	place = glm::clamp(place, vec2(0), vec2(last));
	const ivec2 low(place);
	const vec2 inside = place - vec2(low);
	const auto heightAt = [&](int x, int z)
	{
		return x < 0 || x > last.x
				   ? s_Unknown
				   : Heights[static_cast<size_t>(z) * static_cast<size_t>(Columns) + static_cast<size_t>(x)];
	};

	// Along a line through its four nearest heights: `get` gives that at a number.
	const auto along = [](int from, float share, const auto& get)
	{
		// Those that are right on a number get that number, whether or not there is another one beside it.
		constexpr float Hair = 1e-3f;
		if (share < Hair)
			return get(from);
		if (share > 1 - Hair)
			return get(from + 1);
		const float a = get(from), b = get(from + 1), rise = b - a;
		// How steep it is at a height, from what it rises on its other side: not at all if that is a top or a dent, so
		// nothing goes beyond it. If nothing is known there it goes on as it is.
		const auto steepness = [rise](float other)
		{
			if (std::isnan(other))
				return rise;
			return other * rise > 0 ? 2 * other * rise / (other + rise) : 0.0f;
		};
		const float start = steepness(a - get(from - 1)), stop = steepness(get(from + 2) - b);
		return a + share * (start + share * (3 * rise - 2 * start - stop + share * (start + stop - 2 * rise)));
	};
	return along(low.y, inside.y, [&](int z)
		{ return z < 0 || z > last.y ? s_Unknown : along(low.x, inside.x, [&](int x) { return heightAt(x, z); }); });
}

HeightGrid ReadHeights(const PlacedGround& ground, vec2 from, vec2 to, int columns, int rows)
{
	const auto between = [](float a, float b, int at, int count)
	{ return count == 1 ? (a + b) * 0.5f : a + (b - a) * (static_cast<float>(at) / static_cast<float>(count - 1)); };
	const float middle = (ground.Box().Min.y + ground.Box().Max.y) * 0.5f;
	HeightGrid grid{.Columns = columns};
	grid.Heights.reserve(static_cast<size_t>(columns) * static_cast<size_t>(rows));
	for (int z = 0; z < rows; z++)
		for (int x = 0; x < columns; x++)
		{
			const std::optional<vec3> place =
				ground.PlaceAt({between(from.x, to.x, x, columns), middle, between(from.y, to.y, z, rows)});
			grid.Heights.push_back(place ? place->y : s_Unknown);
		}
	return grid;
}

Ground PutHeights(const PlacedGround& ground, const HeightGrid& heights, vec2 from, vec2 to)
{
	const Ground& cells = *ground.Cells;
	const Standing standing(ground);
	if (heights.Rows() < 1 || !(from.x < to.x && from.y < to.y) || standing.IsWall())
		return cells;
	// Where corners may come from: on a tilted ground they move sideways as they rise.
	Bounds box = ground.Box();
	for (const float height : heights.Heights)
		if (!std::isnan(height))
			box = {glm::min(box.Min, vec3(box.Min.x, height, box.Min.z)),
				glm::max(box.Max, vec3(box.Max.x, height, box.Max.z))};
	const Bounds inCells =
		Transformed(Bounds{{from.x, box.Min.y, from.y}, {to.x, box.Max.y, to.y}}, ground.CellsFromWorld);
	const vec2 size(cells.Cells()), last(heights.Columns - 1, heights.Rows() - 1);
	const auto cornerAt = [&](vec2 place) { return ivec2(glm::clamp(place, vec2(-1), size + 1.0f)); };
	const vec3 up = standing.Up;
	const bool isLevel = up.x == 0 && up.z == 0;
	// Corners that lie on its sides are in it, wherever rounding puts them.
	const float slack =
		PlacedGround::EdgeSlack * std::min(glm::length(vec3(standing.World[0])), glm::length(vec3(standing.World[2])));
	return cells.WithHeights(cornerAt(glm::floor(vec2(inCells.Min.x, inCells.Min.z) - 1.0f)),
		cornerAt(glm::ceil(vec2(inCells.Max.x, inCells.Max.z) + 1.0f)),
		[&](ivec2 corner, float height)
		{
			const vec3 foot = standing.FootOf(corner);
			const auto placeOf = [&](float is) { return vec2(foot.x + up.x * is, foot.z + up.z * is); };
			const auto wantedFor = [&](float is)
			{ return (heights.At((placeOf(is) - from) / (to - from) * last) - foot.y) / up.y; };
			float wanted = wantedFor(height);
			if (!isLevel)
			{
				// Another height is wanted where the corner comes to lie with that. Steps that do not get shorter go to
				// and fro over the right one, so they are halved.
				if (std::isnan(wanted))
					wanted = height;
				float part = 1, before = std::numeric_limits<float>::infinity();
				for (int i = 0; i < 32; i++)
				{
					const float step = wantedFor(wanted) - wanted;
					if (std::isnan(step))
						return height;
					if (std::abs(step) > 0.9f * before)
						part *= 0.5f;
					before = std::abs(step);
					wanted += part * step;
					if (before < 1e-4f)
						break;
				}
			}
			const vec2 at = placeOf(wanted);
			const bool isInside =
				at.x >= from.x - slack && at.y >= from.y - slack && at.x <= to.x + slack && at.y <= to.y + slack;
			return isInside ? wanted : height; // Also if there is no number.
		});
}

Ground PutHeights(const PlacedGround& ground, const HeightGrid& heights)
{
	const Ground& cells = *ground.Cells;
	const Standing standing(ground);
	if (heights.Rows() < 1 || standing.IsWall())
		return cells;
	const vec2 size(cells.Cells()), last(heights.Columns - 1, heights.Rows() - 1);
	return cells.WithHeights(ivec2(0), cells.Cells(),
		[&](ivec2 corner, float height)
		{
			const float wanted = heights.At(vec2(corner) * last / size);
			return std::isnan(wanted) ? height : (wanted - standing.FootOf(corner).y) / standing.Up.y;
		});
}

} // namespace Engine
