#include "AutoTilePicture.h"
#include "Engine/Assets/SpriteSheet.h"
#include "Engine/Core/Json.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Render/AutoTileRules.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <map>
#include <random>

using namespace Engine;
using namespace Tests;

TEST_SUITE_BEGIN("AutoTiles");

namespace
{

constexpr int N = Tile::Nothing;

AutoTile Made(std::string name, const std::vector<uint8_t>& looks, int first = 0)
{
	AutoTile tile{.Name = std::move(name)};
	for (const uint8_t sides : looks)
		tile.Frames.push_back({.Frame = first++, .Around = WriteSides(sides)});
	return tile;
}

void Lay(TileMap& map, const AutoTileRules& rules, const std::vector<CellTile>& put)
{
	for (const auto& [cell, tile] : rules.Choose(map, put))
		map.Put(cell, tile);
}

std::vector<CellTile> Area(ivec2 low, ivec2 high, int tile)
{
	std::vector<CellTile> cells;
	for (int y = low.y; y <= high.y; y++)
		for (int x = low.x; x <= high.x; x++)
			cells.push_back({{x, y}, tile});
	return cells;
}

// The frames, row by row from above: "0 1 2/3 4 5".
std::string Text(const TileMap& map, ivec2 low, ivec2 high)
{
	std::string out;
	for (int y = high.y; y >= low.y; y--)
	{
		for (int x = low.x; x <= high.x; x++)
			out += (x > low.x ? " " : "") + (map.At({x, y}) == N ? "." : std::to_string(map.At({x, y})));
		out += y > low.y ? "/" : "";
	}
	return out;
}

std::string ProblemOf(const char* sheet)
{
	const Result<SpriteSheet> read = FromJson<SpriteSheet>(*ReadJson(sheet), "Sheet");
	return read ? "" : read.GetError().Message;
}

} // namespace

TEST_CASE("What is around a tile is written as three rows")
{
	CHECK_EQ(WriteSides(0), "... .#. ...");
	CHECK_EQ(WriteSides(TileSide::All), "### ### ###");
	CHECK_EQ(WriteSides(1 << TileSide::UpRight | 1 << TileSide::Down), "..# .#. .#.");
	for (int sides = 0; sides < 256; sides++)
		CHECK_EQ(ReadSides(WriteSides(static_cast<uint8_t>(sides))), static_cast<uint8_t>(sides));
	for (const char* wrong : {"", "###", "### #.# ###", "### ### ##", "###-###-###", "### ### ##x", "### ### ### "})
		CHECK_FALSE(ReadSides(wrong));
	CHECK_EQ(AllLooks().size(), 47);
}

