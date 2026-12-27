#include "Engine/Terrain/GroundMesh.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <random>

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

TEST_SUITE_END();
