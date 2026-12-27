// What scripts and plugins do with the ground of a game: ask how it is, dig in it, and get it back as it was.
#include "Engine/Terrain/GameTerrains.h"
#include "Engine/Terrain/GroundFile.h"
#include "Engine/Terrain/HeightGrid.h"
#include "Unit/ScriptFixture.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

TEST_SUITE_BEGIN("TerrainScripts");

namespace Engine
{

namespace
{

// 128 m wide. It rises by 1 m on every 4 m to +X and is at 0 in its middle, and half of it is mostly of the second
// layer: that at +Z.
Ground MakeSlope()
{
	const Ground flat({1, 1});
	return flat
		.WithHeights(ivec2(0), flat.Cells(), [](ivec2 corner, float) { return static_cast<float>(corner.x) / 4 - 16; })
		.WithShares({0, 64}, flat.Cells(), [](ivec2, LayerShares) { return LayerShares{55, 200, 0, 0}; });
}

struct Landed : Scripted // A game with a terrain "Land" and an entity "Thing", which is `entity` in what is asked.
{
	Landed()
	{
		Slope = Make("Slope", MakeSlope());
		Land = PutTerrain("Land", Slope);
		Thing = Put("Thing", {});
	}
	AssetId Make(const std::string& name, const Ground& ground)
	{
		const Result<AssetId> made = Assets.Create("Terrains/" + name + ".terrain", PackGround(ground));
		REQUIRE(made);
		return *made;
	}
	Entity PutTerrain(const std::string& name, AssetId ground, const Transform& place = {}, float spacing = 1)
	{
		const Entity entity = Put(name, {});
		*Scene.TryGet<Transform>(entity) = place;
		Scene.Add(entity, Terrain{.Ground = ground, .Spacing = spacing});
		return entity;
	}
	Json Ask(const std::string& line) { return Run(line, Thing); }
	std::string Deny(const std::string& line) { return Refuse(line, Thing); }
	std::shared_ptr<const Ground> DugOf(Entity ofScene) const
	{
		return Game->Content().TryGet<Terrain>(Playing(ofScene))->Dug;
	}

