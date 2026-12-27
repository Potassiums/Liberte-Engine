#include "Editor/SessionFixture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/File.h"
#include "Engine/Render/GlobalIllumination.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct BounceFixture : SessionFixture
{
	BounceFixture()
	{
		Editor = std::make_unique<Session>(Components, MakeEngineSystems());
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder / "Game")}})));
	}
	std::string Put(const std::string& name, const std::string& components, const std::string& parent = "null")
	{
		return Run("Entity.Create",
			"{\"Name\": \"" + name + "\", \"Parent\": " + parent + ", \"Components\": " + components + "}")
			.Find("Entity")
			->AsString();
	}
	// A cube, one metre each way before its scale.
	std::string PutBlock(const std::string& name, const std::string& position, const std::string& scale)
	{
		return Put(name, R"({"Transform": {"Position": )" + position + R"(, "Scale": )" + scale +
							 R"(}, "MeshRenderer": {"Mesh": ")" + BuiltInMesh("Cube").ToText() + "\"}}");
	}
	void Fit(const std::string& box) { Run("GlobalIllumination.Fit", With(R"({"Entity": $1})", {box})); }
	Json Read(const std::string& box) { return Run("GlobalIllumination.Read", With(R"({"Entity": $1})", {box})); }

	Tests::TemporaryFolder Folder;
};

vec3 VectorOf(const Json& json)
{
	const Json::Array& numbers = json.AsArray();
	return {float(numbers[0].AsReal()), float(numbers[1].AsReal()), float(numbers[2].AsReal())};
}

} // namespace

TEST_SUITE_BEGIN("GlobalIlluminationCommands");

TEST_CASE_FIXTURE(BounceFixture, "A box is fitted around everything that has a mesh, in one step")
{
	const std::string box = Put("Light", R"({"Transform": {}, "GlobalIllumination": {}})");
	CHECK_NE(
		FailureOf("GlobalIllumination.Fit", With(R"({"Entity": $1})", {box})).find("nothing in the scene has a mesh"),
		std::string::npos);
	PutBlock("Floor", "[1, -0.1, 0]", "[8, 0.2, 6]");
	PutBlock("Wall", "[5.1, 1.5, 0]", "[0.2, 3, 6]");
	const std::string before = Text();
	Fit(box);
	CHECK_LT(glm::distance(Get<Transform>(box).Position, vec3(1.1f, 1.4f, 0)), 1e-3f);
	CHECK_LT(glm::distance(Get<GlobalIllumination>(box).Size, vec3(8.2f, 3.2f, 6)), 0.011f);
	Run("Edit.Undo");
	CHECK_EQ(Text(), before);

	// Also from below something that is moved, turned and stretched.
	const std::string parent =
		Put("Parent", R"({"Transform": {"Position": [3, 4, 5], "Rotation": [0, 90, 0], "Scale": [2, 2, 2]}})");
	const std::string below = Put("Below", R"({"Transform": {}, "GlobalIllumination": {}})", "\"" + parent + "\"");
	Fit(below);
	CHECK_LT(glm::distance(Get<GlobalIllumination>(below).Size, vec3(3, 1.6f, 4.1f)), 0.02f);
	const Json read = Read(below);
	CHECK_LT(glm::distance(VectorOf(*read.Find("Live")->Find("Min")), vec3(-3, -0.2f, -3)), 0.02f);
	CHECK_LT(glm::distance(VectorOf(*read.Find("Live")->Find("Max")), vec3(5.2f, 3, 3)), 0.02f);
	CHECK(read.Find("Baked")->IsNull());
	CHECK(read.Find("Baking")->IsNull());
	CHECK_EQ(read.Find("Live")->Find("Probes")->AsInteger(), 6 * 4 * 9);
}

