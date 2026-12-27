#pragma once
// A ground as triangles for whoever cannot draw squares that follow the eye, as rays: exact around certain places, and
// coarser the farther away from all of them it is. Without gaps where pieces of different coarseness meet.
#include "Engine/Math/Math.h"
#include "Engine/Terrain/Ground.h"

#include <span>
#include <vector>

namespace Engine
{

struct GroundPlace // Where a ground has to be exact.
{
	vec2 First{0.0f}, Last{0.0f}; // In cells. It may lie beside the ground.
	float Width = 1;              // Metres: so wide its triangles may be there.
	// What is so many metres away from it may consist of triangles a metre wide. This is less than what one ray of a
	// probe stands for.
	float DistanceOfWidth = 16;
	bool operator==(const GroundPlace&) const = default;
};

struct GroundPiece // A rectangle of whole blocks.
{
	ivec2 First{0}, Last{0}; // Its lowest corner and its highest one, in cells.
	int Step = 1;            // So many cells a side of its triangles is long. A power of two, at most a block.

	ivec2 Across() const { return (Last - First) / Step; } // Pairs of triangles.
	bool operator==(const GroundPiece&) const = default;
};

class GroundCut
{
public:
	// `cellSize`: metres along x and z. Which pieces there are does not depend on the heights, so that digging changes
	// none but those where it is done. Without places all is as coarse as possible.
	GroundCut(ivec2 blocks, vec2 cellSize, std::span<const GroundPlace> places);

	const std::vector<GroundPiece>& Pieces() const { return m_Pieces; }
	// How coarse the blocks around a piece are: with what lies in it that is all its triangles depend on.
	std::vector<int> StepsAround(const GroundPiece& piece) const;
	// The corners of its triangles, row by row. x and z are counted in cells from `origin`. On an edge that it shares
	// with a coarser piece they lie on that one's sides.
	std::vector<vec3> Corners(const Ground& ground, const GroundPiece& piece, ivec2 origin) const;

	static constexpr int MostAcross = 64; // To each side of a piece, unless that is a single block.
	// With what a card makes of them for rays they take about 450 MB. If there would be more, all are coarser than the
	// places want them.
	static constexpr int64_t MostTriangles = 6'000'000;
	// Then no triangle has a shorter side than this, in cells. 1: all places have what they want.
	int LeastStep() const { return m_LeastStep; }

private:
	void Cut(int level, ivec2 square, vec2 cellSize, std::span<const GroundPlace> places, int least);
	int StepOf(ivec2 block) const; // 1 beside the ground.
	float EdgeHeight(const Ground& ground, ivec2 corner, ivec2 along, int step) const;

	ivec2 m_Blocks;
	std::vector<GroundPiece> m_Pieces;
	std::vector<int> m_Steps; // Of each block.
	int m_LeastStep = 1;
};

// How much of each layer there is around the corners of a piece. As many as it has corners.
std::vector<LayerShares> SharesAtCorners(const Ground& ground, const GroundPiece& piece);
// Three numbers of corners for each triangle, two triangles for each of so many squares. They go around it
// counterclockwise when one looks from above. Cut as the cells of a ground are.
std::vector<uint32_t> TrianglesOf(ivec2 across);

} // namespace Engine
