#include "Engine/Render/TerrainLevels.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <random>

using namespace Engine;

TEST_SUITE_BEGIN("TerrainLevels");

namespace
{

PlacedGround Placed(ivec2 blocks, vec3 scale = vec3(1), float height = 0)
{
	Terrain terrain;
	terrain.Dug = std::make_shared<const Ground>(blocks, height);
	const mat4 world = WorldFromCells(terrain, *terrain.Dug, glm::scale(mat4(1.0f), scale));
	return {terrain.Dug, world, glm::inverse(world)};
}

RenderCamera EyeAt(vec3 place)
{
	RenderCamera eye;
	eye.Position = place;
	return eye;
}

// As PlaceOnTerrain in Terrain.hlsli, but without the heights.
vec2 MovedCorner(const TerrainLevels& levels, const Shaders::TerrainPatch& square, ivec2 own)
{
	const ivec2 cells = levels.Placed().Cells->Cells();
	const int cell = 1 << square.Level;
	const vec2 place(glm::min(square.Corner + own * cell, cells));
	if (levels.Reach() <= 0 || static_cast<int>(square.Level) >= levels.Last())
		return place;
	const float moved = Shaders::TerrainMorph(
		Shaders::TerrainDistance(place, levels.Eye(), levels.Stretch()), static_cast<float>(32 * cell), levels.Reach());
	if (moved <= 0)
		return place;
	const vec2 next(glm::min(square.Corner + own / 2 * 2 * cell, cells));
	return moved >= 1 ? next : place + (next - place) * moved;
}

// How many edges of the squares have no other one that runs along them the other way. All around the terrain there is
// nothing beside them.
size_t LooseEdges(const TerrainLevels& levels, const std::vector<Shaders::TerrainPatch>& squares)
{
	using Edge = std::array<float, 4>;
	std::map<Edge, int> edges;
	const vec2 cells(levels.Placed().Cells->Cells());
	for (const Shaders::TerrainPatch& square : squares)
	{
		vec2 last = MovedCorner(levels, square, {0, 0});
		for (int i = 1; i <= 128; i++) // Once around it.
		{
			const int side = i / 32, along = i % 32;
			const ivec2 corner = side == 0   ? ivec2(along, 0)
								 : side == 1 ? ivec2(32, along)
								 : side == 2 ? ivec2(32 - along, 32)
								 : side == 3 ? ivec2(0, 32 - along)
											 : ivec2(0, 0);
			const vec2 now = MovedCorner(levels, square, corner);
			if (now == last)
				continue;
			const bool isOuter = (now.x == last.x && (now.x == 0 || now.x == cells.x)) ||
								 (now.y == last.y && (now.y == 0 || now.y == cells.y));
			if (!isOuter)
			{
				edges[{last.x, last.y, now.x, now.y}]++;
				edges[{now.x, now.y, last.x, last.y}]--;
			}
			last = now;
		}
	}
	return static_cast<size_t>(std::ranges::count_if(edges, [](const auto& edge) { return edge.second != 0; }));
}

std::vector<Shaders::TerrainPatch> Choose(const TerrainLevels& levels, const Frustum& frustum = {})
{
	std::vector<Shaders::TerrainPatch> squares;
	levels.Choose(frustum, 0, squares);
	return squares;
}

} // namespace

TEST_CASE("Squares of a terrain meet without holes, wherever the eye is")
{
	std::mt19937 random(7);
	std::uniform_real_distribution<float> share(0, 1);
	struct Kind
	{
		ivec2 Blocks;
		vec3 Scale;
	};
	size_t mostLevels = 0;
	for (const Kind& kind : {Kind{{1, 1}, vec3(1)}, Kind{{3, 5}, vec3(1)}, Kind{{31, 2}, vec3(1)},
			 Kind{{32, 32}, vec3(1)}, Kind{{7, 9}, {10, 1, 1}}, Kind{{6, 6}, {1, 40, 0.25f}}, Kind{{5, 3}, {-1, 1, 1}}})
	{
		const PlacedGround placed = Placed(kind.Blocks, kind.Scale);
		const vec3 half = placed.Box().HalfSize();
		for (int i = 0; i < 40; i++)
		{
			const float detail = i % 4 == 0 ? 0.75f : i % 4 == 1 ? 1.0f : i % 4 == 2 ? 2.0f : 1.3f;
			vec3 at((share(random) * 3 - 1.5f) * half.x, std::exp(share(random) * 9 - 2),
				(share(random) * 3 - 1.5f) * half.z);
			if (i % 5 == 0) // Exactly on corners, where distances are whole numbers.
				at = glm::round(at);
			const TerrainLevels levels(placed, detail, EyeAt(at), 0);
			const std::vector<Shaders::TerrainPatch> squares = Choose(levels);
			CAPTURE(kind.Blocks.x);
			CAPTURE(at.x);
			CAPTURE(at.y);
			CAPTURE(at.z);
			REQUIRE_EQ(LooseEdges(levels, squares), 0);
			// Each cell is in one of them.
			uint64_t covered = 0;
			std::vector<bool> isUsed(10);
			for (const Shaders::TerrainPatch& square : squares)
			{
				const ivec2 size =
					glm::min(square.Corner + (32 << square.Level), placed.Cells->Cells()) - square.Corner;
				covered += static_cast<uint64_t>(size.x) * static_cast<uint64_t>(size.y);
				isUsed[square.Level] = true;
			}
			CHECK_EQ(covered, static_cast<uint64_t>(kind.Blocks.x) * static_cast<uint64_t>(kind.Blocks.y) * 128 * 128);
			mostLevels = std::max(mostLevels, static_cast<size_t>(std::ranges::count(isUsed, true)));
		}
	}
	CHECK_EQ(mostLevels, 6); // On the largest one, seen from within: from squares of 32 cells to some of 1024.
}

