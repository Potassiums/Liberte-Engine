#include "Engine/Render/TerrainLevels.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Engine
{

static constexpr int s_Side = Shaders::TerrainPatchCells;
static constexpr int s_SpanLevel = 2; // Of Ground::SpanOf, for squares of the finest level.
static_assert(Ground::BlockCells % s_Side == 0 && HeightBlock::FinestSpan << s_SpanLevel == s_Side);

// In widths of a square. The scheme needs more than 3: only then all corners have moved before the next level begins.
static constexpr float s_Reach = 6;
static constexpr float s_LeastPixels = 4; // To a cell, without a perspective.
static constexpr float s_WidestZoom = 50; // Degrees. A narrower lens brings what is far away nearer.
static constexpr float s_MostDetail =
	16; // With that and Terrain::Detail together: shadows are drawn as finely all around.

TerrainLevels::TerrainLevels(PlacedGround placed, float detail, const RenderCamera& eye, float pixel)
	: m_Placed(std::move(placed))
{
	const mat4& world = m_Placed.WorldFromCells;
	const vec3 sides(glm::length(vec3(world[0])), glm::length(vec3(world[1])), glm::length(vec3(world[2])));
	m_CellSize = std::max(sides.x, sides.z);
	m_Stretch = vec2(sides.x, sides.z) / m_CellSize;
	const vec3 at(m_Placed.CellsFromWorld * vec4(eye.Position, 1));
	m_Eye = vec3(at.x, std::max(at.y - m_Placed.Cells->Whole().Highest, 0.0f) * sides.y / m_CellSize, at.z);
	const ivec2 cells = m_Placed.Cells->Cells();
	while (s_Side << m_Last < std::max(cells.x, cells.y))
		m_Last++;
	if (eye.Lens.Kind == Projection::Perspective)
	{
		const float zoom =
			std::tan(glm::radians(s_WidestZoom) * 0.5f) / std::tan(glm::radians(eye.Lens.FieldOfView) * 0.5f);
		m_Reach = s_Reach * std::min(std::clamp(detail, 0.75f, 4.0f) * std::max(zoom, 1.0f), s_MostDetail);
	}
	else
		while (m_Finest < m_Last && m_CellSize * static_cast<float>(1 << m_Finest) < pixel * s_LeastPixels)
			m_Finest++;
}

void TerrainLevels::Choose(const Frustum& frustum, uint32_t number, std::vector<Shaders::TerrainPatch>& squares) const
{
	Visit(m_Last, ivec2(0), frustum, number, squares);
}

void TerrainLevels::Visit(
	int level, ivec2 square, const Frustum& frustum, uint32_t number, std::vector<Shaders::TerrainPatch>& squares) const
{
	const Ground& ground = *m_Placed.Cells;
	const int side = s_Side << level;
	const ivec2 corner = square * side;
	const ivec2 end = glm::min(corner + side, ground.Cells());
	if (end.x <= corner.x || end.y <= corner.y)
		return;
	const HeightSpan span = ground.SpanOf(level + s_SpanLevel, square);
	const Bounds box{{corner.x, span.Lowest, corner.y}, {end.x, span.Highest, end.y}};
	if (!frustum.Touches(Transformed(box, m_Placed.WorldFromCells)))
		return;
	bool isDivided = level > m_Finest;
	if (isDivided && m_Reach > 0)
	{
		const vec2 nearest = glm::clamp(vec2(m_Eye.x, m_Eye.z), vec2(corner), vec2(end));
		isDivided = Shaders::TerrainDistance(nearest, m_Eye, m_Stretch) < m_Reach * static_cast<float>(side / 2);
	}
	if (!isDivided)
	{
		squares.push_back({number, static_cast<uint32_t>(level), corner});
		return;
	}
	for (const ivec2 part : {ivec2(0, 0), ivec2(1, 0), ivec2(0, 1), ivec2(1, 1)})
		Visit(level - 1, square * 2 + part, frustum, number, squares);
}

} // namespace Engine
