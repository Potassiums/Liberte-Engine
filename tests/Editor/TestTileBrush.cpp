#include "Editor/Tiles/TileBrush.h"
#include "Engine/Render/SpriteShape.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <set>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

constexpr int N = Tile::Nothing;

// What is seen of a brush, as 2 x 2 dots for each of its cells: which tile, and which quarter of its picture. That is
// what a flip or a turn has to move about, whatever the tiles are already.
struct Dot
{
	int Frame = 0;
	ivec2 Quarter{0}; // From the picture's lower left corner.
	bool operator==(const Dot&) const = default;
};
std::vector<std::vector<Dot>> SeenOf(const TileBrush& brush)
{
	std::vector<std::vector<Dot>> rows(static_cast<size_t>(brush.Size.y * 2));
	for (int y = 0; y < brush.Size.y * 2; y++)
		for (int x = 0; x < brush.Size.x * 2; x++)
		{
			const int number = brush.At({x / 2, y / 2});
			Dot dot{.Frame = number, .Quarter = ivec2(0)};
			if (number != N)
			{
				const Tile tile = Tile::Unpack(number);
				const vec2 place = PlaceInFrame(tile, (vec2(x % 2, y % 2) + 0.5f) / 2.0f);
				dot = {tile.Frame, ivec2(place * 2.0f)};
			}
			rows[static_cast<size_t>(y)].push_back(dot);
		}
	return rows;
}

TileBrush Mixed() // Three wide and two high, one of its cells empty, with every way a tile can lie.
{
	return {.Size = {3, 2},
		.Tiles = {4, Tile{5, true, false, false}.Pack(), Tile{6, false, true, true}.Pack(), N,
			Tile{7, false, false, true}.Pack(), Tile{8, true, true, true}.Pack()}};
}

TileMap MapOf(const std::vector<std::vector<int>>& rows) // The uppermost first; its lowest left cell is 0, 0.
{
	TileMap map;
	for (size_t y = 0; y < rows.size(); y++)
		for (size_t x = 0; x < rows[y].size(); x++)
			if (const int tile = rows[rows.size() - 1 - y][x]; tile != N)
				map.Put({static_cast<int>(x), static_cast<int>(y)}, tile);
	return map;
}

std::set<std::pair<int, int>> SetOf(const std::vector<ivec2>& cells)
{
	std::set<std::pair<int, int>> out;
	for (const ivec2 cell : cells)
		out.emplace(cell.x, cell.y);
	return out;
}

} // namespace

TEST_SUITE_BEGIN("TileBrush");

TEST_CASE("A brush is flipped as it is seen, whichever way its tiles lie already")
{
	const std::vector<std::vector<Dot>> before = SeenOf(Mixed());
	TileBrush brush = Mixed();
	brush.FlipX();
	std::vector<std::vector<Dot>> wanted = before;
	for (std::vector<Dot>& row : wanted)
		std::ranges::reverse(row);
	CHECK(SeenOf(brush) == wanted);
	brush.FlipX();
	CHECK(brush == Mixed());

	brush.FlipY();
	wanted = before;
	std::ranges::reverse(wanted);
	CHECK(SeenOf(brush) == wanted);
	brush.FlipY();
	CHECK(brush == Mixed());
}

TEST_CASE("A brush is turned by a quarter to the left, and four of them are none")
{
	const std::vector<std::vector<Dot>> before = SeenOf(Mixed());
	TileBrush brush = Mixed();
	brush.Turn();
	CHECK(brush.Size == ivec2(2, 3));
	const std::vector<std::vector<Dot>> after = SeenOf(brush);
	const size_t width = before[0].size(), height = before.size();
	REQUIRE_EQ(after.size(), width);
	for (size_t y = 0; y < height; y++)
		for (size_t x = 0; x < width; x++)
			CHECK(after[x][height - 1 - y] == before[y][x]); // What was at the right is above.
	for (int i = 0; i < 3; i++)
		brush.Turn();
	CHECK(brush == Mixed());
}

