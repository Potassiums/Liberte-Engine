// What brushes, the generator and grids of heights make of a ground, wherever and however it lies in the world.
#include "Engine/Terrain/Brush.h"
#include "Engine/Terrain/Generate.h"
#include "Engine/Terrain/HeightGrid.h"
#include "Engine/World/Transform.h"
#include "PhysicsFixture.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>
#include <numbers>
#include <numeric>
#include <random>

using namespace Engine;

TEST_SUITE_BEGIN("TerrainBrush");

namespace
{

PlacedGround PlaceAs(Ground ground, const mat4& worldFromEntity = mat4(1.0f), float spacing = 1)
{
	const auto cells = std::make_shared<const Ground>(std::move(ground));
	const mat4 world = WorldFromCells(Terrain{.Spacing = spacing}, *cells, worldFromEntity);
	return {cells, world, glm::inverse(world)};
}

// The same place for another ground of the same size.
PlacedGround With(PlacedGround placed, Ground ground)
{
	placed.Cells = std::make_shared<const Ground>(std::move(ground));
	return placed;
}

vec3 WorldOf(const PlacedGround& placed, ivec2 corner)
{
	return vec3(placed.WorldFromCells * vec4(corner.x, placed.Cells->CornerAt(corner), corner.y, 1));
}

template <class Run>
void ForEachCorner(const Ground& ground, const Run& run)
{
	for (int z = 0; z <= ground.Cells().y; z++)
		for (int x = 0; x <= ground.Cells().x; x++)
			run(ivec2(x, z));
}

// The largest distance between the heights of two grounds of one size.
float Difference(const Ground& a, const Ground& b)
{
	float most = 0;
	ForEachCorner(a, [&](ivec2 corner) { most = std::max(most, std::abs(a.CornerAt(corner) - b.CornerAt(corner))); });
	return most;
}

template <class Height>
Ground MakeGround(ivec2 blocks, const Height& height)
{
	const Ground flat(blocks);
	return flat.WithHeights(ivec2(0), flat.Cells(), [&](ivec2 corner, float) { return height(vec2(corner)); });
}

Ground MakeHills(ivec2 blocks)
{
	return MakeGround(blocks, [](vec2 at)
		{ return 9 * std::sin(at.x * 0.043f) * std::cos(at.y * 0.031f) + std::sin(at.x * 1.3f + at.y * 0.7f); });
}

constexpr TerrainTool AllTools[] = {TerrainTool::Raise, TerrainTool::Lower, TerrainTool::Smooth, TerrainTool::Flatten,
	TerrainTool::Noise, TerrainTool::Ramp};

} // namespace

TEST_CASE("A brush is at its full strength in the middle and at none at its edge")
{
	const BrushWay way{.Falloff = 0.4f};
	CHECK_EQ(way.StrengthAt(0), 1);
	CHECK_EQ(way.StrengthAt(0.6f), 1);
	CHECK_EQ(way.StrengthAt(0.8f), doctest::Approx(0.5));
	CHECK_EQ(way.StrengthAt(1), 0);
	CHECK_EQ(way.StrengthAt(7), 0);
	CHECK_EQ(way.StrengthAt(NAN), 0);
	const BrushWay hard{.Falloff = 0};
	CHECK_EQ(hard.StrengthAt(0.999f), 1);
	CHECK_EQ(hard.StrengthAt(1), 0);
}

TEST_CASE("A brush is round and as strong as asked for in metres of the world, however a terrain is scaled")
{
	const mat4 places[] = {
		mat4(1.0f),
		LocalMatrix({.Position = {100, 5, -30}, .Rotation = FromEulerDegrees({0, 30, 0}), .Scale = {2, 3, 0.5f}}),
		LocalMatrix({.Position = {0, 2, 0}, .Scale = {-1, 1, 1}}),
		LocalMatrix({.Scale = {1, -2, 1}}),
		// Turned below something that is stretched: its cells are no rectangles.
		LocalMatrix({.Scale = {2, 1, 1}}) * LocalMatrix({.Rotation = FromEulerDegrees({0, 30, 0})}),
	};
	for (const mat4& place : places)
	{
		INFO("place ", &place - places);
		const PlacedGround before = PlaceAs(Ground({1, 1}, 1), place);
		const vec3 middle = vec3(place[3]) + vec3(7, 900, 3);
		const PlacedGround after =
			With(before, Sculpt(before, {.Way = {.Points = {middle}, .Falloff = 0}, .Amount = 3}));
		int raised = 0;
		bool isGood = true;
		ForEachCorner(*before.Cells,
			[&](ivec2 corner)
			{
				const vec3 old = WorldOf(before, corner), now = WorldOf(after, corner);
				const float away = glm::length(vec2(old.x - middle.x, old.z - middle.z));
				raised += now.y > old.y;
				if (away < 9.99f)
					isGood = isGood && std::abs(now.y - old.y - 3) < 1e-3f;
				else if (away > 10.01f)
					isGood = isGood && now == old;
			});
		CHECK(isGood);
		CHECK_GT(raised, 100);
	}
}

TEST_CASE("On a tilted terrain a brush is round along the ground, and raises it away from it")
{
	const PlacedGround before =
		PlaceAs(Ground({1, 1}), LocalMatrix({.Position = {3, 4, 5}, .Rotation = FromEulerDegrees({35, 0, 20})}));
	const vec3 middle = WorldOf(before, {70, 60});
	const PlacedGround after =
		With(before, Sculpt(before, {.Way = {.Points = {middle}, .Radius = 12, .Falloff = 0}, .Amount = 3}));
	bool isGood = true;
	ForEachCorner(*before.Cells,
		[&](ivec2 corner)
		{
			const vec3 old = WorldOf(before, corner), now = WorldOf(after, corner);
			const float away = glm::length(old - middle);
			if (away < 11.99f)
				isGood = isGood && std::abs(glm::length(now - old) - 3) < 1e-3f && now.y > old.y;
			else if (away > 12.01f)
				isGood = isGood && now == old;
		});
	CHECK(isGood);
	CHECK_EQ(after.Cells->CornerAt({70, 60}), doctest::Approx(3));

	// A place high above it means the one straight below.
	SculptStroke stroke{.Way = {.Points = {middle}, .Radius = 12, .Falloff = 1}, .Amount = 3};
	const Ground onIt = Sculpt(before, stroke);
	stroke.Way.Points = {middle + vec3(0, 50, 0)};
	CHECK_LT(Difference(onIt, Sculpt(before, stroke)), 0.01f);
}