TEST_CASE("Ground near the eye is drawn cell by cell, and a large terrain in few squares")
{
	const PlacedGround placed = Placed({32, 32});
	const std::vector<Shaders::TerrainPatch> squares = Choose(TerrainLevels(placed, 1, EyeAt({3, 2, 5}), 0));
	CHECK_LT(squares.size(), 1300);
	const ivec2 below(2051, 2053);
	for (const Shaders::TerrainPatch& square : squares)
	{
		const vec2 nearest = glm::clamp(vec2(below), vec2(square.Corner), vec2(square.Corner + (32 << square.Level)));
		const float distance = glm::distance(nearest, vec2(below));
		if (square.Level > 0) // It would have been divided.
			CHECK_GE(distance, 0.99f * 6 * static_cast<float>(16 << square.Level));
	}
	// From high above nothing is near.
	const std::vector<Shaders::TerrainPatch> high = Choose(TerrainLevels(placed, 1, EyeAt({3, 3000, 5}), 0));
	CHECK(std::ranges::none_of(high, [](const auto& square) { return square.Level < 3; }));
	// But that is counted from its highest place.
	const PlacedGround raised = Placed({32, 32}, vec3(1), 2995);
	const std::vector<Shaders::TerrainPatch> near = Choose(TerrainLevels(raised, 1, EyeAt({3, 3000, 5}), 0));
	CHECK(std::ranges::any_of(near, [](const auto& square) { return square.Level == 0; }));
}

TEST_CASE("A lens that brings what is far away nearer has it drawn as finely as if it were near")
{
	const PlacedGround placed = Placed({32, 32});
	const auto through = [&](float degrees, float detail)
	{
		RenderCamera eye = EyeAt({3, 40, 5});
		eye.Lens.FieldOfView = degrees;
		const TerrainLevels levels(placed, detail, eye, 0);
		CHECK_EQ(LooseEdges(levels, Choose(levels)), 0);
		return levels.Reach();
	};
	CHECK_EQ(through(90, 1), 6);
	CHECK_EQ(through(50, 1), doctest::Approx(6));
	CHECK_EQ(through(8, 1), doctest::Approx(40).epsilon(0.01));
	CHECK_EQ(through(1, 4), 96); // There is an end to it.
}

TEST_CASE("Without a perspective all of a terrain has cells of the same size, by how large a pixel is")
{
	const PlacedGround placed = Placed({4, 4}, {2, 1, 2});
	RenderCamera eye = EyeAt({0, 100, 0});
	eye.Lens.Kind = Projection::Orthographic;
	const auto levelFor = [&](float pixel)
	{
		const TerrainLevels levels(placed, 1, eye, pixel);
		const std::vector<Shaders::TerrainPatch> squares = Choose(levels);
		CHECK_EQ(levels.Reach(), 0);
		CHECK_EQ(LooseEdges(levels, squares), 0);
		CHECK(std::ranges::all_of(squares, [&](const auto& square) { return square.Level == squares[0].Level; }));
		return squares[0].Level;
	};
	CHECK_EQ(levelFor(0.01f), 0);
	CHECK_EQ(levelFor(0.5f), 0); // Four pixels to a cell of two metres.
	CHECK_EQ(levelFor(0.6f), 1);
	CHECK_EQ(levelFor(1), 1);
	CHECK_EQ(levelFor(1000), 4); // There is no coarser one.
}

TEST_CASE("Only squares that a view sees are chosen, by the heights in them")
{
	Terrain terrain;
	terrain.Dug = std::make_shared<const Ground>(
		Ground({2, 2}).WithHeights({40, 40}, {60, 60}, [](ivec2, float) { return 50.0f; }));
	const std::optional<PlacedGround> placed = PlaceGround(terrain, *std::make_unique<AssetDatabase>(), mat4(1.0f));
	REQUIRE(placed);
	const TerrainLevels levels(*placed, 1, EyeAt({0, 60, 0}), 0);
	Frustum above; // What is higher than 20 metres.
	above.Add({0, 1, 0, -20});
	const std::vector<Shaders::TerrainPatch> squares = Choose(levels, above);
	CHECK_EQ(squares.size(), 1);
	CHECK_EQ(squares[0].Corner, ivec2(32, 32));
	Frustum below;
	below.Add({0, -1, 0, -1});
	CHECK(Choose(levels, below).empty());
}

TEST_SUITE_END();
