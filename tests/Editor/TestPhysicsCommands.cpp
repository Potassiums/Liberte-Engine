#include "Editor/SessionFixture.h"
#include "Editor/View/ColliderLines.h"
#include "Editor/View/SceneShapes.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Image.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/Terrain/GroundFile.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct PhysicsFixture : SessionFixture
{
	PhysicsFixture()
		: SessionFixture(MakeEngineSystems())
	{
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder / "Game")}})));
	}
	std::string Make(const std::string& name, const std::string& components, const std::string& parent = "null")
	{
		return Run("Entity.Create",
			R"({"Name": ")" + name + R"(", "Parent": )" + parent + R"(, "Components": )" + components + "}")
			.Find("Entity")
			->AsString();
	}
	// A picture of eight by eight pixels, 8 to the metre.
	std::string AddPicture(const std::vector<std::string>& rows)
	{
		Image image(8, 8);
		for (uint32_t y = 0; y < 8; y++)
			for (uint32_t x = 0; x < 8; x++)
				if (rows[y][x] == '#')
					std::fill_n(image.At(x, y), 4, uint8_t(255));
		REQUIRE(SavePng(Folder / "Game/Picture.png", image).IsOk());
		Run("Asset.Refresh");
		const std::string id = Editor->Assets().FindFile("Picture.png")->Id.ToText();
		Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Sheet.PixelsPerMeter": 8}})", {id}));
		return id;
	}
	const Collider& Fit(const std::string& id, const char* shape = "Automatic")
	{
		Run("Collider.Fit", With(R"({"Entities": [$1], "Shape": ")" + std::string(shape) + "\"}", {id}));
		return Get<Collider>(id);
	}

	Tests::TemporaryFolder Folder;
};

void CheckNear(vec3 a, vec3 b)
{
	INFO(a.x, " ", a.y, " ", a.z, " and ", b.x, " ", b.y, " ", b.z);
	CHECK_LT(glm::distance(a, b), 1e-4f);
}

} // namespace

TEST_SUITE_BEGIN("PhysicsCommands");

TEST_CASE_FIXTURE(PhysicsFixture, "A sprite's picture may have become smaller since somebody looked at it")
{
	const auto paint = [&](uint32_t side)
	{
		Image image(side, side); // Empty but for its upper left corner.
		std::fill_n(image.At(0, 0), 4, uint8_t(255));
		REQUIRE(SavePng(Folder / "Game/Large.png", image).IsOk());
	};
	paint(64);
	Run("Asset.Refresh");
	const SpriteRenderer sprite{.Texture = Editor->Assets().FindFile("Large.png")->Id};
	SceneShapes shapes(Editor->Assets());
	CHECK_EQ(shapes.SheetOf(sprite.Texture).Picture, uvec2(64));
	paint(4); // Another program does that, and nobody has told the editor to look.
	CHECK_EQ(shapes.EdgesOf({.Sprite = &sprite}).size(), 4); // All of it counts until then.
	Run("Asset.Refresh");
	CHECK_EQ(shapes.SheetOf(sprite.Texture).Picture, uvec2(4));
	CHECK_EQ(shapes.EdgesOf({.Sprite = &sprite}).size(), 4); // Of the one pixel.
}

