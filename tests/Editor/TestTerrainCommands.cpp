// Making, shaping, painting and importing terrains by command, that each is one step, and what becomes of their files.
#include "Editor/SessionFixture.h"
#include "Editor/Terrain/HeightPicture.h"
#include "Engine/Core/Deflate.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Image.h"
#include "Engine/Core/Log.h"
#include "Engine/Terrain/GroundFile.h"
#include "Engine/Terrain/Terrain.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <functional>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct TerrainFixture : SessionFixture
{
	TerrainFixture()
		: Game(std::filesystem::weakly_canonical(Temporary / "Game"))
	{
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Game)}})));
	}
	// Of 256 x 256 cells around 0, 0, 0.
	std::string MakeTerrain(const std::string& more = "")
	{
		return Run("Terrain.Create", R"({"Width": 256, "Depth": 256, "IsSolid": false)" + more + "}")
			.Find("Entity")
			->AsString();
	}
	Json Do(std::string_view command, const std::string& arguments, const std::vector<std::string>& ids,
		const RunOptions& options = {})
	{
		return Run(command, With(arguments, ids), options);
	}
	std::string Refusal(std::string_view command, const std::string& arguments, const std::vector<std::string>& ids)
	{
		const size_t steps = StepCount();
		std::string said = FailureOf(command, With(arguments, ids));
		CHECK_EQ(StepCount(), steps);
		return said;
	}
	void Put(const std::string& entity, const Transform& to)
	{
		Do("Component.Set",
			std::format(R"({{"Entities": [$1], "Component": "Transform", "Values": {}}})",
				WriteJson(ToJson(to), JsonStyle::Compact)),
			{entity});
	}
	std::shared_ptr<const Ground> GroundOf(const std::string& entity)
	{
		return Editor->Assets().Kept<GroundBook>().Find(Get<Terrain>(entity).TerrainData);
	}
	PlacedGround PlacedOf(const std::string& entity)
	{
		std::optional<PlacedGround> placed =
			PlaceGround(Get<Terrain>(entity), Editor->Assets(), WorldMatrix(Editor->Scene(), Find(entity)));
		REQUIRE(placed);
		return *placed;
	}
	std::filesystem::path FileOf(const std::string& entity)
	{
		return Game / PathFromUtf8(Editor->Assets().Find(Get<Terrain>(entity).TerrainData)->Path);
	}
	// What Terrain.Read says about a place. Null beside the terrain.
	Json PointAt(const std::string& entity, float x, float z)
	{
		return Do("Terrain.Read", std::format(R"({{"Entity": $1, "Points": [[{}, 0, {}]]}})", x, z), {entity})
			.Find("Points")
			->AsArray()[0];
	}
	double HeightAt(const std::string& entity, float x, float z)
	{
		return PointAt(entity, x, z).Find("Height")->AsReal();
	}
	size_t StepCount() const { return Editor->GetHistory().Position(); }
	const std::string& LastStep() const { return Editor->GetHistory().Steps().back().Label; }
	size_t FileCount() const
	{
		size_t count = 0;
		std::error_code code;
		for (const auto& entry : std::filesystem::directory_iterator(Game / "Terrains", code))
			count += entry.path().extension() == ".terrain";
		return count;
	}

	Tests::TemporaryFolder Temporary;
	std::filesystem::path Game;
};

void Append(std::vector<std::byte>& out, uint32_t value)
{
	for (int shift = 24; shift >= 0; shift -= 8)
		out.push_back(std::byte(value >> shift & 0xff));
}

using Heights = std::function<uint16_t(int x, int y)>; // The top row first.

// A PNG with sixteen bits of grey.
std::vector<std::byte> MakeGreyPng(int width, int height, const Heights& at)
{
	std::vector<std::byte> rows;
	for (int y = 0; y < height; y++)
	{
		rows.push_back(std::byte{0});
		for (int x = 0; x < width; x++)
		{
			rows.push_back(std::byte(at(x, y) >> 8));
			rows.push_back(std::byte(at(x, y) & 0xff));
		}
	}
	std::vector<std::byte> out;
	for (const int byte : {0x89, 'P' + 0, 'N' + 0, 'G' + 0, 0x0d, 0x0a, 0x1a, 0x0a})
		out.push_back(std::byte(byte));
	const auto chunk = [&](std::string_view kind, const std::vector<std::byte>& data)
	{
		Append(out, static_cast<uint32_t>(data.size()));
		const size_t begin = out.size();
		for (const char letter : kind)
			out.push_back(std::byte(letter));
		out.insert(out.end(), data.begin(), data.end());
		Append(out, Crc32(std::span(out).subspan(begin)));
	};
	std::vector<std::byte> header;
	Append(header, static_cast<uint32_t>(width));
	Append(header, static_cast<uint32_t>(height));
	for (const int value : {16, 0, 0, 0, 0})
		header.push_back(std::byte(value));
	chunk("IHDR", header);
	chunk("IDAT", ZlibCompress(rows));
	chunk("IEND", {});
	return out;
}

std::vector<std::byte> MakeRaw(int width, int height, const Heights& at, bool isBigEndian)
{
	std::vector<std::byte> out;
	for (int y = 0; y < height; y++)
		for (int x = 0; x < width; x++)
			for (const int shift : {isBigEndian ? 8 : 0, isBigEndian ? 0 : 8})
				out.push_back(std::byte(at(x, y) >> shift & 0xff));
	return out;
}

} // namespace

TEST_SUITE_BEGIN("TerrainCommands");

TEST_CASE_FIXTURE(TerrainFixture, "A terrain is made in one step, with a file that stays when it is undone")
{
	const Json made =
		Run("Terrain.Create", R"({"IsSolid": false, "Depth": 256, "Spacing": 0.5, "Position": [1, 2, 3]})");
	const std::string entity = made.Find("Entity")->AsString();
	CHECK_EQ(made.Find("Path")->AsString(), "Terrains/Terrain.terrain");
	CHECK_EQ(LastStep(), "Create terrain");
	CHECK_EQ(StepCount(), 1);
	CHECK_EQ(Tree(), "Terrain");
	CHECK_EQ(Get<Terrain>(entity).TerrainData.ToText(), made.Find("TerrainData")->AsString());
	CHECK_EQ(Get<Terrain>(entity).Spacing, 0.5f);
	CHECK_EQ(Get<Transform>(entity).Position, vec3(1, 2, 3));
	CHECK(*GroundOf(entity) == Ground({4, 2}));
	const Result<Ground> file = LoadGroundFile(Game / "Terrains" / "Terrain.terrain");
	REQUIRE_MESSAGE(file.IsOk(), file.GetError().Describe());
	CHECK(*file == Ground({4, 2}));

	Run("Edit.Undo");
	CHECK_EQ(Tree(), "");
	CHECK_EQ(FileCount(), 1);
	Run("Edit.Redo");
	CHECK_EQ(Get<Terrain>(entity).TerrainData.ToText(), made.Find("TerrainData")->AsString());

	// Another one gets another file, or shows the same.
	CHECK_EQ(Run("Terrain.Create", R"({"IsSolid": false})").Find("Path")->AsString(), "Terrains/Terrain 2.terrain");
	CHECK_EQ(Run("Terrain.Create", R"({"IsSolid": false, "Path": "Land/Hills.terrain"})").Find("Path")->AsString(),
		"Land/Hills.terrain");
	const Json same =
		Do("Terrain.Create", R"({"IsSolid": false, "TerrainData": $1})", {made.Find("TerrainData")->AsString()});
	CHECK_EQ(same.Find("Path")->AsString(), "Terrains/Terrain.terrain");
	CHECK_EQ(FileCount(), 2);

	// Its middle comes to lie there, also when the entity does not stand in it any more.
	Do("Terrain.Resize", R"({"Entity": $1, "East": 256, "North": -128})", {entity});
	const std::string turned = Create("Turned");
	Put(turned, {.Position = {10, 0, 0}, .Rotation = FromEulerDegrees({0, 90, 0})});
	const Json other = Do("Terrain.Create",
		R"({"IsSolid": false, "TerrainData": $1, "Spacing": 2, "Position": [100, 5, -40], "Parent": $2})",
		{made.Find("TerrainData")->AsString(), turned});
	const Bounds box = PlacedOf(other.Find("Entity")->AsString()).Box();
	CHECK_LT(glm::length(box.Center() - vec3(100, 5, -40)), 1e-2f);
	CHECK_LT(glm::length(box.HalfSize() - vec3(128, 0, 768)), 1e-2f);
}

