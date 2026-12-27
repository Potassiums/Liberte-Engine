#include "Engine/Terrain/HeightGrid.h"

#include <cmath>

namespace Engine
{

namespace
{

// What rounding may do to a place on an edge, in metres.
constexpr float s_Slack = 0.01f;

// Catmull-Rom's curve through four heights, from the second (0) to the third (1). Where an outer one is missing it goes
// on as straight as the inner ones lead there.
float Between(float before, float from, float to, float after, float share)
{
	// Those that are right on a number get that number, whether or not there is another one beside it.
	constexpr float Hair = 1e-3f;
	if (share < Hair)
		return from;
	if (share > 1 - Hair)
		return to;
	if (std::isnan(before))
		before = 2 * from - to;
	if (std::isnan(after))
		after = 2 * to - from;
	const float bend = 2 * before - 5 * from + 4 * to - after, turn = 3 * (from - to) + after - before;
	return from + 0.5f * share * (to - before + share * (bend + share * turn));
}

} // namespace

std::optional<float> HeightGrid::HeightAt(vec2 place) const
{
	if (glm::any(glm::lessThan(place, Low - s_Slack)) || glm::any(glm::greaterThan(place, High + s_Slack)))
		return {};
	const vec2 at = glm::clamp((place - Low) / (High - Low), vec2(0), vec2(1)) * vec2(Size - 1);
	const ivec2 cell = glm::min(ivec2(at), Size - 2);
	const vec2 inside = at - vec2(cell);
	const auto number = [&](int x, int z)
	{
		return x < 0 || z < 0 || x >= Size.x || z >= Size.y
				   ? std::numeric_limits<float>::quiet_NaN()
				   : Heights[static_cast<size_t>(z) * static_cast<size_t>(Size.x) + static_cast<size_t>(x)];
	};
	const auto alongX = [&](int z)
	{
		return Between(
			number(cell.x - 1, z), number(cell.x, z), number(cell.x + 1, z), number(cell.x + 2, z), inside.x);
	};
	const float height = Between(alongX(cell.y - 1), alongX(cell.y), alongX(cell.y + 1), alongX(cell.y + 2), inside.y);
	return std::isnan(height) ? std::nullopt : std::optional(height);
}

void ReadHeights(HeightGrid& grid, const PlacedGround& ground)
{
	const vec2 half = vec2(ground.Cells->Cells()) * 0.5f;
	const vec3 middle(ground.WorldFromCells * vec4(half.x, 0, half.y, 1));
	grid.Heights.clear();
	grid.Heights.reserve(static_cast<size_t>(grid.Size.x) * static_cast<size_t>(grid.Size.y));
	for (int z = 0; z < grid.Size.y; z++)
		for (int x = 0; x < grid.Size.x; x++)
		{
			const vec2 at = grid.PlaceOf({x, z});
			std::optional<vec3> place = ground.PlaceAt({at.x, middle.y, at.y});
			if (!place) // Whoever asks for a whole terrain asks for its very edge, which may come out a hair beside it.
			{
				const vec2 inwards = vec2(middle.x, middle.z) - at;
				const vec2 nearer = at + glm::clamp(inwards, vec2(-s_Slack), vec2(s_Slack));
				place = ground.PlaceAt({nearer.x, middle.y, nearer.y});
			}
			grid.Heights.push_back(place ? place->y : std::numeric_limits<float>::quiet_NaN());
		}
}

Ground WithHeightsOf(const PlacedGround& ground, const HeightGrid& grid)
{
	const Bounds box = ground.Box();
	const Bounds cells = Transformed(
		Bounds{{grid.Low.x, box.Min.y, grid.Low.y}, {grid.High.x, box.Max.y, grid.High.y}}, ground.CellsFromWorld);
	const vec2 size(ground.Cells->Cells());
	const ivec2 first(glm::clamp(glm::floor(vec2(cells.Min.x, cells.Min.z)) - 1.0f, vec2(0), size));
	const ivec2 last(glm::clamp(glm::ceil(vec2(cells.Max.x, cells.Max.z)) + 1.0f, vec2(0), size));
	const mat4& world = ground.WorldFromCells;
	const vec3 up(world[1]); // A metre on the ground, in the world. Of a tilted one it also goes sideways.
	return ground.Cells->WithHeights(first, last,
		[&](ivec2 corner, float height)
		{
			const vec3 foot(world * vec4(corner.x, 0, corner.y, 1));
			const std::optional<float> wanted = grid.HeightAt({foot.x + up.x * height, foot.z + up.z * height});
			return wanted ? (*wanted - foot.y) / up.y : height;
		});
}

} // namespace Engine
