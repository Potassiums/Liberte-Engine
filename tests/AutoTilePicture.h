#pragma once
// Draws the tiles of an auto tile, so that tests of every kind have some: a ground with an edge around it.
#include "Engine/Assets/SpriteSheet.h"
#include "Engine/Core/Image.h"

#include <algorithm>
#include <array>
#include <set>
#include <vector>

namespace Tests
{

using namespace Engine;

struct AutoTileLook
{
	std::array<uint8_t, 4> Fill = {90, 170, 80, 255};
	std::array<uint8_t, 4> Edge = {40, 90, 50, 255};
	std::array<uint8_t, 4> Beyond = {0, 0, 0, 0};
	int Uneven = 12; // How far the fill's pixels differ from each other, as in a painted picture.
};

// `sides` as in TileSide. Beyond a closed side an eighth of the tile is something else.
inline void DrawAutoTile(Image& picture, uvec2 at, uint32_t size, uint8_t sides, const AutoTileLook& look = {})
{
	const int last = static_cast<int>(size) - 1, thin = std::max(static_cast<int>(size) / 8, 1);
	const auto isClosed = [&](int side) { return (sides >> side & 1) == 0; };
	for (int y = 0; y <= last; y++)
		for (int x = 0; x <= last; x++)
		{
			// How far it is into the tile, from where it ends.
			int depth = last;
			const int left = x, right = last - x, up = y, down = last - y;
			const auto close = [&](int side, int distance)
			{
				if (isClosed(side))
					depth = std::min(depth, distance);
			};
			close(TileSide::Left, left);
			close(TileSide::Right, right);
			close(TileSide::Up, up);
			close(TileSide::Down, down);
			close(TileSide::UpLeft, std::max(up, left));
			close(TileSide::UpRight, std::max(up, right));
			close(TileSide::DownLeft, std::max(down, left));
			close(TileSide::DownRight, std::max(down, right));
			std::array<uint8_t, 4> color = depth < thin ? look.Beyond : depth < thin * 2 ? look.Edge : look.Fill;
			if (depth >= thin * 2 && look.Uneven > 0)
				for (int i = 0; i < 3; i++)
					color[static_cast<size_t>(i)] = static_cast<uint8_t>(
						std::clamp(color[static_cast<size_t>(i)] + (x * 7 + y * 13 + x * y) % look.Uneven, 0, 255));
			std::ranges::copy(color, picture.At(at.x + static_cast<uint32_t>(x), at.y + static_cast<uint32_t>(y)));
		}
}

inline std::vector<uint8_t> AllLooks() // The 47 that differ: of a corner without both sides nothing is seen.
{
	std::set<uint8_t> looks;
	for (int sides = 0; sides < 256; sides++)
		looks.insert(DropLooseCorners(static_cast<uint8_t>(sides)));
	return {looks.begin(), looks.end()};
}

// As most sheets have them: a block of 3 x 3 with corners, edges and the center.
inline std::vector<uint8_t> BlockLooks(ivec2 size = {3, 3})
{
	std::vector<uint8_t> looks;
	for (int y = 0; y < size.y; y++)
		for (int x = 0; x < size.x; x++)
		{
			uint8_t sides = TileSide::All;
			const auto close = [&](int side, bool isClosed)
			{ sides &= static_cast<uint8_t>(isClosed ? ~(1 << side) : 255); };
			close(TileSide::Left, x == 0);
			close(TileSide::Right, x == size.x - 1);
			close(TileSide::Up, y == 0);
			close(TileSide::Down, y == size.y - 1);
			looks.push_back(DropLooseCorners(sides));
		}
	return looks;
}

// The tiles row by row, `columns` in each.
inline Image DrawAutoTiles(
	const std::vector<uint8_t>& looks, uint32_t columns, uint32_t size, const AutoTileLook& look = {})
{
	const uint32_t rows = (static_cast<uint32_t>(looks.size()) + columns - 1) / columns;
	Image picture(columns * size, rows * size);
	for (uint32_t i = 0; i < looks.size(); i++)
		DrawAutoTile(picture, uvec2(i % columns, i / columns) * size, size, looks[i], look);
	return picture;
}

} // namespace Tests