TEST_CASE("A line of points makes one even ridge")
{
	const PlacedGround ground = PlaceAs(Ground({1, 1}));
	SculptStroke stroke{
		.Way = {.Points = {{-40, 0, 0}, {0, 0, 0}, {40, 0, 0}}, .Radius = 8, .Falloff = 1}, .Amount = 5};
	const Ground ridge = Sculpt(ground, stroke);
	for (int x = 24; x <= 104; x += 5) // From one end of the line to the other. Its middle is no higher.
	{
		CHECK_EQ(ridge.CornerAt({x, 64}), doctest::Approx(5));
		CHECK_EQ(ridge.CornerAt({x, 68}), doctest::Approx(2.5)); // Halfway to the edge.
		CHECK_EQ(ridge.CornerAt({x, 60}), doctest::Approx(2.5));
		CHECK_EQ(ridge.CornerAt({x, 72}), 0);
	}
	CHECK_EQ(ridge.CornerAt({20, 64}), doctest::Approx(2.5)); // Its ends are round.
	CHECK_EQ(ridge.CornerAt({15, 64}), 0);
	// More points on the same line change nothing, nor does it matter which way it goes.
	stroke.Way.Points.clear();
	for (int i = 0; i <= 16; i++)
		stroke.Way.Points.push_back({40 - i * 5, 100, 0});
	CHECK_LT(Difference(ridge, Sculpt(ground, stroke)), 1e-4f);
	stroke.Tool = TerrainTool::Lower;
	CHECK_LT(Difference(Ground({1, 1}), Sculpt(With(ground, ridge), stroke)), 1e-4f);
}

TEST_CASE("A spray counts how long it is over a place, however its way is cut into strokes")
{
	// On a tilted ground, what has been raised already lies over places farther down.
	const mat4 places[] = {
		mat4(1.0f), LocalMatrix({.Position = {3, 40, 5}, .Rotation = FromEulerDegrees({20, 50, 0})})};
	for (const mat4& place : places)
	{
		INFO("place ", &place - places);
		const PlacedGround ground = PlaceAs(Ground({2, 1}), place);
		std::vector<vec3> way{
			{-9, 0, 2}, {-5, 0, 1}, {-1, 0, 0}, {-1, 0, 0}, {2, 0, 0}, {30, 0, 0}, {500, 0, 0}, {6, 0, 3}};
		for (vec3& point : way)
			point = vec3(place * vec4(point, 1));
		const auto spray = [&](const Ground& on, size_t from, size_t count)
		{
			const auto first = way.begin() + static_cast<std::ptrdiff_t>(from);
			// As strong as it is for so many of the points.
			return Sculpt(With(ground, on),
				{.Way = {.Points = {first, first + static_cast<std::ptrdiff_t>(count)}, .Radius = 7, .IsSpray = true},
					.Amount = 3 * static_cast<float>(count)});
		};
		const Ground whole = spray(*ground.Cells, 0, 8);
		CHECK_LT(Difference(whole, spray(spray(spray(*ground.Cells, 0, 1), 1, 4), 5, 3)), 1e-4f);
		// A place that only one of them reaches gets the share of one: 3 metres here.
		CHECK_EQ(whole.CornerAt({128 + 30, 64}), doctest::Approx(3));
		CHECK_GT(whole.CornerAt({128 - 1, 64}), 9); // And here it stood longest.

		// Where it stands still it stays, also when the hill below it is higher than the brush is wide.
		SculptStroke still{.Way = {.Points = {way[2]}, .Radius = 7, .IsSpray = true}, .Amount = 0.25f};
		Ground hill = *ground.Cells;
		for (int i = 0; i < 60; i++)
			hill = Sculpt(With(ground, hill), still);
		still.Amount = 15;
		CHECK_EQ(hill.CornerAt({128 - 1, 64}), doctest::Approx(15));
		CHECK_LT(Difference(hill, Sculpt(ground, still)), 1e-3f);
	}
}

TEST_CASE("What a line costs does not grow with points that make no difference")
{
	const PlacedGround ground = PlaceAs(MakeGround({3, 3}, [](vec2 at) { return at.x * 0.1f + at.y * 0.05f; }));
	const std::vector<vec3> corner{{-100, 0, 20}, {0, 0, 20}, {0, 0, -100}};
	// The same way, but drawn with a hand that trembles by a few centimetres.
	std::vector<vec3> drawn;
	const auto draw = [&](vec3 from, vec3 to, vec3 aside)
	{
		for (int i = 0; i < 4000; i++)
			drawn.push_back(glm::mix(from, to, static_cast<float>(i) / 4000) + aside * (i % 3 == 1 ? 0.03f : 0.0f));
	};
	draw(corner[0], corner[1], {0, 0, 1});
	draw(corner[1], corner[2], {1, 0, 0});
	drawn.push_back(corner[2]);

	SculptStroke stroke{.Way = {.Radius = 40}};
	for (const TerrainTool tool : {TerrainTool::Raise, TerrainTool::Ramp})
	{
		INFO("tool ", static_cast<int>(tool));
		stroke.Tool = tool;
		stroke.Way.Points = corner;
		const Ground wanted = Sculpt(ground, stroke);
		const double work = WorkOf(ground, stroke.Way);
		const float most = Difference(wanted, *ground.Cells);
		CHECK_GT(most, 0.9f);
		stroke.Way.Points = drawn;
		CHECK_LT(Difference(wanted, Sculpt(ground, stroke)), most / 200);
		CHECK_LT(WorkOf(ground, stroke.Way), 2 * work);
		// Two pieces, and each has to do with at least as many cells as a single point.
		CHECK_GT(work, 2 * std::numbers::pi * 40 * 40);
	}
	// Each of a spray counts, and so does a line that goes to and fro.
	stroke.Way.IsSpray = true;
	const double spray = WorkOf(ground, stroke.Way);
	CHECK_GT(spray, 8000 * std::numbers::pi * 40 * 40);
	stroke.Way = {.Radius = 40};
	for (int i = 0; i <= 1000; i++)
		stroke.Way.Points.push_back({i % 2 * 20, 0, i * 0.01f});
	CHECK_GT(WorkOf(ground, stroke.Way), 1000 * std::numbers::pi * 40 * 40);
	// It cannot be more than all of the ground for each.
	stroke.Way = {.Points = {{0, 0, 0}}, .Radius = 1e6f};
	CHECK_EQ(WorkOf(ground, stroke.Way), doctest::Approx(385 * 385).epsilon(0.02));
	stroke.Way.Radius = 0;
	CHECK_EQ(WorkOf(ground, stroke.Way), 0);
}