TEST_CASE_FIXTURE(TerrainFixture, "A new terrain is solid")
{
	const std::string entity = Run("Terrain.Create", R"({"Width": 128, "Depth": 128})").Find("Entity")->AsString();
	const std::optional<ComponentData> collider = Editor->Scene().Read(Find(entity), "Collider");
	REQUIRE(collider);
	CHECK_EQ(collider->Fields.Find("Shape")->AsString(), "Terrain");
}

TEST_CASE_FIXTURE(TerrainFixture, "The Position of a new terrain is in the world, whatever it is below")
{
	const std::string parent = Create("Parent");
	Put(parent, {.Position = {10, 5, 0}, .Rotation = FromEulerDegrees({0, 90, 0}), .Scale = {2, 2, 2}});
	const std::string entity = MakeTerrain(With(R"(, "Parent": $1, "Position": [4, 1, -7])", {parent}));
	CHECK_EQ(Tree(), "Parent(Terrain)");
	CHECK_LT(glm::length(vec3(WorldMatrix(Editor->Scene(), Find(entity))[3]) - vec3(4, 1, -7)), 1e-4f);
	Put(parent, {.Scale = {0, 1, 1}});
	CHECK_EQ(Refusal("Terrain.Create", R"({"Parent": $1, "IsSolid": false})", {parent}),
		"nothing can be placed under \"Parent\", which has a scale of 0");
}

TEST_CASE_FIXTURE(TerrainFixture, "What is wrong with a new terrain is said, and leaves no file behind")
{
	const std::string entity = MakeTerrain(), ground = Get<Terrain>(entity).TerrainData.ToText();
	const auto refusal = [&](const std::string& arguments, const std::vector<std::string>& ids = {})
	{ return Refusal("Terrain.Create", R"({"IsSolid": false, )" + arguments + "}", ids); };
	CHECK_EQ(refusal(R"("Width": 500)"), "Width has to be a multiple of 128, such as 384 or 512, not 500");
	CHECK_EQ(refusal(R"("Depth": 129)"), "Depth has to be a multiple of 128, such as 128 or 256, not 129");
	CHECK_EQ(refusal(R"("Width": 4096, "Spacing": 10)"),
		"4096 x 512 cells of 10 m are 40960 m on a side, but the maximum is 32768");
	CHECK_EQ(refusal(R"("Path": "Land.png")"), "Land.png: the name of a terrain file has to end in .terrain");
	CHECK_EQ(refusal(R"("Path": "Terrains/Terrain.terrain")"), "Terrains/Terrain.terrain: already exists");
	CHECK_EQ(refusal(R"("Path": "New.terrain", "TerrainData": $1)", {ground}),
		"Path names a new file, and TerrainData an existing one: only one of them can be used");
	CHECK_EQ(refusal(R"("Parent": "0123456789abcdef")"), "there is no entity with the id 0123456789abcdef");
	CHECK_EQ(FileCount(), 1);
	CHECK_FALSE(std::filesystem::exists(Game / "New.terrain"));
}

TEST_CASE_FIXTURE(TerrainFixture, "Each stroke is one step that can be taken back, and a drag is one as a whole")
{
	const std::string entity = MakeTerrain();
	const Ground flat = *GroundOf(entity);
	const std::vector<std::pair<std::string, std::string>> names{{"Raise", "Raise terrain"}, {"Lower", "Lower terrain"},
		{"Smooth", "Smooth terrain"}, {"Flatten", "Flatten terrain"}, {"Noise", "Add noise to terrain"},
		{"Ramp", "Add ramp to terrain"}};
	Do("Terrain.Generate", R"({"Entity": $1, "Height": 20})", {entity}); // So that there is something for each to do.
	CHECK_EQ(LastStep(), "Generate terrain");
	std::vector<Ground> before;
	for (const auto& [tool, step] : names)
	{
		INFO(tool);
		before.push_back(*GroundOf(entity));
		const Json answer = Do("Terrain.Sculpt",
			std::format(R"({{"Entity": $1, "Tool": "{}", "Points": [[-20, 0, 0], [30, 0, 9]]}})", tool), {entity});
		CHECK(answer.Find("Changed")->AsBool());
		CHECK_EQ(LastStep(), step);
		CHECK_FALSE(GroundOf(entity)->HasSameBlocks(before.back()));
	}
	const Ground last = *GroundOf(entity);
	for (size_t i = before.size(); i-- > 0;)
	{
		Run("Edit.Undo");
		CHECK(GroundOf(entity)->HasSameBlocks(before[i]));
	}
	for (size_t i = 0; i < before.size(); i++)
		Run("Edit.Redo");
	CHECK(GroundOf(entity)->HasSameBlocks(last));

	const size_t steps = StepCount();
	for (int x = 0; x < 5; x++)
		Do("Terrain.Sculpt",
			std::format(R"({{"Entity": $1, "Tool": "Raise", "Points": [[{}, 0, 50]], "IsSpray": true}})", x * 9),
			{entity}, {.MergeKey = "Drag", .Label = "Pile up"});
	CHECK_EQ(StepCount(), steps + 1);
	CHECK_EQ(LastStep(), "Pile up");
	Run("Edit.Undo");
	CHECK(GroundOf(entity)->HasSameBlocks(last));

	// What reaches nothing is no step.
	const Json answer = Do("Terrain.Sculpt", R"({"Entity": $1, "Tool": "Raise", "Points": [[500, 0, 0]]})", {entity});
	CHECK_FALSE(answer.Find("Changed")->AsBool());
	CHECK_EQ(StepCount(), steps);
	CHECK_FALSE(flat == last);
}

TEST_CASE_FIXTURE(TerrainFixture, "A line raises an even ridge of so many metres, on a scaled terrain as well")
{
	const std::string entity = MakeTerrain();
	Put(entity, {.Position = {10, 5, 0}, .Rotation = FromEulerDegrees({0, 40, 0}), .Scale = {1.5f, 3, 0.75f}});
	Do("Terrain.Sculpt",
		R"({"Entity": $1, "Tool": "Raise", "Points": [[-10, 0, 0], [15, 0, 0], [40, 0, 0]], "Radius": 12, "Amount": 4})",
		{entity});
	for (const float x : {-10.0f, 3.0f, 15.0f, 40.0f})
		CHECK_EQ(HeightAt(entity, x, 0), doctest::Approx(9).epsilon(0.005));
	CHECK_EQ(HeightAt(entity, 15, 14), 5);
	CHECK_EQ(HeightAt(entity, 60, 0), 5);
	Do("Terrain.Sculpt", R"({"Entity": $1, "Tool": "Flatten", "Points": [[15, 0, 0]], "Falloff": 0, "Height": 6.5})",
		{entity});
	CHECK_EQ(HeightAt(entity, 15, 0), doctest::Approx(6.5));
	CHECK_EQ(HeightAt(entity, 20, 3), doctest::Approx(6.5));
}

