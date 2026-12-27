#pragma once
// The heights of a terrain and which layers are painted on it, up to 4096 cells to each side.
//
// It is cut into blocks that never change once they are made. Another ground that differs in one place shares all other
// blocks with it. So copying one costs next to nothing, undo keeps only what a stroke touched, and whoever has made
// something of a block (its place on the graphics card, what is solid of it) sees by its address whether that is still
// good.
//
// Places on it are counted in cells: x to +X and z to +Z from the corner that lies at 0, 0. Heights are in metres.
#include "Engine/Math/TriangleTree.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace Engine
{

struct HeightSpan
{
	float Lowest = std::numeric_limits<float>::infinity();
	float Highest = -std::numeric_limits<float>::infinity();

	void Add(float height)
	{
		Lowest = height < Lowest ? height : Lowest;
		Highest = height > Highest ? height : Highest;
	}
	void Add(HeightSpan other)
	{
		Lowest = other.Lowest < Lowest ? other.Lowest : Lowest;
		Highest = other.Highest > Highest ? other.Highest : Highest;
	}
	bool operator==(const HeightSpan&) const = default;
};

// The heights at the corners of a block's cells. Those on its border are also in the blocks beside it.
class HeightBlock
{
public:
	static constexpr int Cells = 128;
	static constexpr int Corners = Cells + 1;
	static constexpr size_t Count = size_t(Corners) * Corners;
	static constexpr int Levels = 5; // Squares of 8, 16, 32, 64 and 128 cells know between what heights they lie.
	static constexpr int FinestSpan = 8;

	explicit HeightBlock(float height);                 // Flat.
	explicit HeightBlock(std::vector<float>&& heights); // Count of them, row by row.

	const std::vector<float>& Heights() const { return m_Heights; }
	float At(int x, int z) const { return m_Heights[static_cast<size_t>(z) * Corners + static_cast<size_t>(x)]; }
	// Of the square of FinestSpan << level cells at x, z, counted in such squares.
	HeightSpan SpanOf(int level, int x, int z) const;
	HeightSpan Whole() const { return m_Spans.back(); }

private:
	std::vector<float> m_Heights;
	std::vector<HeightSpan> m_Spans; // Those of the finest squares first, row by row.
};

// How much of each layer is painted on a cell. All four together are 255.
using LayerShares = std::array<uint8_t, 4>;

struct LayerBlock
{
	static constexpr int Cells = HeightBlock::Cells;
	static constexpr size_t Count = size_t(Cells) * Cells;

	std::vector<LayerShares> Shares; // Count of them, row by row.
};

struct GroundHit
{
	float Distance = 0; // In lengths of the ray's direction.
	vec3 Place{0.0f};   // x and z in cells.
};

class Ground
{
public:
	static constexpr const char* s_AssetKind = "Terrain";
	static constexpr int Layers = 4;
	static constexpr int BlockCells = HeightBlock::Cells;
	static constexpr int MostBlocks = 32;        // To each side.
	static constexpr float Farthest = 10'000.0f; // Metres up and down.
	// In all there can be: a square of the last level has the whole ground in it, however large that is.
	static constexpr int Levels = HeightBlock::Levels + 5;

	using HeightsPointer = std::shared_ptr<const HeightBlock>;
	using LayersPointer = std::shared_ptr<const LayerBlock>;

	Ground() = default;                              // None at all.
	explicit Ground(ivec2 blocks, float height = 0); // Flat, and all of the first layer.
	// Row by row. Blocks beside each other must have the same heights where they meet: FindSeam.
	Ground(ivec2 blocks, std::vector<HeightsPointer> heights, std::vector<LayersPointer> layers);

	bool IsEmpty() const { return m_Heights.empty(); }
	ivec2 Blocks() const { return m_Blocks; }
	ivec2 Cells() const { return m_Blocks * BlockCells; }
	// The corner at which the entity of a terrain stands, with the height 0. The one in the middle, until cells are
	// added or cut off at a side; it may even lie beside the ground.
	ivec2 Origin() const { return m_Origin; }
	const std::vector<HeightsPointer>& HeightBlocks() const { return m_Heights; } // Row by row, as the next.
	const std::vector<LayersPointer>& LayerBlocks() const { return m_Layers; }
	size_t PlaceOf(ivec2 block) const { return static_cast<size_t>(block.y) * m_Blocks.x + block.x; }

	// --- single ones. Beyond the edge: as at the edge. Not of an empty ground ---
	float CornerAt(ivec2 corner) const;
	LayerShares SharesIn(ivec2 cell) const;

	// --- on the triangles as they are drawn and solid. Each cell is cut from its corner 0, 0 to its corner 1, 1 ---
	std::optional<float> HeightAt(vec2 place) const; // None beside it.
	// By how many metres it rises over one cell along x and along z.
	std::optional<vec2> SlopeAt(vec2 place) const;
	// The first place where the ray comes from above it down to it. x and z of the ray are in cells.
	std::optional<GroundHit> CastRay(const Ray& ray, float farthest = std::numeric_limits<float>::infinity()) const;

	// Of a square of HeightBlock::FinestSpan << level cells, counted in such squares. Empty beside the ground.
	HeightSpan SpanOf(int level, ivec2 square) const;
	HeightSpan Whole() const { return IsEmpty() ? HeightSpan() : SpanOf(Levels - 1, ivec2(0)); }

	// The same blocks at the same place, not only the same heights. Quick.
	bool HasSameBlocks(const Ground& other) const;
	bool operator==(const Ground& other) const; // The same heights and layers.
	// The memory of the blocks that the other one does not have at the same place.
	size_t BytesBeside(const Ground& other) const;

	// Whether all blocks have the same heights where they meet, and otherwise the first corner where two do not.
	std::optional<ivec2> FindSeam() const;

	// --- others that differ from this one ---
	static constexpr int FarthestOrigin = 1'000'000; // To each side.
	Ground WithOrigin(ivec2 origin) const;
	// Asks for the new height of every corner from `first` to `last`, on several threads if there are many. A corner on
	// the border of blocks is asked for once for each, so the answer may depend on nothing but its arguments.
	using NewHeight = std::function<float(ivec2 corner, float height)>;
	Ground WithHeights(ivec2 first, ivec2 last, const NewHeight& height) const;
	// The same for a change that is not the same everywhere: it is asked first what is to be done with each part, from
	// a corner to a corner, which is at most a block. An empty function: nothing.
	using NewHeightsOf = std::function<NewHeight(ivec2 first, ivec2 last)>;
	Ground WithHeightsByPart(ivec2 first, ivec2 last, const NewHeightsOf& part) const;
	using NewShares = std::function<LayerShares(ivec2 cell, LayerShares shares)>;
	Ground WithShares(ivec2 first, ivec2 last, const NewShares& shares) const;
	using NewSharesOf = std::function<NewShares(ivec2 first, ivec2 last)>;
	Ground WithSharesByPart(ivec2 first, ivec2 last, const NewSharesOf& part) const;

private:
	void FindSpans();

	ivec2 m_Blocks{0}, m_Origin{0};
	std::vector<HeightsPointer> m_Heights;
	std::vector<LayersPointer> m_Layers;
	std::vector<HeightSpan> m_Spans; // Of squares larger than a block, level by level.
};

// `amount` of the way (0 to 1) to nothing but this layer, or with less than 0 to nothing of it. Shares are whole
// numbers, and a weak brush changes them by less than one at a time: `chance`, from 0 to just below 1 and another one
// each time, decides whether such a rest counts. So in the end it comes out the same, however many small steps it was.
LayerShares MixLayer(LayerShares shares, int layer, float amount, float chance = 0.5f);

} // namespace Engine