TEST_CASE("Every tool goes over the borders of blocks without a seam, and touches nothing beyond its radius")
{
	const Ground hills = MakeHills({3, 3});
	const mat4 places[] = {mat4(1.0f),
		LocalMatrix({.Position = {3, 40, 5}, .Rotation = FromEulerDegrees({20, 50, -10}), .Scale = {1.5f, 1, 0.8f}})};
	for (const mat4& place : places)
	{
		const PlacedGround ground = PlaceAs(hills, place);
		// Around the corner that four blocks share.
		const vec3 from = WorldOf(ground, {120, 131}), to = WorldOf(ground, {137, 122});
		for (const TerrainTool tool : AllTools)
			for (const bool isSpray : {false, true})
			{
				INFO("tool ", static_cast<int>(tool), " spray ", isSpray, " place ", &place - places);
				const Ground changed =
					Sculpt(ground, {.Tool = tool,
									   .Way = {.Points = {from, to}, .Radius = 20, .IsSpray = isSpray},
									   .Amount = 0.7f,
									   .Scale = 9});
				CHECK_FALSE(changed.FindSeam());
				CHECK(changed.LayerBlocks() == hills.LayerBlocks());
				int touched = 0;
				bool isGood = true;
				ForEachCorner(hills,
					[&](ivec2 corner)
					{
						const bool isSame = changed.CornerAt(corner) == hills.CornerAt(corner);
						touched += !isSame;
						// 20 m are at most 25 cells here.
						if (corner.x < 94 || corner.y < 96 || corner.x > 163 || corner.y > 157)
							isGood = isGood && isSame;
					});
				CHECK(isGood);
				CHECK_GT(touched, 500);
				for (const ivec2 block : {ivec2(0, 0), ivec2(1, 0), ivec2(0, 1), ivec2(1, 1)})
					CHECK(changed.HeightBlocks()[hills.PlaceOf(block)] != hills.HeightBlocks()[hills.PlaceOf(block)]);
				CHECK(changed.HeightBlocks()[8] == hills.HeightBlocks()[8]);
				CHECK(changed.HeightBlocks()[2] == hills.HeightBlocks()[2]);
			}
	}
}

TEST_CASE("Smoothing takes narrow bumps and leaves wide hills, slopes and what is flat")
{
	const auto smoothed = [](const Ground& ground, float scale) { return SmoothAll(PlaceAs(ground), scale); };
	const Ground flat({2, 1}, 3.7f);
	CHECK(smoothed(flat, 25).HasSameBlocks(flat));

	const Ground slope = MakeGround({1, 2}, [](vec2 at) { return at.x * 0.5f - at.y * 0.25f; });
	CHECK_LT(Difference(slope, smoothed(slope, 17)), 1e-3f); // Also at its edges.

	constexpr float Around = 2 * std::numbers::pi_v<float>;
	const Ground narrow =
		MakeGround({1, 1}, [&](vec2 at) { return std::sin(at.x * Around / 8) * std::cos(at.y * Around / 8); });
	const Ground wide = MakeGround({1, 1}, [&](vec2 at) { return 10 * std::sin(at.x * Around / 128); });
	const Ground without = smoothed(narrow, 16), almost = smoothed(wide, 16);
	for (const ivec2 corner : {ivec2(64, 64), ivec2(34, 40), ivec2(90, 71)})
		CHECK_LT(std::abs(without.CornerAt(corner)), 1e-3f);
	CHECK_EQ(almost.CornerAt({32, 50}), doctest::Approx(9.2486).epsilon(0.001));
	CHECK_EQ(almost.CornerAt({96, 50}), doctest::Approx(-9.2486).epsilon(0.001));

	// Cells of half a metre: the same scale is twice as many of them.
	CHECK_LT(Difference(SmoothAll(PlaceAs(narrow, mat4(1.0f), 0.5f), 8), without), 1e-4f);
}

TEST_CASE("A smooth brush makes what smoothing all of it would, as far as it is strong")
{
	const PlacedGround hills = PlaceAs(MakeHills({2, 1}));
	const Ground all = SmoothAll(hills, 12);
	SculptStroke stroke{
		.Tool = TerrainTool::Smooth, .Way = {.Points = {{-120, 0, 0}}, .Radius = 30, .Falloff = 0}, .Scale = 12};
	const Ground whole = Sculpt(hills, stroke); // Up to the edge of the ground.
	stroke.Amount = 0.25f;
	const Ground weak = Sculpt(hills, stroke);
	for (const ivec2 corner : {ivec2(0, 64), ivec2(3, 60), ivec2(8, 64), ivec2(30, 70)})
	{
		const float before = hills.Cells->CornerAt(corner), after = all.CornerAt(corner);
		CHECK_EQ(whole.CornerAt(corner), doctest::Approx(after).epsilon(1e-3));
		CHECK_EQ(weak.CornerAt(corner), doctest::Approx(before + (after - before) * 0.25f).epsilon(1e-3));
	}
	CHECK_EQ(whole.CornerAt({60, 64}), hills.Cells->CornerAt({60, 64}));
	// Without a scale it is a quarter of the radius.
	stroke = {.Tool = TerrainTool::Smooth, .Way = stroke.Way, .Scale = 0};
	const Ground quarter = Sculpt(hills, stroke);
	stroke.Scale = 7.5f;
	CHECK(quarter == Sculpt(hills, stroke));
}