TEST_CASE_FIXTURE(TerrainFixture, "What a brush cannot do is said before anything changes")
{
	const std::string entity = MakeTerrain(), empty = Create("Empty");
	const auto sculpt = [&](const std::string& arguments)
	{ return Refusal("Terrain.Sculpt", R"({"Entity": $1, )" + arguments + "}", {entity}); };
	CHECK_EQ(sculpt(R"("Tool": "Raise", "Points": [])"), "Points is empty. The brush needs at least one point");
	CHECK_EQ(
		sculpt(R"("Tool": "Ramp", "Points": [[0, 0, 0]])"), "a Ramp needs at least two points: its start and its end");
	CHECK_EQ(sculpt(R"("Tool": "Smooth", "Points": [[0, 0, 0]], "Amount": 5)"),
		"Amount is 5, but for this Tool it is a strength from 0 to 1. Only Raise, Lower and Noise use meters");
	CHECK(sculpt(R"("Tool": "Dig", "Points": [[0, 0, 0]])").find("Raise") != std::string::npos);
	CHECK(sculpt(R"("Tool": "Flatten", "Points": [[0, 0, 0]], "Height": "high")").starts_with("Terrain.Sculpt.Height"));
	std::string many = "[0, 0, 0]";
	for (int i = 0; i < 10'000; i++)
		many += ", [0, 0, 0]";
	CHECK_EQ(sculpt(R"("Tool": "Raise", "Points": [)" + many + "]"),
		"10001 points are too many. One stroke can have at most 10000. Split it, or use fewer points");

	const auto paint = [&](const std::string& arguments)
	{ return Refusal("Terrain.Paint", R"({"Entity": $1, "Points": [[0, 0, 0]], )" + arguments + "}", {entity}); };
	CHECK(paint(R"("Layer": 5)").find("from 1 to 4") != std::string::npos);
	CHECK(paint(R"("Layer": 0)").find("from 1 to 4") != std::string::npos);
	CHECK_EQ(paint(R"("Layer": 1, "SlopeFrom": 40, "SlopeTo": 30)"),
		"SlopeFrom is 40 and SlopeTo 30: there is nothing between them");
	CHECK_EQ(Refusal("Terrain.FillLayer", R"({"Entity": $1, "Layer": 1, "HeightFrom": 4, "HeightTo": 3})", {entity}),
		"HeightFrom is 4 and HeightTo 3: there is nothing between them");

	CHECK_EQ(Refusal("Terrain.Flatten", R"({"Entity": $1})", {empty}),
		"\"Empty\" has no Terrain. Terrain.Create creates an entity with one");
	Do("Component.Add", R"({"Entities": [$1], "Component": "Terrain"})", {empty});
	CHECK(Refusal("Terrain.Flatten", R"({"Entity": $1})", {empty})
			.starts_with("the Terrain of \"Empty\" has no TerrainData."));
	Put(entity, {.Scale = {1, 0, 1}});
	CHECK_EQ(Refusal("Terrain.Flatten", R"({"Entity": $1})", {entity}), "\"Terrain\" has a scale of 0");
}

TEST_CASE_FIXTURE(TerrainFixture, "What would take too long is refused, but a line can have many points")
{
	const std::string entity = Run("Terrain.Create", R"({"IsSolid": false})").Find("Entity")->AsString();
	// To and fro beside a line of 200 m.
	const auto arguments = [](float aside, bool isSpray)
	{
		std::string points;
		for (int i = 0; i < 10'000; i++)
			points += std::format("{}[{}, 0, {:.2f}]", i == 0 ? "" : ", ", i % 2 == 0 ? aside : -aside, i * 0.02 - 100);
		return std::format(
			R"({{"Entity": $1, "Tool": "Raise", "Radius": 600, "IsSpray": {}, "Points": [{}]}})", isSpray, points);
	};
	const std::string said =
		"a brush with 10000 points and a Radius of 600 m takes too long. Use fewer points or a smaller Radius";
	CHECK_EQ(Refusal("Terrain.Sculpt", arguments(0.1f, true), {entity}), said);
	CHECK_EQ(Refusal("Terrain.Sculpt", arguments(20, false), {entity}), said);
	// So near to each other they are one straight line for a brush of this size.
	CHECK(Do("Terrain.Sculpt", arguments(0.1f, false), {entity}).Find("Changed")->AsBool());
	CHECK_EQ(HeightAt(entity, 0, 0), doctest::Approx(1));
}

TEST_CASE_FIXTURE(TerrainFixture, "A terrain that stands like a wall cannot be brought to heights in the world")
{
	const std::string entity = MakeTerrain();
	Put(entity, {.Rotation = FromEulerDegrees({90, 0, 0})});
	const std::string said = "\"Terrain\" is rotated to be vertical, so its ground cannot be set to a height in the "
							 "world. Rotate it so that it is horizontal";
	CHECK_EQ(Refusal("Terrain.Flatten", R"({"Entity": $1, "Height": 3})", {entity}), said);
	CHECK_EQ(Refusal("Terrain.Import", R"({"Entity": $1, "File": "Hills.png"})", {entity}), said);
	CHECK_EQ(Refusal("Terrain.SetHeights",
				 R"({"Entity": $1, "From": [-9, 0, -9], "To": [9, 0, 9], "Columns": 1, "Heights": [5]})", {entity}),
		said);
	for (const char* tool : {"Flatten", "Ramp"})
		CHECK_EQ(
			Refusal("Terrain.Sculpt",
				std::format(R"({{"Entity": $1, "Tool": "{}", "Points": [[0, 0, 0], [20, 0, 0]]}})", tool), {entity}),
			said);
	Do("Terrain.Sculpt", R"({"Entity": $1, "Tool": "Raise", "Points": [[0, 0, 0]]})", {entity});
	CHECK_EQ(GroundOf(entity)->CornerAt({128, 128}), doctest::Approx(1));
}

TEST_CASE_FIXTURE(TerrainFixture, "What is changed gets into the file, and what others save into it is taken over")
{
	const std::string entity = MakeTerrain();
	const std::filesystem::path file = FileOf(entity);
	Do("Terrain.Sculpt", R"({"Entity": $1, "Tool": "Raise", "Points": [[0, 0, 0]], "Amount": 7})", {entity});
	Do("Terrain.Paint", R"({"Entity": $1, "Points": [[40, 0, 0]], "Layer": 3})", {entity});
	REQUIRE(Editor->SaveGrounds().IsOk());
	Result<Ground> saved = LoadGroundFile(file);
	REQUIRE(saved.IsOk());
	CHECK(*saved == *GroundOf(entity));
	CHECK_EQ(saved->CornerAt({128, 128}), doctest::Approx(7));
	CHECK_EQ(saved->SharesIn({168, 128}), LayerShares{0, 0, 255, 0});
	Run("Edit.Undo");
	Run("Edit.Undo");
	REQUIRE(Editor->SaveGrounds().IsOk());
	CHECK(*LoadGroundFile(file) == Ground({2, 2}));

	// Another program makes it higher. A stroke goes on from there and does not bring back what was before.
	REQUIRE(SaveGroundFile(file, Ground({2, 2}, 30)).IsOk());
	Do("Terrain.Sculpt", R"({"Entity": $1, "Tool": "Raise", "Points": [[0, 0, 0]], "Amount": 7})", {entity});
	CHECK_EQ(HeightAt(entity, 0, 0), doctest::Approx(37));
	CHECK_EQ(HeightAt(entity, 100, 100), 30);
}

TEST_CASE_FIXTURE(TerrainFixture, "A file that is write-protected is not changed, but can be copied")
{
	const std::string entity = MakeTerrain();
	const std::filesystem::path file = FileOf(entity);
	constexpr auto Writing = std::filesystem::perms::owner_write | std::filesystem::perms::group_write |
							 std::filesystem::perms::others_write;
	std::filesystem::permissions(file, Writing, std::filesystem::perm_options::remove);
	const std::string said =
		Refusal("Terrain.Sculpt", R"({"Entity": $1, "Tool": "Raise", "Points": [[0, 0, 0]]})", {entity});
	CHECK_EQ(said, "Terrains/Terrain.terrain: is write-protected, so the terrain cannot be edited");
	const Json own = Do("Terrain.MakeUnique", R"({"Entity": $1})", {entity});
	CHECK_EQ(own.Find("Path")->AsString(), "Terrains/Terrain 2.terrain");
	Do("Terrain.Sculpt", R"({"Entity": $1, "Tool": "Raise", "Points": [[0, 0, 0]]})", {entity});
	CHECK_EQ(HeightAt(entity, 0, 0), doctest::Approx(1));
	std::filesystem::permissions(file, Writing, std::filesystem::perm_options::add);
	CHECK(*LoadGroundFile(file) == Ground({2, 2}));
}

TEST_CASE_FIXTURE(TerrainFixture, "Copies of a terrain change together until one gets a ground of its own")
{
	const std::string first = MakeTerrain(R"(, "Path": "Land/Hills.terrain")");
	const std::string second =
		Do("Entity.Duplicate", R"({"Entities": [$1]})", {first}).Find("Entities")->AsArray()[0].AsString();
	Do("Terrain.Flatten", R"({"Entity": $1, "Height": 4})", {second});
	CHECK_EQ(HeightAt(first, 0, 0), 4);
	const Json own = Do("Terrain.MakeUnique", R"({"Entity": $1})", {second});
	CHECK_EQ(own.Find("Path")->AsString(), "Land/Hills 2.terrain");
	CHECK_EQ(LastStep(), "Make terrain file unique");
	CHECK_EQ(HeightAt(second, 0, 0), 4);
	Do("Terrain.Flatten", R"({"Entity": $1, "Height": 9})", {second});
	CHECK_EQ(HeightAt(second, 0, 0), 9);
	CHECK_EQ(HeightAt(first, 0, 0), 4);
	Run("Edit.Undo");
	Run("Edit.Undo");
	CHECK_EQ(Get<Terrain>(second).TerrainData, Get<Terrain>(first).TerrainData);
	CHECK_EQ(Do("Terrain.MakeUnique", R"({"Entity": $1, "Path": "Mine.terrain"})", {second}).Find("Path")->AsString(),
		"Mine.terrain");
}

TEST_CASE_FIXTURE(TerrainFixture, "A grid of heights is read as it was set, and a point says all about its ground")
{
	const std::string entity = MakeTerrain();
	Put(entity, {.Position = {0, 2, 0}, .Scale = {1, 2, 1}});
	Do("Terrain.SetHeights",
		R"({"Entity": $1, "From": [40, 0, 60], "To": [-60, 0, -20], "Columns": 3, "Heights": [1, 5, 2, 8, 6, 7, 3, 3, 9]})",
		{entity});
	CHECK_EQ(LastStep(), "Set terrain heights");
	const Json read = Do("Terrain.Read",
		R"({"Entity": $1, "From": [-60, 0, -20], "To": [40, 0, 60], "Columns": 3, "Rows": 3,
			"Points": [[-10, 99, 20], [200, 0, 0], [0, 0, 0]]})",
		{entity});
	const Json::Array& heights = read.Find("Heights")->AsArray();
	REQUIRE_EQ(heights.size(), 9);
	const double wanted[] = {1, 5, 2, 8, 6, 7, 3, 3, 9}; // The first row is the one at the smaller Z.
	for (size_t i = 0; i < 9; i++)
		CHECK_EQ(heights[i].AsReal(), doctest::Approx(wanted[i]).epsilon(0.001));
	CHECK_EQ(read.Find("Points")->AsArray()[0].Find("Height")->AsReal(), doctest::Approx(6).epsilon(0.001));
	CHECK(read.Find("Points")->AsArray()[1].IsNull());
	CHECK_EQ(WriteJson(*read.Find("Cells"), JsonStyle::Compact), "[256,256]");
	CHECK_EQ(WriteJson(*read.Find("Size"), JsonStyle::Compact), "[256,256]");
	const Json::Array& middle = read.Find("Middle")->AsArray();
	CHECK_EQ(middle[0].AsReal(), 0);
	CHECK_EQ(
		middle[1].AsReal(), doctest::Approx(read.Find("Points")->AsArray()[2].Find("Height")->AsReal()).epsilon(0.001));
	CHECK_EQ(middle[2].AsReal(), 0);
	CHECK_EQ(read.Find("Lowest")->AsReal(), doctest::Approx(1).epsilon(0.001));
	CHECK_EQ(read.Find("Highest")->AsReal(), doctest::Approx(9).epsilon(0.001));

	// A slope of 45 degrees up to +X, once it is twice as high.
	Do("Terrain.SetHeights",
		R"({"Entity": $1, "From": [-50, 0, -50], "To": [50, 0, 50], "Columns": 2, "Heights": [-50, 50, -50, 50]})",
		{entity});
	Do("Terrain.Paint", R"({"Entity": $1, "Points": [[0, 0, 0]], "Layer": 4, "Amount": 1})", {entity});
	const Json point = PointAt(entity, 0.3f, 0.6f);
	CHECK_EQ(point.Find("Height")->AsReal(), doctest::Approx(0.3).epsilon(0.002));
	CHECK_EQ(point.Find("Slope")->AsReal(), doctest::Approx(45).epsilon(0.001));
	CHECK_EQ(WriteJson(*point.Find("Normal"), JsonStyle::Compact), "[-0.707,0.707,0]");
	CHECK_EQ(point.Find("Layer")->AsInteger(), 4);
	CHECK_EQ(WriteJson(*point.Find("Shares"), JsonStyle::Compact), "[0,0,0,1]");

	const auto refusal = [&](std::string_view command, const std::string& arguments)
	{ return Refusal(command, R"({"Entity": $1, )" + arguments + "}", {entity}); };
	CHECK_EQ(refusal("Terrain.SetHeights", R"("From": [0, 0, 0], "To": [9, 0, 9], "Columns": 2, "Heights": [1, 2, 3])"),
		"Heights has 3 numbers, which do not make complete rows of 2");
	CHECK_EQ(refusal("Terrain.SetHeights", R"("From": [0, 0, 0], "To": [9, 5, 0], "Columns": 1, "Heights": [1])"),
		"From and To have to be opposite corners of a rectangle seen from above: both x and z have to differ");
	CHECK_EQ(refusal("Terrain.Read", R"("From": [0, 0, 0], "Columns": 3, "Rows": 2)"),
		"Heights needs all four of From, To, Columns and Rows");
	CHECK(refusal("Terrain.Read", R"("From": [0, 0, 0], "To": [9, 5, 0], "Columns": 1000, "Rows": 1000)")
			.starts_with("1000000 places are too many. At most 65536 can be read at once."));
}