TEST_CASE_FIXTURE(PhysicsFixture, "A collider is fitted to what is not empty in a sprite")
{
	const std::string picture = AddPicture({
		"        ",
		"        ",
		"  ####  ",
		"  ####  ",
		"   ##   ",
		"   ##   ",
		"   ##   ",
		"   ##   ",
	});
	const std::string sprite = Make("Nail", With(R"({"SpriteRenderer": {"Texture": $1},
			"Transform": {"Position": [3, 1, 0], "Rotation": [0, 0, 30], "Scale": [2, 2, 1]}})",
												{picture}));
	const std::string before = Text();
	Collider collider = Fit(sprite);
	CHECK_EQ(collider.Shape, ColliderShape::Box);
	CHECK_EQ(collider.Size, vec3(0.5f, 0.75f, 1)); // Exactly, though it was turned and calculated.
	CHECK_EQ(collider.Center, vec3(0, -0.125f, 0));
	Run("Edit.Undo");
	CHECK_EQ(Text(), before);

	// What else is set stays, and so does the shape.
	Run("Component.Add",
		With(
			R"({"Entities": [$1], "Component": "Collider", "Fields": {"Shape": "Capsule", "Bounce": 0.5}})", {sprite}));
	collider = Fit(sprite);
	CHECK_EQ(collider.Shape, ColliderShape::Capsule);
	CHECK_EQ(collider.Radius, doctest::Approx(0.25));
	CHECK_EQ(collider.Height, doctest::Approx(0.75));
	CHECK_EQ(collider.Bounce, 0.5f);
	CHECK_EQ(Fit(sprite, "Sphere").Radius, doctest::Approx(0.375));

	collider = Fit(sprite, "Polygon");
	CheckNear(collider.Center, vec3(0));
	const std::vector<vec2> corners{
		{-0.25f, 0}, {-0.125f, -0.5f}, {0.125f, -0.5f}, {0.25f, 0}, {0.25f, 0.25f}, {-0.25f, 0.25f}};
	REQUIRE_EQ(collider.Points.size(), corners.size());
	for (size_t i = 0; i < corners.size(); i++)
		CheckNear({collider.Points[i], 0}, {corners[i], 0});

	// A flipped picture has its hole elsewhere.
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "SpriteRenderer", "Values": {"IsFlippedY": true}})", {sprite}));
	CheckNear(Fit(sprite, "Box").Center, {0, 0.125f, 0});
}

TEST_CASE_FIXTURE(PhysicsFixture, "A collider is fitted to meshes, also to those below")
{
	const auto mesh = [&](const char* shape, const std::string& more)
	{ return With(R"({"MeshRenderer": {"Mesh": $1})" + more + "}", {BuiltInMesh(shape).ToText()}); };
	const std::string car = Make("Car", R"({"Transform": {"Position": [5, 0, 0], "Rotation": [0, 90, 0]}})");
	Make("Hull", mesh("Cube", R"(, "Transform": {"Position": [0, 1, 0], "Scale": [2, 1, 4]})"), With("$1", {car}));
	// It is solid in a way of its own.
	Make("Aerial", mesh("Cube", R"(, "Transform": {"Position": [0, 9, 0]}, "Collider": {})"), With("$1", {car}));
	const Collider collider = Fit(car);
	CheckNear(collider.Size, {2, 1, 4});
	CheckNear(collider.Center, {0, 1, 0});

	// Round things are as round in the world as they are large there.
	const std::string ball = Make("Ball", mesh("Sphere", R"(, "Transform": {"Scale": [2, 1, 1]})"));
	CHECK_EQ(Fit(ball, "Sphere").Radius, doctest::Approx(0.5));

	const std::string figure = Make("Figure", mesh("Cube", R"(, "Character": {})"));
	CHECK_EQ(Fit(figure).Shape, ColliderShape::Capsule);
	const std::string map = Make("Map", R"({"TileMap": {}})");
	CHECK_EQ(Fit(map).Shape, ColliderShape::Tiles);
	const std::string land = Make("Land", R"({"Terrain": {}})");
	CHECK_EQ(Fit(land).Shape, ColliderShape::Terrain);

	const std::string empty = Make("Empty", R"({"Transform": {}})");
	const std::string both = With(R"({"Entities": [$1, $2], "Shape": "Sphere"})", {figure, empty});
	CHECK_EQ(FailureOf("Collider.Fit", both), "\"Empty\" has nothing visible that a Collider could be fitted to. "
											  "Component.Set can give the Collider any size");
	CHECK_EQ(Get<Collider>(figure).Shape, ColliderShape::Capsule); // All of them or none.
	CHECK(FailureOf("Collider.Fit", With(R"({"Entities": [$1], "Shape": "Polygon"})", {figure}))
			  .find("has no sprite for a Polygon") != std::string::npos);
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "Transform", "Values": {"Scale": [0, 1, 1]}})", {ball}));
	CHECK_EQ(FailureOf("Collider.Fit", With(R"({"Entities": [$1]})", {ball})), "\"Ball\" has a scale of 0");
}

