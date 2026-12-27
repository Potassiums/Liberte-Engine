// What scripts and plugins do with the ground of a game: ask how it is, dig in it, and get it back as it was.
#include "Engine/Terrain/GameTerrains.h"
#include "Engine/Terrain/GroundFile.h"
#include "Unit/ScriptFixture.h"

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

TEST_CASE("Heights are asked for and set where one of several terrains lies")
{
	Landed stage;
	const AssetId flat = stage.Make("Flat", Ground({2, 1}));
	stage.PutTerrain("Cave", flat, {.Position = {0, -40, 0}});
	stage.PutTerrain("Sky", flat, {.Position = {0, 60, 0}});
	stage.Play();
	// The nearest to the middle between the corners, or the one that is given.
	CHECK_TRUE("Terrain.Heights(Vec3(-4, 0, 0), Vec3(4, 0, 9), 2, 2)[2] == 1");
	CHECK_TRUE("Terrain.Heights(Vec3(-4, 50, 0), Vec3(4, 50, 9), 2, 2)[2] == 60");
	CHECK_TRUE(
		"Terrain.SetHeights(Vec3(-4, -30, 0), Vec3(4, -30, 9), 2, { 5, 5, 5, 5 }) and "
		"Terrain.HeightAt(Vec3(0), World.Find('Cave')) == 5 and Terrain.HeightAt(Vec3(0), World.Find('Land')) == 0");
	CHECK_TRUE("Terrain.Heights(Vec3(-4, 0, 0), Vec3(4, 0, 9), 2, 2, World.Find('Sky'))[2] == 60");
	// Without one it is the first in the outliner, and that is Land.
	CHECK_TRUE("Terrain.Size() == Vec2(128, 128) and World.With('Terrain')[1].Name == 'Land'");
	CHECK_TRUE("World.Find('Land'):Copy() return Terrain.Size() == Vec2(128, 128)");
	// What is about to go is not there any more.
	CHECK_TRUE("for _, each in ipairs(World.FindAll('Land*')) do each:Destroy() end "
			   "return Terrain.Size() == Vec2(256, 128) and Terrain.HeightAt(Vec3(0, 0, 0)) == 5 and "
			   "Terrain.Raise(Vec3(0, 0, 0), 5, 2) and math.abs(Terrain.HeightAt(Vec3(0, 0, 0)) - 7) < 1e-3");
}

TEST_CASE("Many weak strokes in one step come out even")
{
	Landed stage;
	stage.Play();
	// Less than half of a 255th each. If all of them rounded alike, most cells would get nothing.
	stage.Run("for i = 1, 50 do Terrain.Paint(Vec3(0, 0, -20), 6, 3, 0.0016) end");
	CHECK_TRUE("for x = -2, 1 do for z = -22, -19 do local share = Terrain.SharesAt(Vec3(x + 0.5, 0, z + 0.5))[3] "
			   "if share < 5 / 255 or share > 40 / 255 then return share end end end return true");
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