TEST_CASE_FIXTURE(TerrainFixture, "Layers are filled by how steep and how high the land is")
{
	const std::string entity = MakeTerrain();
	CHECK_EQ(
		WriteJson(*Do("Terrain.Read", R"({"Entity": $1})", {entity}).Find("Shares"), JsonStyle::Compact), "[1,0,0,0]");
	Do("Terrain.SetHeights",
		R"({"Entity": $1, "From": [0, 0, -128], "To": [100, 0, 128], "Columns": 2, "Heights": [0, 100, 0, 100]})",
		{entity});
	Do("Terrain.FillLayer", R"({"Entity": $1, "Layer": 2, "SlopeFrom": 30})", {entity});
	CHECK_EQ(LastStep(), "Fill terrain layer");
	Do("Terrain.FillLayer", R"({"Entity": $1, "Layer": 4, "HeightFrom": 50, "HeightTo": 90})", {entity});
	CHECK_EQ(PointAt(entity, -50.5f, 0.5f).Find("Layer")->AsInteger(), 1);
	CHECK_EQ(PointAt(entity, 30.5f, 0.5f).Find("Layer")->AsInteger(), 2);
	CHECK_EQ(PointAt(entity, 70.5f, 0.5f).Find("Layer")->AsInteger(), 4);
	CHECK_EQ(PointAt(entity, 95.5f, 0.5f).Find("Layer")->AsInteger(), 2);
	const Json shares = *Do("Terrain.Read", R"({"Entity": $1})", {entity}).Find("Shares");
	double sum = 0;
	for (const Json& share : shares.AsArray())
		sum += share.AsReal();
	CHECK_EQ(sum, doctest::Approx(1).epsilon(0.002));
	// 40 of the 256 columns, half of the one at either side, and where it falls down at the end.
	CHECK_EQ(shares.AsArray()[3].AsReal(), doctest::Approx(42.0 / 256).epsilon(0.002));
}

