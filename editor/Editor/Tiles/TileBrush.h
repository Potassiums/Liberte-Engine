#pragma once
// What is painted on a map of tiles: a brush of one or several tiles, and which cells a stroke, a rectangle or an area
// is made of. Nothing here changes a map; the commands do that.
#include "Engine/Core/Result.h"
#include "Engine/Render/AutoTileRules.h"
#include "Engine/Render/SpriteComponents.h"

#include <utility>
#include <vector>

namespace Engine::Editor
{

using CellTiles = std::vector<CellTile>; // Also with choices of AutoTileRules.

struct TileBrush
{
	ivec2 Size{1};
	std::vector<int> Tiles{0}; // Row by row from the lowest. Tile::Nothing: what is there stays.

	bool IsEmpty() const; // Nothing in it paints.
	bool IsOne() const { return Tiles.size() == 1; }
	// It goes on and on in all directions, so that strokes and rectangles are filled with its pattern.
	int At(ivec2 place) const;
	// As it is seen, whatever each tile is already.
	void FlipX();
	void FlipY();
	void Turn(); // By a quarter, counter-clockwise.
	// Its lowest left cell when it is held in the middle, or beside it.
	ivec2 CornerAt(ivec2 pointer) const { return pointer - (Size - 1) / 2; }

	bool operator==(const TileBrush&) const = default;
};

inline constexpr int s_LargestBrush = 1 << 16; // Cells.
// What lies on a map between two corners, whichever these are. Smaller where nothing is at the sides.
Result<TileBrush> PickTiles(const TileMap& map, ivec2 from, ivec2 to);
// From one cell to another without a gap, both among them: a mouse jumps.
std::vector<ivec2> LineOfCells(ivec2 from, ivec2 to);
// What a stroke with the brush puts there on its way. `first`: the corner of the brush where the stroke began, by
// which its pattern lies. `erases`: the same cells without anything.
CellTiles StrokeOf(const TileBrush& brush, ivec2 from, ivec2 to, ivec2 first, bool erases);
CellTiles FillCells(const TileBrush& brush, const std::vector<ivec2>& cells, ivec2 first, bool erases);
std::vector<ivec2> CellsBetween(ivec2 from, ivec2 to); // Of the rectangle with these corners.

inline constexpr int s_MostCellsAtOnce = 1 << 18; // More would be a slip, and would take seconds.
// All cells with the same tile, or with any of the same auto tile, that hang together with this one by their sides.
// Around a place without a tile there have to be tiles.
Result<std::vector<ivec2>> AreaAround(const TileMap& map, ivec2 start, const AutoTileRules& rules = {});

} // namespace Engine::Editor