TEST_CASE("Flatten makes the ground level in the world")
{
	const Ground hills = MakeHills({1, 1});
	const mat4 places[] = {LocalMatrix({.Position = {0, 5, 0}, .Scale = {1, 2, 1}}),
		LocalMatrix({.Position = {0, 5, 0}, .Rotation = FromEulerDegrees({10, 0, 5})})};
	for (const mat4& place : places)
	{
		const PlacedGround ground = PlaceAs(hills, place);
		const vec3 middle = WorldOf(ground, {60, 70});
		SculptStroke stroke{.Tool = TerrainTool::Flatten,
			.Way = {.Points = {middle, WorldOf(ground, {62, 70})}, .Radius = 15, .Falloff = 0},
			.Height = 7.5f};
		for (const bool hasHeight : {true, false})
		{
			if (!hasHeight)
				stroke.Height = {};
			const PlacedGround after = With(ground, Sculpt(ground, stroke));
			for (const ivec2 corner : {ivec2(60, 70), ivec2(50, 70), ivec2(66, 78), ivec2(61, 58)})
				CHECK_EQ(WorldOf(after, corner).y, doctest::Approx(hasHeight ? 7.5 : middle.y).epsilon(1e-3));
			CHECK_EQ(after.Cells->CornerAt({60, 100}), hills.CornerAt({60, 100}));
		}
	}
}

TEST_CASE("A ramp climbs evenly from the ground at its first point to that at its last")
{
	const PlacedGround cliff = PlaceAs(
		MakeGround({1, 1}, [](vec2 at) { return at.x < 60 ? 0.0f : 10.0f; }), LocalMatrix({.Position = {0, 3, 0}}));
	SculptStroke stroke{.Tool = TerrainTool::Ramp,
		.Way = {
			.Points = {{-40, 0, 0}, {40, 0, 0}}, .Radius = 6, .Falloff = 0, .IsSpray = true}}; // Which has no meaning.
	const Ground straight = Sculpt(cliff, stroke);
	for (const int x : {-40, -20, 0, 13, 40})
		for (const int z : {-5, 0, 4})
			CHECK_EQ(straight.CornerAt({64 + x, 64 + z}), doctest::Approx((x + 40) / 8.0).epsilon(1e-3));
	CHECK_EQ(straight.CornerAt({64, 75}), 10);
	// Around a corner: halfway along the line it is half as high.
	stroke.Way.Points = {{-40, 0, 0}, {0, 0, 0}, {0, 0, 40}};
	const Ground bent = Sculpt(cliff, stroke);
	CHECK_EQ(bent.CornerAt({64, 64}), doctest::Approx(5).epsilon(1e-3));
	CHECK_EQ(bent.CornerAt({64, 104}), doctest::Approx(10).epsilon(1e-3));
	CHECK_EQ(bent.CornerAt({44, 64}), doctest::Approx(2.5).epsilon(1e-3));
}

TEST_CASE("A ground that stands like a wall is brought to no height in the world")
{
	const Ground hills = MakeHills({1, 1});
	// Turned by 90 degrees, its up is not exactly level in numbers.
	for (const vec3 turn : {vec3(90, 0, 0), vec3(-90, 0, 0), vec3(89.998f, 0, 0), vec3(0, 30, 90)})
	{
		INFO("turned by ", turn.x, " ", turn.y, " ", turn.z);
		const PlacedGround wall =
			PlaceAs(hills, LocalMatrix({.Position = {5, 6, 7}, .Rotation = FromEulerDegrees(turn)}));
		const GroundScale scale(wall);
		CHECK(scale.IsWall());
		CHECK_FALSE(std::isfinite(scale.FromWorld({60, 70}, 3)));
		CHECK(Level(wall, 4).HasSameBlocks(hills));
		SculptStroke stroke{.Tool = TerrainTool::Flatten,
			.Way = {.Points = {WorldOf(wall, {60, 70}), WorldOf(wall, {90, 50})}, .Radius = 12},
			.Height = 4.0f};
		CHECK(Sculpt(wall, stroke).HasSameBlocks(hills));
		stroke.Height = {};
		CHECK(Sculpt(wall, stroke).HasSameBlocks(hills));
		stroke.Tool = TerrainTool::Ramp;
		CHECK(Sculpt(wall, stroke).HasSameBlocks(hills));
		// What goes by the ground itself does as it does elsewhere.
		stroke.Tool = TerrainTool::Raise;
		const Ground raised = Sculpt(wall, stroke);
		for (const ivec2 corner : {ivec2(60, 70), ivec2(75, 60), ivec2(90, 50)})
			CHECK_EQ(raised.CornerAt(corner), doctest::Approx(hills.CornerAt(corner) + 1).epsilon(1e-3));
	}
	const PlacedGround steep = PlaceAs(hills, LocalMatrix({.Rotation = FromEulerDegrees({89, 0, 0})}));
	CHECK_FALSE(GroundScale(steep).IsWall());
}

