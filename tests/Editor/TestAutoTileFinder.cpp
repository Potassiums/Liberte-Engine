#include "AutoTilePicture.h"
#include "Editor/Tiles/AutoTileFinder.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <numeric>
#include <random>

using namespace Engine;
using namespace Engine::Editor;
using namespace Tests;

TEST_SUITE_BEGIN("AutoTileFinder");

namespace
{

constexpr AutoTileLook Island;                                // Nothing around it.
constexpr AutoTileLook Shore{.Beyond = {200, 180, 120, 255}}; // Sand around it.
constexpr AutoTileLook Wall{.Fill = {120, 120, 130, 255}, .Edge = {70, 70, 80, 255}, .Beyond = {30, 30, 36, 255}};

std::vector<int> Numbers(size_t count)
{
	std::vector<int> numbers(count);
	std::iota(numbers.begin(), numbers.end(), 0);
	return numbers;
}

// What was not found as it was drawn.
std::string Wrong(
	const std::vector<uint8_t>& looks, uint32_t columns, uint32_t size, const AutoTileLook& look, bool isSure = true)
{
	const FoundAutoTile found =
		FindAutoTile(DrawAutoTiles(looks, columns, size, look), {.CellSize = vec2(float(size))}, Numbers(looks.size()));
	CHECK_EQ(found.IsSure, isSure);
	if (found.Frames.size() != looks.size())
		return "found " + std::to_string(found.Frames.size());
	std::string wrong;
	for (size_t i = 0; i < looks.size(); i++)
		if (found.Frames[i].Frame != static_cast<int>(i) || found.Frames[i].Around != WriteSides(looks[i]))
			wrong += std::to_string(i) + ": " + found.Frames[i].Around + " and not " + WriteSides(looks[i]) + "; ";
	return wrong;
}

std::vector<uint8_t>
Sixteen() // As they are often drawn: a block of 3 x 3, a column and a row one tile thin, and one alone.
{
	std::vector<uint8_t> looks;
	for (int y = 0; y < 4; y++)
		for (int x = 0; x < 4; x++)
		{
			uint8_t sides = TileSide::All;
			const auto close = [&](int side, bool isClosed)
			{ sides &= static_cast<uint8_t>(isClosed ? ~(1 << side) : 255); };
			close(TileSide::Left, x == 0 || x == 3);
			close(TileSide::Right, x >= 2);
			close(TileSide::Up, y == 0 || y == 3);
			close(TileSide::Down, y >= 2);
			looks.push_back(DropLooseCorners(sides));
		}
	return looks;
}

} // namespace

TEST_CASE("The usual layouts are recognized by their pixels, in any order")
{
	std::vector<uint8_t> thirteen = BlockLooks();
	for (const int corner : {TileSide::UpLeft, TileSide::UpRight, TileSide::DownLeft, TileSide::DownRight})
		thirteen.push_back(static_cast<uint8_t>(~(1 << corner)));
	for (const AutoTileLook& look : {Island, Shore, Wall})
		for (const uint32_t size : {8u, 16u, 24u, 32u})
		{
			CAPTURE(size);
			CAPTURE(look.Beyond[0]);
			CHECK_EQ(Wrong(BlockLooks(), 3, size, look), "");
			CHECK_EQ(Wrong(thirteen, 5, size, look), "");
			CHECK_EQ(Wrong(Sixteen(), 4, size, look), "");
			CHECK_EQ(Wrong(AllLooks(), 8, size, look), "");
			std::vector<uint8_t> mixed = AllLooks();
			std::shuffle(mixed.begin(), mixed.end(), std::mt19937(3));
			CHECK_EQ(Wrong(mixed, 7, size, look), "");
		}
}

TEST_CASE("Variants of the center are centers too")
{
	std::vector<uint8_t> looks = BlockLooks();
	looks.insert(looks.end(), 3, TileSide::All);
	Image picture = DrawAutoTiles(looks, 3, 16, Shore);
	for (uint32_t i = 0; i < 3; i++) // A flower in each, another place each time.
		std::fill_n(picture.At(i * 16 + 5 + i * 2, 3 * 16 + 7), 8, uint8_t(255));
	const FoundAutoTile found = FindAutoTile(picture, {.CellSize = vec2(16)}, Numbers(12));
	CHECK(found.IsSure);
	for (size_t i = 0; i < 12; i++)
		CHECK_EQ(found.Frames[i].Around, WriteSides(looks[i]));
}

