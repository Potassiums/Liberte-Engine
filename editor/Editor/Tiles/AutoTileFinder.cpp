#include "Editor/Tiles/AutoTileFinder.h"

#include "Engine/Core/Image.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <set>
#include <tuple>

namespace Engine::Editor
{

namespace
{

constexpr size_t LeastToCompare = 9; // Tiles. Of fewer the arrangement says more than the pixels.
constexpr size_t LeastLooks = 9;     // Different ones, as a block of 3 x 3 has them.
constexpr float LeastEdge = 0.08f;   // How far the border of an edge is from that of a center, as a color from 0 to 1.
constexpr float LeastEdgeInside = 0.25f; // The same from the inside of its own tile, which may have a pattern.
constexpr float MostOfSame = 0.12f;      // The same between two centers that look alike.
using Borders = std::array<vec4, 8>;     // The mean color at each side and corner, multiplied with its opacity.

bool Joins(uint8_t sides, int side)
{
	return (sides >> side & 1) != 0;
}

vec4 MeanOf(const Image& picture, uvec2 low, uvec2 high)
{
	dvec4 sum(0);
	for (uint32_t y = low.y; y < high.y; y++)
		for (uint32_t x = low.x; x < high.x; x++)
		{
			const uint8_t* pixel = picture.At(x, y);
			const double opacity = pixel[3] / 255.0;
			sum += dvec4(pixel[0] / 255.0 * opacity, pixel[1] / 255.0 * opacity, pixel[2] / 255.0 * opacity, opacity);
		}
	return vec4(sum / double((high.x - low.x) * (high.y - low.y)));
}

bool HasPixels(const Image& picture, const SpriteFrame& frame)
{
	const uvec2 low(frame.At), high(frame.At + frame.Size);
	for (uint32_t y = low.y; y < high.y; y++)
		for (uint32_t x = low.x; x < high.x; x++)
			if (picture.At(x, y)[3] > 0)
				return true;
	return false;
}

// Of a corner only its outermost pixels, because an inner corner takes no more. Of a side its middle, where the corners
// beside it do not reach.
Borders BordersOf(const Image& picture, const SpriteFrame& frame)
{
	const uvec2 at(frame.At), size(frame.Size), thin = glm::max((size + 4u) / 8u, uvec2(1)), quarter = size / 4u;
	Borders borders;
	int side = 0;
	for (int row = 0; row < 3; row++)
		for (int column = 0; column < 3; column++)
		{
			if (row == 1 && column == 1)
				continue;
			const ivec2 place(column, row);
			uvec2 low(0), high(size);
			for (int axis = 0; axis < 2; axis++)
			{
				if (place[axis] == 0)
					high[axis] = thin[axis];
				else if (place[axis] == 2)
					low[axis] = size[axis] - thin[axis];
				else
				{
					low[axis] = quarter[axis];
					high[axis] = std::max(size[axis] - quarter[axis], quarter[axis] + 1);
				}
			}
			borders[static_cast<size_t>(side++)] = MeanOf(picture, at + low, at + high);
		}
	return borders;
}

vec4 InsideOf(const Image& picture, const SpriteFrame& frame)
{
	const uvec2 at(frame.At), size(frame.Size), quarter = size / 4u;
	return MeanOf(picture, at + quarter, at + glm::max(size - quarter, quarter + 1u));
}

float SpreadOf(const Borders& borders) // Of a center all sides look alike.
{
	vec4 mean(0);
	for (const vec4& border : borders)
		mean += border / 8.0f;
	float most = 0;
	for (const vec4& border : borders)
		most = std::max(most, glm::distance(border, mean));
	return most;
}

// Each tile in turn is taken for the center: what looks there as the center does, joins. In a real set a corner never
// joins without both sides next to it, and the tiles are different from each other. That is only so for the right one.
std::optional<std::vector<uint8_t>> FindByBorders(const std::vector<Borders>& tiles)
{
	const size_t count = tiles.size();
	if (count < LeastToCompare)
		return {};
	struct Try
	{
		int Score = 0;
		float Spread = 0;
		float Margin = 0; // Between what joins and what does not.
		std::vector<uint8_t> Sides;
	};
	Try best;
	for (size_t center = 0; center < count; center++)
	{
		std::vector<std::array<float, 8>> distances(count);
		for (size_t i = 0; i < count; i++)
			for (size_t side = 0; side < 8; side++)
				distances[i][side] = glm::distance(tiles[i][side], tiles[center][side]);
		const float spread = SpreadOf(tiles[center]);
		for (float limit = 0.01f; limit < 1; limit *= 1.4f)
		{
			Try one{.Spread = spread, .Sides = std::vector<uint8_t>(count)};
			int wrong = 0;
			float in = 0, out = 2;
			for (size_t i = 0; i < count; i++)
			{
				uint8_t sides = 0;
				for (size_t side = 0; side < 8; side++)
				{
					const float distance = distances[i][side];
					(distance <= limit ? in : out) =
						distance <= limit ? std::max(in, distance) : std::min(out, distance);
					sides |= static_cast<uint8_t>((distance <= limit ? 1 : 0) << side);
				}
				one.Sides[i] = DropLooseCorners(sides);
				wrong += one.Sides[i] != sides ? 1 : 0;
			}
			if (static_cast<size_t>(wrong) * 10 > count)
				continue;
			const std::set<uint8_t> looks(one.Sides.begin(), one.Sides.end());
			if (looks.size() < LeastLooks)
				continue;
			one.Score = static_cast<int>(looks.size()) - 2 * wrong;
			one.Margin = out / (in + 0.005f);
			if (best.Sides.empty() ||
				std::tuple(one.Score, -one.Spread, one.Margin) > std::tuple(best.Score, -best.Spread, best.Margin))
				best = std::move(one);
		}
	}
	return best.Sides.empty() ? std::nullopt : std::optional(std::move(best.Sides));
}

// By where they are: the outer ones of a block are its edges, if they look like some. In a block of 4 x 4 the last
// column and the last row are one tile thin.
std::vector<uint8_t> FindByPlace(
	const std::vector<Borders>& tiles, const std::vector<vec4>& insides, const std::vector<vec2>& places)
{
	std::array<std::vector<float>, 2> lines;
	for (int axis = 0; axis < 2; axis++)
	{
		std::vector<float>& line = lines[static_cast<size_t>(axis)];
		for (const vec2& place : places)
			line.push_back(place[axis]);
		std::ranges::sort(line);
		const auto again = std::ranges::unique(line);
		line.erase(again.begin(), again.end());
	}
	const ivec2 size(lines[0].size(), lines[1].size());
	std::vector<ivec2> cells;
	for (const vec2& place : places)
		cells.push_back({std::ranges::find(lines[0], place.x) - lines[0].begin(),
			std::ranges::find(lines[1], place.y) - lines[1].begin()});
	const auto tileAt = [&](ivec2 cell) -> const Borders*
	{
		const auto found = std::ranges::find(cells, cell);
		return found == cells.end() ? nullptr : &tiles[static_cast<size_t>(found - cells.begin())];
	};
	// Whether the outer tiles look different there from those next to them. Variants of one tile do not.
	const auto isEdge = [&](int side)
	{
		const int axis = side == TileSide::Left || side == TileSide::Right ? 0 : 1;
		if (size[axis] < 2) // There is nothing to compare it with but itself.
		{
			float sum = 0;
			for (size_t i = 0; i < tiles.size(); i++)
				sum += glm::distance(tiles[i][static_cast<size_t>(side)], insides[i]);
			return sum / static_cast<float>(tiles.size()) > LeastEdgeInside;
		}
		const bool isFirst = side == TileSide::Left || side == TileSide::Up;
		float sum = 0, number = 0;
		for (int i = 0; i < size[1 - axis]; i++)
		{
			ivec2 outer(i), inner(i);
			outer[axis] = isFirst ? 0 : size[axis] - 1;
			inner[axis] = isFirst ? 1 : size[axis] - 2;
			const Borders *a = tileAt(outer), *b = tileAt(inner);
			if (!a || !b)
				continue;
			sum += glm::distance((*a)[static_cast<size_t>(side)], (*b)[static_cast<size_t>(side)]);
			number++;
		}
		return number > 0 && sum / number > LeastEdge;
	};
	const bool left = isEdge(TileSide::Left), right = isEdge(TileSide::Right), up = isEdge(TileSide::Up),
			   down = isEdge(TileSide::Down);
	const bool isSixteen = size == ivec2(4) && tiles.size() == 16 && left && right && up && down;
	std::vector<uint8_t> all;
	for (const ivec2 cell : cells)
	{
		const ivec2 last = isSixteen ? ivec2(2) : size - 1;
		uint8_t sides = TileSide::All;
		const auto close = [&](int side, bool isClosed)
		{
			if (isClosed)
				sides &= static_cast<uint8_t>(~(1 << side));
		};
		close(TileSide::Left, left && (cell.x == 0 || cell.x > last.x));
		close(TileSide::Right, right && cell.x >= last.x);
		close(TileSide::Up, up && (cell.y == 0 || cell.y > last.y));
		close(TileSide::Down, down && cell.y >= last.y);
		all.push_back(DropLooseCorners(sides));
	}
	return all;
}

} // namespace

FoundAutoTile FindAutoTile(const Image& picture, const SpriteSheet& sheet, std::span<const int> frames)
{
	const uvec2 size(picture.Width, picture.Height);
	std::vector<Borders> tiles;
	std::vector<vec4> insides;
	std::vector<vec2> places;
	FoundAutoTile found;
	for (const int number : frames)
	{
		const std::optional<SpriteFrame> frame = sheet.FrameAt(number, size);
		if (!frame || !HasPixels(picture, *frame))
			continue;
		tiles.push_back(BordersOf(picture, *frame));
		insides.push_back(InsideOf(picture, *frame));
		places.push_back(frame->At);
		found.Frames.push_back({.Frame = number});
	}
	const std::optional<std::vector<uint8_t>> byBorders = FindByBorders(tiles);
	const std::vector<uint8_t> sides = byBorders ? *byBorders : FindByPlace(tiles, insides, places);
	found.IsCompared = byBorders.has_value();
	found.IsSure = byBorders || tiles.size() <= LeastToCompare;
	for (size_t i = 0; i < sides.size(); i++)
		found.Frames[i].Around = WriteSides(sides[i]);
	return found;
}

std::optional<std::string> FindAgainst(
	const Image& picture, const SpriteSheet& sheet, const AutoTile& tile, std::span<const AutoTileFrame> frames)
{
	const uvec2 size(picture.Width, picture.Height);
	// What is seen in a corner that joins on neither side is farthest from the tile itself.
	vec4 beyond(0);
	float count = 0, opacity = 0, open = 0;
	constexpr std::array<std::array<int, 3>, 4> Corners = {{{TileSide::UpLeft, TileSide::Up, TileSide::Left},
		{TileSide::UpRight, TileSide::Up, TileSide::Right}, {TileSide::DownLeft, TileSide::Down, TileSide::Left},
		{TileSide::DownRight, TileSide::Down, TileSide::Right}}};
	const auto centerOf = [&](const AutoTile& one) -> std::optional<vec4>
	{
		for (const AutoTileFrame& frame : one.Frames)
			if (const std::optional<SpriteFrame> look = sheet.FrameAt(frame.Frame, size);
				look && DropLooseCorners(ReadSides(frame.Around).value_or(0)) == TileSide::All)
			{
				vec4 mean(0);
				for (const vec4& border : BordersOf(picture, *look))
					mean += border / 8.0f;
				return mean;
			}
		return {};
	};
	for (const AutoTileFrame& frame : frames)
	{
		const std::optional<SpriteFrame> look = sheet.FrameAt(frame.Frame, size);
		const uint8_t sides = ReadSides(frame.Around).value_or(TileSide::All);
		if (!look)
			continue;
		const Borders borders = BordersOf(picture, *look);
		for (const auto& [corner, a, b] : Corners)
			if (!Joins(sides, a) && !Joins(sides, b))
			{
				beyond += borders[static_cast<size_t>(corner)];
				count++;
			}
		for (int side = 0; side < 8; side++)
			if (!Joins(sides, side))
			{
				opacity += borders[static_cast<size_t>(side)].a;
				open++;
			}
	}
	if (count > 0)
		beyond /= count;
	// Without a corner the edges tell at least whether there is anything.
	if (count > 0 ? beyond.a < 0.5f : open > 0 && opacity / open < 0.5f)
		return "";
	if (count == 0)
		return {};
	const std::optional<vec4> own = centerOf(tile);
	if (!own)
		return {};
	std::optional<std::string> best;
	float least = std::min(MostOfSame, glm::distance(beyond, *own));
	for (const AutoTile& other : sheet.AutoTiles)
		if (other.Name != tile.Name)
			if (const std::optional<vec4> center = centerOf(other); center && glm::distance(beyond, *center) < least)
			{
				least = glm::distance(beyond, *center);
				best = other.Name;
			}
	return best;
}

} // namespace Engine::Editor