TEST_CASE("Noise is the same land at the same place, neither higher nor lower in the mean")
{
	SculptStroke stroke{.Tool = TerrainTool::Noise,
		.Way = {.Points = {{0, 0, 0}}, .Radius = 60, .Falloff = 0.1f},
		.Amount = 4,
		.Scale = 12};
	const Ground small = Sculpt(PlaceAs(Ground({1, 1})), stroke);
	double sum = 0;
	float most = 0;
	int count = 0;
	ForEachCorner(small,
		[&](ivec2 corner)
		{
			if (glm::length(vec2(corner - 64)) > 48)
				return;
			sum += small.CornerAt(corner);
			most = std::max(most, std::abs(small.CornerAt(corner)));
			count++;
		});
	CHECK_LT(std::abs(sum / count), 0.2);
	CHECK_GT(most, 2.5f);
	CHECK_LT(most, 6.5f);
	// Another ground and another brush, but the same place in the world.
	stroke.Way = {.Points = {{5, 0, 9}}, .Radius = 40, .Falloff = 0};
	const Ground large = Sculpt(PlaceAs(Ground({3, 2})), stroke);
	for (const ivec2 at : {ivec2(0, 0), ivec2(13, -7), ivec2(-20, 11)})
		CHECK_EQ(large.CornerAt(ivec2(192, 128) + at), doctest::Approx(small.CornerAt(ivec2(64) + at)).epsilon(1e-3));
	stroke.Seed = 1;
	CHECK_GT(Difference(large, Sculpt(PlaceAs(Ground({3, 2})), stroke)), 1);
}

TEST_CASE("The noise says how steep it is, and stays between -1 and 1")
{
	std::mt19937 random(5);
	std::uniform_real_distribution<float> anywhere(-300, 300);
	double sum = 0;
	for (int i = 0; i < 2000; i++)
	{
		const vec2 at(anywhere(random), anywhere(random));
		const NoisePoint point = NoiseAt(at, 3);
		CHECK_LE(std::abs(point.Height), 1);
		sum += point.Height;
		constexpr float Step = 1.0f / 64;
		const vec2 rise(NoiseAt(at + vec2(Step, 0), 3).Height - NoiseAt(at - vec2(Step, 0), 3).Height,
			NoiseAt(at + vec2(0, Step), 3).Height - NoiseAt(at - vec2(0, Step), 3).Height);
		CHECK_LT(glm::length(rise / (2 * Step) - point.Slope), 0.02f);
	}
	CHECK_LT(std::abs(sum / 2000), 0.03);
	CHECK_EQ(NoiseAt({5, -7}, 3).Height, 0); // Where its squares meet.
	CHECK_NE(NoiseAt({0.5f, 0.5f}, 3).Height, NoiseAt({0.5f, 0.5f}, 4).Height);
}

TEST_CASE("Painting puts one layer over the others, and erasing takes it away again")
{
	const PlacedGround ground = PlaceAs(Ground({2, 2}));
	PaintStroke stroke{.Way = {.Points = {{-20, 0, 0}, {20, 0, 0}}, .Radius = 9, .Falloff = 0}, .Layer = 2};
	const Ground painted = Paint(ground, stroke);
	CHECK_EQ(painted.SharesIn({128, 128}), LayerShares{0, 0, 255, 0});
	CHECK_EQ(painted.SharesIn({110, 121}), LayerShares{0, 0, 255, 0});
	CHECK_EQ(painted.SharesIn({128, 140}), LayerShares{255, 0, 0, 0});
	CHECK(painted.HeightBlocks() == ground.Cells->HeightBlocks());
	stroke.Erases = true;
	CHECK(Paint(With(ground, painted), stroke) == *ground.Cells);
	stroke.Erases = false;
	stroke.Amount = 0.5f;
	CHECK_LE(std::abs(Paint(ground, stroke).SharesIn({128, 128})[2] - 128), 1);
}

TEST_CASE("Many weak strokes come to as much as they should, if each has another seed")
{
	const auto painted = [](bool hasSeeds)
	{
		PlacedGround ground = PlaceAs(Ground({1, 1}));
		for (int i = 0; i < 100; i++)
			ground = With(ground, Paint(ground, {.Way = {.Points = {{0, 0, 0}}, .Falloff = 0},
													.Layer = 1,
													.Amount = 0.002f, // Of 255 that is half a step.
													.Seed = hasSeeds ? i : 0}));
		std::vector<int> shares;
		for (int z = 58; z < 70; z++)
			for (int x = 58; x < 70; x++)
				shares.push_back(ground.Cells->SharesIn({x, z})[1]);
		return shares;
	};
	const std::vector<int> shares = painted(true);
	const double mean = std::accumulate(shares.begin(), shares.end(), 0.0) / static_cast<double>(shares.size());
	CHECK_EQ(mean, doctest::Approx(255 * (1 - std::pow(0.998, 100))).epsilon(0.05));
	CHECK_GT(std::ranges::min(shares), 20);
	CHECK_LT(std::ranges::max(shares), 75);
	CHECK_EQ(std::ranges::min(painted(false)), 0); // That is what the seed is for.
}

TEST_CASE("Layers can be put only where it is steep, or high enough")
{
	// Flat on the left and then up by so much with each cell.
	const auto climbing = [](float rise)
	{ return MakeGround({1, 1}, [&](vec2 at) { return std::max(at.x - 64, 0.0f) * rise; }); };
	const mat4 stretched = LocalMatrix({.Position = {0, 3, 0}, .Scale = {1, 2, 1}});
	// Half a metre for each cell and twice as high: 45 degrees.
	const PlacedGround ground = PlaceAs(climbing(0.5f), stretched);
	const Ground steep = FillLayer(ground, 1, 1, {.SlopeFrom = 30});
	CHECK_EQ(steep.SharesIn({20, 20}), LayerShares{255, 0, 0, 0});
	CHECK_EQ(steep.SharesIn({90, 20}), LayerShares{0, 255, 0, 0});
	const Ground flat = FillLayer(ground, 1, 1, {.SlopeTo = 30});
	CHECK_EQ(flat.SharesIn({20, 20}), LayerShares{0, 255, 0, 0});
	CHECK_EQ(flat.SharesIn({90, 20}), LayerShares{255, 0, 0, 0});
	// Flat ground is not steep, however little is asked for. Two degrees too few are half of it.
	CHECK_EQ(FillLayer(ground, 1, 1, {.SlopeFrom = 1}).SharesIn({20, 20})[1], 0);
	const PlacedGround softer = PlaceAs(climbing(std::tan(glm::radians(28.0f))));
	CHECK_LE(std::abs(FillLayer(softer, 1, 1, {.SlopeFrom = 30}).SharesIn({90, 20})[1] - 128), 1);

	// A cell's middle at x is 3 + (x + 0.5 - 64) high there.
	const Ground low = FillLayer(ground, 3, 1, {.HeightTo = 23.5f});
	CHECK_EQ(low.SharesIn({84, 9})[3], 255); // 23.5
	CHECK_EQ(low.SharesIn({86, 9})[3], 0);
	const Ground between = FillLayer(ground, 3, 1, {.HeightFrom = 13.5f, .HeightTo = 23.5f});
	CHECK_EQ(between.SharesIn({72, 9})[3], 0);
	CHECK_EQ(between.SharesIn({74, 9})[3], 255);
	CHECK_EQ(between.SharesIn({86, 9})[3], 0);

	// The same for a brush.
	const Ground painted = Paint(
		ground, {.Way = {.Points = {{0, 0, 0}}, .Radius = 40, .Falloff = 0}, .Layer = 1, .Where = {.SlopeFrom = 30}});
	CHECK_EQ(painted.SharesIn({50, 64})[1], 0);
	CHECK_EQ(painted.SharesIn({80, 64})[1], 255);
	CHECK_EQ(painted.SharesIn({120, 64})[1], 0); // Beyond the brush.
}