TEST_CASE_FIXTURE(TerrainFixture, "All of a terrain is generated, smoothed and levelled in one step each")
{
	const std::string entity = MakeTerrain();
	Put(entity, {.Position = {0, 10, 0}});
	Do("Terrain.Generate", R"({"Entity": $1, "Seed": 4, "Height": 40, "Scale": 90})", {entity});
	const Ground hills = *GroundOf(entity);
	Json read = Do("Terrain.Read", R"({"Entity": $1})", {entity});
	CHECK_EQ(read.Find("Lowest")->AsReal(), 10); // The entity's height.
	CHECK_EQ(read.Find("Highest")->AsReal(), doctest::Approx(50));
	Do("Terrain.Smooth", R"({"Entity": $1, "Scale": 30})", {entity});
	CHECK_EQ(LastStep(), "Smooth whole terrain");
	read = Do("Terrain.Read", R"({"Entity": $1})", {entity});
	CHECK_LT(read.Find("Highest")->AsReal(), 49.9);
	Do("Terrain.Flatten", R"({"Entity": $1, "Height": 12})", {entity});
	CHECK_EQ(LastStep(), "Flatten whole terrain");
	CHECK_EQ(HeightAt(entity, 17, 3), 12);
	Run("Edit.Undo");
	Run("Edit.Undo");
	CHECK(GroundOf(entity)->HasSameBlocks(hills));
}

TEST_CASE_FIXTURE(TerrainFixture, "Heights come from a PNG with all of its sixteen bits")
{
	const std::string entity = MakeTerrain();
	Put(entity, {.Position = {0, 10, 0}, .Scale = {1, 2, 1}});
	// Up to the right and down, by steps that eight bits could not tell apart.
	const Heights at = [](int x, int y) { return static_cast<uint16_t>(x * 3 + y * 200); };
	REQUIRE(WriteFile(Temporary / "Heights.PNG", MakeGreyPng(385, 129, at)).IsOk());
	const std::string file = WriteJson(Json(PathToUtf8(Temporary / "Heights.PNG")));
	Do("Terrain.Paint", R"({"Entity": $1, "Points": [[0, 0, 0]], "Layer": 2})", {entity});
	const Ground before = *GroundOf(entity);
	const Json answer = Do("Terrain.Import",
		std::format(R"({{"Entity": $1, "File": {}, "Lowest": -20, "Highest": 111.07}})", file), {entity});
	CHECK_EQ(LastStep(), "Import heights");
	CHECK_EQ(WriteJson(*answer.Find("Cells"), JsonStyle::Compact), "[384,128]");
	CHECK_EQ(WriteJson(*answer.Find("Pixels"), JsonStyle::Compact), "[385,129]");
	CHECK_EQ(answer.Find("Bits")->AsInteger(), 16);
	// 131.07 metres for 65535: two millimetres each.
	CHECK_EQ(HeightAt(entity, -192, -64), doctest::Approx(-20));
	CHECK_EQ(HeightAt(entity, 192, -64), doctest::Approx(-20 + 384 * 3 * 0.002).epsilon(1e-4));
	CHECK_EQ(HeightAt(entity, -192, 64), doctest::Approx(-20 + 128 * 200 * 0.002).epsilon(1e-4));
	CHECK_EQ(HeightAt(entity, -191, -64), doctest::Approx(-20 + 3 * 0.002).epsilon(1e-4));
	CHECK_EQ(GroundOf(entity)->SharesIn({192, 64}), LayerShares{255, 0, 0, 0});
	Run("Edit.Undo");
	CHECK(GroundOf(entity)->HasSameBlocks(before));

	// Turned over, and stretched over the terrain as it is. Now there are more pixels than cells along X.
	Do("Terrain.Import",
		std::format(R"({{"Entity": $1, "File": {}, "Highest": 131.07, "FlipsZ": true, "Resizes": false}})", file),
		{entity});
	CHECK_EQ(GroundOf(entity)->Cells(), ivec2(256));
	CHECK(GroundOf(entity)->LayerBlocks() == before.LayerBlocks());
	CHECK_EQ(HeightAt(entity, -128, 128), doctest::Approx(0).epsilon(0.005));
	CHECK_EQ(HeightAt(entity, -128, -128), doctest::Approx(128 * 200 * 0.002).epsilon(0.005));
	CHECK_EQ(HeightAt(entity, -128, 0), doctest::Approx(64 * 200 * 0.002).epsilon(0.005));
	CHECK_EQ(HeightAt(entity, 128, 128), doctest::Approx(384 * 3 * 0.002).epsilon(0.005));

	// Eight bits are taken as well, and said.
	Image small(129, 129);
	for (uint32_t y = 0; y < small.Height; y++)
		for (uint32_t x = 0; x < small.Width; x++)
			std::fill_n(small.At(x, y), 4, static_cast<uint8_t>(x));
	REQUIRE(SavePng(Game / "Small.png", small).IsOk());
	const Json coarse =
		Do("Terrain.Import", R"({"Entity": $1, "File": "Small.png", "Highest": 255})", {entity}); // From the project.
	CHECK_EQ(coarse.Find("Bits")->AsInteger(), 8);
	CHECK_EQ(HeightAt(entity, -44, 5), doctest::Approx(20));
}