TEST_CASE_FIXTURE(BounceFixture, "Fitting a box moves nothing that belongs to the scene")
{
	// On the entity that holds the whole room, or on one that is something else as well, the box grows where it is.
	const std::string room = Put("Room", R"({"Transform": {"Position": [1, 0, 0]}, "GlobalIllumination": {}})");
	const std::string cube = R"("MeshRenderer": {"Mesh": ")" + BuiltInMesh("Cube").ToText() + "\"}";
	const std::string wall = Put("Wall",
		R"({"Transform": {"Position": [2, 1.5, 0], "Scale": [0.2, 3, 6]}, "GlobalIllumination": {}, )" + cube + "}",
		"\"" + room + "\"");
	Fit(room);
	CHECK_EQ(Get<Transform>(room).Position, vec3(1, 0, 0));
	CHECK_LT(glm::distance(Get<GlobalIllumination>(room).Size, vec3(4.2f, 6, 6)), 0.03f);
	PutBlock("Other", "[-1, 1.5, 0]", "[1, 1, 1]");
	Fit(wall);
	CHECK_EQ(Get<Transform>(wall).Position, vec3(2, 1.5f, 0));
	const Json read = *Read(wall).Find("Live");
	CHECK_LT(glm::distance(VectorOf(*read.Find("Min")), vec3(-1.5f, 0, -3)), 0.03f);
	CHECK_LT(glm::distance(VectorOf(*read.Find("Max")), vec3(7.5f, 3, 3)), 0.03f);
}

TEST_CASE_FIXTURE(BounceFixture, "A box is told of although its file cannot be read")
{
	const std::string file = PathToUtf8(Folder / "Game" / "Old.bakedlight");
	REQUIRE(WriteFile(PathFromUtf8(file), std::vector<std::byte>(100)).IsOk());
	CHECK(Editor->Assets().Refresh().empty());
	const AssetEntry* entry = Editor->Assets().FindFile("Old.bakedlight");
	REQUIRE(entry);
	const std::string box =
		Put("Light", R"({"Transform": {}, "GlobalIllumination": {"Baked": ")" + entry->Id.ToText() + "\"}}");
	const Json read = Read(box);
	CHECK(read.Find("Baked")->IsNull());
	CHECK_NE(read.Find("Problem")->AsString().find("is no baked light"), std::string::npos);
	CHECK_GT(read.Find("Live")->Find("Probes")->AsInteger(), 0);
}

TEST_CASE_FIXTURE(BounceFixture, "Over a lone floor there is room for light")
{
	const std::string box = Put("Light", R"({"Transform": {}, "GlobalIllumination": {"Spacing": 2}})");
	PutBlock("Floor", "[0, -0.05, 0]", "[10, 0.1, 10]");
	Fit(box);
	CHECK_LT(glm::distance(Get<GlobalIllumination>(box).Size, vec3(10, 4, 10)), 0.02f);
	CHECK_EQ(Get<Transform>(box).Position.y, doctest::Approx(1.9));
}

TEST_CASE_FIXTURE(BounceFixture, "Of a terrain a box takes the ground around what stands there, not kilometres of it")
{
	const std::string land = Run("Terrain.Create", R"({"Width": 1024, "Depth": 1024})").Find("Entity")->AsString();
	// A hill far away, and a hollow beside the house.
	Run("Terrain.Sculpt",
		With(R"({"Entity": $1, "Tool": "Raise", "Points": [[300, 0, 300]], "Radius": 60, "Amount": 50})", {land}));
	Run("Terrain.Sculpt",
		With(R"({"Entity": $1, "Tool": "Lower", "Points": [[9, 0, 0]], "Radius": 3, "Amount": 1})", {land}));
	const std::string box = Put("Light", R"({"Transform": {}, "GlobalIllumination": {}})");
	const std::string house = PutBlock("House", "[0, 3, 0]", "[8, 6, 10]");
	Fit(box);
	// As far beside it as it is high, down to the bottom of the hollow, and with nothing over the roof.
	const auto low = [&] { return Get<Transform>(box).Position - Get<GlobalIllumination>(box).Size * 0.5f; };
	const auto high = [&] { return Get<Transform>(box).Position + Get<GlobalIllumination>(box).Size * 0.5f; };
	CHECK_LT(glm::distance(low(), vec3(-10, -1, -11)), 0.03f);
	CHECK_LT(glm::distance(high(), vec3(10, 6, 11)), 0.03f);

	// A stone hardly higher than the ground still has room for light over it.
	Run("Entity.Delete", With(R"({"Entities": [$1]})", {house}));
	const std::string stone = PutBlock("Stone", "[-100, 0, 0]", "[1, 0.5, 1]");
	Fit(box);
	CHECK_LT(glm::distance(low(), vec3(-102.5f, -0.25f, -2.5f)), 0.03f);
	CHECK_LT(glm::distance(high(), vec3(-97.5f, 2, 2.5f)), 0.03f);

	// What stands beside the terrain has nothing of it.
	Run("Entity.Delete", With(R"({"Entities": [$1]})", {stone}));
	PutBlock("Stone", "[-2000, 0, 0]", "[1, 0.5, 1]");
	Fit(box);
	CHECK_LT(glm::distance(low(), vec3(-2001, -0.25f, -1)), 0.03f);
	CHECK_LT(glm::distance(high(), vec3(-1999, 1.75f, 1)), 0.03f);
}