TEST_CASE_FIXTURE(PhysicsFixture, "A model becomes solid as a whole or part by part, by its meshes")
{
	const auto mesh = [&](const char* shape, const std::string& place)
	{
		return With(R"({"MeshRenderer": {"Mesh": $1}, "Transform": {"Position": )" + place + "}}",
			{BuiltInMesh(shape).ToText()});
	};
	const auto fit = [&](const std::string& id, const std::string& more)
	{ return Run("Collider.Fit", With(R"({"Entities": [$1], )" + more + "}", {id})); };
	const std::string table = Make("Table", R"({"Transform": {}})");
	const std::string top = Make("Top", mesh("Cube", "[0, 2, 0]"), With("$1", {table}));
	const std::string leg = Make("Leg", mesh("Cylinder", "[0, 1, 0]"), With("$1", {table}));
	const std::string before = Text();

	Json answer = fit(table, R"("Shape": "Mesh")");
	CHECK_EQ(Get<Collider>(table).Shape, ColliderShape::Mesh);
	const Json& whole = answer.Find("Entities")->AsArray()[0];
	CHECK_GT(whole.Find("Solid")->Find("Triangles")->AsInteger(), 12);
	CHECK_EQ(whole.Find("Solid")->Find("Remarks"), nullptr);
	CHECK_FALSE(Editor->Scene().Has<Collider>(Find(top)));
	const Json down = Run("Physics.CastRay", R"({"From": [0.4, 9, 0.4], "To": [0.4, 0, 0.4]})");
	CHECK_EQ(down.Find("Distance")->AsReal(), doctest::Approx(6.5));
	Run("Edit.Undo");
	CHECK_EQ(Text(), before);

	answer = fit(table, R"("Shape": "Convex", "EachPart": true)");
	REQUIRE_EQ(answer.Find("Entities")->AsArray().size(), 2);
	CHECK_EQ(answer.Find("Entities")->AsArray()[0].Find("Solid")->Find("Corners")->AsInteger(), 8);
	CHECK_FALSE(Editor->Scene().Has<Collider>(Find(table)));
	CHECK_EQ(Get<Collider>(top).Shape, ColliderShape::Convex);
	CHECK_EQ(Get<Collider>(leg).Shape, ColliderShape::Convex);
	Run("Edit.Undo");
	CHECK_EQ(Text(), before);
	// The same with simple shapes, each as large as its part.
	fit(table, R"("Shape": "Box", "EachPart": true)");
	CheckNear(Get<Collider>(top).Size, vec3(1));
	CheckNear(Get<Collider>(top).Center, vec3(0));
	Run("Edit.Undo");

	// What cannot be is refused, and nothing has changed then.
	const std::string ground = Make("Ground", mesh("Plane", "[0, 0, 0]"));
	const std::string named = Text();
	const auto refusal = [&](const std::string& id, const char* shape)
	{ return FailureOf("Collider.Fit", With(R"({"Entities": [$1], "Shape": ")" + std::string(shape) + "\"}", {id})); };
	CHECK_EQ(refusal(ground, "Convex"), "\"Ground\" cannot get this collider: its mesh is flat, and a convex "
										"hull needs a volume. Use a Mesh or a Box");
	const std::string bare = Make("Bare", R"({"Transform": {}})");
	CHECK_EQ(refusal(bare, "Mesh"), "\"Bare\" cannot get this collider: its Collider is made from a mesh, but it "
									"has no visible mesh. Set its Mesh, or use another Shape");
	CHECK_EQ(FailureOf("Collider.Fit", With(R"({"Entities": [$1], "EachPart": true})", {bare})),
		"\"Bare\" has no visible parts");
	Run("Edit.Undo");
	CHECK_EQ(Text(), named);
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "RigidBody"})", {table}));
	CHECK_EQ(refusal(table, "Mesh"),
		"\"Table\" cannot get this collider: the RigidBody of \"Table\" is Dynamic, but the triangles of a Mesh "
		"cannot fall. Use Convex, with EachPart if the dents matter, or make the RigidBody Kinematic or Static");
	CHECK_FALSE(Editor->Scene().Has<Collider>(Find(table)));
}

