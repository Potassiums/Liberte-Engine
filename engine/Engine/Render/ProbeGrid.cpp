#include "Engine/Render/ProbeGrid.h"

#include <algorithm>
#include <cmath>

namespace Engine
{

mat4 ProbeGrid::GridFromWorld() const
{
	return glm::scale(mat4(1.0f), 1.0f / Spacing) * glm::inverse(WorldFromBox);
}

Bounds ProbeGrid::Box() const
{
	return Transformed(Bounds{Spacing * -0.5f, Size() - Spacing * 0.5f}, WorldFromBox);
}

float ProbeGrid::GroundWidth() const
{
	// The middle one of the three: along a side that has only one probe the next one is nowhere, however low the box.
	const float least = std::min(Spacing.x, Spacing.y), most = std::max(Spacing.x, Spacing.y);
	const float apart = std::max(least, std::min(most, Spacing.z));
	// The largest side that it can lie on the ground with, for each of its probes.
	const vec3 size = Size();
	const float side = size.x * size.y * size.z / std::min(size.x, std::min(size.y, size.z));
	return std::max(apart / 4, std::sqrt(side / static_cast<float>(Probes())) / 2);
}

ProbeGrid MakeProbeGrid(const mat4& worldFromLocal, vec3 size, float spacing, uint32_t most)
{
	vec3 whole = glm::max(glm::abs(size * FromMatrix(worldFromLocal).Scale), vec3(0.01f));
	for (int axis = 0; axis < 3; axis++)
		if (!(whole[axis] < 1e9f)) // Or not a number at all: nobody could count its cells.
			whole[axis] = 1e9f;
	uvec3 count;
	float wanted = std::max(spacing, 0.01f);
	while (true)
	{
		double probes = 1;
		for (int axis = 0; axis < 3; axis++)
		{
			// A tiny part of a cell more is none: 10 m in steps of 0.1 m are not 101 cells.
			const double cells = std::max(std::ceil(double(whole[axis]) / double(wanted) - 1e-3), 1.0);
			probes *= cells;
			count[axis] = static_cast<uint32_t>(std::min(cells, 1e6));
		}
		if (probes <= std::max(most, 1u))
			break;
		wanted *= std::max(static_cast<float>(std::cbrt(probes / most)), 1.01f);
	}
	return PlaceProbeGrid(worldFromLocal, count, whole / vec3(count));
}

ProbeGrid PlaceProbeGrid(const mat4& worldFromLocal, uvec3 count, vec3 spacing)
{
	const Placement place = FromMatrix(worldFromLocal);
	ProbeGrid grid;
	grid.Count = count;
	grid.Spacing = spacing;
	grid.WorldFromBox = glm::translate(mat4(1.0f), place.Position) * glm::mat4_cast(place.Rotation) *
						glm::translate(mat4(1.0f), (grid.Size() - spacing) * -0.5f);
	return grid;
}

ProbeRange ProbesNear(const ProbeGrid& grid, const Bounds& box)
{
	if (box.IsEmpty())
		return {};
	const Bounds inGrid = Transformed(box, grid.GridFromWorld());
	const vec3 last = vec3(grid.Count - 1u);
	constexpr float Reach = 1.5f; // Cells.
	const vec3 first = glm::ceil(inGrid.Min - Reach), end = glm::floor(inGrid.Max + Reach);
	if (glm::any(glm::greaterThan(first, last)) || glm::any(glm::lessThan(end, vec3(0))) ||
		glm::any(glm::isnan(first + end)))
		return {};
	return {uvec3(glm::max(first, vec3(0))), uvec3(glm::min(end, last)) + 1u};
}

} // namespace Engine