TEST_CASE_FIXTURE(BounceFixture, "A box around nothing but a terrain has all of it, and room over the hills")
{
	const std::string land = Run("Terrain.Create", R"({"Width": 512, "Depth": 256})").Find("Entity")->AsString();
	Run("Terrain.Sculpt",
		With(R"({"Entity": $1, "Tool": "Raise", "Points": [[0, 0, 0]], "Radius": 60, "Amount": 40})", {land}));
	const std::string box = Put("Light", R"({"Transform": {}, "GlobalIllumination": {}})");
	Fit(box);
	const vec3 size = Get<GlobalIllumination>(box).Size;
	CHECK_EQ(size.x, doctest::Approx(512));
	CHECK_EQ(size.z, doctest::Approx(256));
	const Json live = *Read(box).Find("Live");
	const float apart = VectorOf(*live.Find("Spacing")).y;
	CHECK_GT(apart, 2);
	CHECK_GT(VectorOf(*live.Find("Max")).y, 40 + 1.5f * apart);
	CHECK_EQ(VectorOf(*live.Find("Min")).y, doctest::Approx(0).epsilon(0.01));
	CHECK_LE(live.Find("Probes")->AsInteger(), 16384);
}

TEST_CASE_FIXTURE(BounceFixture, "What cannot be baked is refused with what would be possible")
{
	const std::string plain = Create("Plain");
	const auto has = [](const std::string& message, const char* words)
	{ return message.find(words) != std::string::npos ? std::string() : message; };
	CHECK_EQ(has(FailureOf("GlobalIllumination.Bake"), "nothing in the scene has a GlobalIllumination"), "");
	CHECK_EQ(has(FailureOf("GlobalIllumination.Bake", With(R"({"Entities": [$1]})", {plain})),
				 "\"Plain\" has no GlobalIllumination"),
		"");
	const std::string one = Put("One", R"({"Transform": {}, "GlobalIllumination": {}})");
	const std::string other = Put("Other", R"({"Transform": {}, "GlobalIllumination": {}})");
	CHECK_EQ(has(FailureOf("GlobalIllumination.Bake", R"({"Path": "Light.bakedlight"})"), "there are 2 to bake"), "");
	CHECK_EQ(has(FailureOf("GlobalIllumination.Bake", With(R"({"Entities": [$1], "Path": "Light.png"})", {one})),
				 "has to end in .bakedlight"),
		"");
	CHECK_EQ(
		has(FailureOf("GlobalIllumination.Bake", With(R"({"Entities": [$1], "Path": "../Light.bakedlight"})", {other})),
			"../Light.bakedlight"),
		"");
	Run("Edit.BeginGroup", R"({"Label": "Something"})");
	CHECK_EQ(has(FailureOf("GlobalIllumination.Bake"), "is still open"), "");
	Run("Edit.EndGroup");
	Run("Play.Start");
	const Result<Json> played = Editor->Run("GlobalIllumination.Bake", Json::MakeObject());
	REQUIRE_FALSE(played.IsOk());
	CHECK_EQ(has(played.GetError().Describe(), "baking light"), "");
	Run("Play.Stop");
	CHECK_FALSE(Editor->Baking().IsRunning());
}

TEST_SUITE_END();