TEST_CASE_FIXTURE(PhysicsFixture, "What is fitted to a group counts the land in it")
{
	REQUIRE(SaveGroundFile(Folder / "Game/Plain.terrain", Ground({2, 1}, 3)).IsOk());
	Run("Asset.Refresh");
	const std::string plain = Editor->Assets().FindFile("Plain.terrain")->Id.ToText();
	const std::string village = Make("Village", R"({"Transform": {}})");
	const std::string land =
		Make("Land", With(R"({"Transform": {}, "Terrain": {"TerrainData": $1}})", {plain}), With("$1", {village}));
	const std::string hut = Make("Hut",
		With(R"({"Transform": {"Position": [0, 4, 0]}, "MeshRenderer": {"Mesh": $1}})", {BuiltInMesh("Cube").ToText()}),
		With("$1", {village}));
	Run("Collider.Fit", With(R"({"Entities": [$1], "Shape": "Convex", "EachPart": true})", {village}));
	CHECK_EQ(Get<Collider>(land).Shape, ColliderShape::Terrain);
	CHECK_EQ(Get<Collider>(hut).Shape, ColliderShape::Convex);
	Run("Edit.Undo");
	Run("Collider.Fit", With(R"({"Entities": [$1], "Shape": "Box"})", {village}));
	CheckNear(Get<Collider>(village).Size, {256, 1.5f, 128});
	CheckNear(Get<Collider>(village).Center, {0, 3.75f, 0});

	// Also one that was a box before.
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "Collider"})", {land}));
	REQUIRE_EQ(Get<Collider>(land).Shape, ColliderShape::Box);
	Run("Collider.Fit", With(R"({"Entities": [$1], "EachPart": true})", {land}));
	CHECK_EQ(Get<Collider>(land).Shape, ColliderShape::Terrain);
}

TEST_CASE_FIXTURE(PhysicsFixture, "Who makes a terrain solid is told at once when it cannot be")
{
	REQUIRE(SaveGroundFile(Folder / "Game/Hills.terrain", Ground({3, 1})).IsOk());
	Run("Asset.Refresh");
	const std::string hills = Editor->Assets().FindFile("Hills.terrain")->Id.ToText();
	const std::string cart = Make("Cart", R"({"Transform": {}, "RigidBody": {"Kind": "Kinematic"}})");
	const std::string land =
		Make("Land", With(R"({"Transform": {}, "Terrain": {"TerrainData": $1}})", {hills}), With("$1", {cart}));
	const auto fit = [&] { return Run("Collider.Fit", With(R"({"Entities": [$1]})", {land})); };
	const auto refusal = [&]
	{
		const std::string message = FailureOf("Collider.Fit", With(R"({"Entities": [$1]})", {land}));
		CHECK_FALSE(Editor->Scene().Has<Collider>(Find(land)));
		return message;
	};
	const auto set = [&](const std::string& id, const char* component, const char* values)
	{
		Run("Component.Set",
			With(R"({"Entities": [$1], "Component": ")" + std::string(component) + R"(", "Values": )" + values + "}",
				{id}));
	};

	// On what moves by itself it is solid.
	Json told = fit();
	CHECK_EQ(Get<Collider>(land).Shape, ColliderShape::Terrain);
	const Json* solid = told.Find("Entities")->AsArray()[0].Find("Solid");
	REQUIRE(solid);
	CHECK_EQ(solid->Find("Triangles")->AsInteger(), 2 * 384 * 128);
	CHECK_EQ(solid->Find("Remarks"), nullptr);
	Run("Edit.Undo");

	set(cart, "RigidBody", R"({"Kind": "Dynamic"})");
	CHECK_EQ(refusal(), "\"Land\" cannot get this collider: the RigidBody of \"Cart\" is Dynamic, but a Terrain "
						"cannot fall. Make the RigidBody Kinematic or Static, or remove it");
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "RigidBody"})", {land}));
	CHECK(refusal().find("the RigidBody of \"Land\" is Dynamic") != std::string::npos);
	Run("Edit.Undo");
	set(cart, "RigidBody", R"({"Kind": "Static"})");

	set(land, "Terrain", R"({"Spacing": 100})");
	CHECK(
		refusal().find("its Terrain is 38400 m wide, but a collider can be at most 32768 m wide") != std::string::npos);
	set(land, "Terrain", R"({"Spacing": 1})");
	set(cart, "Transform", R"({"Scale": [1, 1, 3]})");
	set(land, "Transform", R"({"Rotation": [0, 30, 0]})");
	CHECK(refusal().find("its Terrain is skewed") != std::string::npos);
	set(land, "Transform", R"({"Rotation": [0, 0, 0]})");

	const std::string rules = Make("Rules", R"({"PhysicsRules": {"IsFlat": true}})");
	CHECK_EQ(refusal(), "\"Land\" cannot get this collider: its Collider is a Terrain, which cannot be used in a "
						"flat scene. Use Tiles or a Polygon");
	set(rules, "PhysicsRules", R"({"IsFlat": false})");

	// It may get its ground later.
	set(land, "Terrain", R"({"TerrainData": null})");
	told = fit();
	solid = told.Find("Entities")->AsArray()[0].Find("Solid");
	REQUIRE(solid);
	CHECK_EQ(solid->Find("Triangles")->AsInteger(), 0);
	REQUIRE(solid->Find("Remarks"));
	CHECK_EQ(solid->Find("Remarks")->AsArray().size(), 1);

	// It has a Collider from now on, and that stays as it is.
	set(land, "Collider", R"({"IsTrigger": true})");
	CHECK(FailureOf("Collider.Fit", With(R"({"Entities": [$1]})", {land})).find("a Terrain has no volume") !=
		  std::string::npos);
}