TEST_CASE_FIXTURE(TerrainFixture, "Heights come from the bare numbers of a RAW file")
{
	const std::string entity = MakeTerrain();
	const Heights at = [](int x, int y) { return static_cast<uint16_t>(x * 100 + y * 7); };
	REQUIRE(WriteFile(Game / "Square.r16", MakeRaw(129, 129, at, false)).IsOk());
	REQUIRE(WriteFile(Game / "Wide.raw", MakeRaw(256, 128, at, true)).IsOk());
	REQUIRE(WriteFile(Game / "Bytes.raw", std::vector<std::byte>(33 * 33)).IsOk());
	REQUIRE(WriteFile(Game / "Notes.txt", std::vector<std::byte>(2)).IsOk());
	Do("Terrain.Import", R"({"Entity": $1, "File": "Square.r16", "Highest": 655.35})", {entity});
	CHECK_EQ(GroundOf(entity)->Cells(), ivec2(128));
	CHECK_EQ(HeightAt(entity, -64, -64), doctest::Approx(0));
	CHECK_EQ(HeightAt(entity, 36, -54), doctest::Approx(100 + 0.7).epsilon(1e-4));

	// With one pixel less than there are corners it is stretched by as much.
	const Json wide = Do("Terrain.Import",
		R"({"Entity": $1, "File": "Wide.raw", "Highest": 655.35, "Width": 256, "IsBigEndian": true})", {entity});
	CHECK_EQ(WriteJson(*wide.Find("Cells"), JsonStyle::Compact), "[256,128]");
	CHECK_EQ(HeightAt(entity, 128, -64), doctest::Approx(255).epsilon(1e-4));
	CHECK_EQ(HeightAt(entity, 128, 64), doctest::Approx(255 + 127 * 0.07).epsilon(1e-4));

	const auto refuse = [&](const std::string& arguments)
	{ return Refusal("Terrain.Import", R"({"Entity": $1, )" + arguments + "}", {entity}); };
	const auto refusal = [&](const std::string& arguments)
	{
		const std::string said = refuse(arguments);
		return said.substr(said.find(": ") + 2); // Without the file.
	};
	CHECK(refusal(R"("File": "Wide.raw")").starts_with("has 65536 bytes, which are not 16-bit numbers in a square"));
	CHECK(refusal(R"("File": "Wide.raw", "Width": 100)")
			.ends_with(
				"in rows of 100. It may have 8 bits for each of 256 x 256 heights, which is too few for terrain"));
	CHECK(refusal(R"("File": "Bytes.raw")").find("8 bits for each of 33 x 33") != std::string::npos);
	CHECK(refusal(R"("File": "Notes.txt")")
			.starts_with("heights are read from a .png file, or from a .raw or .r16 file"));
	CHECK(refuse(R"("File": "None.png")").find("None.png: ") != std::string::npos);
	Do("Component.Set", R"({"Entities": [$1], "Component": "Terrain", "Values": {"Spacing": 100}})", {entity});
	REQUIRE(WriteFile(Game / "Long.raw", MakeRaw(385, 2, at, false)).IsOk());
	CHECK_EQ(refuse(R"("File": "Long.raw", "Width": 385)"),
		"384 x 128 cells of 100 m are 38400 m on a side, but the "
		"maximum is 32768. Use a smaller Spacing, or set Resizes to false");
}

TEST_CASE_FIXTURE(TerrainFixture, "A picture of another size keeps the middle of the land where it is")
{
	const std::string entity = MakeTerrain();
	Do("Terrain.Resize", R"({"Entity": $1, "East": 512, "South": 128})", {entity});
	const auto middle = [&]
	{
		const Json read = Do("Terrain.Read", R"({"Entity": $1})", {entity});
		const Json::Array& place = read.Find("Middle")->AsArray();
		return vec2(place[0].AsReal(), place[2].AsReal());
	};
	REQUIRE_EQ(middle(), vec2(256, 64));
	const Heights rising = [](int x, int) { return static_cast<uint16_t>(x); };
	REQUIRE(WriteFile(Game / "Square.r16", MakeRaw(129, 129, rising, false)).IsOk());
	Do("Terrain.Import", R"({"Entity": $1, "File": "Square.r16"})", {entity});
	CHECK_EQ(GroundOf(entity)->Cells(), ivec2(128));
	CHECK_EQ(middle(), vec2(256, 64));
}

TEST_CASE("A picture that is larger than a terrain can be keeps its form")
{
	const auto cells = [](uint32_t width, uint32_t height)
	{ return CellsFor(GreyImage{.Width = width, .Height = height}); };
	CHECK_EQ(cells(4097, 2049), ivec2(4096, 2048));
	CHECK_EQ(cells(8192, 4096), ivec2(4096, 2048));
	CHECK_EQ(cells(4096, 16384), ivec2(1024, 4096));
	CHECK_EQ(cells(5000, 3000), ivec2(4096, 2432)); // 2457 of 4096, and that is 19.2 times 128.
	CHECK_EQ(cells(16384, 16384), ivec2(4096));
	CHECK_EQ(cells(16384, 2), ivec2(4096, 128));
	// Smaller ones: as many as they have, rounded.
	CHECK_EQ(cells(192, 193), ivec2(128, 256));
	CHECK_EQ(cells(1000, 2), ivec2(1024, 128));
}

TEST_CASE_FIXTURE(TerrainFixture, "A ground gets no larger than what fits into every terrain that shows it")
{
	const std::string entity = MakeTerrain(), ground = Get<Terrain>(entity).TerrainData.ToText();
	Do("Terrain.Create", R"({"IsSolid": false, "Name": "Copy", "Spacing": 100, "TerrainData": $1})", {ground});
	REQUIRE(WriteFile(Game / "Long.raw", MakeRaw(
											 385, 2, [](int x, int) { return static_cast<uint16_t>(x); }, false))
			.IsOk());
	const std::string file = R"("File": "Long.raw", "Width": 385)";
	CHECK_EQ(Refusal("Terrain.Import", R"({"Entity": $1, )" + file + "}", {entity}),
		"\"Copy\" uses the same terrain file: 384 x 128 cells of 100 m are 38400 m on a side, but the maximum is "
		"32768. Use a "
		"smaller Spacing, or set Resizes to false");
	CHECK_EQ(Refusal("Terrain.Resize", R"({"Entity": $1, "East": 128})", {entity}),
		"\"Copy\" uses the same terrain file: 384 x 256 cells of 100 m are 38400 m on a side, but the maximum is "
		"32768");
	CHECK_EQ(GroundOf(entity)->Cells(), ivec2(256));
	// As large as it is, it fits.
	CHECK(
		Do("Terrain.Import", R"({"Entity": $1, "Resizes": false, )" + file + "}", {entity}).Find("Changed")->AsBool());
}

