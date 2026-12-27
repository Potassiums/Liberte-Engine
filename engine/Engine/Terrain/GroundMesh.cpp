#include "Engine/Terrain/GroundMesh.h"

#include <algorithm>
#include <cassert>
#include <limits>

namespace Engine
{

// What is so many metres away may consist of triangles a metre wide. It is less than what one ray of a probe stands
// for.
static constexpr float s_DistanceOfWidth = 16;

GroundCut::GroundCut(ivec2 blocks, vec2 cellSize, std::span<const GroundPlace> places)
	: m_Blocks(blocks),
	  m_Steps(static_cast<size_t>(blocks.x) * static_cast<size_t>(blocks.y), 1)
{
	if (m_Steps.empty())
		return;
	int level = 0;
	while (1 << level < std::max(blocks.x, blocks.y))
		level++;
	int64_t triangles = 0;
	for (int least = 1; least == 1 || triangles > MostTriangles; least *= 2)
	{
		m_LeastStep = least;
		m_Pieces.clear();
		Cut(level, ivec2(0), cellSize, places, least);
		triangles = 0;
		for (const GroundPiece& piece : m_Pieces)
			triangles += int64_t(piece.Across().x) * piece.Across().y * 2;
	}
	for (const GroundPiece& piece : m_Pieces)
		for (int z = piece.First.y; z < piece.Last.y; z += Ground::BlockCells)
			for (int x = piece.First.x; x < piece.Last.x; x += Ground::BlockCells)
				m_Steps[static_cast<size_t>(z / Ground::BlockCells) * blocks.x + x / Ground::BlockCells] = piece.Step;
}

// `least`: no triangle has a shorter side, in cells.
void GroundCut::Cut(int level, ivec2 square, vec2 cellSize, std::span<const GroundPlace> places, int least)
{
	const int side = Ground::BlockCells << level;
	const ivec2 first = square * side, last = glm::min(first + side, m_Blocks * Ground::BlockCells);
	if (last.x <= first.x || last.y <= first.y)
		return;
	float width = std::numeric_limits<float>::infinity();
	for (const GroundPlace& place : places)
	{
		const vec2 gap = glm::max(glm::max(vec2(first) - place.Last, place.First - vec2(last)), vec2(0));
		width = std::min(width, std::max(place.Width, glm::length(gap * cellSize) / s_DistanceOfWidth));
	}
	const float cells = width / std::max(cellSize.x, cellSize.y);
	int step = least;
	while (step < Ground::BlockCells && static_cast<float>(step * 2) <= cells)
		step *= 2;
	if (level == 0 || side <= step * MostAcross)
	{
		m_Pieces.push_back({first, last, step});
		return;
	}
	for (const ivec2 part : {ivec2(0, 0), ivec2(1, 0), ivec2(0, 1), ivec2(1, 1)})
		Cut(level - 1, square * 2 + part, cellSize, places, least);
}

int GroundCut::StepOf(ivec2 block) const
{
	if (block.x < 0 || block.y < 0 || block.x >= m_Blocks.x || block.y >= m_Blocks.y)
		return 1;
	return m_Steps[static_cast<size_t>(block.y) * m_Blocks.x + block.x];
}

std::vector<int> GroundCut::StepsAround(const GroundPiece& piece) const
{
	const ivec2 first = piece.First / Ground::BlockCells, last = piece.Last / Ground::BlockCells;
	std::vector<int> steps;
	for (int x = first.x; x < last.x; x++)
	{
		steps.push_back(StepOf({x, first.y - 1}));
		steps.push_back(StepOf({x, last.y}));
	}
	for (int z = first.y; z < last.y; z++)
	{
		steps.push_back(StepOf({first.x - 1, z}));
		steps.push_back(StepOf({last.x, z}));
	}
	return steps;
}

// On the straight line between the two corners that the coarser piece has there.
float GroundCut::EdgeHeight(const Ground& ground, ivec2 corner, ivec2 along, int step) const
{
	const int beyond = (corner.x * along.x + corner.y * along.y) % step;
	if (beyond == 0)
		return ground.CornerAt(corner);
	const float before = ground.CornerAt(corner - along * beyond);
	const float after = ground.CornerAt(corner + along * (step - beyond));
	return before + (after - before) * (static_cast<float>(beyond) / static_cast<float>(step));
}

std::vector<vec3> GroundCut::Corners(const Ground& ground, const GroundPiece& piece, ivec2 origin) const
{
	assert(ground.Blocks() == m_Blocks);
	const ivec2 across = piece.Across();
	std::vector<vec3> corners;
	corners.reserve(static_cast<size_t>(across.x + 1) * (across.y + 1));
	for (int z = 0; z <= across.y; z++)
		for (int x = 0; x <= across.x; x++)
		{
			const ivec2 corner = piece.First + ivec2(x, z) * piece.Step;
			// Of the block on the other side of an edge. Where blocks meet at a corner all pieces have that corner.
			const ivec2 block = glm::min(corner, piece.Last - 1) / Ground::BlockCells;
			float height;
			if (x == 0 || x == across.x)
				height = EdgeHeight(ground, corner, {0, 1},
					std::max(piece.Step, StepOf({x == 0 ? block.x - 1 : block.x + 1, block.y})));
			else if (z == 0 || z == across.y)
				height = EdgeHeight(ground, corner, {1, 0},
					std::max(piece.Step, StepOf({block.x, z == 0 ? block.y - 1 : block.y + 1})));
			else
				height = ground.CornerAt(corner);
			corners.emplace_back(corner.x - origin.x, height, corner.y - origin.y);
		}
	return corners;
}

std::vector<LayerShares> SharesAtCorners(const Ground& ground, const GroundPiece& piece)
{
	// From all around the corner, as far as halfway to the next one, but not beyond the piece: so what is painted
	// beside it changes nothing here. Of many cells some have to do. These do not lie in straight rows, which would
	// meet only one of two layers where they are painted in narrow stripes.
	const int half = std::max(piece.Step / 2, 1), stride = std::max(half / 2, 1);
	const ivec2 across = piece.Across();
	std::vector<LayerShares> shares;
	shares.reserve(static_cast<size_t>(across.x + 1) * (across.y + 1));
	for (int z = 0; z <= across.y; z++)
		for (int x = 0; x <= across.x; x++)
		{
			const ivec2 corner = piece.First + ivec2(x, z) * piece.Step;
			glm::ivec4 sum(0);
			int count = 0;
			for (int row = 0; row < 2 * half / stride; row++)
				for (int column = 0; column < 2 * half / stride; column++)
				{
					ivec2 away = ivec2(column, row) * stride + stride / 2 - half;
					if (stride > 1)
						away -= ivec2(row & 1, column & 1);
					const LayerShares one = ground.SharesIn(glm::clamp(corner + away, piece.First, piece.Last - 1));
					sum += glm::ivec4(one[0], one[1], one[2], one[3]);
					count++;
				}
			LayerShares& mean = shares.emplace_back();
			for (int layer = 0; layer < Ground::Layers; layer++)
				mean[static_cast<size_t>(layer)] = static_cast<uint8_t>((sum[layer] + count / 2) / count);
		}
	return shares;
}

std::vector<uint32_t> TrianglesOf(ivec2 across)
{
	std::vector<uint32_t> corners;
	corners.reserve(static_cast<size_t>(across.x) * across.y * 6);
	const auto row = static_cast<uint32_t>(across.x + 1);
	for (uint32_t z = 0; z < static_cast<uint32_t>(across.y); z++)
		for (uint32_t x = 0; x + 1 < row; x++)
			for (const uint32_t corner : {0u, row, row + 1, 0u, row + 1, 1u})
				corners.push_back(z * row + x + corner);
	return corners;
}

} // namespace Engine