TEST_CASE_FIXTURE(PhysicsFixture, "Copies of what is joined are joined to each other")
{
	const std::string frame = Make("Frame", R"({"Transform": {}, "Collider": {}})");
	const std::string door = Make(
		"Door", With(R"({"Transform": {}, "Collider": {}, "RigidBody": {}, "Joint": {"ConnectedBody": $1}})", {frame}));
	const std::string before = Text();
	const Json copies = Run("Entity.Duplicate", With(R"({"Entities": [$1, $2]})", {door, frame}));
	const std::string newFrame = copies.Find("Entities")->AsArray()[0].AsString(); // In the scene's order.
	const std::string newDoor = copies.Find("Entities")->AsArray()[1].AsString();
	CHECK_EQ(Get<Joint>(newDoor).ConnectedBody.ToText(), newFrame);
	CHECK_EQ(Get<Joint>(door).ConnectedBody.ToText(), frame);
	Run("Edit.Undo");
	CHECK_EQ(Text(), before);
	// The copy of the door alone hangs at the same frame.
	const Json copy = Run("Entity.Duplicate", With(R"({"Entities": [$1]})", {door}));
	CHECK_EQ(Get<Joint>(copy.Find("Entities")->AsArray()[0].AsString()).ConnectedBody.ToText(), frame);
}

TEST_CASE_FIXTURE(PhysicsFixture, "What a joint holds can be read, and why it holds nothing")
{
	const std::string frame = Make("Frame", R"({"Transform": {}, "Collider": {}})");
	const std::string door =
		Make("Door", With(R"({"Transform": {}, "Collider": {}, "Joint": {"ConnectedBody": $1}})", {frame}));
	const auto read = [&] { return *Run("Physics.Read", With(R"({"Entity": $1})", {door})).Find("Joint"); };
	CHECK_EQ(read().Find("Problem")->AsString(),
		"its Joint has no effect, because neither it nor any of its parents has a RigidBody");
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "RigidBody"})", {door}));
	const Json good = read();
	CHECK_EQ(good.Find("Problem"), nullptr);
	CHECK_EQ(good.Find("Holds")->Find("Entity")->AsString(), door);
	CHECK_EQ(good.Find("To")->Find("Entity")->AsString(), frame);
	CHECK_EQ(Run("Physics.Read").Find("Joints")->AsInteger(), 1);
	CHECK_EQ(FailureOf("Component.Set", With(R"({"Entities": [$1], "Component": "Joint",
		"Values": {"HasLimits": true, "Min": 20, "Max": 90}})",
											{door})),
		"Joint: Min has to be 0 or less and Max 0 or more, because 0 is the position of the two at the start of the "
		"game");
}