	AssetId Slope;
	Entity Land = Entity::None, Thing = Entity::None;
};

#define CHECK_TRUE(line) CHECK_EQ(WriteJson(stage.Ask(line), JsonStyle::Compact), "true")

PlacedGround Placed(const Ground& ground, const Transform& place, float spacing = 1)
{
	const mat4 world = WorldFromCells(Terrain{.Spacing = spacing}, ground, LocalMatrix(place));
	return {std::make_shared<const Ground>(ground), world, glm::inverse(world)};
}

} // namespace

TEST_CASE("Scripts ask how the ground is, below and above")
{
	Landed stage;
	stage.Play();
	CHECK_TRUE("Terrain.HeightAt(Vec3(8, 50, 3)) == 2 and Terrain.HeightAt(Vec3(8, -50, 3)) == 2");
	CHECK_TRUE("Terrain.HeightAt(Vec3(64, 0, -64)) == 16");
	CHECK_TRUE("Terrain.NormalAt(Vec3(8.5, 0, 3)):Distance(Vec3(-1, 4, 0):Normalized()) < 1e-5");
	CHECK_TRUE("Terrain.LayerAt(Vec3(0, 0, -5)) == 1 and Terrain.LayerAt(Vec3(0, 0, 5)) == 2");
	CHECK_TRUE("local all = Terrain.SharesAt(Vec3(0, 0, 5)) return #all == 4 and math.abs(all[1] - 55 / 255) < 1e-6 "
			   "and math.abs(all[2] - 200 / 255) < 1e-6 and all[3] == 0 and all[4] == 0");
	CHECK_TRUE("Terrain.Size() == Vec2(128, 128)");
	CHECK_TRUE("Terrain.HeightAt(Vec3(65, 0, 0)) == nil and Terrain.NormalAt(Vec3(65, 0, 0)) == nil and "
			   "Terrain.LayerAt(Vec3(65, 0, 0)) == nil and Terrain.SharesAt(Vec3(65, 0, 0)) == nil");

	CHECK_CONTAINS(stage.Deny("Terrain.HeightAt()"), "Terrain.HeightAt: place has to be a Vec3");
	CHECK_CONTAINS(stage.Deny("Terrain.HeightAt(Vec3(0), entity)"),
		"terrain has to be an entity with a Terrain, and \"Thing\" has none");
	CHECK_CONTAINS(stage.Deny("Terrain.Size(entity)"), "\"Thing\" has none");
}

TEST_CASE("Of several terrains the nearest is meant, unless one is given")
{
	Landed stage;
	stage.PutTerrain("Roof", stage.Make("Flat", Ground({1, 1})), {.Position = {0, 30, 0}, .Scale = {2, 1, 1}}, 0.25f);
	stage.PutTerrain("Nothing", {});
	stage.Play();
	CHECK_TRUE("Terrain.HeightAt(Vec3(0, 10, 0)) == 0 and Terrain.HeightAt(Vec3(0, 20, 0)) == 30");
	CHECK_TRUE("Terrain.HeightAt(Vec3(0, 20, 0), World.Find('Land')) == 0");
	// It is 64 m wide and 32 m deep.
	CHECK_TRUE(
		"Terrain.HeightAt(Vec3(40, 30, 0)) == 10 and Terrain.HeightAt(Vec3(40, 30, 0), World.Find('Roof')) == nil");
	CHECK_TRUE("Terrain.Size(World.Find('Roof')) == Vec2(64, 32)");
	CHECK_TRUE("Terrain.Size(World.Find('Nothing')) == nil");
	CHECK_TRUE("Terrain.HeightAt(Vec3(0, 0, 0), World.Find('Nothing')) == nil");
	stage.Run("World.Find('Land'):Destroy()");
	stage.Step();
	CHECK_TRUE("Terrain.HeightAt(Vec3(0, 0, 0)) == 30");
	stage.Run("World.Find('Roof'):Destroy()");
	stage.Step();
	CHECK_TRUE("Terrain.HeightAt(Vec3(0, 0, 0)) == nil and Terrain.Size() == nil and "
			   "Terrain.Raise(Vec3(0, 0, 0), 5, 1) == nil");
}

TEST_CASE("Scripts dig, and whoever asks next sees it")
{
	Landed stage;
	stage.Play();
	const std::shared_ptr<const Ground> before = stage.Assets.Kept<GroundBook>().Find(stage.Slope);
	REQUIRE(before);
	CHECK_FALSE(stage.DugOf(stage.Land));

	CHECK_TRUE("Terrain.Raise(Vec3(8, 0, 0), 6, -3) and math.abs(Terrain.HeightAt(Vec3(8, 0, 0)) + 1) < 1e-3");
	CHECK_TRUE("Terrain.HeightAt(Vec3(14.5, 0, 0)) == 3.625"); // It is beyond the radius.
	CHECK_TRUE("Terrain.Raise(Vec3(8, 0, 0), 6, 5, 1) and math.abs(Terrain.HeightAt(Vec3(8, 0, 0)) - 4) < 1e-3");
	CHECK_TRUE("Terrain.Flatten(Vec3(-20, 0, 0), 5, 7) and math.abs(Terrain.HeightAt(Vec3(-20, 0, 0)) - 7) < 1e-3");
	CHECK_TRUE("Terrain.Flatten(Vec3(-40, 0, 0), 5, 0, 0.5) and "
			   "math.abs(Terrain.HeightAt(Vec3(-40, 0, 0)) + 5) < 1e-3"); // It was at -10.
	// A spike of one corner goes nearly down to the slope, which is at 7.5 there and stays one.
	CHECK_TRUE("Terrain.Raise(Vec3(30, 0, 0), 1, 5) and math.abs(Terrain.HeightAt(Vec3(30, 0, 0)) - 12.5) < 1e-3");
	CHECK_TRUE("Terrain.Smooth(Vec3(30, 0, 0), 12) and Terrain.HeightAt(Vec3(30, 0, 0)) < 10 and "
			   "Terrain.HeightAt(Vec3(30, 0, 0)) > 7.4");
	CHECK_TRUE("Terrain.Paint(Vec3(0, 0, -20), 4, 3) and Terrain.LayerAt(Vec3(0, 0, -20)) == 3 and "
			   "Terrain.SharesAt(Vec3(0, 0, -20))[3] == 1");
	CHECK_TRUE("Terrain.Paint(Vec3(0, 0, -40), 4, 4, 0.5) and "
			   "math.abs(Terrain.SharesAt(Vec3(0, 0, -40))[4] - 0.5) < 0.01");

	// Nothing to do, nothing to do it on, and from beside it.
	CHECK_TRUE("Terrain.Raise(Vec3(0, 0, 40), 6, 0) == false");
	CHECK_TRUE("Terrain.Raise(Vec3(66, 0, 0), 6, 1) == nil");
	CHECK_TRUE("Terrain.Raise(Vec3(66, 0, 0), 6, 1, 0, World.Find('Land')) == true");
	CHECK_TRUE("Terrain.Raise(Vec3(99, 0, 0), 6, 1, 0, World.Find('Land')) == false");

	// All of this is the game's alone.
	REQUIRE(stage.DugOf(stage.Land));
	CHECK_FALSE(*stage.DugOf(stage.Land) == *before);
	CHECK(stage.Assets.Kept<GroundBook>().Find(stage.Slope) == before);
	CHECK(*before == MakeSlope());
	CHECK_FALSE(stage.Scene.TryGet<Terrain>(stage.Land)->Dug);
	stage.Play();
	CHECK_TRUE("Terrain.HeightAt(Vec3(8, 0, 0)) == 2 and Terrain.LayerAt(Vec3(0, 0, -20)) == 1");
}

TEST_CASE("What is wrong with a brush is said")
{
	Landed stage;
	stage.Play();
	CHECK_CONTAINS(stage.Deny("Terrain.Raise(Vec3(0), 0, 1)"), "Terrain.Raise: radius has to be more than 0, not 0");
	CHECK_CONTAINS(stage.Deny("Terrain.Raise(Vec3(0), 5, 1, 2)"), "falloff has to be from 0 to 1, not 2");
	CHECK_CONTAINS(stage.Deny("Terrain.Flatten(Vec3(0), 5, 0, -1)"), "strength has to be from 0 to 1, not -1");
	CHECK_CONTAINS(stage.Deny("Terrain.Smooth(Vec3(0), 5, 1.5)"), "strength has to be from 0 to 1, not 1.5");
	CHECK_CONTAINS(stage.Deny("Terrain.Paint(Vec3(0), 5, 0)"), "layer has to be from 1 to 4, not 0");
	CHECK_CONTAINS(stage.Deny("Terrain.Paint(Vec3(0), 5, 5)"), "layer has to be from 1 to 4, not 5");
	CHECK_CONTAINS(stage.Deny("Terrain.Paint(Vec3(0), 5, 1.5)"), "layer has to be an integer");
	CHECK_FALSE(stage.DugOf(stage.Land));
}

TEST_CASE("Digging takes only the blocks anew that it touches")
{
	Landed stage;
	const Entity wide = stage.PutTerrain("Wide", stage.Make("Wide", Ground({4, 4})), {.Position = {0, 500, 0}});
	stage.Play();
	const std::shared_ptr<const Ground> before =
		stage.Assets.Kept<GroundBook>().Find(stage.Scene.TryGet<Terrain>(wide)->Ground);
	REQUIRE(before);
	CHECK_TRUE("for i = 1, 50 do Terrain.Raise(Vec3(-192, 500, -192), 5, -0.1) end "
			   "return math.abs(Terrain.HeightAt(Vec3(-192, 500, -192)) - 495) < 1e-2");
	REQUIRE(stage.DugOf(wide));
	CHECK_EQ(stage.DugOf(wide)->BytesBeside(*before), HeightBlock::Count * sizeof(float));
}

TEST_CASE("Many heights go out and come in as numbers")
{
	Landed stage;
	stage.Play();
	const std::string same = "local function Same(a, b) if #a ~= #b then return false end for i = 1, #a do "
							 "if a[i] ~= b[i] then return false end end return true end ";
	// Row by row from -Z to +Z, whichever two corners are given.
	CHECK_TRUE(same + "return Same(Terrain.Heights(Vec3(-64, 0, -64), Vec3(64, 0, 64), 3, 2), "
					  "{ -16, 0, 16, -16, 0, 16 })");
	CHECK_TRUE(same + "return Same(Terrain.Heights(Vec3(64, 9, -64), Vec3(-64, 5, 64), 3, 2), "
					  "{ -16, 0, 16, -16, 0, 16 })");
	CHECK_TRUE(same + "return Same(Terrain.Heights(Vec3(-96, 0, -10), Vec3(32, 0, 10), 3, 2), "
					  "{ false, -8, 8, false, -8, 8 })");
	CHECK_TRUE("Terrain.Heights(Vec3(200, 0, 0), Vec3(300, 0, 10), 2, 2) == nil");
	// What was read, set again, changes nothing.
	CHECK_TRUE("local a, b = Vec3(-20, 0, -20), Vec3(20, 0, 20) "
			   "return Terrain.SetHeights(a, b, 41, Terrain.Heights(a, b, 41, 41)) == false");
	CHECK_FALSE(stage.DugOf(stage.Land));

	CHECK_TRUE("Terrain.SetHeights(Vec3(-10, 0, -10), Vec3(10, 0, 10), 3, { 1, 2, 3, 4, 5, 6, 7, 8, 9 })");
	CHECK_TRUE("Terrain.HeightAt(Vec3(-10, 0, -10)) == 1 and Terrain.HeightAt(Vec3(0, 0, -10)) == 2 and "
			   "Terrain.HeightAt(Vec3(-10, 0, 0)) == 4 and Terrain.HeightAt(Vec3(10, 0, 10)) == 9");
	CHECK_TRUE("math.abs(Terrain.HeightAt(Vec3(5, 0, 0)) - 5.5) < 1e-4"); // On an even slope there is no wave.
	CHECK_TRUE("Terrain.HeightAt(Vec3(12, 0, 0)) == 3 and Terrain.HeightAt(Vec3(0, 0, 12)) == 0");
	// Where nothing is said it stays, also between that and the next number.
	CHECK_TRUE("Terrain.SetHeights(Vec3(-10, 0, -10), Vec3(10, 0, 10), 3, { 0, 0, 0, 0, false, 0, 0, 0, 0 })");
	CHECK_TRUE("Terrain.HeightAt(Vec3(0, 0, 0)) == 5 and math.abs(Terrain.HeightAt(Vec3(5, 0, 0)) - 5.5) < 1e-4");
	CHECK_TRUE("Terrain.HeightAt(Vec3(10, 0, 10)) == 0 and Terrain.HeightAt(Vec3(0, 0, 10)) == 0");
	CHECK_TRUE("Terrain.SetHeights(Vec3(200, 0, 0), Vec3(300, 0, 10), 2, { 1, 1, 1, 1 }) == nil");

	const std::string corners = "(Vec3(-10, 0, -10), Vec3(10, 0, 10), ";
	CHECK_CONTAINS(stage.Deny("Terrain.SetHeights" + corners + "3, { 1, 2 })"),
		"heights has 2 numbers, which does not come out even with 3 in each row");
	CHECK_CONTAINS(stage.Deny("Terrain.SetHeights" + corners + "3, { 1, 2, 3, 'x', 5, 6 })"),
		"heights[4] has to be a number, or false where the ground stays as it is, not the text \"x\"");
	CHECK_CONTAINS(stage.Deny("Terrain.SetHeights" + corners + "2, { 1, 2, 3, 0 / 0 })"), "heights[4]");
	CHECK_CONTAINS(stage.Deny("Terrain.SetHeights" + corners + "2, 5)"), "heights has to be a list of number, not");
	CHECK_CONTAINS(stage.Deny("Terrain.SetHeights" + corners + "2, {})"), "2 columns and 2 rows or more");
	CHECK_CONTAINS(stage.Deny("Terrain.Heights" + corners + "1, 5)"), "2 columns and 2 rows or more");
	CHECK_CONTAINS(stage.Deny("Terrain.Heights" + corners + "300, 300)"), "at most 65536 numbers");
	CHECK_CONTAINS(stage.Deny("Terrain.Heights(Vec3(0), Vec3(0, 9, 5), 2, 2)"), "two corners of a rectangle");
}

TEST_CASE("What was dug stays with its entity until the scene begins again")
{
	Landed stage;
	REQUIRE(SaveSceneFile(stage.Folder / "Scenes/First.scene", stage.Scene));
	stage.Play({.Scene = "Scenes/First.scene"});
	CHECK_TRUE("Terrain.Raise(Vec3(0), 5, 3)");
	stage.Step(3);
	CHECK_TRUE("math.abs(Terrain.HeightAt(Vec3(0)) - 3) < 1e-3");
	CHECK_TRUE("local other = World.Find('Land'):Copy() other.WorldPosition = Vec3(0, 40, 0) "
			   "return math.abs(Terrain.HeightAt(Vec3(0), other) - 43) < 1e-3");
	// A picture of the game is made from a copy of its world.
	const std::unique_ptr<World> copy = stage.Game->Content().Copy();
	CHECK(copy->TryGet<Terrain>(copy->Find(stage.Scene.IdOf(stage.Land)))->Dug == stage.DugOf(stage.Land));
	stage.Run("World.Reload()");
	stage.Step();
	stage.ExpectNoProblems();
	CHECK_EQ(stage.Game->Scripts().Scene(), "Scenes/First.scene");
	CHECK_FALSE(stage.DugOf(stage.Land));
	CHECK_TRUE("Terrain.HeightAt(Vec3(0)) == 0");
}

TEST_CASE("The same game leaves the same ground")
{
	Landed stage;
	stage.PutText(R"(
local Thing = {}
function Thing:Update()
	local place = Vec3(math.random() * 4, 0, 0)
	Terrain.Paint(place, 6, 3, 0.05)
	Terrain.Raise(place, 6, -0.01)
end
return Thing)");
	std::vector<std::shared_ptr<const Ground>> left;
	for (int i = 0; i < 2; i++)
	{
		stage.Play();
		stage.Step(60);
		stage.ExpectNoProblems();
		left.push_back(stage.DugOf(stage.Land));
		REQUIRE(left.back());
		CHECK_TRUE("Terrain.LayerAt(Vec3(2, 0, 0)) == 3 and Terrain.HeightAt(Vec3(2, 0, 0)) < 0.2");
	}
	CHECK(left[0] != left[1]);
	CHECK(*left[0] == *left[1]);
}

TEST_CASE("The terrain of a game has its very edges in a grid of heights, wherever it lies")
{
	const Ground ground = MakeSlope();
	for (int i = 0; i < 200; i++)
	{
		const vec3 at(static_cast<float>(i) * 7.37f + 0.1f, 0, static_cast<float>(i) * -3.19f - 0.3f);
		const PlacedGround placed = Placed(ground, {.Position = at}, 0.7f);
		const float half = 64 * 0.7f;
		HeightGrid grid{.Low = {at.x - half, at.z - half}, .High = {at.x + half, at.z + half}, .Size = {5, 3}};
		ReadHeights(grid, placed);
		REQUIRE_EQ(grid.Heights.size(), 15);
		INFO(i);
		for (size_t k = 0; k < grid.Heights.size(); k++)
			CHECK(grid.Heights[k] == doctest::Approx(static_cast<float>(k % 5) * 8 - 16).epsilon(0.001));
	}
}

TEST_CASE("Heights are set in the world, however the terrain is turned, stretched or tilted")
{
	const HeightGrid even{.Low = {85, -20}, .High = {115, 10}, .Size = {2, 2}, .Heights = {20, 20, 20, 20}};
	const vec3 middle(100, 0, -5), beside(100, 0, 20);
	const Ground flat({1, 1});
	for (const Transform& place : {
			 Transform{.Position = {100, 7, -5}},
			 Transform{.Position = {100.1f, 7, -5.3f},
				 .Rotation = glm::angleAxis(glm::radians(30.0f), vec3(0, 1, 0)),
				 .Scale = {2, 3, 1.5f}},
			 Transform{.Position = {100, 7, -5}, .Scale = {-1, 1, 1}},
			 Transform{.Position = {100, 7, -5}, .Rotation = glm::angleAxis(glm::radians(20.0f), vec3(0, 0, 1))},
		 })
	{
		const PlacedGround before = Placed(flat, place);
		PlacedGround after = before;
		after.Cells = std::make_shared<const Ground>(WithHeightsOf(before, even));
		CHECK_EQ(after.PlaceAt(middle)->y, doctest::Approx(20).epsilon(1e-4));
		CHECK_EQ(after.PlaceAt(beside)->y, doctest::Approx(before.PlaceAt(beside)->y).epsilon(1e-4));
	}
	// Between numbers that go up and down it is round, without a corner at any of them.
	HeightGrid waves{.Low = {0, 0}, .High = {4, 1}, .Size = {5, 2}, .Heights = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0}};
	const auto slopeAt = [&](float x) { return (*waves.HeightAt({x + 0.1f, 0.5f}) - *waves.HeightAt({x, 0.5f})) * 10; };
	CHECK_EQ(*waves.HeightAt({2.5f, 0.5f}), doctest::Approx(0.5));
	CHECK_LT(std::abs(slopeAt(1.9f) - slopeAt(2.0f)), 0.7f); // Straight lines would turn by 2.
	CHECK_FALSE(waves.HeightAt({4.1f, 0.5f}));
}

