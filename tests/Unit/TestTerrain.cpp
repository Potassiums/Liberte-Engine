#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Hash.h"
#include "Engine/Core/Parallel.h"
#include "Engine/Terrain/Ground.h"
#include "Engine/Terrain/GroundFile.h"
#include "Engine/Terrain/Terrain.h"
#include "Engine/World/Transform.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <limits>
#include <random>

using namespace Engine;

TEST_SUITE_BEGIN("Terrain");

namespace
{

// Hills that are nowhere even, the same on both sides of every border.
float HillAt(vec2 at)
{
	return 20 * std::sin(at.x * 0.031f) * std::cos(at.y * 0.023f) + 3 * std::sin(at.x * 0.41f + at.y * 0.17f) +
		   0.5f * std::sin(at.x * 1.9f) * std::sin(at.y * 2.3f);
}

Ground MakeHills(ivec2 blocks)
{
	const Ground flat(blocks);
	return flat.WithHeights(ivec2(0), flat.Cells(), [](ivec2 corner, float) { return HillAt(vec2(corner)); });
}

LayerShares Shares(int a, int b, int c, int d)
{
	return {static_cast<uint8_t>(a), static_cast<uint8_t>(b), static_cast<uint8_t>(c), static_cast<uint8_t>(d)};
}

} // namespace

TEST_CASE("Work in parallel is done once for each number")
{
	for (const size_t count : {0, 1, 3, 1000})
	{
		std::vector<std::atomic<int>> done(count);
		ForEachInParallel(count, [&](size_t i) { done[i]++; });
		CHECK(std::ranges::all_of(done, [](const std::atomic<int>& times) { return times == 1; }));
	}
}