TEST_CASE_FIXTURE(PhysicsFixture, "The scene is asked what is solid, and then the game")
{
	Run("Project.Set", R"({"Values": {"CollisionLayers": [{"Name": "Ground"}, {"Name": "Loot"}]}})");
	const std::string floor = Make(
		"Floor", R"({"Transform": {"Position": [0, -1, 0]}, "Collider": {"Size": [20, 2, 20], "Layer": "Ground"}})");
	const std::string crate = Make("Crate", R"({"Transform": {"Position": [0, 1, 0]}, "RigidBody": {}})");
	const std::string lid =
		Make("Lid", R"({"Transform": {"Position": [0, 0.5, 0]}, "Collider": {"Layer": "Loot"}})", With("$1", {crate}));
	const std::string door = Make("Door", R"({"Transform": {"Position": [0, 4, 0]}, "Collider": {"IsTrigger": true}})");
	const std::string before = Text();
	const auto cast = [&](const std::string& more = "")
	{ return Run("Physics.CastRay", With(R"({"From": [0, 9, 0], "To": [0, -9, 0])" + more + "}", {crate})); };
	const auto name = [](const Json& hit)
	{ return hit.Find("Entity")->IsNull() ? std::string("nothing") : hit.Find("Name")->AsString(); };

	Json hit = cast();
	CHECK_EQ(name(hit), "Crate");
	CHECK_EQ(hit.Find("Collider")->AsString(), lid);
	CHECK_EQ(hit.Find("Distance")->AsReal(), doctest::Approx(7).epsilon(1e-4));
	CHECK_EQ(hit.Find("Normal")->AsArray()[1].AsReal(), doctest::Approx(1).epsilon(1e-4));
	hit = cast(R"(, "Except": $1)");
	CHECK_EQ(name(hit), "Floor");
	CHECK_EQ(hit.Find("Collider"), nullptr);
	CHECK_EQ(name(cast(R"(, "Layers": ["Ground"])")), "Floor");
	CHECK_EQ(name(cast(R"(, "SeesTriggers": true)")), "Door");
	CHECK_EQ(name(Run("Physics.CastRay", R"({"From": [0, 9, 0], "To": [0, 5, 0]})")), "nothing");
	CHECK_EQ(FailureOf("Physics.CastRay", R"({"From": [0, 9, 0], "To": [0, 0, 0], "Layers": ["Sky"]})"),
		"the project has no CollisionLayer named \"Sky\". The layers are Ground, Loot");
	CHECK_EQ(FailureOf("Physics.CastRay", R"({"From": [0, 9, 0], "To": [0, 9, 0]})"),
		"From and To are the same position, so there is no ray between them");
	const auto countAt = [&](const char* at)
	{
		return Run("Physics.Overlap", R"({"At": )" + std::string(at) + R"(, "Size": [0.5, 2.5, 0.5]})")
			.Find("Entities")
			->AsArray()
			.size();
	};
	CHECK_EQ(countAt("[0, 1, 0]"), 2);
	CHECK_EQ(countAt("[5, 2, 0]"), 0);
	const auto read = [&](const std::string& id) { return Run("Physics.Read", With(R"({"Entity": $1})", {id})); };
	CHECK(read(crate).Find("Touches")->AsArray().empty());
	CHECK_EQ(Text(), before);

	Run("Play.Start", R"({"Paused": true})");
	CHECK_EQ(cast().Find("Distance")->AsReal(), doctest::Approx(7).epsilon(1e-4));
	const auto stepUntil = [&](const std::string& id, std::string_view field)
	{
		int steps = 0;
		while (steps < 200 && !read(id).Find(field)->AsBool())
			Run("Play.Step"), steps++;
		return steps;
	};
	CHECK_LT(stepUntil(crate, "IsAsleep"), 200);
	CHECK_EQ(cast().Find("Distance")->AsReal(), doctest::Approx(8).epsilon(0.01)); // It has fallen by a metre.
	Json state = read(crate);
	REQUIRE_EQ(state.Find("Touches")->AsArray().size(), 1);
	const Json& touch = state.Find("Touches")->AsArray()[0];
	CHECK_EQ(touch.Find("Entity")->AsString(), floor);
	CHECK_EQ(touch.Find("Phase")->AsString(), "Stays");
	CHECK_FALSE(touch.Find("IsTrigger")->AsBool());
	CHECK_EQ(touch.Find("Normal")->AsArray()[1].AsReal(), doctest::Approx(1).epsilon(1e-3));
	CHECK_EQ(Run("Physics.Read").Find("Things")->AsInteger(), 3);
	CHECK_EQ(Run("Physics.Read").Find("Awake")->AsInteger(), 0);
	Run("Play.Stop");
	CHECK_EQ(Text(), before);

	const std::string figure = Make(
		"Figure", R"({"Transform": {"Position": [5, 1.5, 0]}, "Character": {}, "Collider": {"Shape": "Capsule"}})");
	Run("Play.Start", R"({"Paused": true})");
	CHECK_LT(stepUntil(figure, "IsOnGround"), 60);
	CHECK_EQ(read(figure).Find("Ground")->Find("Name")->AsString(), "Floor");
	Run("Play.Stop");
	const std::string other = Create("Other");
	CHECK_EQ(FailureOf("Physics.Read", With(R"({"Entity": $1})", {other})),
		"\"Other\" has no RigidBody, Character, Collider, Joint or Ragdoll");
}