TEST_CASE("Filling and levelling all of a ground takes one block whatever its size")
{
	const PlacedGround ground = PlaceAs(MakeHills({4, 3}), LocalMatrix({.Position = {0, 5, 0}}));
	const Ground filled = FillLayer(ground, 3, 1, {});
	CHECK_EQ(filled.SharesIn({511, 0}), LayerShares{0, 0, 0, 255});
	CHECK(std::ranges::count(filled.LayerBlocks(), filled.LayerBlocks()[0]) == 12);
	CHECK(filled.HeightBlocks() == ground.Cells->HeightBlocks());
	CHECK(FillLayer(With(ground, filled), 3, 1, {}).HasSameBlocks(filled));

	const Ground level = Level(ground, 7);
	CHECK_EQ(level.Whole(), HeightSpan{2, 2});
	CHECK(std::ranges::count(level.HeightBlocks(), level.HeightBlocks()[0]) == 12);
	CHECK(level.LayerBlocks() == ground.Cells->LayerBlocks());
	CHECK(Level(With(ground, level), 7).HasSameBlocks(level));

	const PlacedGround tilted = PlaceAs(MakeHills({1, 1}), LocalMatrix({.Rotation = FromEulerDegrees({12, 30, -8})}));
	const PlacedGround upright = With(tilted, Level(tilted, 4));
	for (const ivec2 corner : {ivec2(0, 0), ivec2(128, 7), ivec2(50, 128)})
		CHECK_EQ(WorldOf(upright, corner).y, doctest::Approx(4).epsilon(1e-3));
}

TEST_CASE("Between the heights of a grid the land is smooth and never beyond them")
{
	const HeightGrid slope{2, {0, 10, 20, 30}};
	CHECK_EQ(slope.Rows(), 2);
	CHECK_EQ(slope.At({0.25f, 0}), doctest::Approx(2.5));
	CHECK_EQ(slope.At({0.5f, 0.5f}), doctest::Approx(15));
	CHECK_EQ(slope.At({-3, 9}), 20); // As at the edge.
	CHECK_EQ(HeightGrid{1, {4}}.At({7, 7}), 4);

	std::mt19937 random(3);
	std::uniform_real_distribution<float> heights(-50, 50);
	HeightGrid grid{6, {}};
	for (int i = 0; i < 6 * 5; i++)
		grid.Heights.push_back(i % 6 == 3 ? 12 : heights(random));
	const auto at = [&](int x, int z) { return grid.Heights[static_cast<size_t>(z) * 6 + static_cast<size_t>(x)]; };
	for (int z = 0; z < 5; z++)
		for (int x = 0; x < 6; x++)
			CHECK_EQ(grid.At({x, z}), at(x, z));
	for (float z = 0; z < 4; z += 0.23f)
		for (float x = 0; x < 5; x += 0.19f)
		{
			const int low = static_cast<int>(x), front = static_cast<int>(z);
			const auto [least, most] =
				std::minmax({at(low, front), at(low + 1, front), at(low, front + 1), at(low + 1, front + 1)});
			CHECK_GE(grid.At({x, z}), least - 1e-3f);
			CHECK_LE(grid.At({x, z}), most + 1e-3f);
		}
	CHECK_EQ(grid.At({3, 2.7f}), doctest::Approx(12)); // Level along that column.
	// Without an edge where one piece meets the next.
	const HeightGrid hill{5, {0, 2, 7, 9, 9}};
	const float before = hill.At({1.99f, 0}), top = hill.At({2, 0}), after = hill.At({2.01f, 0});
	CHECK_LT(std::abs((top - before) - (after - top)), 0.002f);
	CHECK_GT(top - before, 0.01f);
	// Level land beside a hill does not sink at the hill's foot.
	const HeightGrid plain{3, {0, 0, 20}};
	for (float x = 0; x <= 1; x += 0.1f)
		CHECK_EQ(plain.At({x, 0}), 0);
	// Where one is missing nothing is known, but for the others themselves.
	const HeightGrid open{4, {1, 2, std::numeric_limits<float>::quiet_NaN(), 5}};
	CHECK_EQ(open.At({0.5f, 0}), doctest::Approx(1.5));
	CHECK_EQ(open.At({1, 0}), 2);
	CHECK(std::isnan(open.At({1.5f, 0})));
	CHECK(std::isnan(open.At({2, 0})));
	CHECK_EQ(open.At({3, 0}), 5);
}