TEST_CASE("A new ground is flat, of the first layer, and takes one block whatever its size")
{
	const Ground ground({32, 32}, 2);
	CHECK_EQ(ground.Cells(), ivec2(4096));
	CHECK_EQ(ground.CornerAt({4096, 17}), 2);
	CHECK_EQ(ground.SharesIn({4095, 0}), Shares(255, 0, 0, 0));
	CHECK_EQ(ground.Whole(), HeightSpan{2, 2});
	CHECK(std::ranges::all_of(
		ground.HeightBlocks(), [&](const auto& block) { return block == ground.HeightBlocks().front(); }));
	CHECK_LT(ground.BytesBeside(Ground()), 200'000);
	CHECK(Ground().IsEmpty());
	CHECK_FALSE(Ground().HeightAt({0, 0}));
	CHECK_FALSE(Ground().CastRay({{0, 5, 0}, {0, -1, 0}}));
}

TEST_CASE("A change makes only the blocks new in which something changed")
{
	const Ground flat({3, 2});
	const Ground changed = flat.WithHeights({130, 5}, {140, 9}, [](ivec2, float height) { return height + 1; });
	for (size_t i = 0; i < 6; i++)
	{
		CHECK_EQ(changed.HeightBlocks()[i] == flat.HeightBlocks()[i], i != 1);
		CHECK(changed.LayerBlocks()[i] == flat.LayerBlocks()[i]);
	}
	CHECK_EQ(changed.CornerAt({130, 5}), 1);
	CHECK_EQ(changed.CornerAt({129, 5}), 0);
	CHECK_EQ(changed.CornerAt({140, 9}), 1);
	CHECK_EQ(changed.CornerAt({141, 9}), 0);
	CHECK_FALSE(changed.HasSameBlocks(flat));
	CHECK_FALSE(changed == flat);
	CHECK_EQ(changed.BytesBeside(flat), HeightBlock::Count * sizeof(float));
	// Nothing changed: not even a new block.
	CHECK(changed.WithHeights({0, 0}, {500, 500}, [](ivec2, float height) { return height; }).HasSameBlocks(changed));
	// Back again: other blocks with the same in them.
	const Ground back = changed.WithHeights({130, 5}, {140, 9}, [](ivec2, float) { return 0.0f; });
	CHECK_FALSE(back.HasSameBlocks(flat));
	CHECK(back == flat);
}

TEST_CASE("A corner that several blocks have is the same in all of them")
{
	const Ground flat({2, 2});
	const Ground changed = flat.WithHeights({128, 128}, {128, 128}, [](ivec2, float) { return 7.0f; });
	for (size_t i = 0; i < 4; i++)
		CHECK(changed.HeightBlocks()[i] != flat.HeightBlocks()[i]);
	CHECK_EQ(changed.HeightBlocks()[0]->At(128, 128), 7);
	CHECK_EQ(changed.HeightBlocks()[1]->At(0, 128), 7);
	CHECK_EQ(changed.HeightBlocks()[2]->At(128, 0), 7);
	CHECK_EQ(changed.HeightBlocks()[3]->At(0, 0), 7);
	CHECK_FALSE(changed.FindSeam());
	CHECK_FALSE(MakeHills({3, 2}).FindSeam());

	std::vector<Ground::HeightsPointer> torn = changed.HeightBlocks();
	torn[1] = std::make_shared<const HeightBlock>(7.0f);
	const std::optional<ivec2> seam = Ground({2, 2}, torn, changed.LayerBlocks()).FindSeam();
	REQUIRE(seam);
	CHECK_EQ(seam->x, 128);
}

TEST_CASE("Heights that are none, or beyond all bounds, do not get in")
{
	const Ground flat({1, 1}, 3);
	const Ground changed = flat.WithHeights({0, 0}, {2, 0}, [](ivec2 corner, float)
		{ return corner.x == 0   ? std::nanf("")
				 : corner.x == 1 ? 1e30f
								 : -std::numeric_limits<float>::infinity(); });
	CHECK_EQ(changed.CornerAt({0, 0}), 3);
	CHECK_EQ(changed.CornerAt({1, 0}), Ground::Farthest);
	CHECK_EQ(changed.CornerAt({2, 0}), 3);
}

TEST_CASE("What is as high as can be and is to rise further is no other ground afterwards")
{
	for (const float farthest : {Ground::Farthest, -Ground::Farthest})
	{
		const Ground ground({1, 1}, farthest);
		CHECK(
			ground.WithHeights({0, 0}, {9, 9}, [&](ivec2, float height) { return height * 2; }).HasSameBlocks(ground));
	}
}

TEST_CASE("Every square knows between which heights it lies")
{
	const Ground hills = MakeHills({3, 2});
	for (int level = 0; level < Ground::Levels; level++)
	{
		const int size = HeightBlock::FinestSpan << level;
		const ivec2 across = (hills.Cells() + size - 1) / size;
		for (int z = 0; z < across.y; z++)
			for (int x = 0; x < across.x; x++)
			{
				HeightSpan expected;
				const ivec2 low = ivec2(x, z) * size, high = glm::min(low + size, hills.Cells());
				for (int row = low.y; row <= high.y; row++)
					for (int column = low.x; column <= high.x; column++)
						expected.Add(HillAt({column, row}));
				REQUIRE_EQ(hills.SpanOf(level, {x, z}), expected);
			}
		CHECK_GT(hills.SpanOf(level, across).Lowest, hills.SpanOf(level, across).Highest); // Nothing is there.
	}
	CHECK_EQ(hills.Whole(), hills.SpanOf(Ground::Levels - 1, ivec2(0)));
}

TEST_CASE("Between its corners the ground is as its triangles are")
{
	const Ground ground = Ground({1, 1}).WithHeights({0, 0}, {1, 1}, [](ivec2 corner, float)
		{ return corner == ivec2(0)      ? 0.0f
				 : corner == ivec2(1, 0) ? 4.0f
				 : corner == ivec2(0, 1) ? 8.0f
										 : 2.0f; });
	const auto near = [](float value) { return doctest::Approx(value).epsilon(1e-5); };
	CHECK_EQ(*ground.HeightAt({0.5f, 0.5f}), near(1)); // On the line from corner 0, 0 to 1, 1.
	CHECK_EQ(*ground.HeightAt({0.5f, 0}), near(2));
	CHECK_EQ(*ground.HeightAt({0, 0.5f}), near(4));
	CHECK_EQ(*ground.HeightAt({0.75f, 0.25f}), near(2.5f));
	CHECK_EQ(*ground.HeightAt({0.25f, 0.75f}), near(4.5f));
	CHECK_EQ(*ground.HeightAt({128, 128}), 0);
	CHECK_FALSE(ground.HeightAt({-0.01f, 3}));
	CHECK_FALSE(ground.HeightAt({3, 128.01f}));
	CHECK_FALSE(ground.HeightAt({std::nanf(""), 3}));
	CHECK_EQ(*ground.SlopeAt({0.75f, 0.25f}), vec2(4, -2));
	CHECK_EQ(*ground.SlopeAt({0.25f, 0.75f}), vec2(-6, 8));
	CHECK_FALSE(ground.SlopeAt({-1, 0}));
}

TEST_CASE("A ray hits what trying every triangle hits")
{
	const Ground hills = MakeHills({2, 1});
	std::vector<vec3> corners;
	std::vector<uint32_t> indices;
	const ivec2 size = hills.Cells();
	for (int z = 0; z <= size.y; z++)
		for (int x = 0; x <= size.x; x++)
			corners.emplace_back(x, HillAt({x, z}), z);
	for (int z = 0; z < size.y; z++)
		for (int x = 0; x < size.x; x++)
		{
			const auto at = [&](int right, int down)
			{ return static_cast<uint32_t>((z + down) * (size.x + 1) + x + right); };
			for (const uint32_t index : {at(0, 0), at(0, 1), at(1, 1), at(0, 0), at(1, 1), at(1, 0)})
				indices.push_back(index);
		}
	const TriangleTree tree(corners, indices);

	std::mt19937 random(5);
	std::uniform_real_distribution<float> any(0, 1);
	int hits = 0;
	for (int i = 0; i < 20000; i++)
	{
		const vec3 from(any(random) * 300 - 20, 25 + any(random) * 30, any(random) * 170 - 20);
		const vec3 to(any(random) * 256, any(random) * 40 - 20, any(random) * 128);
		const Ray ray{from, (to - from) * (0.01f + any(random))};
		const std::optional<RayHit> expected = tree.Hit(corners, indices, ray, HitSides::Front);
		const std::optional<GroundHit> hit = hills.CastRay(ray);
		// Where a ray only just touches a ridge the two may differ.
		if (expected.has_value() != hit.has_value())
		{
			const float distance = expected ? expected->Distance : hit->Distance;
			const vec3 place = ray.From + ray.Direction * distance;
			CHECK_LT(std::abs(place.y -
							  hills.HeightAt({std::clamp(place.x, 0.0f, 256.0f), std::clamp(place.z, 0.0f, 128.0f)})
								  .value_or(1e9f)),
				0.01f);
			continue;
		}
		if (!hit)
			continue;
		hits++;
		REQUIRE_LT(std::abs(hit->Distance - expected->Distance) * glm::length(ray.Direction), 0.05f);
		REQUIRE_LT(std::abs(hit->Place.y - *hills.HeightAt(glm::clamp(
											   vec2(hit->Place.x, hit->Place.z), vec2(0), vec2(hills.Cells())))),
			0.01f);
	}
	CHECK_GT(hits, 10000);
}

TEST_CASE("Rays along the lines of the ground, straight down and from below")
{
	const Ground hills = MakeHills({2, 2});
	for (int i = 0; i <= 256; i++) // Exactly on corners and borders of blocks.
	{
		const auto at = static_cast<float>(i);
		const std::optional<GroundHit> down = hills.CastRay({{at, 100, 128}, {0, -2, 0}});
		REQUIRE(down);
		CHECK_EQ(down->Distance, doctest::Approx((100 - HillAt({at, 128})) / 2));
		CHECK(hills.CastRay({{at, 60, 0}, {0, -1, 1}})); // Along a line of the grid,
		CHECK(hills.CastRay({{0, 60, at}, {1, -1, 0}}));
		// and nearly straight down. At the last corner that leads off the ground.
		CHECK_EQ(hills.CastRay({{at, 60, 128}, {0.0001f, -1, 0.0001f}}).has_value(), i < 256);
	}
	CHECK(hills.CastRay({{0, 60, 0}, {1, -1, 1}}));         // Along the lines that cut the cells in two.
	CHECK_FALSE(hills.CastRay({{50, -60, 50}, {0, 1, 0}})); // It is seen from above only.
	CHECK_FALSE(hills.CastRay({{50, -60, 50}, {0.3f, 1, 0.1f}}));
	CHECK_FALSE(hills.CastRay({{50, -60, 50}, {0, -1, 0}}));
	CHECK_FALSE(hills.CastRay({{50, 60, 50}, {0, 1, 0}}));
	CHECK_FALSE(hills.CastRay({{-5, 60, 50}, {0, -1, 0}})); // Beside it.
	CHECK_FALSE(hills.CastRay({{50, 60, 50}, {0, 0, 0}}));
	CHECK_FALSE(hills.CastRay({{50, 60, 50}, {0, std::nanf(""), 0}}));
	CHECK_FALSE(hills.CastRay({{50, 100, 50}, {0, -1, 0}}, 20)); // Too far away.
	CHECK_FALSE(hills.CastRay({{50, 100, 50}, {0.1f, -1, 0}}, 20));
	// Far away over the whole of a flat one, where only a little less than nothing is left of the height at each step.
	const std::optional<GroundHit> grazing = Ground({32, 1}).CastRay({{0, 1, 64}, {1, -0.00025f, 0.001f}});
	REQUIRE(grazing);
	CHECK_EQ(grazing->Distance, doctest::Approx(4000).epsilon(0.01));
}

TEST_CASE("Layers are painted on cells, and always make up a whole")
{
	const Ground flat({2, 1});
	const Ground painted =
		flat.WithShares({126, 3}, {129, 3}, [](ivec2, LayerShares shares) { return MixLayer(shares, 2, 0.5f); });
	CHECK_EQ(painted.SharesIn({126, 3}), Shares(127, 0, 128, 0)); // 127.5, rounded.
	CHECK_EQ(painted.SharesIn({129, 3}), Shares(127, 0, 128, 0));
	CHECK_EQ(painted.SharesIn({130, 3}), Shares(255, 0, 0, 0));
	CHECK(painted.HeightBlocks() == flat.HeightBlocks());
	CHECK(painted.LayerBlocks()[0] != flat.LayerBlocks()[0]);

	std::mt19937 random(3);
	std::uniform_real_distribution<float> any(-1, 1);
	LayerShares shares = Shares(255, 0, 0, 0);
	for (int i = 0; i < 10000; i++)
	{
		shares = MixLayer(shares, static_cast<int>(random() % 4), any(random) * 0.6f);
		REQUIRE_EQ(shares[0] + shares[1] + shares[2] + shares[3], 255);
	}
}

TEST_CASE("Painting comes out the same in many small steps as in a few large ones")
{
	// Four seconds with a brush that covers half of what is left in one, at 30 and at 1,000 pictures a second.
	std::mt19937 random(9);
	std::uniform_real_distribution<float> any(0, 0.9999f);
	for (const int steps : {120, 4000})
	{
		const float amount = 1 - std::pow(0.5f, 4.0f / static_cast<float>(steps));
		double sum = 0;
		constexpr int Cells = 400;
		for (int cell = 0; cell < Cells; cell++)
		{
			LayerShares shares = Shares(255, 0, 0, 0);
			for (int i = 0; i < steps; i++)
				shares = MixLayer(shares, 3, amount, any(random));
			sum += shares[3];
		}
		CHECK_EQ(sum / Cells, doctest::Approx(255.0 * 15 / 16).epsilon(0.01));
	}
}

TEST_CASE("Mixing layers leaves no rest and nothing beyond the ends")
{
	CHECK_EQ(MixLayer(Shares(100, 155, 0, 0), 3, 1), Shares(0, 0, 0, 255));
	CHECK_EQ(MixLayer(Shares(100, 155, 0, 0), 3, 7), Shares(0, 0, 0, 255));
	CHECK_EQ(MixLayer(Shares(0, 0, 0, 255), 3, -1), Shares(255, 0, 0, 0)); // Nothing else: the first layer comes out.
	CHECK_EQ(MixLayer(Shares(255, 0, 0, 0), 0, -1), Shares(255, 0, 0, 0));
	CHECK_EQ(MixLayer(Shares(55, 100, 100, 0), 0, -1), Shares(0, 128, 127, 0));
	CHECK_EQ(MixLayer(Shares(5, 250, 0, 0), 1, 0), Shares(5, 250, 0, 0));
	CHECK_EQ(MixLayer(Shares(5, 250, 0, 0), 1, std::nanf("")), Shares(5, 250, 0, 0));
}

TEST_CASE("A terrain in a file is to the last bit what it was")
{
	const Ground hills = MakeHills({3, 2})
							 .WithHeights({10, 10}, {12, 10}, [](ivec2 corner, float)
								 { return corner.x == 10   ? -0.0f
										  : corner.x == 11 ? 1e-40f
														   : -9999.9f; })
							 .WithShares({100, 100}, {200, 180}, [](ivec2 cell, LayerShares shares)
								 { return MixLayer(shares, cell.x % 4, static_cast<float>(cell.y - 100) / 90); });
	const std::vector<std::byte> bytes = PackGround(hills);
	const Result<Ground> read = UnpackGround(bytes);
	REQUIRE_MESSAGE(read, (read ? "" : read.GetError().Describe()));
	CHECK(*read == hills);
	CHECK(std::signbit(read->CornerAt({10, 10})));
	CHECK(PackGround(*read) == bytes);

	// Blocks that are one stay one, and flat ones take next to nothing.
	const std::vector<std::byte> flat = PackGround(Ground({32, 32}, 5));
	CHECK_LT(flat.size(), 5000);
	const Result<Ground> readFlat = UnpackGround(flat);
	REQUIRE(readFlat);
	CHECK_EQ(readFlat->Cells(), ivec2(4096));
	CHECK(readFlat->HeightBlocks()[0] == readFlat->HeightBlocks()[1023]);
	CHECK_EQ(readFlat->CornerAt({7, 7}), 5);
}

TEST_CASE("A damaged terrain file says so and is not used")
{
	const std::vector<std::byte> good = PackGround(MakeHills({1, 1}));
	for (const size_t length : {size_t(0), size_t(20), size_t(40), good.size() - 1})
		CHECK_FALSE(UnpackGround(std::span(good).first(length)));
	std::vector<std::byte> bad = good;
	bad[good.size() / 2] ^= std::byte{4};
	CHECK_FALSE(UnpackGround(bad));
	bad = good;
	bad[0] = std::byte{'X'};
	const Result<Ground> other = UnpackGround(bad);
	REQUIRE_FALSE(other);
	CHECK_NE(other.GetError().Message.find("is not a terrain"), std::string::npos);
	bad = good;
	bad[4] = std::byte{9};
	const Result<Ground> newer = UnpackGround(bad);
	REQUIRE_FALSE(newer);
	CHECK_NE(newer.GetError().Message.find("format 9"), std::string::npos);
}

TEST_CASE("The file says where the entity stands, and an older one means the middle")
{
	const Ground hills = MakeHills({2, 1});
	CHECK_EQ(hills.Origin(), ivec2(128, 64));
	const Ground moved = hills.WithOrigin({-300, 7});
	CHECK_FALSE(moved.HasSameBlocks(hills));
	CHECK_FALSE(moved == hills);
	CHECK_EQ(moved.WithHeights({0, 0}, {5, 5}, [](ivec2, float) { return 1.0f; }).Origin(), ivec2(-300, 7));
	CHECK_EQ(moved.WithShares({0, 0}, {5, 5}, [](ivec2, LayerShares) { return Shares(0, 255, 0, 0); }).Origin(),
		ivec2(-300, 7));
	const Result<Ground> read = UnpackGround(PackGround(moved));
	REQUIRE(read);
	CHECK(*read == moved);

	// Format 1: the same without the eight bytes after the header.
	const auto put = [](std::vector<std::byte>& bytes, size_t at, auto number)
	{ std::memcpy(bytes.data() + at, &number, sizeof(number)); };
	std::vector<std::byte> bytes = PackGround(hills);
	constexpr size_t HeaderSize = 32;
	bytes.erase(bytes.begin() + HeaderSize, bytes.begin() + HeaderSize + 8);
	put(bytes, 4, uint32_t(1));
	put(bytes, 24, HashBytes(std::span(bytes).subspan(HeaderSize)));
	const Result<Ground> old = UnpackGround(bytes);
	REQUIRE_MESSAGE(old, (old ? "" : old.GetError().Describe()));
	CHECK(*old == hills);

	// One that lies beyond all bounds is no terrain.
	bytes = PackGround(hills);
	put(bytes, HeaderSize, int32_t(Ground::FarthestOrigin + 1));
	put(bytes, 24, HashBytes(std::span(bytes).subspan(HeaderSize)));
	CHECK_FALSE(UnpackGround(bytes));
	put(bytes, HeaderSize, std::numeric_limits<int32_t>::min());
	put(bytes, 24, HashBytes(std::span(bytes).subspan(HeaderSize)));
	CHECK_FALSE(UnpackGround(bytes));
}

TEST_CASE("A terrain is one more kind of asset, read once and held")
{
	const Tests::TemporaryFolder folder;
	const Ground hills = MakeHills({1, 1});
	REQUIRE(SaveGroundFile(folder / "Hills.terrain", hills));
	REQUIRE(WriteTextFile(folder / "Broken.terrain", "no terrain at all"));
	AssetDatabase assets;
	CHECK(assets.Open(folder.Path()).empty());
	const AssetEntry* entry = assets.FindFile("Hills.terrain");
	REQUIRE(entry);
	CHECK_EQ(entry->Kind, "Terrain");
	const AssetId id = entry->Id; // The entry itself is another one after each Refresh.

	GroundBook& book = assets.Kept<GroundBook>();
	const std::shared_ptr<const Ground> found = book.Find(id);
	REQUIRE(found);
	CHECK(*found == hills);
	const Ground* address = found.get();
	CHECK_EQ(book.Find(id).get(), address);
	CHECK_EQ(GroundOf(Terrain{.TerrainData = id}, assets).get(), address);
	CHECK_FALSE(GroundOf(Terrain(), assets));

	// The editor changes it, and later somebody else its file.
	const auto changed = std::make_shared<const Ground>(ivec2(1), 3.0f);
	book.Put(id, changed);
	CHECK_EQ(book.Find(id), changed);
	const auto dug = std::make_shared<const Ground>(ivec2(1), -3.0f);
	CHECK_EQ(GroundOf(Terrain{.TerrainData = id, .Dug = dug}, assets), dug);
	REQUIRE(SaveGroundFile(folder / "Hills.terrain", Ground({2, 1}, 9)));
	assets.Refresh();
	std::shared_ptr<const Ground> other = book.Find(id);
	REQUIRE(other);
	CHECK_EQ(other->Cells(), ivec2(256, 128));
	// The book holds nothing that is gone: a large one is a hundred megabytes.
	const std::weak_ptr<const Ground> old = std::exchange(other, nullptr);
	CHECK_FALSE(old.expired());
	std::filesystem::rename(folder / "Hills.terrain", folder / "Hills.txt");
	assets.Refresh();
	book.DropWhatIsGone();
	CHECK(old.expired());

	const AssetId broken = assets.FindFile("Broken.terrain")->Id;
	CHECK_FALSE(book.Find(broken));
	const Result<std::shared_ptr<const Ground>> problem = book.Load(broken);
	REQUIRE_FALSE(problem);
	CHECK_NE(problem.GetError().Describe().find("Broken.terrain"), std::string::npos);
	REQUIRE(SaveGroundFile(folder / "Broken.terrain", hills));
	assets.Refresh();
	CHECK(book.Find(broken));
	CHECK_FALSE(book.Find({123}));
	CHECK_FALSE(book.Load({123}));
	assets.Close();
}

TEST_CASE("A terrain lies around its entity, wherever and however that is")
{
	const auto near = [](float value) { return doctest::Approx(value).epsilon(1e-3); };
	const auto ground = std::make_shared<const Ground>(MakeHills({2, 1}));
	AssetDatabase assets;
	const Terrain terrain{.Spacing = 2, .Dug = ground};
	const std::optional<PlacedGround> placed =
		PlaceGround(terrain, assets, ToMatrix({.Position = {100, 10, -50}, .Scale = {1, 3, 1}}));
	REQUIRE(placed);
	CHECK_EQ(placed->Box().Min.x, near(100 - 256));
	CHECK_EQ(placed->Box().Max.z, near(-50 + 128));
	const std::optional<vec3> middle = placed->PlaceAt({100, 0, -50});
	REQUIRE(middle);
	CHECK_EQ(middle->y, near(10 + 3 * HillAt({128, 64})));
	CHECK_EQ(*placed->PlaceAt({100, 5000, -50}), *middle); // From wherever.
	CHECK_FALSE(placed->PlaceAt({100 + 257, 0, -50}));
	// The entity stands elsewhere on it.
	const Terrain other{.Spacing = 2, .Dug = std::make_shared<const Ground>(ground->WithOrigin({0, 128}))};
	const std::optional<PlacedGround> moved = PlaceGround(other, assets, ToMatrix({.Position = {100, 10, -50}}));
	REQUIRE(moved);
	CHECK_EQ(moved->Box().Min.x, near(100));
	CHECK_EQ(moved->Box().Max.z, near(-50));
	CHECK_EQ(moved->PlaceAt({100 + 256, 0, -50 - 128})->y, near(10 + HillAt({128, 64})));
	const std::optional<GroundHit> hit = placed->CastRay({{100, 200, -50}, {0, -1, 0}});
	REQUIRE(hit);
	CHECK_EQ(hit->Place.y, near(middle->y));

	// Tilted and mirrored: what is found lies on it, and its normal points out of it.
	for (const vec3 scale : {vec3(1), vec3(-1, 1, 1), vec3(2, 0.5f, 1)})
	{
		const mat4 world =
			ToMatrix({.Position = {5, 6, 7}, .Rotation = FromEulerDegrees({20, 30, 10}), .Scale = scale});
		const std::optional<PlacedGround> tilted = PlaceGround(terrain, assets, world);
		REQUIRE(tilted);
		const std::optional<vec3> place = tilted->PlaceAt({15, 0, 20});
		REQUIRE(place);
		CHECK_EQ(place->x, near(15));
		CHECK_EQ(place->z, near(20));
		const vec3 cells(tilted->CellsFromWorld * vec4(*place, 1));
		CHECK_EQ(cells.y, near(*ground->HeightAt({cells.x, cells.z})));
		const std::optional<vec3> normal = tilted->NormalAt({15, 0, 20});
		REQUIRE(normal);
		CHECK_EQ(glm::length(*normal), near(1));
		CHECK_GT(normal->y, 0);
		const std::optional<vec3> beside = tilted->PlaceAt({15.01f, 0, 20});
		REQUIRE(beside);
		CHECK_LT(std::abs(glm::dot(*normal, *beside - *place)), 0.001f);
	}
	CHECK_FALSE(PlaceGround(terrain, assets, ToMatrix({.Scale = {1, 0, 1}})));

	// So far over that a wall hangs over what is below it: there are two places above each other, each with its own way
	// up.
	const auto wall = std::make_shared<const Ground>(
		Ground(ivec2(1)).WithHeights({64, 0}, {128, 128}, [](ivec2, float) { return 40.0f; }));
	const std::optional<PlacedGround> over =
		PlaceGround(Terrain{.Dug = wall}, assets, ToMatrix({.Rotation = FromEulerDegrees({0, 0, 30})}));
	REQUIRE(over);
	const vec3 below(over->WorldFromCells * vec4(60, 0, 64, 1)), up = FromEulerDegrees({0, 0, 30}) * vec3(0, 1, 0);
	REQUIRE_GT(over->PlaceAt(below)->y, below.y + 1);
	CHECK_LT(glm::distance(over->NormalOn(below), up), 1e-5f);
	CHECK_EQ(StrongestLayer(Shares(100, 100, 55, 0)), 0);
	CHECK_EQ(StrongestLayer(Shares(5, 100, 55, 95)), 1);
}

TEST_CASE("What the largest terrain costs" * doctest::skip())
{
	const auto measure = [](const std::string& what, auto&& work)
	{
		const auto before = std::chrono::steady_clock::now();
		auto result = work();
		MESSAGE(what, ": ",
			std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - before).count(), " ms");
		return result;
	};
	const Ground flat = measure("new, flat", [] { return Ground({32, 32}); });
	const Ground hills = measure("hills everywhere", [] { return MakeHills({32, 32}); });
	const Ground painted = measure("painted everywhere",
		[&]
		{
			return hills.WithShares(ivec2(0), ivec2(4095), [](ivec2 cell, LayerShares shares)
				{ return MixLayer(shares, 1, 0.5f + 0.5f * std::sin(static_cast<float>(cell.x + cell.y) * 0.05f)); });
		});
	for (const float radius : {10.0f, 100.0f, 500.0f})
		measure("one touch of a brush",
			[&]
			{
				return painted.WithHeights(ivec2(2048 - int(radius)), ivec2(2048 + int(radius)),
					[&](ivec2 corner, float height)
					{ return height + std::max(0.0f, 1 - glm::length(vec2(corner) - vec2(2048)) / radius); });
			});
	measure("a thousand rays",
		[&]
		{
			float sum = 0;
			for (int i = 0; i < 1000; i++)
				if (const auto hit = painted.CastRay({{float(i * 4), 40, 10}, {0.1f, -0.02f, 1}}))
					sum += hit->Distance;
			return sum;
		});
	const std::vector<std::byte> bytes = measure("packed", [&] { return PackGround(painted); });
	MESSAGE("size of the file: ", bytes.size() / 1048576.0, " MB");
	const auto read = measure("unpacked", [&] { return UnpackGround(bytes); });
	CHECK(read);
}