TEST_CASE("Few tiles, or some that look alike, are told by where they lie")
{
	// A platform of one row, and a column.
	for (const AutoTileLook& look : {Island, Shore, Wall})
	{
		CHECK_EQ(Wrong(BlockLooks({3, 1}), 3, 16, look), "");
		CHECK_EQ(Wrong(BlockLooks({1, 3}), 1, 16, look), "");
		CHECK_EQ(Wrong(BlockLooks({1, 1}), 1, 16, look), "");
	}
	const FoundAutoTile alike = FindAutoTile(
		DrawAutoTiles(std::vector<uint8_t>(4, TileSide::All), 4, 16, Shore), {.CellSize = vec2(16)}, Numbers(4));
	for (const AutoTileFrame& frame : alike.Frames)
		CHECK_EQ(frame.Around, "### ### ###"); // Four variants.

	// Cells with nothing in them are no tiles.
	Image picture = DrawAutoTiles(BlockLooks(), 3, 16, Shore);
	for (uint32_t y = 16; y < 32; y++)
		std::fill_n(picture.At(16, y), 16 * 4, uint8_t(0));
	CHECK_EQ(FindAutoTile(picture, {.CellSize = vec2(16)}, Numbers(9)).Frames.size(), 8);
	CHECK(FindAutoTile(Image(32, 32), {.CellSize = vec2(16)}, Numbers(4)).Frames.empty());
	// Many that look alike are taken for variants, but nobody should trust that.
	const FoundAutoTile many = FindAutoTile(
		DrawAutoTiles(std::vector<uint8_t>(12, TileSide::All), 4, 16, Shore), {.CellSize = vec2(16)}, Numbers(12));
	CHECK_FALSE(many.IsSure);
	CHECK_EQ(many.Frames[0].Around, "### ### ###");
}

TEST_CASE("What a tile shows beyond its edges is the auto tile that looks like it")
{
	Image picture(3 * 16, 9 * 16);
	const AutoTileLook sand{.Fill = {200, 180, 120, 255}, .Edge = {150, 130, 80, 255}, .Uneven = 6};
	const auto draw = [&](uint32_t row, const AutoTileLook& look)
	{
		const std::vector<uint8_t> looks = BlockLooks();
		for (uint32_t i = 0; i < 9; i++)
			DrawAutoTile(picture, uvec2(i % 3, row + i / 3) * 16u, 16, looks[i], look);
	};
	draw(0, Shore);
	draw(3, sand);
	draw(6, Wall);
	SpriteSheet sheet{.CellSize = vec2(16)};
	for (const auto& [name, first] : {std::pair("Grass", 0), std::pair("Sand", 9), std::pair("Wall", 18)})
	{
		std::vector<int> frames(9);
		std::iota(frames.begin(), frames.end(), first);
		sheet.AutoTiles.push_back({.Name = name, .Frames = FindAutoTile(picture, sheet, frames).Frames});
	}
	const auto against = [&](size_t which)
	{ return FindAgainst(picture, sheet, sheet.AutoTiles[which], sheet.AutoTiles[which].Frames).value_or("?"); };
	CHECK_EQ(against(0), "Sand");
	CHECK_EQ(against(1), "");  // There is nothing.
	CHECK_EQ(against(2), "?"); // There is something, and it looks like none of the others.
	// One corner is enough if the center is known. An edge does not tell, and neither does a corner by itself.
	const AutoTile& grass = sheet.AutoTiles[0];
	const std::span<const AutoTileFrame> frames(grass.Frames);
	CHECK_EQ(FindAgainst(picture, sheet, grass, frames.first(1)).value_or("?"), "Sand");
	CHECK_FALSE(FindAgainst(picture, sheet, grass, frames.subspan(1, 1)));
	const AutoTile corner{.Name = "Grass", .Frames = {grass.Frames[0]}};
	CHECK_FALSE(FindAgainst(picture, sheet, corner, corner.Frames));
}

TEST_SUITE_END();
