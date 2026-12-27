#include "Engine/Render/ProbeLight.h"
#include "Engine/Render/TerrainRays.h"
#include "Engine/Terrain/GroundMesh.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <random>
#include <span>
#include <vector>

using namespace Engine;

TEST_SUITE_BEGIN("GroundMesh");

namespace
{

Ground MakeHills(ivec2 blocks)
{
	const Ground flat(blocks);
	return flat.WithHeights(ivec2(0), flat.Cells(),
		[](ivec2 corner, float)
		{
			const vec2 at(corner);
			return 20 * std::sin(at.x * 0.031f) * std::cos(at.y * 0.023f) + 3 * std::sin(at.x * 0.41f + at.y * 0.17f);
		});
}

// The triangles of a piece, asked for heights as a ray from above would.
class Surface
{
public:
	Surface(const Ground& ground, const GroundCut& cut, const GroundPiece& piece)
		: m_Piece(piece),
		  m_Corners(cut.Corners(ground, piece, ivec2(0)))
	{
	}
	const std::vector<vec3>& Corners() const { return m_Corners; }
	// On the border of the piece, where only one side of a triangle counts.
	float OnBorder(vec2 place) const
	{
		const vec2 at = (place - vec2(m_Piece.First)) / static_cast<float>(m_Piece.Step);
		const ivec2 before(glm::floor(at)), after = glm::min(before + 1, m_Piece.Across());
		const vec2 beyond = at - vec2(before);
		const float share = std::max(beyond.x, beyond.y);
		return HeightOf(before) * (1 - share) +
			   HeightOf({beyond.x > 0 ? after.x : before.x, beyond.y > 0 ? after.y : before.y}) * share;
	}

private:
	float HeightOf(ivec2 corner) const
	{
		return m_Corners[static_cast<size_t>(corner.y) * (m_Piece.Across().x + 1) + corner.x].y;
	}

	GroundPiece m_Piece;
	std::vector<vec3> m_Corners;
};

struct Case
{
	ivec2 Blocks;
	vec2 CellSize;
	std::vector<GroundPlace> Places;
};

std::vector<Case> RandomCases()
{
	std::mt19937 random(11);
	std::uniform_real_distribution<float> share(0, 1);
	std::vector<Case> cases{{{1, 1}, vec2(1), {}}, {{3, 2}, vec2(1), {}}};
	for (int i = 0; i < 40; i++)
	{
		Case& one = cases.emplace_back();
		one.Blocks = {1 + int(share(random) * 9), 1 + int(share(random) * 9)};
		one.CellSize = vec2(std::exp2(share(random) * 5 - 3), std::exp2(share(random) * 5 - 3));
		const vec2 cells(one.Blocks * Ground::BlockCells);
		for (int place = 0; place <= i % 3; place++)
		{
			const vec2 first = (vec2(share(random), share(random)) * 1.6f - 0.4f) * cells;
			one.Places.push_back({first, first + vec2(share(random), share(random)) * 100.0f / one.CellSize,
				0.2f + 4 * share(random) * share(random)});
		}
	}
	return cases;
}

} // namespace

TEST_CASE("Pieces of a ground lie beside each other over all of it, and are fine where they have to be")
{
	for (const Case& one : RandomCases())
	{
		const GroundCut cut(one.Blocks, one.CellSize, one.Places);
		std::vector<int> covered(static_cast<size_t>(one.Blocks.x) * one.Blocks.y);
		for (const GroundPiece& piece : cut.Pieces())
		{
			CHECK_EQ(piece.First % Ground::BlockCells, ivec2(0));
			CHECK_EQ(piece.Last % Ground::BlockCells, ivec2(0));
			CHECK_EQ(piece.Across() * piece.Step, piece.Last - piece.First);
			const int across = std::max(piece.Across().x, piece.Across().y);
			CHECK((across <= GroundCut::MostAcross || piece.Last - piece.First == ivec2(Ground::BlockCells)));
			for (int z = piece.First.y / Ground::BlockCells; z < piece.Last.y / Ground::BlockCells; z++)
				for (int x = piece.First.x / Ground::BlockCells; x < piece.Last.x / Ground::BlockCells; x++)
					covered[static_cast<size_t>(z) * one.Blocks.x + x]++;
			// No triangle is wider than any of the places wants it there, but for those of one cell.
			const float width = static_cast<float>(piece.Step) * std::max(one.CellSize.x, one.CellSize.y);
			for (const GroundPlace& place : one.Places)
				if (glm::all(glm::lessThanEqual(place.First, vec2(piece.Last))) &&
					glm::all(glm::greaterThanEqual(place.Last, vec2(piece.First))))
					CHECK((piece.Step == 1 || width <= place.Width));
			if (one.Places.empty())
				CHECK_EQ(piece.Step, Ground::BlockCells);
		}
		CHECK(std::ranges::all_of(covered, [](int times) { return times == 1; }));
	}
}