TEST_CASE("Auto tiles that contradict themselves are refused with the reason")
{
	const auto check = [](const char* tiles, const char* reason)
	{
		const std::string problem = ProblemOf(("{\"AutoTiles\": " + std::string(tiles) + "}").c_str());
		CHECK_MESSAGE(problem.find(reason) != std::string::npos, problem);
	};
	CHECK_EQ(ProblemOf(R"({"AutoTiles": [{"Name": "Grass", "Frames": [[0, "... .## .##"], [1]], "JoinsWith": ["Path"]},
		{"Name": "Path", "Frames": [[2, "### ### ###", 1, "Grass"]]}]})"),
		"");
	check(R"([{"Name": ""}])", "an auto tile needs a Name");
	check(R"([{"Name": "Grass"}, {"Name": "Grass"}])", "two auto tiles are named \"Grass\"");
	check(R"([{"Name": "Grass", "Frames": [[0, "##"]]}])", "has to be three rows of three");
	check(R"([{"Name": "Grass", "Frames": [[0], [0]]}])", "the frame 0 is in two auto tiles or twice in one");
	check(R"([{"Name": "Grass", "Frames": [[4]]}, {"Name": "Sand", "Frames": [[4]]}])", "\"Grass\" and \"Sand\"");
	check(R"([{"Name": "Grass", "JoinsWith": ["Sand"]}])", "joins with \"Sand\", which is no other auto tile");
	check(R"([{"Name": "Grass", "JoinsWith": ["Grass"]}])", "joins with \"Grass\", which is no other auto tile");
	check(R"([{"Name": "Grass", "Frames": [[0, "### ### ###", 1, "Sand"]]}])", "is against \"Sand\"");
	check(R"([{"Name": "Grass", "Frames": [[0, "### ### ###", -1]]}])", "Weight");

	// Read again it is the same, and a sheet without any is written as before there were some.
	SpriteSheet sheet{.AutoTiles = {Made("Grass", AllLooks())}};
	sheet.AutoTiles[0].Frames[3].Weight = 2.5f;
	const Json written = ToJson(sheet);
	const Result<SpriteSheet> again = FromJson<SpriteSheet>(written, "Sheet");
	REQUIRE(again.IsOk());
	CHECK_EQ(WriteJson(ToJson(*again)), WriteJson(written));
	CHECK(again->AutoTiles[0].Frames == sheet.AutoTiles[0].Frames);
}

TEST_CASE("With all 47 tiles each cell shows exactly what is around it, however it was painted")
{
	const std::vector<uint8_t> looks = AllLooks();
	const SpriteSheet sheet{.AutoTiles = {Made("Grass", looks)}};
	const AutoTileRules rules(sheet);
	CHECK_EQ(rules.Find("Grass"), 0);
	CHECK_EQ(rules.Find("Sand"), AutoTileRules::None);
	CHECK_EQ(rules.Of(46), 0);
	CHECK_EQ(rules.Of(47), AutoTileRules::None);
	CHECK_EQ(rules.Of(N), AutoTileRules::None);

	TileMap map;
	std::mt19937 random(7);
	for (int stroke = 0; stroke < 300; stroke++)
	{
		std::vector<CellTile> put;
		ivec2 at(int(random() % 24) - 12, int(random() % 24) - 12);
		const int tile = stroke % 3 == 2 ? N : AutoTileRules::Choice(0);
		for (int i = 0; i < 9; i++)
		{
			put.push_back({at, tile});
			at += s_CellsAround[random() % 8];
		}
		Lay(map, rules, put);
		for (int y = -24; y <= 24; y++)
			for (int x = -24; x <= 24; x++)
			{
				const int there = map.At({x, y});
				if (there == N)
					continue;
				uint8_t sides = 0;
				for (int side = 0; side < 8; side++)
					sides |= static_cast<uint8_t>((map.At(ivec2(x, y) + s_CellsAround[side]) != N ? 1 : 0) << side);
				REQUIRE_EQ(WriteSides(looks[static_cast<size_t>(there)]), WriteSides(DropLooseCorners(sides)));
			}
	}
}

TEST_CASE("A block of nine tiles is enough, and what it has no tile for gets the closest")
{
	const AutoTileRules rules(SpriteSheet{.AutoTiles = {Made("Grass", BlockLooks())}});
	const int grass = AutoTileRules::Choice(0);
	TileMap map;
	Lay(map, rules, Area({0, 0}, {3, 2}, grass));
	CHECK_EQ(Text(map, {0, 0}, {3, 2}), "0 1 1 2/3 4 4 5/6 7 7 8");
	// What is painted beside it makes the edge go away, and only what changed is put.
	const std::vector<CellTile> more = rules.Choose(map, Area({4, 0}, {4, 2}, grass));
	CHECK_EQ(more.size(), 6);
	for (const auto& [cell, tile] : more)
		map.Put(cell, tile);
	CHECK_EQ(Text(map, {0, 0}, {4, 2}), "0 1 1 1 2/3 4 4 4 5/6 7 7 7 8");
	// Erased again it is what it was.
	Lay(map, rules, Area({4, 0}, {4, 2}, N));
	CHECK_EQ(Text(map, {0, 0}, {4, 2}), "0 1 1 2 ./3 4 4 5 ./6 7 7 8 .");
	// A hole has no inner corners in this block: the center is what looks most like one.
	Lay(map, rules, Area({0, 0}, {4, 4}, grass));
	Lay(map, rules, Area({2, 2}, {2, 2}, N));
	CHECK_EQ(Text(map, {0, 0}, {4, 4}), "0 1 1 1 2/3 4 7 4 5/3 5 . 3 5/3 4 1 4 5/6 7 7 7 8");
	// Sixteen know sides only, so also a line and a single cell are right.
	std::vector<uint8_t> sixteen;
	for (int i = 0; i < 16; i++)
	{
		uint8_t sides = 0;
		constexpr int Sides[] = {TileSide::Up, TileSide::Right, TileSide::Down, TileSide::Left};
		for (int side = 0; side < 4; side++)
			sides |= static_cast<uint8_t>((i >> side & 1) << Sides[side]);
		sixteen.push_back(sides);
	}
	const AutoTileRules line(SpriteSheet{.AutoTiles = {Made("Pipe", sixteen)}});
	map = {};
	Lay(map, line, Area({0, 0}, {2, 0}, grass));
	Lay(map, line, Area({1, 1}, {1, 1}, grass));
	Lay(map, line, Area({9, 9}, {9, 9}, grass));
	CHECK_EQ(Text(map, {0, 0}, {2, 1}), ". 4 ./2 11 8");
	CHECK_EQ(map.At({9, 9}), 0);
}

TEST_CASE("Of several tiles for one place one is chosen by its weight, and it stays")
{
	AutoTile grass = Made("Grass", BlockLooks());
	grass.Frames.push_back({.Frame = 9, .Weight = 0.5f});
	grass.Frames.push_back({.Frame = 10, .Weight = 0});
	const AutoTileRules rules(SpriteSheet{.AutoTiles = {grass}});
	const std::vector<CellTile> all = Area({0, 0}, {99, 99}, AutoTileRules::Choice(0));
	TileMap map;
	Lay(map, rules, all);
	std::map<int, int> counts;
	for (int y = 1; y < 99; y++)
		for (int x = 1; x < 99; x++)
			counts[map.At({x, y})]++;
	CHECK_EQ(counts.size(), 2);
	CHECK_EQ(double(counts[4]) / counts[9], doctest::Approx(2).epsilon(0.08));
	CHECK_EQ(counts[10], 0);

	// Painted a second time nothing changes, nor when something beside it does, nor what was put there by hand.
	Lay(map, rules, std::vector<CellTile>{{{50, 50}, 10}});
	CHECK_EQ(map.At({50, 50}), 10);
	const TileMap before = map;
	Lay(map, rules, all);
	Lay(map, rules, std::vector<CellTile>{{{100, 50}, AutoTileRules::Choice(0)}, {{-1, 7}, N}});
	for (int y = 1; y < 99; y++)
		for (int x = 1; x < 99; x++)
			REQUIRE_EQ(map.At({x, y}), before.At({x, y}));
	// The same map is made anew wherever a stroke began.
	std::vector<CellTile> reversed = all;
	std::ranges::reverse(reversed);
	TileMap other;
	Lay(other, rules, reversed);
	CHECK_EQ(other.At({31, 41}), before.At({31, 41}));
	CHECK_EQ(other.At({59, 26}), before.At({59, 26}));
}

TEST_CASE("A tile that is only put by hand is not chosen, even where it alone would fit, and stays where it was put")
{
	AutoTile grass = Made("Grass", BlockLooks());
	grass.Frames.push_back({.Frame = 9, .Around = WriteSides(0), .Weight = 0});
	const AutoTileRules rules(SpriteSheet{.AutoTiles = {grass}});
	const std::vector<CellTile> one{{{0, 0}, AutoTileRules::Choice(0)}};
	TileMap map;
	Lay(map, rules, one);
	CHECK_EQ(map.At({0, 0}), 0); // The closest of the others.
	Lay(map, rules, std::vector<CellTile>{{{0, 0}, 9}});
	Lay(map, rules, one);
	CHECK_EQ(map.At({0, 0}), 9);
	// An auto tile that has no others is painted with these.
	for (AutoTileFrame& frame : grass.Frames)
		frame.Weight = 0;
	TileMap other;
	Lay(other, AutoTileRules(SpriteSheet{.AutoTiles = {grass}}), one);
	CHECK_EQ(other.At({0, 0}), 9);
}

TEST_CASE("Two auto tiles meet: with an edge each, joined, or with tiles that show the other")
{
	const std::vector<uint8_t> block = BlockLooks();
	const int a = AutoTileRules::Choice(0), b = AutoTileRules::Choice(1);
	const auto laid = [&](const SpriteSheet& sheet)
	{
		const AutoTileRules rules(sheet);
		TileMap map;
		Lay(map, rules, Area({0, 0}, {5, 2}, a));
		Lay(map, rules, Area({3, 0}, {5, 2}, b));
		return Text(map, {0, 0}, {5, 2});
	};
	SpriteSheet sheet{.AutoTiles = {Made("Grass", block), Made("Sand", block, 10)}};
	CHECK_EQ(laid(sheet), "0 1 2 10 11 12/3 4 5 13 14 15/6 7 8 16 17 18");
	// One that shows the other and is only put by hand is not there on its own, so both need their edge.
	sheet.AutoTiles[0].Frames.push_back({.Frame = 9, .Around = WriteSides(block[5]), .Weight = 0, .Against = "Sand"});
	CHECK_EQ(laid(sheet), "0 1 2 10 11 12/3 4 5 13 14 15/6 7 8 16 17 18");
	sheet.AutoTiles[0].Frames.pop_back();
	sheet.AutoTiles[1].JoinsWith = {"Grass"}; // Said once it goes for both.
	CHECK_EQ(laid(sheet), "0 1 1 11 11 12/3 4 4 14 14 15/6 7 7 17 17 18");
	// Sand has tiles with grass beyond their edges, and others for where nothing is. Grass has no edge there then.
	sheet.AutoTiles[1].JoinsWith.clear();
	for (int i = 0; i < 9; i++)
		sheet.AutoTiles[1].Frames.push_back(
			{.Frame = 20 + i, .Around = WriteSides(block[static_cast<size_t>(i)]), .Against = "Grass"});
	CHECK_EQ(laid(sheet), "0 1 1 20 11 12/3 4 4 23 14 15/6 7 7 26 17 18");

	// Not only where it is painted: also when the other one is put beside it.
	const AutoTileRules rules(sheet);
	TileMap map;
	Lay(map, rules, Area({3, 0}, {5, 2}, b));
	CHECK_EQ(Text(map, {3, 0}, {5, 2}), "10 11 12/13 14 15/16 17 18");
	Lay(map, rules, Area({0, 0}, {2, 2}, a));
	CHECK_EQ(Text(map, {0, 0}, {5, 2}), "0 1 1 20 11 12/3 4 4 23 14 15/6 7 7 26 17 18");
}

TEST_CASE("A tile that is put by its number lies as it was put, and nothing beside it changes")
{
	const AutoTileRules rules(SpriteSheet{.AutoTiles = {Made("Grass", BlockLooks())}});
	const int grass = AutoTileRules::Choice(0);
	TileMap map;
	Lay(map, rules, Area({0, 0}, {2, 2}, grass));
	const int turned = Tile{4, true, false, true}.Pack();
	CHECK_EQ(rules.Choose(map, std::vector<CellTile>{{{3, 1}, turned}}).size(), 1);
	CHECK_EQ(rules.Choose(map, std::vector<CellTile>{{{3, 1}, 77}}).size(), 1);
	map.Put({3, 1}, turned);
	// But it belongs to the auto tile, so what is painted later joins with it.
	Lay(map, rules, std::vector<CellTile>{{{4, 1}, grass}});
	CHECK_EQ(map.At({4, 1}), 2); // It goes on to the left. For a row that is one tile high the block has none.
	// The last one counts when a cell is named twice.
	const std::vector<CellTile> twice = {{{9, 9}, grass}, {{9, 9}, 77}};
	REQUIRE_EQ(rules.Choose(map, twice).size(), 1);
	CHECK_EQ(rules.Choose(map, twice)[0].second, 77);
	// Without any rules everything is put as it is.
	CHECK(AutoTileRules().IsEmpty());
	CHECK_EQ(AutoTileRules().Choose(map, std::vector<CellTile>{{{0, 0}, N}, {{1, 1}, 5}}).size(), 2);
}

TEST_SUITE_END();