// What is drawn must be what one bumps into: a thin plate just beside the lines meets nothing, and a little farther in
// it does, from every side. A little, because corners are rounded.
TEST_CASE("The lines around colliders lie where things are solid")
{
	Log::SetEcho(false);
	ComponentRegistry registry;
	AddEngineComponents(registry);
	AssetDatabase assets;
	SceneShapes shapes(assets);
	AnimationPlayer animations(assets);
	const vec3 at(3, -2, 0.5f), stretched(1.5f, 0.5f, 2);
	const auto check =
		[&](const Collider& collider, const Transform& transform, bool isFlat, const TileMap* map = nullptr)
	{
		World world(registry);
		const Entity parent = world.Create("Parent"), entity = world.Create("Solid", parent);
		world.Add(parent, Transform{{1, 1, 0}, FromEulerDegrees({0, 0, isFlat ? 20.0f : 0.0f})});
		world.Add(entity, transform);
		world.Add(entity, collider);
		if (map)
			world.Add(entity, *map);
		world.Add(world.Create("Physics"), PhysicsRules{.IsFlat = isFlat});
		const std::vector<RenderLine> lines = LinesOfColliders(world, shapes, animations);
		REQUIRE_FALSE(lines.empty());
		Bounds box;
		for (const RenderLine& line : lines)
		{
			box.Add(line.From);
			box.Add(line.To);
		}
		if (isFlat)
			CHECK_EQ(box.HalfSize().z, doctest::Approx(0).epsilon(1e-4));
		const PhysicsWorld physics(world, assets, {});
		for (int axis = 0; axis < (isFlat ? 2 : 3); axis++)
			for (const float side : {-1.0f, 1.0f})
				for (const bool isIn : {false, true})
				{
					vec3 place = box.Center(), size(20);
					size[axis] = 0.02f;
					place[axis] += side * (box.HalfSize()[axis] + (isIn ? -0.05f : 0.02f));
					CAPTURE(axis);
					CAPTURE(side);
					CAPTURE(isIn);
					CHECK_EQ(physics.Overlap({.Size = size}, place, quat(1, 0, 0, 0)).size(), isIn ? 1 : 0);
				}
	};
	TileMap map;
	map.CellSize = {0.5f, 0.25f};
	for (const ivec2 cell : {ivec2(-3, 0), ivec2(-2, 0), ivec2(-2, 1), ivec2(20, -5)})
		map.Put(cell, 0);
	const vec3 centre(0.25f, 0.5f, 0);
	const std::vector<vec2> triangle{{-1, 0}, {1, 0.5f}, {0, 2}};
	for (const Collider& collider : {Collider{.Shape = ColliderShape::Box, .Center = centre, .Size = {1, 2, 3}},
			 Collider{.Shape = ColliderShape::Polygon, .Center = centre, .Points = triangle},
			 Collider{.Shape = ColliderShape::Tiles, .Size = {1, 1, 0.5f}},
			 Collider{.Shape = ColliderShape::Sphere, .Center = centre, .Radius = 0.7f},
			 Collider{.Shape = ColliderShape::Capsule, .Center = centre, .Radius = 0.3f, .Height = 2},
			 Collider{.Shape = ColliderShape::Capsule, .Center = centre, .Radius = 0.8f, .Height = 0.5f},
			 Collider{.Shape = ColliderShape::Convex, .Mesh = BuiltInMesh("Cone")},
			 Collider{.Shape = ColliderShape::Mesh, .Mesh = BuiltInMesh("Cone")}})
	{
		const std::string shape = ToJson(collider).Find("Shape")->AsString();
		CAPTURE(shape);
		const bool isRound = collider.Shape == ColliderShape::Sphere || collider.Shape == ColliderShape::Capsule;
		const TileMap* tiles = collider.Shape == ColliderShape::Tiles ? &map : nullptr;
		check(collider, {at, FromEulerDegrees({0, 0, 35}), stretched}, true, tiles);
		if (!isRound && !tiles) // Out of the plane as well.
			check(collider, {at, FromEulerDegrees({10, 30, 35}), stretched}, true);
		// Three circles around a ball reach farthest only while it stands straight.
		check(collider, {at, isRound ? quat(1, 0, 0, 0) : FromEulerDegrees({20, 50, 35}), stretched}, false, tiles);
	}
}