TEST_CASE("Heights are laid over a rectangle in the world, from -X to +X and from -Z to +Z")
{
	const Ground hills = MakeHills({1, 1});
	// However the ground itself is turned.
	const mat4 places[] = {mat4(1.0f), LocalMatrix({.Position = {0, 2, 0}, .Scale = {-1, 1, 1}}),
		LocalMatrix({.Rotation = FromEulerDegrees({0, 90, 0}), .Scale = {1, 4, 1}})};
	const HeightGrid heights{3, {1, 2, 3, 11, 12, 13}};
	for (const mat4& place : places)
	{
		INFO("place ", &place - places);
		const PlacedGround ground = PlaceAs(hills, place);
		const PlacedGround after = With(ground, PutHeights(ground, heights, {-20, -30}, {20, 10}));
		const auto heightAt = [&](float x, float z) { return after.PlaceAt({x, 0, z})->y; };
		CHECK_EQ(heightAt(-20, -30), doctest::Approx(1).epsilon(1e-3));
		CHECK_EQ(heightAt(20, -30), doctest::Approx(3).epsilon(1e-3));
		CHECK_EQ(heightAt(-20, 10), doctest::Approx(11).epsilon(1e-3));
		CHECK_EQ(heightAt(0, -10), doctest::Approx(7).epsilon(1e-3));
		int kept = 0;
		ForEachCorner(hills,
			[&](ivec2 corner)
			{
				const vec3 at = WorldOf(ground, corner);
				if (std::abs(at.x) > 20.5f || at.z < -30.5f || at.z > 10.5f)
					kept += after.Cells->CornerAt(corner) == hills.CornerAt(corner);
			});
		CHECK_EQ(kept, 129 * 129 - 41 * 41);
	}
	const Ground whole = PutHeights(PlaceAs(hills), heights);
	CHECK_EQ(whole.CornerAt({0, 0}), 1);
	CHECK_EQ(whole.CornerAt({128, 0}), 3);
	CHECK_EQ(whole.CornerAt({64, 128}), 12);
	CHECK(PutHeights(PlaceAs(hills), heights, {5, 5}, {5, 9}).HasSameBlocks(hills)); // No rectangle at all.
}

TEST_CASE("Heights laid over a tilted ground are there when they are read again")
{
	const mat4 places[] = {LocalMatrix({.Position = {100, 7, -5}, .Rotation = FromEulerDegrees({0, 0, 20})}),
		LocalMatrix({.Position = {100, 7, -5}, .Rotation = FromEulerDegrees({-15, 40, 10}), .Scale = {-1, 1.5f, 1}})};
	// Rising by 20 m from -X to +X, and another 6 m from -Z to +Z.
	const HeightGrid slope{2, {0, 20, 6, 26}};
	for (const mat4& place : places)
	{
		INFO("place ", &place - places);
		const PlacedGround ground = PlaceAs(Ground({1, 1}), place);
		const PlacedGround after = With(ground, PutHeights(ground, slope, {85, -20}, {115, 10}));
		const HeightGrid read = ReadHeights(after, {90, -15}, {110, 5}, 5, 3);
		REQUIRE_EQ(read.Rows(), 3);
		for (int z = 0; z < 3; z++)
			for (int x = 0; x < 5; x++)
			{
				const float wanted =
					20 * (static_cast<float>(5 + 5 * x) / 30) + 6 * (static_cast<float>(5 + 10 * z) / 30);
				CHECK_EQ(read.Heights[static_cast<size_t>(z) * 5 + static_cast<size_t>(x)],
					doctest::Approx(wanted).epsilon(1e-3));
			}
		CHECK_EQ(after.PlaceAt({100, 0, 35})->y, doctest::Approx(ground.PlaceAt({100, 0, 35})->y).epsilon(1e-4));
	}
	// One that stands like a wall has no heights that could be set.
	const PlacedGround wall = PlaceAs(Ground({1, 1}), LocalMatrix({.Rotation = FromEulerDegrees({90, 0, 0})}));
	CHECK(PutHeights(wall, slope, {-20, -20}, {20, 20}).HasSameBlocks(*wall.Cells));
	CHECK(PutHeights(wall, slope).HasSameBlocks(*wall.Cells));
}

TEST_CASE("A terrain has its very edges in what is read, wherever it lies")
{
	for (int i = 0; i < 200; i++)
	{
		const vec3 at(static_cast<float>(i) * 7.37f + 0.1f, 0, static_cast<float>(i) * -3.19f - 0.3f);
		for (const vec3 turn : {vec3(0), vec3(0, 90, 0), vec3(0, -90, 0), vec3(0, 180, 0), vec3(8, 0, 0)})
			for (const float spacing : {0.5f, 0.7f, 1.0f, 3.0f})
			{
				const Transform transform{.Position = at, .Rotation = FromEulerDegrees(turn)};
				const PlacedGround ground = PlaceAs(Ground({1, 2}), LocalMatrix(transform), spacing);
				const Bounds box = ground.Box();
				const HeightGrid read = ReadHeights(ground, {box.Min.x, box.Min.z}, {box.Max.x, box.Max.z}, 3, 3);
				INFO("place ", i, ", turned ", turn.x, " ", turn.y, ", spacing ", spacing);
				CHECK(std::ranges::none_of(read.Heights, [](float height) { return std::isnan(height); }));
			}
	}
	// But not more than its edges.
	const PlacedGround ground = PlaceAs(Ground({1, 1}));
	CHECK(ground.PlaceAt({64.005f, 0, 0}));
	CHECK_FALSE(ground.PlaceAt({64.02f, 0, 0}));
}

TEST_CASE("Generated hills and valleys stay in their places when the ground gets larger on one side")
{
	// Not their heights: those go from the lowest place of all to the highest.
	const auto extremes = [](const Ground& ground)
	{
		ivec2 lowest(0), highest(0);
		for (int z = 0; z <= 256; z++)
			for (int x = 0; x <= 256; x++)
			{
				lowest = ground.CornerAt({x, z}) < ground.CornerAt(lowest) ? ivec2(x, z) : lowest;
				highest = ground.CornerAt({x, z}) > ground.CornerAt(highest) ? ivec2(x, z) : highest;
			}
		return glm::ivec4(lowest, highest);
	};
	const Ground before = Generate(PlaceAs(Ground({2, 2})), {}),
				 after = Generate(PlaceAs(Ground({3, 2}).WithOrigin({128, 128})), {});
	CHECK_EQ(extremes(after), extremes(before));
}