TEST_CASE("Of the largest ground there are few pieces, however fine it is somewhere")
{
	const GroundPlace room{{2000, 2000}, {2040, 2030}, 0.25f};
	const GroundCut cut({32, 32}, vec2(1), {&room, 1});
	size_t triangles = 0;
	for (const GroundPiece& piece : cut.Pieces())
		triangles += static_cast<size_t>(piece.Across().x) * piece.Across().y * 2;
	MESSAGE(cut.Pieces().size() << " pieces, " << triangles << " triangles");
	CHECK_LT(cut.Pieces().size(), 150);
	CHECK_LT(triangles, 500'000);
}

TEST_CASE("However much of a ground has to be fine, there is room for its triangles")
{
	const GroundPlace all{{0, 0}, {4096, 4096}, 0.01f};
	const GroundCut cut({32, 32}, vec2(1), {&all, 1});
	size_t triangles = 0;
	for (const GroundPiece& piece : cut.Pieces())
	{
		triangles += static_cast<size_t>(piece.Across().x) * piece.Across().y * 2;
		CHECK_EQ(piece.Step, cut.Pieces()[0].Step);
	}
	CHECK_LE(triangles, GroundCut::MostTriangles);
	CHECK_GT(triangles, 1'000'000);
}

TEST_CASE("The ground is as fine in each box as its light is looked up for, whatever other boxes there are")
{
	// Terrain.hlsl reckons with what the box asked for, or with what is the least for all (GroundForProbes).
	struct Box
	{
		vec3 Size;
		float Spacing;
		vec2 At;
		float Degrees;
	};
	const auto check = [](std::span<const Box> boxes, vec2 cell, int least)
	{
		std::vector<ProbeVolumeSource> sources;
		for (const Box& box : boxes)
		{
			const Placement place{
				.Position = {box.At.x, 0, box.At.y}, .Rotation = FromEulerDegrees({0, box.Degrees, 0})};
			sources.push_back({.Grid = MakeProbeGrid(ToMatrix(place), box.Size, box.Spacing, s_MostProbesInBox)});
		}
		const mat4 cellsFromWorld =
			glm::translate(mat4(1.0f), vec3(2048, 0, 2048)) * glm::scale(mat4(1.0f), vec3(1 / cell.x, 1, 1 / cell.y));
		std::vector<GroundPlace> places;
		for (const ProbeVolumeSource& source : ThoseThatFit(std::move(sources)))
			std::ranges::copy(PlacesOf(source.Grid, cellsFromWorld), std::back_inserter(places));
		const GroundCut cut({32, 32}, cell, places);
		CHECK_EQ(cut.LeastStep(), least);
		for (const GroundPiece& piece : cut.Pieces())
			for (const GroundPlace& place : places)
				if (vec2(piece.First).x < place.Last.x && vec2(piece.First).y < place.Last.y &&
					vec2(piece.Last).x > place.First.x && vec2(piece.Last).y > place.First.y)
					if (static_cast<float>(piece.Step) >
						std::max(place.Width / std::max(cell.x, cell.y), static_cast<float>(cut.LeastStep())))
						return false;
		return true;
	};
	const float half = 0.5f;
	CHECK(check(std::vector<Box>{{{1000, 4, 1000}, 1, {0, 0}, 20}, {{10, 4, 10}, half, {700, 0}, 0}}, vec2(1), 1));
	CHECK(check(std::vector<Box>{{{1000, 4, 1000}, 1, {-600, 0}, 0}, {{1000, 4, 1000}, 1, {600, 0}, 0}}, vec2(1), 1));
	CHECK(check(std::vector<Box>{{{2000, 4, 2000}, 1, {0, 0}, 20}}, vec2(1), 1));
	CHECK(check(std::vector<Box>{{{1011, 7.9f, 1011}, 7.9f, {0, 0}, 45}}, vec2(1), 1));
	// Around long thin ones there is much more ground than in them, and the same goes for cells that are not square.
	const auto across = [](vec3 size, float spacing, float degrees, float apart, int count)
	{
		std::vector<Box> boxes;
		for (int i = 0; i < count; i++)
			boxes.push_back(
				{size, spacing, {0, (static_cast<float>(i) - static_cast<float>(count - 1) / 2) * apart}, degrees});
		return boxes;
	};
	CHECK(check(across({2500, 4, 4}, 2, 45, 1200, 3), vec2(1), 2));
	CHECK(check(across({1000, 4, 8}, 2, 30, 200, 4), vec2(half), 2));
	CHECK(check(across({480, 8, 480}, 4, 0, 500, 2), {1, 0.25f}, 2));
	std::minstd_rand random(7);
	const auto between = [&](float low, float high)
	{ return low + (high - low) * static_cast<float>(random() % 10000) / 10000; };
	for (int i = 0; i < 200; i++)
	{
		const float cell = std::exp2(std::floor(between(-2, 2)));
		std::vector<Box> boxes(1 + random() % 4);
		for (Box& box : boxes)
		{
			const float length = std::exp(between(3, 8));
			box = {{length * cell, std::exp(between(-1, 5)), length * cell * std::exp(between(-3, 0))},
				std::exp(between(-1, 3)), vec2(between(-1500, 1500), between(-1500, 1500)) * cell, between(0, 90)};
		}
		CAPTURE(i);
		CHECK(check(boxes, vec2(cell), 1));
	}
}

TEST_CASE("On each side of a piece it counts how fine the ground is there")
{
	const auto check = [](ivec2 blocks, GroundPiece piece, vec2 first, vec2 then)
	{
		const Ground ground = MakeHills(blocks);
		const auto cutAt = [&](vec2 room)
		{
			const GroundPlace place{room, room + 40.0f, 1};
			return GroundCut(blocks, vec2(1), {&place, 1});
		};
		const GroundCut before = cutAt(first), now = cutAt(then);
		REQUIRE(std::ranges::find(before.Pieces(), piece) != before.Pieces().end());
		REQUIRE(std::ranges::find(now.Pieces(), piece) != now.Pieces().end());
		CHECK_NE(before.Corners(ground, piece, ivec2(0)), now.Corners(ground, piece, ivec2(0)));
		CHECK_NE(before.StepsAround(piece), now.StepsAround(piece));
	};
	check({2, 1}, {{0, 0}, {128, 128}, 1}, {80, 40}, {0, 40});
	check({2, 1}, {{128, 0}, {256, 128}, 1}, {136, 40}, {216, 40});
	check({1, 2}, {{0, 0}, {128, 128}, 1}, {40, 80}, {40, 0});
	check({1, 2}, {{0, 128}, {128, 256}, 1}, {40, 136}, {40, 216});
}

TEST_CASE("A piece that stays as it is while others are cut anew has other corners only if the steps around it changed")
{
	// That is what tells whoever keeps pieces which of them to make again.
	const ivec2 blocks(16, 14);
	const Ground ground = MakeHills(blocks);
	const auto cutAround = [&](vec2 place)
	{
		const GroundPlace room{place, place + 40.0f, 1};
		return GroundCut(blocks, vec2(1), {&room, 1});
	};
	size_t alike = 0, different = 0;
	GroundCut before = cutAround({30, 30});
	for (const vec2 place : {vec2(200, 60), vec2(420, 300), vec2(700, 500), vec2(900, 800), vec2(1500, 900)})
	{
		const GroundCut now = cutAround(place);
		for (const GroundPiece& piece : now.Pieces())
		{
			if (std::ranges::find(before.Pieces(), piece) == before.Pieces().end())
				continue;
			const bool hasSameAround = before.StepsAround(piece) == now.StepsAround(piece);
			const bool hasSameCorners = before.Corners(ground, piece, ivec2(0)) == now.Corners(ground, piece, ivec2(0));
			if (hasSameAround)
				CHECK(hasSameCorners);
			alike += hasSameAround;
			different += !hasSameCorners;
		}
		before = now;
	}
	CHECK_GT(alike, 0);
	CHECK_GT(different, 0);
}

TEST_CASE("Around a long box the ground is fine only where the box is, however it lies across the cells")
{
	const auto count = [](vec3 size, float degrees)
	{
		const Placement place{.Position = vec3(0), .Rotation = FromEulerDegrees({0, degrees, 0})};
		const mat4 cellsFromWorld = glm::translate(mat4(1.0f), vec3(2048, 0, 2048));
		const std::vector<GroundPlace> places =
			PlacesOf(MakeProbeGrid(ToMatrix(place), size, 1, s_MostProbesInBox), cellsFromWorld);
		// All of the box is in one of them.
		for (const vec3 at : {vec3(-0.5f), vec3(-0.3f, 0, 0.5f), vec3(0), vec3(0.2f, 0, -0.5f), vec3(0.5f)})
		{
			const vec3 cell = place.Rotation * (at * size) + vec3(2048, 0, 2048);
			CHECK(std::ranges::any_of(places,
				[&](const GroundPlace& one)
				{
					return cell.x >= one.First.x - 0.01f && cell.z >= one.First.y - 0.01f &&
						   cell.x <= one.Last.x + 0.01f && cell.z <= one.Last.y + 0.01f;
				}));
		}
		const GroundCut cut({32, 32}, vec2(1), places);
		const auto middle = std::ranges::find_if(cut.Pieces(), [](const GroundPiece& piece)
			{ return piece.First.x <= 2048 && piece.First.y <= 2048 && piece.Last.x > 2048 && piece.Last.y > 2048; });
		REQUIRE(middle != cut.Pieces().end());
		CHECK_EQ(middle->Step, 1);
		size_t triangles = 0;
		for (const GroundPiece& piece : cut.Pieces())
			triangles += static_cast<size_t>(piece.Across().x) * piece.Across().y * 2;
		return triangles;
	};
	CHECK_LT(count({24, 8, 24}, 45), 500'000);
	const size_t straight = count({2000, 4, 4}, 0), turned = count({2000, 4, 4}, 45);
	MESSAGE("2 km long: " << straight << " triangles, turned " << turned);
	CHECK_LT(turned, 2 * straight);
	CHECK_EQ(count({4, 4, 2000}, 90), straight);
}

TEST_CASE("Where pieces of a ground meet there is no gap between them")
{
	for (const Case& one : RandomCases())
	{
		const Ground ground = MakeHills(one.Blocks);
		const GroundCut cut(one.Blocks, one.CellSize, one.Places);
		std::vector<Surface> surfaces;
		for (const GroundPiece& piece : cut.Pieces())
			surfaces.emplace_back(ground, cut, piece);
		float widest = 0;
		size_t compared = 0;
		for (size_t i = 0; i < surfaces.size(); i++)
			for (size_t j = 0; j < i; j++)
			{
				const GroundPiece &a = cut.Pieces()[i], &b = cut.Pieces()[j];
				const ivec2 first = glm::max(a.First, b.First), last = glm::min(a.Last, b.Last);
				if (first.x > last.x || first.y > last.y)
					continue;
				for (int z = first.y; z <= last.y; z++)
					for (int x = first.x; x <= last.x; x++)
					{
						widest =
							std::max(widest, std::abs(surfaces[i].OnBorder({x, z}) - surfaces[j].OnBorder({x, z})));
						compared++;
					}
			}
		CHECK((compared > 0 || cut.Pieces().size() == 1));
		CHECK_LT(widest, 1e-4f);
	}
}

TEST_CASE("The corners of a piece lie on the ground, counted from where its entity stands")
{
	const Ground ground = MakeHills({2, 2});
	const GroundPlace all{{0, 0}, {256, 256}, 1};
	const GroundCut cut({2, 2}, vec2(1), {&all, 1});
	REQUIRE_EQ(cut.Pieces().size(), 4);
	const GroundPiece piece = cut.Pieces()[3];
	CHECK_EQ(piece, GroundPiece{{128, 128}, {256, 256}, 1});
	const std::vector<vec3> corners = cut.Corners(ground, piece, {100, -20});
	REQUIRE_EQ(corners.size(), 129 * 129);
	bool areRight = true;
	for (int z = 0; z <= 128; z++)
		for (int x = 0; x <= 128; x++)
			areRight = areRight && corners[static_cast<size_t>(z) * 129 + x] ==
									   vec3(28 + x, ground.CornerAt(ivec2(128) + ivec2(x, z)), 148 + z);
	CHECK(areRight);
}

TEST_CASE("The triangles of a piece look up and cover each square once")
{
	const ivec2 across(5, 3);
	const std::vector<uint32_t> corners = TrianglesOf(across);
	REQUIRE_EQ(corners.size(), 5 * 3 * 6);
	int area = 0;
	for (size_t i = 0; i < corners.size(); i += 3)
	{
		const auto place = [&](size_t corner) { return glm::ivec3(corners[corner] % 6, 0, corners[corner] / 6); };
		const glm::ivec3 one = place(i + 1) - place(i), other = place(i + 2) - place(i);
		const int up = one.z * other.x - one.x * other.z;
		CHECK_EQ(up, 1);
		area += up;
	}
	CHECK_EQ(area, 2 * 5 * 3);
	CHECK_EQ(std::ranges::max(corners), 6 * 4 - 1);
}

TEST_CASE("At a corner there is as much of each layer as around it")
{
	const Ground ground = Ground({2, 1}).WithShares({0, 0}, {256, 128},
		[](ivec2 cell, LayerShares) { return cell.x < 64 ? LayerShares{255, 0, 0, 0} : LayerShares{0, 0, 255, 0}; });
	for (const int step : {1, 4, 32})
	{
		const GroundPiece piece{{0, 0}, {128, 128}, step};
		const std::vector<LayerShares> shares = SharesAtCorners(ground, piece);
		const int row = 128 / step + 1;
		REQUIRE_EQ(shares.size(), static_cast<size_t>(row) * row);
		CHECK_EQ(shares[0], LayerShares{255, 0, 0, 0});
		CHECK_EQ(shares[static_cast<size_t>(64 / step)], LayerShares{128, 0, 128, 0});
		CHECK_EQ(shares.back(), LayerShares{0, 0, 255, 0});
	}
}

TEST_CASE("From far away narrow stripes and squares of two layers are as much of the one as of the other")
{
	const auto check = [](const char* name, bool (*isFirst)(ivec2 cell))
	{
		CAPTURE(name);
		const Ground ground = Ground({1, 1}).WithShares({0, 0}, {128, 128}, [&](ivec2 cell, LayerShares)
			{ return isFirst(cell) ? LayerShares{255, 0, 0, 0} : LayerShares{0, 255, 0, 0}; });
		for (const int step : {4, 8, 16, 32})
		{
			CAPTURE(step);
			const std::vector<LayerShares> shares = SharesAtCorners(ground, {{0, 0}, {128, 128}, step});
			const size_t inside = static_cast<size_t>(128 / step + 1) + 1; // On the edge half of the cells are missing.
			CHECK_LE(std::abs(int(shares[inside][0]) - 128), 1);
			CHECK_LE(std::abs(int(shares[inside][1]) - 128), 1);
		}
	};
	check("across", [](ivec2 cell) { return cell.x % 2 == 0; });
	check("down", [](ivec2 cell) { return cell.y % 2 == 0; });
	check("squares", [](ivec2 cell) { return (cell.x + cell.y) % 2 == 0; });
	check("two cells wide", [](ivec2 cell) { return cell.x / 2 % 2 == 0; });
}

TEST_SUITE_END();