// A joint is shown before anybody plays. Where its line, its arc or its bars end is where the thing gets to in a game,
// and there they still are when it has got there.
TEST_CASE("The lines of a joint end where it ends")
{
	Log::SetEcho(false);
	ComponentRegistry registry;
	AddEngineComponents(registry);
	AssetDatabase assets;
	SceneShapes shapes(assets);
	AnimationPlayer animations(assets);
	const auto check = [&](const Joint& joint, const Transform& parent, bool isFlat, float share)
	{
		World world(registry);
		const Entity house = world.Create("House"), door = world.Create("Door", house);
		world.Add(house, parent);
		world.Add(door, Transform{.Position = {0.5f, 0, 0}});
		world.Add(door, Collider{.Size = {1, 2, 0.1f}});
		world.Add(door, RigidBody{.GravityScale = 0});
		world.Add(door, joint);
		if (isFlat)
			world.Add(world.Create("Physics"), PhysicsRules{.IsFlat = true});
		const vec3 at(WorldMatrix(world, door) * vec4(joint.Position, 1));
		// How near the lines come to a part of the way from the joint to the middle of the door.
		const auto distance = [&](const std::vector<RenderLine>& lines)
		{
			const vec3 end = glm::mix(at, vec3(WorldMatrix(world, door)[3]), share);
			float nearest = 1000;
			for (const RenderLine& line : lines)
				if (vec3(line.Color) == vec3(JointColor))
					nearest = std::min({nearest, glm::distance(line.From, end), glm::distance(line.To, end)});
			return nearest;
		};
		const std::vector<RenderLine> before = LinesOfColliders(world, shapes, animations);
		PhysicsWorld physics(world, assets, {});
		for (int i = 0; i < 240; i++)
			physics.Step(1.0f / 60);
		CHECK_GT(glm::distance(at, vec3(WorldMatrix(world, door)[3])), 0.4f);
		CHECK_LT(distance(before), 0.03f);
		CHECK_LT(distance(LinesOfColliders(world, shapes, animations)), 0.03f);
	};
	const Transform places[] = {{}, {.Position = {3, 2, 1}, .Rotation = FromEulerDegrees({20, 50, 0})},
		{.Position = {3, 2, 1}, .Scale = {-1, 1, 1}}};
	for (const float speed : {90.0f, -90.0f})
		for (const Transform& place : places)
		{
			CAPTURE(speed);
			CAPTURE(place.Scale.x);
			Joint hinge{.Position = {-0.5f, 0, 0},
				.HasLimits = true,
				.Min = -40,
				.Max = 110,
				.Motor = JointMotor::Speed,
				.Speed = speed};
			check(hinge, place, false, 0.9f);
			hinge.Axis = {0, 0, 1};
			check(hinge, place, false, 0.9f);
			check(hinge, {.Rotation = FromEulerDegrees({0, 0, 30})}, true, 0.9f);
			const Joint slider{.Kind = JointKind::Slider,
				.Position = {-0.5f, 0, 0},
				.Axis = {1, 0, 0},
				.HasLimits = true,
				.Min = -2,
				.Max = 3,
				.Motor = JointMotor::Speed,
				.Speed = speed / 60};
			World world(registry);
			const Entity crate = world.Create("Crate");
			world.Add(crate, place);
			world.Add(crate, Collider());
			world.Add(crate, RigidBody{.GravityScale = 0});
			world.Add(crate, slider);
			const std::vector<RenderLine> lines = LinesOfColliders(world, shapes, animations);
			PhysicsWorld physics(world, assets, {});
			for (int i = 0; i < 240; i++)
				physics.Step(1.0f / 60);
			const vec3 end(WorldMatrix(world, crate) * vec4(slider.Position, 1));
			CHECK(std::ranges::any_of(lines, [&](const RenderLine& line)
				{ return glm::distance(line.From, end) < 0.03f || glm::distance(line.To, end) < 0.03f; }));
		}
}

TEST_SUITE_END();