TEST_CASE("Generated hills are the same on every computer, as high as asked for and without seams")
{
	const PlacedGround flat = PlaceAs(Ground({2, 2}));
	const Ground hills = Generate(flat, {});
	// Worked out elsewhere, by the same steps.
	CHECK_EQ(hills.CornerAt({0, 0}), doctest::Approx(28.0526).epsilon(0.001));
	CHECK_EQ(hills.CornerAt({100, 40}), doctest::Approx(13.5109).epsilon(0.001));
	CHECK_EQ(hills.CornerAt({128, 128}), doctest::Approx(35.0275).epsilon(0.001));
	CHECK_EQ(hills.CornerAt({255, 200}), doctest::Approx(22.6064).epsilon(0.001));
	const GroundHills other{.Seed = 7, .Height = 20, .Scale = 60, .Roughness = 0.8f, .Ridges = 1};
	const Ground crests = Generate(flat, other);
	CHECK_EQ(crests.CornerAt({0, 0}), doctest::Approx(5.2788).epsilon(0.001));
	CHECK_EQ(crests.CornerAt({128, 128}), doctest::Approx(4.8509).epsilon(0.001));
	CHECK_EQ(Generate(flat, {.Seed = -3}).CornerAt({255, 200}), doctest::Approx(55.4364).epsilon(0.001));

	CHECK_EQ(hills.Whole().Lowest, 0);
	CHECK_EQ(hills.Whole().Highest, doctest::Approx(60));
	CHECK_EQ(crests.Whole().Highest, doctest::Approx(20));
	CHECK_FALSE(hills.FindSeam());
	CHECK(Generate(flat, {}) == hills);
	CHECK(hills.LayerBlocks() == flat.Cells->LayerBlocks());

	// It takes the place of what was there, or goes on top of it.
	const PlacedGround raised = PlaceAs(Ground({2, 2}, 5));
	CHECK(Generate(raised, {}) == hills);
	const Ground added = Generate(raised, {.Adds = true});
	CHECK_EQ(added.Whole().Lowest, 5);
	CHECK_EQ(added.CornerAt({128, 128}), doctest::Approx(40.0275).epsilon(0.001));

	// Metres in the world: with cells of two metres that are three times as high, a hill has half as many of them.
	const PlacedGround stretched =
		PlaceAs(Ground({1, 1}), LocalMatrix({.Position = {900, 8, 4}, .Scale = {1, 3, 1}}), 2);
	const Ground same = Generate(stretched, other);
	CHECK_EQ(same.Whole().Highest * 3, doctest::Approx(20));
	CHECK_LT(std::abs(same.CornerAt({64, 64}) * 3 - crests.CornerAt({128, 128})), 1.5f);
}

TEST_CASE("Strokes that make no sense change nothing")
{
	const Ground hills = MakeHills({1, 1});
	const PlacedGround ground = PlaceAs(hills);
	const BrushWay ways[] = {{}, {.Points = {{0, 0, 0}}, .Radius = 0}, {.Points = {{0, 0, 0}}, .Radius = NAN},
		{.Points = {{NAN, 0, 0}}}, {.Points = {{INFINITY, 0, 0}, {NAN, NAN, NAN}}}, {.Points = {{500, 0, 0}}},
		{.Points = {{1e30f, 0, -1e30f}}}};
	for (const BrushWay& way : ways)
	{
		INFO("way ", &way - ways);
		for (const TerrainTool tool : AllTools)
			CHECK(Sculpt(ground, {.Tool = tool, .Way = way}).HasSameBlocks(hills));
		CHECK(Paint(ground, {.Way = way, .Layer = 1}).HasSameBlocks(hills));
	}
	const BrushWay good{.Points = {{0, 0, 0}}};
	for (const TerrainTool tool : AllTools)
		CHECK(Sculpt(ground, {.Tool = tool, .Way = good, .Amount = NAN}).HasSameBlocks(hills));
	CHECK(Paint(ground, {.Way = good, .Layer = 1, .Amount = NAN}).HasSameBlocks(hills));
	CHECK(SmoothAll(ground, 0).HasSameBlocks(hills));
	CHECK(Generate(ground, {.Scale = 0}).HasSameBlocks(hills));
	// Never beyond what a ground can be, however hard one presses.
	const Ground peak = Sculpt(ground, {.Way = good, .Amount = 1e30f});
	CHECK_EQ(peak.Whole().Highest, Ground::Farthest);
}

TEST_CASE("What brushes cost" * doctest::skip())
{
	const PlacedGround flat = PlaceAs(Ground({32, 32}));
	std::optional<PlacedGround> hills;
	Measure("Hills on 4096 x 4096 cells", 3, [&] { hills = With(flat, Generate(flat, {})); });
	Measure("a layer where they are steep", 3, [&] { FillLayer(*hills, 1, 1, {.SlopeFrom = 30}); });
	Measure("all of it smooth", 3, [&] { SmoothAll(*hills, 20); });
	for (const float radius : {10.0f, 100.0f, 500.0f})
	{
		const BrushWay way{.Points = {{-3, 0, 5}, {3, 0, 5}}, .Radius = radius, .IsSpray = true};
		const auto measure = [&](const char* what, const std::function<void()>& run)
		{ Measure(std::format("{}, a step of a brush of {} m", what, radius), 20, run); };
		measure("Raise", [&] { Sculpt(*hills, {.Way = way}); });
		measure("Smooth", [&] { Sculpt(*hills, {.Tool = TerrainTool::Smooth, .Way = way, .Amount = 0.2f}); });
		measure("Noise", [&] { Sculpt(*hills, {.Tool = TerrainTool::Noise, .Way = way}); });
		measure("Paint", [&] { Paint(*hills, {.Way = way, .Layer = 2, .Amount = 0.2f}); });
	}
}

TEST_SUITE_END();