TEST_CASE("Plugins reach the ground through an interface that catches their mistakes")
{
	Landed stage;
	stage.Play();
	World& world = stage.Game->Content();
	GameTerrains terrains(world, stage.Assets);
	TerrainAccess& access = terrains;
	const Entity land = stage.Playing(stage.Land), thing = stage.Playing(stage.Thing);
	CHECK_EQ(access.PlaceAt({8, 50, 3})->y, 2);
	CHECK_EQ(access.NormalAt({8, 50, 3}, land)->z, 0);
	CHECK_EQ(StrongestLayer(*access.SharesAt({0, 0, 5})), 1);
	CHECK_FALSE(access.PlaceAt({0, 0, 0}, thing));
	CHECK(access.Sculpt({.Tool = TerrainTool::Flatten, .Way = {.Points = {{0, 0, 0}}, .Radius = 8}, .Height = 9.0f}));
	CHECK_EQ(access.PlaceAt({0, 0, 0})->y, doctest::Approx(9));
	CHECK_FALSE(access.Sculpt({.Way = {.Points = {}}}));
	CHECK_FALSE(access.Sculpt({.Way = {.Points = {{500, 0, 0}}}}));
	CHECK(access.Paint({.Way = {.Points = {{0, 0, 0}}, .Radius = 8}, .Layer = 3}, land));
	CHECK_EQ(StrongestLayer(*access.SharesAt({0, 0, 0})), 3);
	CHECK_THROWS_AS(access.Paint({.Way = {.Points = {{0, 0, 0}}}, .Layer = 4}), std::logic_error);
	const Entity gone = world.Create("Gone");
	world.Destroy(gone);
	CHECK_THROWS_AS(access.PlaceAt({0, 0, 0}, gone), std::logic_error);
}

} // namespace Engine