TEST_CASE_FIXTURE(TerrainFixture, "The land stays where it is when a terrain gets larger or smaller")
{
	const std::string entity = MakeTerrain(R"(, "Spacing": 0.5)");
	Put(entity, {.Position = {100, 5, -20}, .Rotation = FromEulerDegrees({0, 30, 0}), .Scale = {2, 1, 2}});
	const std::string copy = MakeTerrain(); // Another one with the same ground.
	Do("Component.Set", R"({"Entities": [$1], "Component": "Terrain", "Values": {"TerrainData": $2}})",
		{copy, Get<Terrain>(entity).TerrainData.ToText()});
	Do("Terrain.Generate", R"({"Entity": $1, "Height": 30, "Scale": 80})", {entity});
	Do("Terrain.FillLayer", R"({"Entity": $1, "Layer": 3, "SlopeFrom": 25})", {entity});

	const Ground before = *GroundOf(entity);
	const World& world = Editor->Scene();
	const mat4 where = WorldMatrix(world, Find(entity));
	const std::string text = Text();
	std::vector<vec3> places; // On what is left of it afterwards.
	std::vector<Json> points, copyPoints;
	for (const vec3 local : {vec3(-60.2f, 0, 5.1f), vec3(12.3f, 0, 33.1f), vec3(50.2f, 0, 60.1f), vec3(0.25f, 0, 1.6f)})
	{
		places.push_back(vec3(where * vec4(local, 1)));
		points.push_back(PointAt(entity, places.back().x, places.back().z));
		copyPoints.push_back(PointAt(copy, local.x * 2, local.z * 2));
	}
	const size_t steps = StepCount();
	const Json answer = Do("Terrain.Resize", R"({"Entity": $1, "West": 256, "North": -128})", {entity});
	CHECK_EQ(LastStep(), "Resize terrain");
	CHECK_EQ(StepCount(), steps + 1);
	CHECK_EQ(WriteJson(*answer.Find("Cells"), JsonStyle::Compact), "[512,128]");
	for (size_t i = 0; i < places.size(); i++)
	{
		const Json now = PointAt(entity, places[i].x, places[i].z);
		CHECK_EQ(now.Find("Height")->AsReal(), doctest::Approx(points[i].Find("Height")->AsReal()).epsilon(0.005));
		CHECK_EQ(now.Find("Layer")->AsInteger(), points[i].Find("Layer")->AsInteger());
	}
	const Json other = PointAt(copy, 24.6f, 66.2f);
	CHECK_EQ(other.Find("Height")->AsReal(), doctest::Approx(copyPoints[1].Find("Height")->AsReal()).epsilon(0.005));
	const Ground after = *GroundOf(entity);
	CHECK(after.HeightBlocks()[2] == before.HeightBlocks()[2]); // Not even other blocks.
	CHECK(after.LayerBlocks()[3] == before.LayerBlocks()[3]);
	CHECK_EQ(after.CornerAt({0, 70}), before.CornerAt({0, 198})); // What is new goes on from the edge.
	CHECK_FALSE(after.FindSeam());
	// Nothing in the scene is another now, so whichever of the two files is saved without the other, they fit.
	CHECK_EQ(Text(), text);
	CHECK_EQ(after.Origin(), ivec2(128 + 256, 0));
	const Json read = Do("Terrain.Read", R"({"Entity": $1})", {entity}); // Else nobody would know where the land is.
	const vec3 wanted(where * vec4(-128 * 0.5f, 0, 64 * 0.5f, 1));
	CHECK_EQ(read.Find("Middle")->AsArray()[0].AsReal(), doctest::Approx(wanted.x).epsilon(0.0001));
	CHECK_EQ(read.Find("Middle")->AsArray()[2].AsReal(), doctest::Approx(wanted.z).epsilon(0.0001));

	Run("Edit.Undo");
	CHECK_EQ(Text(), text);
	CHECK(GroundOf(entity)->HasSameBlocks(before));

	const auto refusal = [&](const std::string& arguments)
	{ return Refusal("Terrain.Resize", R"({"Entity": $1, )" + arguments + "}", {entity}); };
	CHECK_EQ(refusal(R"("West": -100)"), "West has to be a multiple of 128, such as -128 or 0, not -100");
	const std::string bounds =
		"the terrain has 256 x 256 cells, and would then have less than 128 or more than 4096 on one side";
	CHECK_EQ(refusal(R"("West": -128, "East": -128)"), bounds);
	CHECK_EQ(refusal(R"("South": 3968)"), bounds);
	CHECK_EQ(refusal(R"("South": 2147483520, "North": 2147483520)"), bounds);
	CHECK_EQ(refusal(R"("West": 512, "East": -256)"), "nothing of the old terrain would be left");
	const auto farAway = std::make_shared<const Ground>(before.WithOrigin({Ground::FarthestOrigin - 100, 0}));
	Editor->Assets().Kept<GroundBook>().Put(Get<Terrain>(entity).TerrainData, farAway);
	CHECK_EQ(refusal(R"("West": 128)"), "the terrain would start more than 1000000 cells away from its entity");
}

TEST_CASE_FIXTURE(TerrainFixture, "Things are put on the ground, and turned with it if asked for")
{
	const std::string entity = MakeTerrain();
	Do("Terrain.Flatten", R"({"Entity": $1, "Height": 5})", {entity});
	const std::string high = Create("High"), low = Create("Low"), child = Create("Child", low);
	Put(high, {.Position = {10, 50, 3}, .Rotation = FromEulerDegrees({0, 30, 0})});
	Put(low, {.Position = {-7, -90, 2}, .Rotation = FromEulerDegrees({0, 90, 0}), .Scale = {2, 2, 2}});
	Put(child, {.Position = {1, 2, 3}});
	const auto placeOf = [&](const std::string& id) { return vec3(WorldMatrix(Editor->Scene(), Find(id))[3]); };
	const vec3 childBefore = placeOf(child);
	Do("Entity.PlaceOnGround", R"({"Entities": [$1, $2, $3], "Offset": 0.5})", {child, high, low});
	CHECK_EQ(LastStep(), "Snap to terrain");
	CHECK_LT(glm::length(placeOf(high) - vec3(10, 5.5f, 3)), 1e-4f);
	CHECK_LT(glm::length(placeOf(low) - vec3(-7, 5.5f, 2)), 1e-4f);
	CHECK_LT(glm::length(placeOf(child) - vec3(childBefore.x, 5.5f, childBefore.z)), 1e-4f);
	CHECK_LT(glm::length(Get<Transform>(high).Rotation - FromEulerDegrees({0, 30, 0})), 1e-6f);

	// Up to +X by as much as it goes there.
	Do("Terrain.SetHeights",
		R"({"Entity": $1, "From": [-50, 0, -50], "To": [50, 0, 50], "Columns": 2, "Heights": [-50, 50, -50, 50]})",
		{entity});
	Do("Entity.PlaceOnGround", R"({"Entities": [$1, $2], "Offset": 1, "Aligns": true})", {high, low});
	const float half = std::sqrt(0.5f);
	const vec3 up(-half, half, 0);
	CHECK_LT(glm::length(placeOf(high) - (vec3(10, 10, 3) + up)), 1e-3f);
	for (const std::string& id : {high, low})
	{
		const quat rotation = Get<Transform>(id).Rotation;
		CHECK_LT(glm::length(rotation * vec3(0, 1, 0) - up), 1e-4f);
	}
	CHECK_EQ(Get<Transform>(low).Scale, vec3(2));

	// Of two terrains above each other the nearer one.
	const std::string roof = MakeTerrain(R"(, "Position": [0, 40, 0])");
	Put(high, {.Position = {-30, 38, 0}});
	Do("Entity.PlaceOnGround", R"({"Entities": [$1]})", {high});
	CHECK_EQ(placeOf(high).y, doctest::Approx(40));
	Put(high, {.Position = {-30, -20, 0}});
	Do("Entity.PlaceOnGround", R"({"Entities": [$1]})", {high});
	CHECK_EQ(placeOf(high).y, doctest::Approx(-30));
	Put(high, {.Position = {300, 0, 0}});
	CHECK_EQ(Refusal("Entity.PlaceOnGround", R"({"Entities": [$1]})", {high}),
		"there is no terrain below or above \"High\"");
	// One terrain on the other, but not on itself.
	Do("Entity.PlaceOnGround", R"({"Entities": [$1]})", {roof});
	CHECK_EQ(placeOf(roof).y, doctest::Approx(0).epsilon(1e-3));
	Do("Entity.Delete", R"({"Entities": [$1]})", {entity});
	CHECK_EQ(Refusal("Entity.PlaceOnGround", R"({"Entities": [$1]})", {roof}),
		"there is no terrain below or above \"Terrain\"");
}

