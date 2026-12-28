#include "Editor/Tiles/TileBrush.h"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <limits>
#include <unordered_set>

namespace Engine::Editor
{

bool TileBrush::IsEmpty() const
{
	return std::ranges::all_of(Tiles, [](int tile) { return tile == Tile::Nothing; });
}

int TileBrush::At(ivec2 place) const
{
	const ivec2 within = ((place % Size) + Size) % Size;
	return Tiles[static_cast<size_t>(within.y * Size.x + within.x)];
}

// A tile is flipped first and turned then. To flip what is turned already is to flip it the other way before that.
void TileBrush::FlipX()
{
	for (int y = 0; y < Size.y; y++)
		std::reverse(Tiles.begin() + y * Size.x, Tiles.begin() + (y + 1) * Size.x);
	for (int& number : Tiles)
		if (number != Tile::Nothing)
		{
			Tile tile = Tile::Unpack(number);
			bool& flip = tile.IsTurned ? tile.IsFlippedY : tile.IsFlippedX;
			flip = !flip;
			number = tile.Pack();
		}
}

void TileBrush::FlipY()
{
	for (int y = 0; y < Size.y / 2; y++)
		std::swap_ranges(
			Tiles.begin() + y * Size.x, Tiles.begin() + (y + 1) * Size.x, Tiles.begin() + (Size.y - 1 - y) * Size.x);
	for (int& number : Tiles)
		if (number != Tile::Nothing)
		{
			Tile tile = Tile::Unpack(number);
			bool& flip = tile.IsTurned ? tile.IsFlippedX : tile.IsFlippedY;
			flip = !flip;
			number = tile.Pack();
		}
}

void TileBrush::Turn()
{
	std::vector<int> turned(Tiles.size());
	for (int y = 0; y < Size.y; y++)
		for (int x = 0; x < Size.x; x++)
		{
			int number = Tiles[static_cast<size_t>(y * Size.x + x)];
			if (number != Tile::Nothing)
			{
				Tile tile = Tile::Unpack(number);
				if (tile.IsTurned) // Two quarters are the same as both flips.
				{
					tile.IsFlippedX = !tile.IsFlippedX;
					tile.IsFlippedY = !tile.IsFlippedY;
				}
				tile.IsTurned = !tile.IsTurned;
				number = tile.Pack();
			}
			turned[static_cast<size_t>(x * Size.y + Size.y - 1 - y)] = number;
		}
	Tiles = std::move(turned);
	Size = {Size.y, Size.x};
}

Result<TileBrush> PickTiles(const TileMap& map, ivec2 from, ivec2 to)
{
	const auto [mapFirst, mapLast] = map.Extent();
	const ivec2 low = glm::max(glm::min(from, to), mapFirst), high = glm::min(glm::max(from, to), mapLast);
	ivec2 first(std::numeric_limits<int>::max()), last(std::numeric_limits<int>::min());
	for (int y = low.y; y <= high.y; y++)
		for (int x = low.x; x <= high.x; x++)
			if (map.At({x, y}) != Tile::Nothing)
			{
				first = glm::min(first, ivec2(x, y));
				last = glm::max(last, ivec2(x, y));
			}
	if (first.x > last.x || first.y > last.y)
		return TileBrush{.Size = ivec2(1), .Tiles = {Tile::Nothing}};
	if (const int64_t count = int64_t(last.x - first.x + 1) * (last.y - first.y + 1); count > s_LargestBrush)
		return Error{std::format("{} x {} tiles are too many. At most {} can be picked at once", last.x - first.x + 1,
			last.y - first.y + 1, s_LargestBrush)};
	TileBrush brush{.Size = last - first + 1, .Tiles = {}};
	for (int y = first.y; y <= last.y; y++)
		for (int x = first.x; x <= last.x; x++)
			brush.Tiles.push_back(map.At({x, y}));
	return brush;
}

std::vector<ivec2> LineOfCells(ivec2 from, ivec2 to)
{
	const ivec2 way = to - from;
	const int steps = std::max(std::abs(way.x), std::abs(way.y));
	std::vector<ivec2> cells;
	for (int i = 0; i <= steps; i++)
		cells.push_back(steps == 0 ? from : from + ivec2(glm::round(dvec2(way) * double(i) / double(steps))));
	return cells;
}

CellTiles FillCells(const TileBrush& brush, const std::vector<ivec2>& cells, ivec2 first, bool erases)
{
	CellTiles tiles;
	tiles.reserve(cells.size());
	for (const ivec2 cell : cells)
	{
		const int tile = erases ? Tile::Nothing : brush.At(cell - first);
		if (erases || tile != Tile::Nothing)
			tiles.push_back({cell, tile});
	}
	return tiles;
}

CellTiles StrokeOf(const TileBrush& brush, ivec2 from, ivec2 to, ivec2 first, bool erases)
{
	std::vector<ivec2> cells;
	const std::vector<ivec2> line = LineOfCells(from, to);
	for (size_t i = 0; i < line.size(); i++)
		for (int y = 0; y < brush.Size.y; y++)
			for (int x = 0; x < brush.Size.x; x++)
			{
				const ivec2 cell = brush.CornerAt(line[i]) + ivec2(x, y);
				// Of what the step before has covered as well, once is enough.
				const ivec2 before = i == 0 ? ivec2(-1) : cell - brush.CornerAt(line[i - 1]);
				if (before.x < 0 || before.y < 0 || before.x >= brush.Size.x || before.y >= brush.Size.y)
					cells.push_back(cell);
			}
	return FillCells(brush, cells, first, erases);
}

std::vector<ivec2> CellsBetween(ivec2 from, ivec2 to)
{
	const ivec2 low = glm::min(from, to), high = glm::max(from, to);
	std::vector<ivec2> cells;
	for (int y = low.y; y <= high.y; y++)
		for (int x = low.x; x <= high.x; x++)
			cells.push_back({x, y});
	return cells;
}

Result<std::vector<ivec2>> AreaAround(const TileMap& map, ivec2 start, const AutoTileRules& rules)
{
	const auto whatIsAt = [&](ivec2 cell)
	{
		const int tile = map.At(cell), autoTile = rules.Of(tile);
		return autoTile == AutoTileRules::None ? tile : AutoTileRules::Choice(autoTile);
	};
	const int before = whatIsAt(start);
	const auto [first, last] = map.Extent();
	const auto numberOf = [](ivec2 cell) { return uint64_t(uint32_t(cell.y)) << 32 | uint32_t(cell.x); };
	std::vector<ivec2> cells{start};
	std::unordered_set<uint64_t> seen{numberOf(start)};
	for (size_t i = 0; i < cells.size(); i++)
	{
		const ivec2 cell = cells[i];
		if (before == Tile::Nothing && (cell.x <= first.x || cell.y <= first.y || cell.x >= last.x || cell.y >= last.y))
			return Error{std::format(
				"the empty cells around {}, {} are not enclosed by tiles: they continue past the map's edge", start.x,
				start.y)};
		if (cells.size() > static_cast<size_t>(s_MostCellsAtOnce))
			return Error{std::format("the area around {}, {} has more than the {} cells that can be filled at once",
				start.x, start.y, s_MostCellsAtOnce)};
		for (const ivec2 way : {ivec2(1, 0), ivec2(-1, 0), ivec2(0, 1), ivec2(0, -1)})
			if (whatIsAt(cell + way) == before && seen.insert(numberOf(cell + way)).second)
				cells.push_back(cell + way);
	}
	return cells;
}

} // namespace Engine::Editor