TEST_CASE("The pattern of a brush goes on in all directions")
{
	const TileBrush brush{.Size = {2, 2}, .Tiles = {0, 1, 2, 3}};
	CHECK_EQ(brush.At({0, 0}), 0);
	CHECK_EQ(brush.At({1, 1}), 3);
	CHECK_EQ(brush.At({2, 5}), 2);
	CHECK_EQ(brush.At({-1, 0}), 1);
	CHECK_EQ(brush.At({-2, -3}), 2);
	CHECK(TileBrush().IsOne());
	CHECK_FALSE(TileBrush().IsEmpty());
	CHECK(TileBrush{.Size = {2, 1}, .Tiles = {N, N}}.IsEmpty());
	// It is held in its middle, and one with an even number of cells beside that.
	CHECK(TileBrush{.Size = {3, 1}, .Tiles = {0, 1, 2}}.CornerAt({5, 5}) == ivec2(4, 5));
	CHECK(brush.CornerAt({5, 5}) == ivec2(5, 5));
}

TEST_CASE("A stroke has no gaps, however far the mouse jumps, and each cell only once")
{
	for (const ivec2 to : {ivec2(7, 3), ivec2(-2, 9), ivec2(-5, -5), ivec2(0, -4), ivec2(0, 0)})
	{
		CAPTURE(to.x);
		CAPTURE(to.y);
		const std::vector<ivec2> line = LineOfCells({0, 0}, to);
		CHECK(line.front() == ivec2(0));
		CHECK(line.back() == to);
		for (size_t i = 1; i < line.size(); i++)
		{
			const ivec2 step = glm::abs(line[i] - line[i - 1]);
			CHECK_EQ(std::max(step.x, step.y), 1);
		}
	}
	const TileBrush brush{.Size = {2, 2}, .Tiles = {0, 1, 2, N}};
	const CellTiles stroke = StrokeOf(brush, {0, 0}, {3, 0}, {0, 0}, false);
	std::vector<ivec2> cells;
	for (const auto& [cell, tile] : stroke)
	{
		cells.push_back(cell);
		CHECK_EQ(tile, brush.At(cell)); // The pattern lies as it began.
	}
	CHECK_EQ(SetOf(cells).size(), cells.size());
	CHECK_EQ(cells.size(), 5 + 3); // Five below, and above them two are nothing.
	CHECK_FALSE(SetOf(cells).contains({1, 1}));

	const CellTiles erased = StrokeOf(brush, {0, 0}, {3, 0}, {0, 0}, true);
	CHECK_EQ(erased.size(), 10); // Also under its empty cells.
	CHECK(std::ranges::all_of(erased, [](const auto& tile) { return tile.second == N; }));
}

TEST_CASE("Tiles are picked up without the empty cells at their sides")
{
	const TileMap map = MapOf({{N, 1, 2}, {N, N, 3}, {N, N, N}});
	Result<TileBrush> brush = PickTiles(map, {5, 5}, {-1, 0});
	REQUIRE(brush.IsOk());
	CHECK(brush->Size == ivec2(2, 2));
	CHECK(brush->Tiles == std::vector<int>{N, 3, 1, 2});
	brush = PickTiles(map, {2, 1}, {2, 1});
	REQUIRE(brush.IsOk());
	CHECK(*brush == TileBrush{.Size = {1, 1}, .Tiles = {3}});
	brush = PickTiles(map, {0, 0}, {1, 1});
	REQUIRE(brush.IsOk());
	CHECK(brush->IsEmpty());
	CHECK(PickTiles(TileMap(), {0, 0}, {9, 9})->IsEmpty());
	// Nobody waits for what is beside the map, however far the mouse went.
	CHECK(PickTiles(map, ivec2(-1'000'000), ivec2(1'000'000))->Size == ivec2(2, 2));
}

TEST_CASE("An area is what hangs together by its sides, and ends at tiles")
{
	const TileMap map = MapOf({
		{1, 1, 1, 1, 1},
		{1, N, 2, N, 1},
		{1, N, N, 2, 1},
		{1, 1, 1, 1, 1},
	});
	Result<std::vector<ivec2>> area = AreaAround(map, {1, 1});
	REQUIRE(area.IsOk());
	CHECK(SetOf(*area) == std::set<std::pair<int, int>>{{1, 1}, {2, 1}, {1, 2}}); // Not over the corner to 3, 2.
	area = AreaAround(map, {0, 0});
	REQUIRE(area.IsOk());
	CHECK_EQ(area->size(), 14);
	CHECK_EQ(AreaAround(map, {9, 9}).GetError().Message,
		"the empty cells around 9, 9 are not enclosed by tiles: they continue past the map's edge");
	CHECK_FALSE(AreaAround(TileMap(), {0, 0}).IsOk());
}

TEST_SUITE_END();