TEST_CASE_FIXTURE(TerrainFixture, "Mirrored and stretched things are turned no more than the ground asks for")
{
	const std::string entity = MakeTerrain(), thing = Create("Thing"), parent = Create("Parent"),
					  child = Create("Child", parent);
	const auto matrixOf = [&](const std::string& id) { return WorldMatrix(Editor->Scene(), Find(id)); };
	const auto place = [&](const Transform& terrain, vec3 scale)
	{
		Put(entity, terrain);
		Put(thing, {.Position = {10, 4, 3}, .Rotation = FromEulerDegrees({0, 30, 0}), .Scale = scale});
		Put(parent, {.Position = {-9, 2, 5}, .Rotation = FromEulerDegrees({0, -70, 0}), .Scale = scale});
		Put(child, {.Position = {1, 6, 2}, .Rotation = FromEulerDegrees({0, 20, 0}), .Scale = {1, 1, -1}});
		const std::vector<mat4> before{matrixOf(thing), matrixOf(child)};
		Do("Entity.PlaceOnGround", R"({"Entities": [$1, $2], "Aligns": true})", {thing, child});
		return before;
	};

	// They stand upright on level ground already: nothing changes but how high they are.
	for (const vec3 scale : {vec3(1, 1, -1), vec3(-1, 1, 1), vec3(-2, 3, -1)})
	{
		INFO("scale ", scale.x, " ", scale.y, " ", scale.z);
		std::vector<mat4> wanted = place({.Position = {0, 7, 0}}, scale);
		const mat4 now[] = {matrixOf(thing), matrixOf(child)};
		for (size_t i = 0; i < wanted.size(); i++)
		{
			wanted[i][3].y = 7;
			for (int column = 0; column < 4; column++)
				CHECK_LT(glm::length(now[i][column] - wanted[i][column]), 1e-4f);
		}
	}

	// Going up to +X by as much. What was upside down stands on its feet afterwards.
	const float half = std::sqrt(0.5f);
	const vec3 up(-half, half, 0);
	for (const vec3 scale : {vec3(1, 1, -1), vec3(-1, 1, 1), vec3(-2, 3, -1), vec3(1, -1, 1)})
	{
		INFO("scale ", scale.x, " ", scale.y, " ", scale.z);
		const std::vector<mat4> before = place({.Rotation = FromEulerDegrees({0, 0, 45})}, scale);
		const mat4 now[] = {matrixOf(thing), matrixOf(child)};
		for (size_t i = 0; i < before.size(); i++)
		{
			CHECK_LT(glm::length(glm::normalize(vec3(now[i][1])) - up), 1e-4f);
			CHECK_LT(glm::length(vec3(now[i][3]) - vec3(before[i][3].x, before[i][3].x, before[i][3].z)), 1e-3f);
			CHECK_EQ(glm::determinant(mat3(now[i])), doctest::Approx(glm::determinant(mat3(before[i]))).epsilon(1e-3));
		}
	}
}

TEST_CASE_FIXTURE(TerrainFixture, "Ground that is replaced is not overwritten with what replaces it")
{
	const std::string one = MakeTerrain(R"(, "Path": "One.terrain")"),
					  other = MakeTerrain(R"(, "Path": "Other.terrain")");
	const auto dataOf = [&](const std::string& entity) { return Get<Terrain>(entity).TerrainData; };
	const char* const raise = R"({"Entity": $1, "Tool": "Raise", "Points": [[0, 0, 0]]})";
	Run("Project.Save");
	Do("Asset.Replace", R"({"Assets": [$1], "By": $2})", {dataOf(one).ToText(), dataOf(other).ToText()});
	CHECK_EQ(Refusal("Terrain.Sculpt", raise, {one}),
		"'One' is replaced by 'Other.terrain' and cannot be changed. Change that one, or remove the replacement");
	// What becomes of that one is seen wherever the first one is.
	const double before = HeightAt(one, 0, 0);
	Do("Terrain.Sculpt", raise, {other});
	CHECK_GT(HeightAt(one, 0, 0), before);
	CHECK_EQ(GroundOf(one), GroundOf(other));
	Run("Edit.Undo");
	CHECK_EQ(HeightAt(one, 0, 0), before);
	Run("Edit.Redo");
	CHECK_GT(HeightAt(one, 0, 0), before);
	Do("Asset.Replace", R"({"Assets": [$1]})", {dataOf(one).ToText()});
	CHECK_EQ(HeightAt(one, 0, 0), before);
	Do("Terrain.Sculpt", raise, {one});
}

TEST_CASE_FIXTURE(TerrainFixture, "Ground that is replaced right after it was changed keeps the change")
{
	const std::string one = MakeTerrain(R"(, "Path": "One.terrain")"),
					  other = MakeTerrain(R"(, "Path": "Other.terrain")");
	const std::string id = Get<Terrain>(one).TerrainData.ToText(), by = Get<Terrain>(other).TerrainData.ToText();
	const char* const raise = R"({"Entity": $1, "Tool": "Raise", "Points": [[0, 0, 0]]})";
	const double before = HeightAt(one, 0, 0);
	const uint64_t last = Log::LastNumber();
	const auto problems = [&]
	{
		std::string all;
		for (const LogEntry& entry : Log::ReadAfter(last))
			if (entry.Level >= LogLevel::Warning)
				all += entry.Message + "\n";
		return all;
	};
	Do("Terrain.Sculpt", raise, {one}); // Not written yet.
	const double after = HeightAt(one, 0, 0);
	REQUIRE_GT(after, before);
	Do("Asset.Replace", R"({"Assets": [$1], "By": $2})", {id, by});
	CHECK_EQ(HeightAt(one, 0, 0), before);
	Do("Asset.Replace", R"({"Assets": [$1]})", {id});
	CHECK_EQ(HeightAt(one, 0, 0), after);
	for (int i = 0; i < 3; i++)
		Run("Edit.Undo");
	CHECK_EQ(HeightAt(one, 0, 0), before);
	CHECK_EQ(problems(), "");

	// Both in one step, in whichever order.
	Run("Edit.BeginGroup", R"({"Label": "Both"})");
	Do("Terrain.Sculpt", raise, {one});
	Do("Asset.Replace", R"({"Assets": [$1], "By": $2})", {id, by});
	Run("Edit.EndGroup");
	Run("Edit.BeginGroup", R"({"Label": "Back"})");
	Do("Asset.Replace", R"({"Assets": [$1]})", {id});
	Do("Terrain.Sculpt", raise, {one});
	Run("Edit.EndGroup");
	const double twice = HeightAt(one, 0, 0);
	CHECK_GT(twice, after);
	for (int i = 0; i < 2; i++)
	{
		CAPTURE(i);
		Run("Edit.Undo");
		Run("Edit.Undo");
		CHECK_EQ(HeightAt(one, 0, 0), before);
		Run("Edit.Redo");
		Run("Edit.Redo");
		CHECK_EQ(HeightAt(one, 0, 0), twice);
	}
	CHECK_EQ(problems(), "");
}

TEST_SUITE_END();
