#include "Editor/Automation/McpServer.h"
#include "Editor/PluginFault.h"
#include "Editor/SessionFixture.h"

#include "Engine/Animation/Animator.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Interface/Font.h"
#include "Engine/Interface/InterfaceComponents.h"
#include "Engine/Particles/ParticleEffect.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/PluginApi/Key.h"
#include "Engine/PluginApi/NetworkAccess.h"
#include "Engine/Render/BakedLight.h"
#include "Engine/Render/Cloud.h"
#include "Engine/Render/GlobalIllumination.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/ShaderGraph/ShaderGraph.h"
#include "Engine/Terrain/GroundFile.h"
#include "Engine/Terrain/Terrain.h"
#include "Engine/World/Transform.h"
#include "TemporaryFolder.h"
#include "Unit/SoundMaker.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

using namespace Engine;
using namespace Engine::Editor;
using Tests::SetFault;
using Tests::TemporaryFolder;

TEST_SUITE_BEGIN("Plugins");

namespace
{

const std::string s_Buoys = "example.buoys", s_Faulty = "example.faulty";

bool Contains(const std::string& text, std::string_view part)
{
	return text.find(part) != std::string::npos;
}

struct Folders
{
	TemporaryFolder Temporary;
	std::filesystem::path Project = Temporary / "Project", User = Temporary / "User";
};

struct PluginFixture : Folders, SessionFixture
{
	PluginFixture()
		: SessionFixture(MakeEngineSystems(), {.Places = {PathFromUtf8(TEST_PLUGINS)}, .User = User})
	{
		SetFault("");
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Project)}})));
	}
	~PluginFixture() { SetFault(""); }

	Json Use(const std::string& plugin, bool isUsed = true)
	{
		return Run("Plugin.Use", WriteJson(Json::MakeObject({{"Plugin", plugin}, {"IsUsed", isUsed}})));
	}
	Json Reload(const std::string& plugin)
	{
		return Run("Plugin.Reload", WriteJson(Json::MakeObject({{"Plugin", plugin}})));
	}
	PluginStatus StatusOf(const std::string& id) const
	{
		const std::vector<PluginStatus> all = Editor->Plugins().List();
		const auto found = std::ranges::find(all, id, &PluginStatus::Id);
		return found == all.end() ? PluginStatus() : *found;
	}
	bool IsActive(const std::string& id) const { return StatusOf(id).IsActive; }
	AssetId FindAsset(std::string_view kind, std::string_view name) const
	{
		for (const AssetEntry* entry : Editor->Assets().All())
			if (entry->Kind == kind && entry->Name == name)
				return entry->Id;
		return {};
	}
	// Until a line of the log since `after` contains the text.
	bool WaitForLog(uint64_t after, std::string_view text)
	{
		for (int i = 0; i < 500; i++)
		{
			Editor->Poll();
			for (const LogEntry& entry : Log::ReadAfter(after))
				if (Contains(entry.Message, text))
					return true;
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
		return false;
	}
	size_t CountCopies() const
	{
		std::error_code none;
		size_t count = 0;
		for (const auto& entry : std::filesystem::directory_iterator(User / "PluginModules", none))
			count += entry.is_directory();
		return count;
	}
};

void WriteManifest(const std::filesystem::path& folder, const std::string& content)
{
	REQUIRE(WriteTextFile(
		folder / "Plugin.json", R"({"format": 1, "kind": "Plugin", "version": 1, "plugin": {)" + content + "}}"));
}

// Of a component type in the text of a scene.
void SetVersion(std::string& scene, const std::string& type, const std::string& from, const std::string& to)
{
	const std::string before = "\"" + type + "\": " + from;
	const size_t at = scene.find(before);
	REQUIRE_NE(at, std::string::npos);
	scene.replace(at, before.size(), "\"" + type + "\": " + to);
}

} // namespace

TEST_CASE("A manifest says what is wrong with it")
{
	const TemporaryFolder folder;
	const auto problemOf = [&](const std::string& content)
	{
		WriteManifest(folder.Path(), content);
		const Result<PluginManifest> manifest = LoadPluginManifest(folder.Path());
		return manifest ? "none" : manifest.GetError().Describe();
	};
	const std::string rest = R"(, "Name": "A", "Version": "1.0", "EngineApi": "1.0", "Runtime": "A.Runtime")";
	CHECK_EQ(problemOf(R"("Id": "example.a-1")" + rest), "none");
	for (const char* id : {"example", "Example.a", ".a", "a.", "a..b", "a.1b", "a.b-", "a/b.c", "a.b c",
			 "example.much-too-long-to-be-part-of-every-name"})
		CHECK_MESSAGE(
			Contains(problemOf("\"Id\": \"" + std::string(id) + "\"" + rest), "is not a valid id for a plugin"), id);
	CHECK(Contains(problemOf(R"("Id": "a.b", "Name": "A", "Version": "1.x", "EngineApi": "1.0", "Runtime": "A")"),
		"numbers separated by dots"));
	CHECK(Contains(problemOf(R"("Id": "a.b", "Name": "A", "Version": "1.0", "EngineApi": "1.0")"), "nothing to load"));
	CHECK(Contains(problemOf(R"("Id": "a.b", "Name": "A", "Version": "1.0", "EngineApi": "1.0", "Runtime": "../A")"),
		"not paths"));
	CHECK(Contains(problemOf(R"("Name": "A")"), "Id"));
	REQUIRE(WriteTextFile(folder / "Plugin.json", R"({"kind": "Project"})"));
	CHECK(Contains(LoadPluginManifest(folder.Path()).GetError().Describe(), "this is not a plugin file"));
}

TEST_CASE("Versions are compared number by number")
{
	CHECK_EQ(CompareVersions("1.10", "1.9"), 1);
	CHECK_EQ(CompareVersions("1.2", "1.2.0"), 0);
	CHECK_EQ(CompareVersions("0.9.9", "1.0"), -1);
	CHECK_EQ(MajorVersion("12.3"), 12);
}

TEST_CASE("Plugins are found in folders, the first of an id counts")
{
	const TemporaryFolder folder;
	const auto add = [&](const char* place, const char* id)
	{
		WriteManifest(folder / place,
			"\"Id\": \"" + std::string(id) + R"(", "Name": "A", "Version": "1.0", "EngineApi": "1.0", "Runtime": "A")");
	};
	add("One/B", "a.b");
	add("One/A", "a.a");
	add("Two", "a.a");
	add("Three", "a.c");
	REQUIRE(WriteTextFile(folder / "One/Broken/Plugin.json", "{"));
	REQUIRE(WriteTextFile(folder / "One/Else/Readme.md", "no plugin"));
	std::vector<Error> problems;
	const std::vector<FoundPlugin> found =
		FindPlugins({folder / "One", folder / "Two", folder / "Three", folder / "Three", folder / "Missing"}, problems);
	std::string ids;
	for (const FoundPlugin& plugin : found)
		ids += plugin.Manifest.Id + " ";
	CHECK_EQ(ids, "a.a a.b a.c ");
	REQUIRE_EQ(problems.size(), 2);
	CHECK(Contains(problems[0].Describe(), "Broken"));
	CHECK(Contains(problems[1].Describe(), "a.a is ignored"));
}

TEST_CASE("A module that does not fit is refused before any of its C++ types is used")
{
	const PluginStamp good{
		sizeof(PluginStamp), s_PluginMagic, s_PluginApiMajor, s_PluginApiMinor, s_PluginBuild, ENGINE_PLUGIN_KEY};
	CHECK(CheckPluginStamp(&good));
	const auto problemOf = [&](auto change)
	{
		PluginStamp stamp = good;
		change(stamp);
		const Result<void> result = CheckPluginStamp(&stamp);
		return result ? "none" : result.GetError().Message;
	};
	CHECK(Contains(CheckPluginStamp(nullptr).GetError().Message, "not a plugin module"));
	CHECK(Contains(problemOf([](PluginStamp& stamp) { stamp.StructSize++; }), "not a plugin module"));
	CHECK(Contains(problemOf([](PluginStamp& stamp) { stamp.Magic = 1; }), "not a plugin module"));
	CHECK(Contains(problemOf([](PluginStamp& stamp) { stamp.ApiMajor++; }), "version 2.0 of the plugin interface"));
	CHECK(Contains(problemOf([](PluginStamp& stamp) { stamp.ApiMinor++; }), "version 1.1 of the plugin interface"));
	CHECK(Contains(problemOf([](PluginStamp& stamp) { stamp.Build = "gcc 2"; }), "built with gcc 2"));
	CHECK(Contains(problemOf([](PluginStamp& stamp) { stamp.Key = "0"; }), "headers of another version"));
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin from another compiler is refused and the project opens")
{
	const Json answer = Use("example.stranger");
	CHECK(Contains(WriteJson(answer), "built with another compiler"));
	CHECK_FALSE(IsActive("example.stranger"));
	CHECK(Contains(StatusOf("example.stranger").Problem, "built with another compiler"));
	CHECK(Contains(WriteJson(Run("Plugin.List")), "\"Failed\""));
	Run("Project.Save");
	CHECK(Contains(
		WriteJson(Run("Project.Open", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Project)}})))), "compiler"));
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin adds one of everything")
{
	const uint64_t log = Log::LastNumber();
	CHECK_EQ(WriteJson(Use(s_Buoys), JsonStyle::Compact), "{}");
	REQUIRE(IsActive(s_Buoys));
	CHECK(WaitForLog(log, "hello"));
	CHECK(WaitForLog(log, "the sum is 5050"));

	// Commands, which use its components, the engine's and an asset from its provider.
	const Json row = Run("example.buoys/PlaceRow", R"({"Count": 2, "Distance": 3})");
	const std::string first = row.Find("Entities")->AsArray()[0].AsString();
	const std::string second = row.Find("Entities")->AsArray()[1].AsString();
	CHECK_EQ(Tree(), "Buoy 1 Buoy 2");
	CHECK_EQ(Get<Transform>(second).Position.x, 3);
	CHECK_EQ(Run("example.buoys/Count").Find("Count")->AsInteger(), 2);
	const Json made = Run("Asset.Create", R"({"Path": "Fast.wave"})");
	const std::string wave = made.Find("Asset")->AsString();
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Seconds": 1}})", {wave}));
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "example.buoys/Buoy", "Values": {"Height": 2, "Wave": $2}})",
			{second, wave}));
	CHECK(Contains(
		FailureOf("Component.Set",
			With(R"({"Entities": [$1], "Component": "example.buoys/Buoy", "Values": {"Height": 20}})", {first})),
		"10"));

	// The system: a quarter of a wave later one is on its crest, the other, whose wave is faster, down again.
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "SpriteRenderer"})", {first}));
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "TileMap"})", {first}));
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "Text"})", {first}));
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "ParticleSource"})", {first}));
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "GlobalIllumination"})", {first}));
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "Animator"})", {first}));
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step", R"({"Frames": 60})");
	const auto heightOf = [&](const std::string& id)
	{ return Editor->Shown().TryGet<Transform>(Editor->Shown().Find(*EntityId::Parse(id)))->Position.y; };
	CHECK_EQ(heightOf(first), doctest::Approx(0.5));
	CHECK_EQ(heightOf(second), doctest::Approx(0).epsilon(0.001));
	Run("Play.Step", R"({"Frames": 30})");
	const Entity flat = Editor->Shown().Find(*EntityId::Parse(first));
	CHECK(Editor->Shown().TryGet<SpriteRenderer>(flat)->IsFlippedX);
	const TileMap& marks = *Editor->Shown().TryGet<TileMap>(flat);
	CHECK_EQ(marks.At({1, 0}), 3);
	CHECK_EQ(marks.At({2, 0}), Tile::Nothing);
	CHECK_EQ(Editor->Shown().TryGet<Label>(flat)->Text, "0.4 waves");
	const ParticleSource& spray = *Editor->Shown().TryGet<ParticleSource>(flat);
	REQUIRE_EQ(spray.Parameters.size(), 1);
	CHECK_EQ(spray.Parameters[0].X, doctest::Approx(std::sqrt(0.5)));
	CHECK_EQ(Editor->Shown().TryGet<GlobalIllumination>(flat)->Intensity, doctest::Approx(std::sqrt(0.5)));
	// It has sampled a clip.
	const std::vector<mat4>& joints = Editor->Shown().TryGet<Animator>(flat)->Held;
	REQUIRE_EQ(joints.size(), 1);
	CHECK_EQ(joints[0][3].x, doctest::Approx(std::sqrt(0.5)));
	// Its mesh is lower and wider for the moment, in the game only.
	const MeshRenderer& squeezedCone = *Editor->Shown().TryGet<MeshRenderer>(flat);
	const std::shared_ptr<const Mesh> plain = *Editor->Assets().Load<Mesh>(squeezedCone.Mesh);
	REQUIRE_EQ(squeezedCone.Shape.Positions.size(), plain->Positions.size());
	CHECK_EQ(squeezedCone.Shape.Normals.size(), plain->Positions.size());
	const float squeezed = 0.3f * std::sqrt(0.5f);
	const RenderScene seen = GatherScene(Editor->Shown(), Editor->Animations());
	const auto drawn = std::ranges::find(seen.Things, flat, &RenderThing::Source);
	REQUIRE_NE(drawn, seen.Things.end());
	CHECK(HasShape(*drawn, plain->Positions.size()));
	CHECK_EQ(drawn->ShapeBox.Max.y, doctest::Approx(plain->Box.Max.y * (1 - squeezed)));
	CHECK_EQ(drawn->ShapeBox.Max.x, doctest::Approx(plain->Box.Max.x * (1 + squeezed)));
	Run("Play.Stop");
	CHECK(Editor->Shown().TryGet<MeshRenderer>(Editor->Shown().Find(*EntityId::Parse(first)))->Shape.Positions.empty());
	CHECK_EQ(Get<Transform>(first).Position.y, 0);

	// It asks what touches its buoys, and pushes that.
	const std::string thrown = Run("Entity.Create", R"({"Name": "Ball", "Components": {"RigidBody": {},
		"Collider": {"Shape": "Sphere"}, "Transform": {"Position": [0, 2, 0]}}})")
								   .Find("Entity")
								   ->AsString();
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "Collider"})", {first}));
	Run("Play.Start", R"({"Paused": true})");
	const auto highestLater = [&]
	{
		float highest = 0;
		for (int i = 0; i < 20; i++)
		{
			Run("Play.Step", R"({"Frames": 3})");
			highest = i < 13 ? 0 : std::max(highest, heightOf(thrown)); // It has fallen by then.
		}
		return highest;
	};
	CHECK_GT(highestLater(), 1.5f);
	Run("Play.Stop");
	Run("Edit.Undo");
	Run("Play.Start", R"({"Paused": true})");
	CHECK_LT(highestLater(), 0.5f); // Nothing is solid under it.
	Run("Play.Stop");
	Run("Edit.Undo");

	// It is told which joint broke, and lets that buoy rise.
	const std::string torn = Run("Entity.Create", R"({"Name": "Torn", "Components": {"RigidBody": {}, "Collider": {},
		"Joint": {"Kind": "Fixed", "BreakForce": 5}, "example.buoys/Buoy": {"Height": 0},
		"Transform": {"Position": [9, 5, 0]}}})")
								 .Find("Entity")
								 ->AsString();
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step", R"({"Frames": 60})");
	CHECK_GT(heightOf(torn), 7);
	Run("Play.Stop");
	Run("Edit.Undo");

	// It finds the ground below its buoys, digs in it and paints it, and the ground's file knows nothing of it.
	REQUIRE(SaveGroundFile(Project / "Land.terrain", Ground({1, 1}, 1)));
	Run("Asset.Refresh");
	const AssetId ground = FindAsset("Terrain", "Land");
	REQUIRE(ground);
	const std::string land = Run("Entity.Create",
		With(
			R"({"Name": "Land", "Components": {"Terrain": {"TerrainData": $1}, "Transform": {"Position": [0, -1, 0]}}})",
			{ground.ToText()}))
								 .Find("Entity")
								 ->AsString();
	const auto landNow = [&]
	{
		const World& shown = Editor->Shown();
		const Entity entity = shown.Find(*EntityId::Parse(land));
		const std::optional<PlacedGround> placed =
			PlaceGround(*shown.TryGet<Terrain>(entity), Editor->Assets(), WorldMatrix(shown, entity));
		REQUIRE(placed);
		return *placed;
	};
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step", R"({"Frames": 60})");
	const PlacedGround washed = landNow();
	CHECK_LT(washed.PlaceAt({0, 0, 0})->y, -0.099f); // Two buoys are near it, and the second is 3 m away.
	CHECK_GT(washed.PlaceAt({0, 0, 0})->y, -0.201f);
	CHECK_EQ(washed.PlaceAt({30, 0, 0})->y, 0);
	CHECK_EQ(StrongestLayer(*washed.SharesAt({0, 0, 0})), 3);
	CHECK_EQ(StrongestLayer(*washed.SharesAt({30, 0, 0})), 0);
	Run("Play.Stop");
	CHECK_EQ(landNow().PlaceAt({0, 0, 0})->y, 0);
	CHECK(*Editor->Assets().Kept<GroundBook>().Find(ground) == Ground({1, 1}, 1));
	Run("Edit.Undo");

	// The provider, whose assets cannot be changed but copied by nobody else either.
	const AssetId cone = FindAsset("Mesh", "With 4 sides");
	REQUIRE(cone);
	CHECK_EQ(cone, ProvidedId(s_Buoys, "Cones", "Mesh", "4"));
	const Result<std::shared_ptr<const Mesh>> mesh = Editor->Assets().Load<Mesh>(cone);
	REQUIRE(mesh);
	CHECK_EQ((*mesh)->Indices.size(), 24);
	CHECK(Contains(FailureOf("Asset.Set", With(R"({"Asset": $1, "Values": {}})", {cone.ToText()})),
		"comes from example.buoys/Cones"));
	CHECK(Contains(FailureOf("Asset.Move", With(R"({"Asset": $1, "Path": "Cone.glb"})", {cone.ToText()})),
		"comes from example.buoys/Cones"));
	CHECK(Contains(WriteJson(Run("Asset.List", R"({"Kind": "Mesh"})")), "example.buoys/Cones"));
	// One that has parts, as a glTF file has.
	const AssetId hat = FindAsset("Model", "Hat"), felt = FindAsset("Mesh", "Felt"),
				  paint = FindAsset("Material", "Paint");
	REQUIRE(hat);
	CHECK_EQ(felt, ProvidedId(s_Buoys, "Cones", "Mesh", "HatMesh"));
	CHECK_EQ(paint, ProvidedId(s_Buoys, "Cones", "Material", "HatPaint"));
	const Json hats = Run("Asset.Read", With(R"({"Assets": [$1, $2]})", {hat.ToText(), felt.ToText()}));
	const Json &whole = hats.Find("Assets")->AsArray()[0], &part = hats.Find("Assets")->AsArray()[1];
	CHECK_EQ(WriteJson(*whole.Find("Parts"), JsonStyle::Compact),
		With(R"([{"Asset":$1,"Kind":"Mesh","Name":"Felt"},{"Asset":$2,"Kind":"Material","Name":"Paint"}])",
			{felt.ToText(), paint.ToText()}));
	CHECK_FALSE(whole.Find("PartOf"));
	CHECK_EQ(part.Find("PartOf")->AsString(), hat.ToText());
	CHECK_EQ(part.Find("Path")->AsString(), "Cones/Hat");
	CHECK_EQ((*Editor->Assets().Load<Mesh>(felt))->Parts[0].Material, paint);
	CHECK(Contains(FailureOf("Asset.Set", With(R"({"Asset": $1, "Values": {"Roughness": 1}})", {paint.ToText()})),
		"comes from example.buoys/Cones"));
	// One that is made from another one, and follows it.
	const auto redOf = [&](AssetId id) { return (*Editor->Assets().Load<Material>(id))->Color.r; };
	const AssetId shade = FindAsset("Material", "Shade");
	CHECK_EQ(redOf(shade), 0.05f);
	const std::string red =
		Run("Asset.Create", R"({"Path": "Red.material", "Values": {"Color": [1, 0, 0, 1]}})").Find("Asset")->AsString();
	Run("Asset.Replace", With(R"({"Assets": [$1], "By": $2})", {paint.ToText(), red}));
	CHECK_EQ(redOf(shade), 0.5f);
	Run("Edit.Undo");
	CHECK_EQ(redOf(shade), 0.05f);
	const Result<std::shared_ptr<const ShaderGraph>> stripes =
		Editor->Assets().Load<ShaderGraph>(FindAsset("Shader", "Stripes"));
	REQUIRE(stripes);
	CHECK(CheckShaderGraph(**stripes));
	CHECK_EQ((*stripes)->Wires.size(), 1);
	const Result<std::shared_ptr<const BakedLight>> dusk =
		Editor->Assets().Load<BakedLight>(FindAsset("BakedLight", "Dusk"));
	REQUIRE(dusk);
	CHECK_EQ((*dusk)->Probes(), 4);
	CHECK(ReadBakedLight(WriteBakedLight(**dusk)));
	const Result<std::shared_ptr<const ParticleEffect>> sprayed =
		Editor->Assets().Load<ParticleEffect>(FindAsset("ParticleEffect", "Spray"));
	REQUIRE(sprayed);
	CHECK(CheckParticleEffect(**sprayed));
	CHECK_EQ(
		(*sprayed)->Emitters.at(0).Update.at(0).Values.Find("Acceleration")->Find("Parameter")->AsString(), "Weight");
	const Result<std::shared_ptr<const Font>> letters = Editor->Assets().Load<Font>(FindAsset("Font", "Letters"));
	REQUIRE(letters);
	CHECK_NE((*letters)->GlyphOf('A'), 0);
	Run("Model.Place", With(R"({"Model": $1})", {hat.ToText()}));
	CHECK(Contains(Tree(), "Hat(Felt)"));
	Run("Edit.Undo");

	// Settings.
	CHECK_FALSE(FindAsset("Mesh", "With 6 sides"));
	Run("Plugin.SetForProject", R"({"Plugin": "example.buoys", "Values": {"MostSides": 6}})");
	CHECK(FindAsset("Mesh", "With 6 sides"));
	Run("Edit.Undo");
	CHECK_FALSE(FindAsset("Mesh", "With 6 sides"));
	Run("Edit.Redo");
	CHECK(FindAsset("Mesh", "With 6 sides"));
	CHECK(Contains(
		FailureOf("Plugin.SetForProject", R"({"Plugin": "example.buoys", "Values": {"MostSides": 60}})"), "12"));
	const uint64_t before = Log::LastNumber();
	Run("Plugin.SetForUser", R"({"Plugin": "example.buoys", "Values": {"Greeting": "good day"}})");
	CHECK(WaitForLog(before, "now it is good day"));
	const Json about = Run("Plugin.Read", R"({"Plugin": "example.buoys"})");
	CHECK_EQ(WriteJson(*about.Find("Components"), JsonStyle::Compact), R"(["example.buoys/Buoy"])");
	CHECK_EQ(about.Find("Commands")->AsArray().size(), 4);
	const auto listOf = [&](const char* name) { return WriteJson(*about.Find(name), JsonStyle::Compact); };
	CHECK_EQ(listOf("Pages"), R"(["example.buoys/Sea"])");
	CHECK_EQ(listOf("Panels"), R"(["example.buoys/Buoys","example.buoys/Wave"])");
	CHECK_EQ(listOf("ViewportParts"), R"(["example.buoys/Swing"])");
	CHECK_EQ(listOf("DetailsParts"), R"(["example.buoys/Swing","example.buoys/Uses"])");
	CHECK_EQ(listOf("Thumbnails"), R"(["example.buoys/Wave"])");
	CHECK_EQ(about.Find("ForProject")->Find("Values")->Find("MostSides")->AsInteger(), 6);
	CHECK_EQ(about.Find("ForUser")->Find("Values")->Find("Greeting")->AsString(), "good day");

	// All of it is there again in another session.
	Run("Scene.Save", R"({"Path": "Main.scene"})");
	Run("Project.Set", R"({"Values": {"StartScene": "Main.scene"}})");
	Run("Project.Save");
	const std::string text = Text();
	const uint64_t later = Log::LastNumber();
	CHECK(Run("Project.Open", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Project)}})))
			.Find("Problems")
			->AsArray()
			.empty());
	CHECK_EQ(Text(), text);
	CHECK(WaitForLog(later, "good day"));
	CHECK(FindAsset("Mesh", "With 6 sides"));
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin brings a prefab, and its copies wait for it while it is away")
{
	Use(s_Buoys);
	const AssetId ring = FindAsset("Prefab", "Ring");
	REQUIRE(ring);
	const std::string copy =
		Run("Prefab.Place", With(R"({"Prefab": $1, "Name": "Left"})", {ring.ToText()})).Find("Entity")->AsString();
	CHECK_EQ(Tree(), "Left(Buoy Cone Cone Cone Cone)");
	const Entity buoy = Editor->Scene().ChildrenOf(Find(copy))[0];
	const std::string part = Editor->Scene().IdOf(buoy).ToText();
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "example.buoys/Buoy", "Values": {"Height": 3}})", {part}));
	const auto changes = [&]
	{
		return WriteJson(*Run("Prefab.Changes", With(R"({"Entity": $1})", {copy})).Find("Changes"), JsonStyle::Compact);
	};
	const std::string before = changes();
	CHECK(Contains(before, R"("Field":"Height","Value":3)"));
	Run("Scene.Save", R"({"Path": "Main.scene"})");
	const std::string text = Text();

	// It is of the plugin, so what is different can only be taken back.
	CHECK(Contains(FailureOf("Prefab.Apply", With(R"({"Entity": $1})", {copy})), "comes from example.buoys/Cones"));
	CHECK_EQ(changes(), before);

	// Whatever happens to the plugin, nothing is lost and nothing becomes another scene.
	Use(s_Buoys, false);
	CHECK_EQ(Tree(), "Left");
	CHECK_EQ(Text(), text);
	Run("Scene.Save");
	Run("Edit.Undo");
	CHECK_EQ(Tree(), "Left(Buoy Cone Cone Cone Cone)");
	CHECK_EQ(changes(), before);
	Reload(s_Buoys);
	CHECK_EQ(changes(), before);
	CHECK_EQ(Text(), text);
	Run("Scene.Open", R"({"Path": "Main.scene"})");
	CHECK_EQ(changes(), before);

	// What it brings can be made one's own.
	Run("Prefab.Unpack", With(R"({"Entity": $1})", {copy}));
	Run("Prefab.Create", With(R"({"Entity": $1, "Path": "Ring.prefab"})", {copy}));
	Run("Prefab.Revert", With(R"({"Entity": $1})", {copy}));
	CHECK_EQ(changes(), "[]");
	CHECK(std::filesystem::exists(Project / "Ring.prefab"));
}

TEST_CASE_FIXTURE(PluginFixture, "What was unpacked stays so when nobody knows any more what the prefab had")
{
	const std::string lamp = Create("Lamp");
	Create("Bulb", lamp);
	Run("Prefab.Create", With(R"({"Entity": $1, "Path": "Lamp.prefab"})", {lamp}));
	Run("Prefab.Unpack", With(R"({"Entity": $1})", {lamp}));
	const std::string unpacked = Text();
	Use(s_Buoys);
	std::filesystem::rename(Project / "Lamp.prefab", Folders::Temporary / "Away");
	Run("Asset.Refresh");
	Run("Edit.Undo"); // The plugin goes, and what is known of prefabs with it.
	const uint64_t before = Log::LastNumber();
	Run("Edit.Undo");
	CHECK_EQ(Tree(), "Lamp(Bulb)");
	CHECK_EQ(Text(), unpacked);
	CHECK(WaitForLog(before, "\"Lamp\" could not become an instance of its prefab again"));
	std::filesystem::rename(Folders::Temporary / "Away", Project / "Lamp.prefab");
	Run("Asset.Refresh");
	CHECK_EQ(Text(), unpacked);
	Run("Edit.Redo");
	CHECK_EQ(Text(), unpacked);
	Run("Edit.Undo");
	CHECK(Editor->Scene().LinkOf(Find(lamp)));
	CHECK_EQ(Tree(), "Lamp(Bulb)");
}

TEST_CASE_FIXTURE(PluginFixture, "Scripts call what a plugin has for them")
{
	// Whoever writes one before the plugin is there is told so, and not any more once it is.
	REQUIRE(WriteTextFile(Project / "Lifter.lua", R"(
local Buoys = Plugins["example.buoys"]
local Lifter = {}
Lifter.Values = { {"Height", 2} }
function Lifter:Create()
	local before = self.Entity.Transform.Position.y
	local lifted = Buoys.Raise{ Which = self.Entity, Height = self.Height }
	Shared.IsThere = lifted.Position.y == self.Entity.Transform.Position.y
	Shared.IsHigher = math.abs(lifted.Position.y - before - 2) < 1e-4
	Shared.Swing = lifted.Swing
end
function Lifter:FixedUpdate() self.Entity["example.buoys/Buoy"].Height = 0 end
return Lifter)"));
	Run("Asset.Refresh");
	CHECK(Contains(WriteJson(Run("Script.Check", R"({"Script": "Lifter.lua"})")), "Plugins has no 'example.buoys'"));
	Use(s_Buoys);
	CHECK_FALSE(Contains(WriteJson(Run("Script.Check", R"({"Script": "Lifter.lua"})")), "Plugins has no"));
	CHECK_EQ(WriteJson(*Run("Plugin.Read", R"({"Plugin": "example.buoys"})").Find("ForScripts"), JsonStyle::Compact),
		R"(["Raise","WaitForWaves"])");

	const Json row = Run("example.buoys/PlaceRow", R"({"Count": 1})");
	const std::string buoy = row.Find("Entities")->AsArray()[0].AsString();
	Run("Script.Attach", With(R"({"Entities": [$1], "Script": "Lifter.lua"})", {buoy}));
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step", R"({"Frames": 1})");
	const auto ask = [&](const std::string& line)
	{ return WriteJson(Run("Script.Run", WriteJson(Json::MakeObject({{"Text", line}}))), JsonStyle::Compact); };
	CHECK_EQ(ask("return { Shared.IsThere, Shared.IsHigher, Shared.Swing }"), R"({"Value":[true,true,0.5]})");
	CHECK(Contains(FailureOf("Script.Run", R"json({"Text": "Plugins['example.buoys'].Raise()"})json"),
		"Raise: Which has to be an entity with a Buoy"));
	Run("Play.Stop");

	// People and agents are told of it.
	const std::string found = WriteJson(Run("Script.Api", R"({"Find": "raise"})"));
	CHECK(Contains(found, R"(Plugins[\"example.buoys\"].Raise{ Which: Entity, Height: number }: Lifted)"));
	CHECK(Contains(found, "An entity with a Buoy"));
	Run("Script.WriteHints");
	const std::string hints = *ReadTextFile(Project / ".lua-api/engine.lua");
	CHECK(Contains(hints, "---@param arguments? Lift\n---@return Lifted\n"
						  "Plugins[\"example.buoys\"].Raise = function(arguments) end"));

	Use(s_Buoys, false);
	CHECK(Contains(WriteJson(Run("Script.Check", R"({"Script": "Lifter.lua"})")), "Plugins has no 'example.buoys'"));
	CHECK_FALSE(Contains(WriteJson(Run("Script.Api")), "example.buoys"));
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin changes a cloud, as any component of the engine")
{
	Use(s_Buoys);
	const Json row = Run("example.buoys/PlaceRow", R"({"Count": 1})");
	const std::string buoy = row.Find("Entities")->AsArray()[0].AsString();
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "Cloud"})", {buoy}));
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step", R"({"Frames": 20})");
	const float density = Editor->Shown().TryGet<Cloud>(Editor->Shown().Find(*EntityId::Parse(buoy)))->Density;
	CHECK_NE(density, 1);
	CHECK_GE(density, 0.5f);
	CHECK_LE(density, 1.5f);
	Run("Play.Stop");
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin brings a script, and a copy of it takes its place")
{
	Use(s_Buoys);
	const AssetId nod = FindAsset("Script", "Nod");
	REQUIRE(nod);
	const std::string entity = Run("Entity.Create", R"({"Name": "Mast"})").Find("Entity")->AsString();
	Run("Script.Attach", With(R"({"Entities": [$1], "Script": $2})", {entity, nod.ToText()}));
	const auto nods = [&]
	{
		Run("Play.Start", R"({"Paused": true})");
		Run("Play.Step", R"({"Frames": 1})");
		const std::string said = WriteJson(Run("Script.Run", R"({"Text": "Shared.Nods"})"), JsonStyle::Compact);
		Run("Play.Stop");
		return said;
	};
	CHECK_EQ(nods(), R"({"Value":1})");

	Run("Asset.MakeEditable", With(R"({"Assets": [$1]})", {nod.ToText()}));
	const std::filesystem::path file = Project / "Scripts/Nod.lua";
	std::string text = *ReadTextFile(file);
	const size_t one = text.find("= 1");
	REQUIRE_NE(one, std::string::npos);
	REQUIRE(WriteTextFile(file, text.replace(one, 3, "= 2")));
	Run("Asset.Refresh");
	CHECK_EQ(nods(), R"({"Value":2})");
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin brings a way to other games")
{
	const auto problemOf = [&](const std::string& address)
	{
		const Result<std::unique_ptr<Transport>> transport = OpenTransport(Editor->Transports(), address, 0);
		return transport ? "none" : transport.GetError().Message;
	};
	CHECK(Contains(problemOf("bottle:a"), "starts with 'memory:' or 'udp:'"));
	Use(s_Buoys);
	CHECK(Contains(problemOf("steam:1"), "starts with 'memory:', 'udp:' or 'bottle:'"));
	CHECK(Contains(problemOf("bottle"), "nothing can connect to 'bottle'"));
	CHECK_EQ(WriteJson(*Run("Plugin.Read", R"({"Plugin": "example.buoys"})").Find("Transports"), JsonStyle::Compact),
		R"(["bottle"])");
	// It is updated without a game. Before that this one is not ready, and says so.
	Reload(s_Buoys);
	CHECK_EQ(problemOf("bottle:a"), "the sea is not there yet");
	Editor->Poll();
	std::unique_ptr<Transport> host = OpenTransport(Editor->Transports(), "bottle:a", 0).Take();
	const std::unique_ptr<Transport> guest = OpenTransport(Editor->Transports(), "bottle:a", 0).Take();
	REQUIRE(host->Listen("bottle:a"));
	CHECK_EQ(host->Address(), "bottle:a");
	CHECK(Contains(guest->Connect("memory:a").GetError().Message, "bottle:host"));
	const ConnectionId connection = *guest->Connect("bottle:a");
	std::vector<TransportEvent> atHost, atGuest;
	host->Update(0, atHost);
	guest->Update(0, atGuest);
	REQUIRE_EQ(atHost.size(), 1);
	REQUIRE_EQ(atGuest.size(), 1);
	atGuest.clear();

	// What was opened stays of use after the plugin has gone, and its code stays in memory for it.
	Use(s_Buoys, false);
	CHECK_EQ(Editor->Transports().size(), 2); // The engine's.
	CHECK_EQ(CountCopies(), 1);
	const std::byte byte{7};
	REQUIRE(host->Send(atHost[0].Connection, 3, Delivery::Reliable, {&byte, 1}));
	host.reset();
	guest->Update(0, atGuest);
	REQUIRE_EQ(atGuest.size(), 2);
	CHECK_EQ(atGuest[0].Channel, 3);
	CHECK(atGuest[0].Bytes == std::vector{byte});
	CHECK(atGuest[1].What == TransportEvent::Kind::Closed);
	CHECK_EQ(atGuest[1].Connection, connection);
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin brings a place where games find each other")
{
	const LobbyGame game{"test.boats", 1};
	const Lobby lobby{.Address = "bottle:a", .Name = "Ann", .Members = 1, .Max = 2, .Data = {{"sea", "calm"}}};
	Use(s_Buoys);
	CHECK_EQ(WriteJson(*Run("Plugin.Read", R"({"Plugin": "example.buoys"})").Find("LobbyServices"), JsonStyle::Compact),
		R"(["flags"])");
	const std::unique_ptr<LobbyService> host = OpenLobbies(Editor->Lobbies(), "flags").Take();
	const std::unique_ptr<LobbyService> guest = OpenLobbies(Editor->Lobbies(), "flags").Take();
	REQUIRE(host->Open(game, lobby));
	REQUIRE(guest->Find(game, {{"sea", "calm"}}));
	CHECK(guest->Update(0) == LobbyAnswer{.Lobbies = {lobby}});
	CHECK(host->Connect().IsOk());
	CHECK_EQ(host->MyName(), "Buoy");
	CHECK_EQ(host->Friends().at(0).Id, "gull");
	CHECK(Contains(host->Invite("crab").GetError().Message, "only the gull"));
	REQUIRE(host->Invite("gull"));
	CHECK(host->TakeInvitation(game) == lobby);
	CHECK_FALSE(host->TakeInvitation(game));

	// A game that has it goes on with it when the plugin has gone.
	Use(s_Buoys, false);
	CHECK_EQ(Editor->Lobbies().size(), 1); // The engine's.
	CHECK_EQ(CountCopies(), 1);
	REQUIRE(guest->Find(game, {}));
	CHECK(guest->Update(0) == LobbyAnswer{.Lobbies = {lobby}});
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin speaks with the games of others, in the session of its game")
{
	Use(s_Buoys);
	const std::string buoy = Run(
		"Entity.Create", R"({"Name": "Buoy", "Components": {"Transform": {}, "example.buoys/Buoy": {"Height": 1}}})")
								 .Find("Entity")
								 ->AsString();
	const auto height = [&]
	{ return Editor->Shown().TryGet<Transform>(Editor->Shown().Find(*EntityId::Parse(buoy)))->Position.y; };
	const auto connect = [&](const char* address)
	{
		return std::make_unique<NetworkSession>(
			OpenTransport(Editor->Transports(), address, 0).Take(), SessionSettings{.Game = Editor->Project()->Name});
	};

	// As the host it says how far the waves are.
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step", R"({"Frames": 60})");
	CHECK_EQ(height(), doctest::Approx(1)); // A wave takes 4 seconds.
	Run("Network.Host", R"({"Address": "memory:sea"})");
	std::unique_ptr<NetworkSession> other = connect("memory:sea");
	REQUIRE(other->Join("memory:sea"));
	CHECK(Run("Network.Read").Find("Lobby")->IsNull());
	std::vector<std::byte> tide;
	for (int i = 0; i < 5; i++)
	{
		Run("Play.Step");
		for (SessionEvent& event : other->Receive(1.0 / 60))
			if (event.What == SessionEvent::Kind::Message)
			{
				CHECK_EQ(event.Channel, NetworkAccess::FirstChannel);
				tide = std::move(event.Bytes);
			}
		other->Flush();
	}
	REQUIRE_EQ(tide.size(), 8); // The mark of its type, and a number.

	const Json lobby = *Run("Network.Read").Find("Lobby"); // Made when it became the host.
	REQUIRE(lobby.IsObject());
	CHECK_EQ(WriteJson(lobby, JsonStyle::Compact), R"({"Service":"local","Texts":{"sea":"calm"}})");
	CHECK_EQ(PacketReader(std::span(tide).subspan(4)).Float(), doctest::Approx(65.0 / 60));
	Run("Play.Stop");

	// As a guest it follows the host. The test is one now, and sends back what it got: the sea of the 65th step.
	other = connect("memory:sea");
	REQUIRE(other->StartHosting("memory:sea"));
	Run("Play.Start", R"({"Paused": true})");
	Run("Network.Join", R"({"Address": "memory:sea"})");
	for (int i = 0; i < 5; i++)
	{
		Run("Play.Step");
		static_cast<void>(other->Receive(1.0 / 60));
		REQUIRE(other->SendToAll(SendWay::Newest, tide, NetworkAccess::FirstChannel));
		other->Flush();
	}
	CHECK_EQ(height(), doctest::Approx(std::sin(6.2831853 * 65 / 60 / 4)));
	Run("Play.Stop");
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin plays sounds, and asks whether they are over")
{
	Use(s_Buoys);
	REQUIRE(WriteFile(Project / "Splash.wav", Tests::MakeWav(Tests::Tone(300, 24000)))); // Half a second.
	Run("Asset.Refresh");
	const std::string buoy = Run("example.buoys/PlaceRow", R"({"Count": 1})").Find("Entities")->AsArray()[0].AsString();
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "example.buoys/Buoy", "Values": {"Splash": $2}})",
							 {buoy, FindAsset("Sound", "Splash").ToText()}));
	Run("Play.Start", R"({"Paused": true})");
	const auto secondsAfter = [&](int frames)
	{
		Run("Play.Step", WriteJson(Json::MakeObject({{"Frames", frames}})));
		const Json read = Run("Sound.Read");
		const Json::Array& playing = read.Find("Playing")->AsArray();
		REQUIRE_EQ(playing.size(), 1); // One at a time.
		CHECK_EQ(playing[0].Find("Name")->AsString(), "Splash");
		CHECK_EQ(playing[0].Find("Position")->AsArray()[1].AsReal(),
			doctest::Approx(
				Editor->Shown().TryGet<Transform>(Editor->Shown().Find(*EntityId::Parse(buoy)))->Position.y));
		return playing[0].Find("Seconds")->AsReal();
	};
	CHECK_EQ(secondsAfter(15), doctest::Approx(0.25));
	CHECK_LT(secondsAfter(20), 0.2); // Begun again.
	Run("Play.Stop");
	const Json check = Run("Sound.Check", R"({"Seconds": 1.4})");
	CHECK_EQ(check.Find("Count")->AsInteger(), 3);
	CHECK(check.Find("Sounds")->AsArray()[0].Find("Entity")->IsNull());
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin brings actions for its keys, and puts prefabs into a game")
{
	Use(s_Buoys);
	// They are there too when the sounds of a scene are checked. Without them the script makes a mistake.
	Run("Script.Create",
		R"({"Path": "Ask.lua", "Text": "return { Update = function(self) Input.IsDown('DropRing') end }"})");
	const std::string asks = Run("Entity.Create", R"({"Name": "Asks"})").Find("Entity")->AsString();
	Run("Script.Attach", With(R"({"Entities": [$1], "Script": $2})", {asks, FindAsset("Script", "Ask").ToText()}));
	const uint64_t before = Log::LastNumber();
	Run("Sound.Check", R"({"Seconds": 0.1})");
	for (const LogEntry& entry : Log::ReadAfter(before))
		CHECK_FALSE(Contains(entry.Message, "DropRing"));
	Run("Entity.Delete", With(R"({"Entities": [$1]})", {asks}));
	Run("Entity.Create", R"({"Name": "One", "Components": {"Transform": {}, "example.buoys/Buoy": {"Height": 0}}})");
	const auto press = [&](const char* control)
	{
		for (const char* value : {"1", "0"})
		{
			Run("Play.Press", std::format(R"({{"Controls": [{{"Control": "{}", "Value": {}}}]}})", control, value));
			Run("Play.Step");
		}
	};
	const auto ids = [&]
	{
		std::vector<EntityId> all;
		for (const Entity entity : Editor->Shown().InOrder())
			all.push_back(Editor->Shown().IdOf(entity));
		return all;
	};
	const auto play = [&](const char* control)
	{
		Run("Play.Start", R"({"Paused": true})");
		press(control);
	};
	play("Insert");
	press("F9");
	const World& game = Editor->Shown();
	REQUIRE_EQ(game.InOrder().size(), 13);
	const Entity ring = game.ChildrenOf(Entity::None)[1];
	CHECK_EQ(game.NameOf(ring), "Ring");
	CHECK_EQ(game.TryGet<Transform>(ring)->Position, vec3(0, 2, 0));
	const std::vector<EntityId> first = ids();
	Run("Play.Stop");
	CHECK_EQ(Editor->Scene().Count(), 1);
	// The same input gives the same game, down to the ids of what was put into it.
	play("Insert");
	press("F9");
	CHECK(ids() == first);
	Run("Play.Stop");

	// The project has the last word about the keys, and may leave the action without any.
	Run("Project.Set", R"({"Values": {"Input": {"Actions": [{"Name": "DropRing", "Bindings": [{"Control": "K"}]}]}}})");
	play("Insert");
	CHECK_EQ(Editor->Shown().Count(), 1);
	press("K");
	CHECK_EQ(Editor->Shown().Count(), 7);
	Run("Play.Stop");
	Run("Project.Set", R"({"Values": {"Input": {"Actions": []}}})");
	Use(s_Buoys, false);
	Run("Play.Start", R"({"Paused": true})");
	CHECK(Run("Play.Read").Find("Players")->AsArray()[0].Find("Actions")->AsObject().empty());
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin knows where something is seen on the screen, and what was clicked there")
{
	Use(s_Buoys);
	Run("Entity.Create", R"({"Name": "Eye", "Components": {"Transform": {"Position": [0, 0, 10]}, "Camera": {}}})");
	Run("Entity.Create", R"({"Name": "One", "Components": {"Transform": {}, "example.buoys/Buoy": {"Height": 0}}})");
	const std::string canvas =
		Run("Entity.Create", R"({"Name": "Signs", "Components": {"Canvas": {}}})").Find("Entity")->AsString();
	const std::string sign = Run("Entity.Create",
		With(R"({"Name": "Sign", "Parent": $1, "Components": {"Box": {"Position": [5, 5]}, "Button": {},
			"example.buoys/Buoy": {}}})",
			{canvas}))
								 .Find("Entity")
								 ->AsString();
	const auto box = [&] { return Editor->Shown().TryGet<Box>(Editor->Shown().Find(*EntityId::Parse(sign))); };
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step", R"({"Frames": 2})");
	CHECK(box()->IsShown);
	CHECK_LT(glm::distance(box()->Position, vec2(960, 540)), 0.01f); // The camera looks right at the buoy.
	Run("Play.Click", With(R"({"Entity": $1})", {sign}));
	Run("Play.Step", R"({"Frames": 2})");
	CHECK_FALSE(box()->IsShown);
}

TEST_CASE("What the project says about an action counts more than what a plugin says")
{
	InputMap map;
	map.Actions = {{.Name = "Jump", .Bindings = {{.Control = InputControl::Up}}}};
	const std::vector<PluginAction> actions = {
		{"one", {.Name = "Jump", .Bindings = {{.Control = InputControl::Space}}}},
		{"one", {.Name = "Fire", .Bindings = {{.Control = InputControl::MouseLeft}}}},
		{"two", {.Name = "Fire", .Bindings = {{.Control = InputControl::F}}}}};
	const InputMap both = WithActions(map, actions);
	REQUIRE_EQ(both.Actions.size(), 2);
	CHECK_EQ(both.Actions[0].Bindings[0].Control, InputControl::Up);
	CHECK_EQ(both.Actions[1].Name, "Fire");
	CHECK_EQ(both.Actions[1].Bindings[0].Control, InputControl::MouseLeft);
}

TEST_CASE_FIXTURE(PluginFixture, "What a plugin's command does is one step, whichever way it does it")
{
	Use(s_Buoys);
	const std::string empty = Text();
	Run("example.buoys/PlaceRow");
	Run("example.buoys/PlaceTwice");
	CHECK_EQ(Editor->Scene().Count(), 9);
	Run("Edit.Undo");
	CHECK_EQ(Editor->Scene().Count(), 3);
	Run("Edit.Undo");
	CHECK_EQ(Text(), empty);
	CHECK(Contains(FailureOf("example.buoys/PlaceRow", R"({"Parent": "00000000000000aa"})"), "no entity"));
	CHECK(Contains(FailureOf("example.buoys/PlaceRow", R"({"Count": 0})"), "example.buoys/PlaceRow"));
}

TEST_CASE_FIXTURE(PluginFixture, "Without a plugin its data is kept and saved as it was")
{
	Use(s_Buoys);
	Run("example.buoys/PlaceRow", R"({"Count": 2})");
	Run("Scene.Save", R"({"Path": "Main.scene"})");
	const Result<std::string> saved = ReadTextFile(Project / "Main.scene");
	REQUIRE(saved);

	Use(s_Buoys, false);
	CHECK_FALSE(IsActive(s_Buoys));
	CHECK_FALSE(Editor->Commands().Find("example.buoys/PlaceRow"));
	CHECK_FALSE(Components.Find("example.buoys/Buoy"));
	CHECK_FALSE(FindAsset("Mesh", "With 4 sides"));
	Run("Scene.Save");
	CHECK_EQ(*ReadTextFile(Project / "Main.scene"), *saved);
	Run("Scene.Open", R"({"Path": "Main.scene"})");
	Run("Scene.Save");
	CHECK_EQ(*ReadTextFile(Project / "Main.scene"), *saved);

	// What an older version wrote is brought up to date once the plugin is back.
	std::string old = *saved;
	for (size_t at; (at = old.find("\"Height\"")) != std::string::npos;)
		old.replace(at, 8, "\"Amplitude\"");
	SetVersion(old, "example.buoys/Buoy", "2", "1");
	REQUIRE(WriteTextFile(Project / "Main.scene", old));
	Run("Scene.Open", R"({"Path": "Main.scene"})");
	CHECK_EQ(WriteJson(Use(s_Buoys), JsonStyle::Compact), "{}");
	CHECK_EQ(Run("example.buoys/Count").Find("Count")->AsInteger(), 2);
	Run("Scene.Save");
	CHECK_EQ(*ReadTextFile(Project / "Main.scene"), *saved);
}

TEST_CASE_FIXTURE(PluginFixture, "The history works across the coming and going of a plugin")
{
	Use(s_Buoys);
	Run("example.buoys/PlaceRow", R"({"Count": 1})");
	const std::string text = Text();
	Use(s_Buoys, false);
	const std::string kept = Text();
	CHECK_EQ(kept, text);
	Run("Edit.Undo"); // Of doing without it.
	CHECK(IsActive(s_Buoys));
	Run("Edit.Undo"); // Of the row.
	Run("Edit.Undo"); // Of using it.
	CHECK_FALSE(IsActive(s_Buoys));
	CHECK_EQ(Editor->Scene().Count(), 0);
	for (int i = 0; i < 3; i++)
		Run("Edit.Redo");
	CHECK_FALSE(IsActive(s_Buoys));
	CHECK_EQ(Text(), text);
	Run("Edit.Undo");
	CHECK_EQ(Run("example.buoys/Count").Find("Count")->AsInteger(), 1);
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin cannot pull away what is running")
{
	Use(s_Faulty);
	// Its edits ask for other commands in the middle of their work.
	CHECK(Contains(FailureOf("example.faulty/RunInside"), "during another edit"));
	// One that takes itself out goes when its code is no longer needed.
	Run("example.faulty/Leave");
	Editor->Poll();
	CHECK_FALSE(IsActive(s_Faulty));
	CHECK_FALSE(Editor->Commands().Find("example.faulty/Leave"));
	Run("Edit.Undo");
	CHECK(IsActive(s_Faulty));

	SetFault("StopInStep"); // Its system asks for the end of the game.
	const uint64_t log = Log::LastNumber();
	Run("Play.Start", R"({"Paused": true})");
	Run("Play.Step", R"({"Frames": 2})");
	CHECK(WaitForLog(log, "during a step of the game"));
	Run("Play.Stop");
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin that needs another brings it and holds it")
{
	CHECK_EQ(WriteJson(Use(s_Faulty), JsonStyle::Compact), "{}");
	CHECK(IsActive(s_Buoys));
	CHECK(IsActive(s_Faulty));
	CHECK(Contains(
		FailureOf("Plugin.Use", R"({"Plugin": "example.buoys", "IsUsed": false})"), "is needed by example.faulty"));
	CHECK(Contains(FailureOf("Plugin.Use", R"({"Plugin": "example.none"})"), "example.buoys, example.faulty"));

	// Even when somebody writes the file by hand.
	Run("Project.Set", R"({"Values": {"Plugins": [{"Id": "example.faulty", "Version": "0.3"}]}})");
	CHECK_FALSE(IsActive(s_Faulty));
	CHECK(Contains(StatusOf(s_Faulty).Problem, "the project does not use example.buoys"));
	CHECK(Contains(FailureOf("Project.Set",
					   R"({"Values": {"Plugins": [{"Id": "a.b", "Version": "1"}, {"Id": "a.b", "Version": "1"}]}})"),
		"twice"));

	// Reloading the one below takes the upper one with it and brings it back.
	Use(s_Buoys);
	CHECK(IsActive(s_Faulty));
	CHECK(Reload(s_Buoys).Find("Problems")->AsArray().empty());
	CHECK(IsActive(s_Buoys));
	CHECK(IsActive(s_Faulty));
}

TEST_CASE_FIXTURE(PluginFixture, "Requirements that cannot be met are explained")
{
	const auto add = [&](const std::string& id, const std::string& version, const std::string& requires_)
	{
		std::filesystem::create_directories(Project / "Plugins");
		std::filesystem::copy(PathFromUtf8(TEST_PLUGINS) / "Example", Project / "Plugins" / id,
			std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing);
		WriteManifest(Project / "Plugins" / id,
			"\"Id\": \"" + id + "\", \"Version\": \"" + version +
				R"(", "Name": "A", "EngineApi": "1.0", "Runtime": "Example.Runtime", "Requires": [)" + requires_ + "]");
	};
	add("a.old", "1.0", R"({"Id": "example.buoys", "Version": "1.3"})");
	add("a.next", "1.0", R"({"Id": "example.buoys", "Version": "2.0"})");
	add("a.round", "1.0", R"({"Id": "a.trip", "Version": "1.0"})");
	add("a.trip", "1.0", R"({"Id": "a.round", "Version": "1.0"})");
	add("a.lonely", "1.0", R"({"Id": "a.missing", "Version": "1.0"})");
	CHECK(Contains(WriteJson(Use("a.old")), "it needs version 1.3 of example.buoys"));
	CHECK(Contains(WriteJson(Use("a.next")), "it needs version 2.0 of example.buoys"));
	CHECK(Contains(WriteJson(Use("a.round")), "in a loop: a.round, a.trip and then a.round"));
	CHECK(Contains(FailureOf("Plugin.Use", R"({"Plugin": "a.lonely"})"), "a.lonely needs a.missing"));
	CHECK(IsActive(s_Buoys));

	// The project knows a newer one than there is. Data of it might not be understood.
	Run("Project.Set", R"({"Values": {"Plugins": [{"Id": "example.buoys", "Version": "1.3"}]}})");
	CHECK(IsActive(s_Buoys)); // It was loaded before, and that is fine for as long as it runs.
	CHECK(Contains(WriteJson(Reload(s_Buoys)), "this is the older 1.2.0"));
	CHECK_FALSE(IsActive(s_Buoys));

	// One that is newer than the project knew is what the project was used with once it is saved.
	Run("Project.Set", R"({"Values": {"Plugins": [{"Id": "example.buoys", "Version": "1.1"}]}})");
	CHECK(IsActive(s_Buoys));
	Run("Project.Save");
	CHECK_EQ(LoadProjectFile(Project / s_ProjectFileName)->Plugins[0].Version, "1.2.0");
	CHECK_FALSE(Editor->IsProjectModified());
}

TEST_CASE_FIXTURE(PluginFixture, "Whatever throws in a plugin, the editor goes on")
{
	Use(s_Buoys);
	Run("example.buoys/PlaceRow", R"({"Count": 1})");
	const std::string text = Text();
	const auto sizeOf = [&]
	{
		return Editor->Commands().All().size() + 1000 * Components.All().size() +
			   1000 * 1000 * Editor->ForWindow().Panels().size();
	};
	const size_t before = sizeOf();

	SUBCASE("while it is loaded")
	{
		for (const char* place :
			{"Constructor", "ProviderName", "Register", "Start", "EditorConstructor", "EditorRegister", "EditorStart"})
		{
			INFO(place);
			SetFault(place);
			const std::string answer = WriteJson(Use(s_Faulty));
			CHECK_MESSAGE(Contains(answer, "thrown in " + std::string(place)), answer);
			CHECK_FALSE(IsActive(s_Faulty));
			CHECK_EQ(sizeOf(), before); // It is there whole or not at all.
			CHECK_EQ(Text(), text);
			CHECK_EQ(CountCopies(), 2);
			SetFault("");
			CHECK(Reload(s_Faulty).Find("Problems")->AsArray().empty());
			CHECK(IsActive(s_Faulty));
			Use(s_Faulty, false);
			CHECK_EQ(sizeOf(), before);
		}
	}
	SUBCASE("while it goes")
	{
		for (const char* place : {"Stop", "EditorStop"})
		{
			INFO(place);
			Use(s_Faulty);
			SetFault(place);
			Use(s_Faulty, false);
			CHECK_EQ(sizeOf(), before);
			CHECK_EQ(CountCopies(), 2);
		}
	}
	SUBCASE("in its commands and tasks")
	{
		Use(s_Faulty);
		SetFault("Edit");
		for (int i = 0; i < 2; i++)
			CHECK(Contains(FailureOf("example.faulty/Edit"), "thrown in Edit"));
		CHECK_EQ(StatusOf(s_Faulty).Failures.size(), 1);
		SetFault("DeadEntity");
		Reload(s_Faulty);
		CHECK(Contains(FailureOf("example.faulty/Edit"), "an entity that does not exist"));
		for (const char* place : {"Task", "Done"})
		{
			SetFault(place);
			const uint64_t log = Log::LastNumber();
			Run("example.faulty/Task");
			CHECK(WaitForLog(log, "thrown in " + std::string(place)));
		}
		for (const char* place : {"SettingsChanged", "EditorSettingsChanged"})
		{
			SetFault(place);
			const uint64_t log = Log::LastNumber();
			Run("Plugin.SetForUser", R"({"Plugin": "example.faulty", "Values": {"Number": 1}})");
			CHECK(WaitForLog(log, "thrown in " + std::string(place)));
		}
	}
	SUBCASE("in its assets")
	{
		SetFault("SameProvider"); // Their assets would have the same ids.
		CHECK(Contains(WriteJson(Use(s_Faulty)), "there is already an asset provider 'Things' in this plugin"));
		SetFault("");
		Reload(s_Faulty);
		REQUIRE(WriteTextFile(Project / "A.thing", "x"));
		for (const char* place : {"ListCompanions", "Open", "Parts", "List"})
		{
			INFO(place);
			SetFault(place);
			const uint64_t log = Log::LastNumber();
			REQUIRE(WriteTextFile(Project / "A.thing", place));
			Run("Asset.Refresh");
			CHECK(WaitForLog(log, "thrown in " + std::string(place)));
			CHECK(FindAsset("example.faulty/Thing", "A"));
			SetFault("");
			REQUIRE(WriteTextFile(Project / "A.thing", "again"));
			Run("Asset.Refresh");
			CHECK(FindAsset("example.faulty/Thing", "One"));
		}
		for (const auto& [place, name] : {std::pair("ReadFile", "A"), std::pair("ReadProvided", "One")})
		{
			SetFault(place);
			const AssetId id = FindAsset("example.faulty/Thing", name);
			REQUIRE(id);
			const Result<std::shared_ptr<const void>> data = Editor->Assets().Load(id, "example.faulty/Thing");
			REQUIRE_FALSE(data);
			CHECK(Contains(data.GetError().Describe(), "thrown in " + std::string(place)));
			SetFault("");
			CHECK(Editor->Assets().Load(id, "example.faulty/Thing"));
		}
		const PluginThumbnail* const painter = Editor->ForWindow().ThumbnailFor("example.faulty/Thing");
		REQUIRE(painter);
		const auto thing = Editor->Assets().Load(FindAsset("example.faulty/Thing", "A"), "example.faulty/Thing");
		REQUIRE(thing);
		const auto paint = [&]
		{
			Image picture;
			const Result<void> good = Editor->CallPlugin(
				[&]() -> Result<void>
				{
					Result<Image> painted = painter->Paint(thing->get(), 8);
					if (!painted)
						return painted.GetError();
					picture = painted.Take();
					return {};
				},
				true);
			return good ? std::format("{} x {}", picture.Width, picture.Height) : good.GetError().Describe();
		};
		CHECK_EQ(paint(), "8 x 4");
		SetFault("Thumbnail");
		CHECK(Contains(paint(), "thrown in Thumbnail"));
		CHECK(Contains(StatusOf(s_Faulty).Failures.back(), "thrown in Thumbnail"));
		const std::string scene = Text();
		SetFault("EditInThumbnail");
		CHECK_EQ(paint(), "8 x 4"); // Only what it asked for was refused.
		CHECK_EQ(Text(), scene);
		SetFault("");
		CHECK_EQ(paint(), "8 x 4");
	}
	SUBCASE("in the name of an icon")
	{
		const auto isWarned = [&]
		{
			const uint64_t log = Log::LastNumber();
			Use(s_Faulty);
			const std::vector<LogEntry> entries = Log::ReadAfter(log);
			Use(s_Faulty, false);
			return std::ranges::any_of(entries, [](const LogEntry& entry)
				{ return Contains(entry.Message, "example.faulty gives an icon to 'example.faulty/Ghost'"); });
		};
		CHECK_FALSE(isWarned()); // Its provider may still bring assets of this kind.
		SetFault("NoProvider");
		CHECK(isWarned());
	}
	SUBCASE("in its data")
	{
		Use(s_Faulty);
		const std::string id = Create("a");
		SetFault("Check");
		CHECK(Contains(
			FailureOf("Component.Add", With(R"({"Entities": [$1], "Component": "example.faulty/Part"})", {id})),
			"thrown in Check"));
		SetFault("");
		Run("Component.Add", With(R"({"Entities": [$1], "Component": "example.faulty/Part"})", {id}));
		Run("Scene.Save", R"({"Path": "Main.scene"})");
		std::string saved = *ReadTextFile(Project / "Main.scene");
		SetVersion(saved, "example.faulty/Part", "2", "1");
		REQUIRE(WriteTextFile(Project / "Main.scene", saved));
		SetFault("Upgrade");
		CHECK(Contains(WriteJson(Run("Scene.Open", R"({"Path": "Main.scene"})")), "thrown in Upgrade"));
		Run("Scene.Save");
		CHECK_EQ(*ReadTextFile(Project / "Main.scene"), saved);
	}
	SUBCASE("in a game")
	{
		Use(s_Faulty);
		SetFault("System");
		for (int game = 0; game < 2; game++)
		{
			const uint64_t log = Log::LastNumber();
			Run("Play.Start", R"({"Paused": true})");
			Run("Play.Step", R"({"Frames": 10})");
			CHECK_EQ(std::ranges::count_if(Log::ReadAfter(log),
						 [](const LogEntry& entry) { return Contains(entry.Message, "thrown in System"); }),
				1); // Not in each step.
			CHECK_EQ(StatusOf(s_Faulty).Failures.size(), 1);
			// The others go on.
			const Json buoy = Run("Entity.Find", R"({"Components": ["example.buoys/Buoy"]})");
			CHECK_EQ(buoy.Find("Entities")->AsArray().size(), 1);
			CHECK(Contains(FailureOf("Plugin.Reload", R"({"Plugin": "example.faulty"})"), "Play.Stop"));
			Run("Play.Stop");
		}
	}
	SUBCASE("in its update")
	{
		Use(s_Faulty);
		SetFault("Update");
		const uint64_t log = Log::LastNumber();
		for (int i = 0; i < 10; i++)
			Editor->Poll();
		CHECK_EQ(std::ranges::count_if(Log::ReadAfter(log),
					 [](const LogEntry& entry) { return Contains(entry.Message, "thrown in Update"); }),
			1);
		CHECK_EQ(StatusOf(s_Faulty).Failures.size(), 1);
	}
	SUBCASE("in its actions")
	{
		SetFault("NoControls");
		CHECK(Contains(WriteJson(Use(s_Faulty)), "the action Break has no default controls"));
		SetFault("SameAction");
		CHECK(Contains(WriteJson(Reload(s_Faulty)), "example.faulty already has an action Break"));
	}
	SUBCASE("in its transport")
	{
		SetFault("TransportName");
		CHECK(Contains(WriteJson(Use(s_Faulty)), "'udp:' belong to the engine"));
		CHECK_EQ(Editor->Transports().size(), 3); // The engine's, and that of the other plugin.
		SetFault("");
		Reload(s_Faulty);
		const auto open = [&] { return OpenTransport(Editor->Transports(), "faulty:a", 0); };
		SetFault("NoTransport");
		CHECK(Contains(open().GetError().Message, "opened nothing"));
		SetFault("OpenTransport");
		CHECK(Contains(open().GetError().Message, "thrown in OpenTransport"));

		// Whatever fails, whoever uses it hears of the end of each connection once, and of nothing else.
		for (const char* place :
			{"Listen", "Address", "StopListening", "Connect", "Close", "Send", "Flush", "UpdateTransport", "Numbers"})
		{
			INFO(place);
			SetFault("");
			const std::unique_ptr<Transport> way = open().Take();
			REQUIRE(way->Listen("faulty:a"));
			const ConnectionId closed = *way->Connect("faulty:a"), kept = *way->Connect("faulty:a");
			std::vector<TransportEvent> events;
			way->Update(0, events);
			REQUIRE_EQ(events.size(), 4);
			events.clear();
			REQUIRE(way->Send(kept, 0, Delivery::Reliable, {}));
			SetFault(place);
			static_cast<void>(way->Listen("faulty:b"));
			static_cast<void>(way->Address());
			way->StopListening();
			static_cast<void>(way->Connect("faulty:b"));
			way->Close(closed);
			CHECK(way->Send(kept, 0, Delivery::Reliable, {}));
			way->Flush();
			static_cast<void>(way->Numbers(kept));
			SetFault(place == std::string_view("UpdateTransport") ? place : "");
			way->Update(0, events);
			way->Update(0, events);
			CHECK_EQ(std::ranges::count(events, kept, &TransportEvent::Connection), 1);
			CHECK_EQ(std::ranges::count(events, closed, &TransportEvent::Connection), 0);
			CHECK(std::ranges::all_of(events, [](const TransportEvent& event)
				{ return event.What == TransportEvent::Kind::Closed && Contains(event.Reason, "error in its code"); }));
			CHECK_EQ(way->Address(), "");
			CHECK_FALSE(way->Connect("faulty:a"));
		}
	}
	SUBCASE("in its lobbies")
	{
		SetFault("LobbyName");
		CHECK(Contains(WriteJson(Use(s_Faulty)), "the lobby service 'local' is already provided by the engine"));
		CHECK_EQ(Editor->Lobbies().size(), 2); // The engine's, and those of the other plugin.
		SetFault("");
		Reload(s_Faulty);
		const auto open = [&] { return OpenLobbies(Editor->Lobbies(), "faulty"); };
		SetFault("NoLobbies");
		CHECK(Contains(open().GetError().Message, "opened nothing"));
		SetFault("OpenLobbies");
		CHECK(Contains(open().GetError().Message, "thrown in OpenLobbies"));

		// Whatever fails, whoever waits for an answer gets one, and after that everything says why it does nothing.
		const LobbyGame game{"test.boats", 1};
		const Lobby lobby{.Address = "memory:a", .Name = "Ann", .Members = 1, .Max = 2};
		for (const char* place : {"OpenLobby", "CloseLobby", "FindLobbies", "UpdateLobbies", "ConnectLobbies", "MyName",
				 "Friends", "Invite", "TakeInvitation"})
		{
			INFO(place);
			SetFault("");
			const std::unique_ptr<LobbyService> service = open().Take();
			REQUIRE(service->Open(game, lobby));
			REQUIRE(service->Find(game, {}));
			CHECK(service->Update(0) == LobbyAnswer{.Lobbies = {lobby}});
			CHECK_FALSE(service->Update(0));
			REQUIRE(service->Find(game, {}));
			SetFault(place);
			const bool isLooking = place != std::string_view("FindLobbies");
			if (!isLooking)
				CHECK_FALSE(service->Find(game, {}));
			static_cast<void>(service->Open(game, lobby));
			service->Close();
			static_cast<void>(service->Connect());
			static_cast<void>(service->MyName());
			static_cast<void>(service->Friends());
			static_cast<void>(service->Invite("1"));
			static_cast<void>(service->TakeInvitation(game));
			const std::optional<LobbyAnswer> answer = service->Update(0);
			REQUIRE_EQ(answer.has_value(), isLooking);
			CHECK((!answer || Contains(answer->Problem, "error in its code")));
			SetFault("");
			CHECK_FALSE(service->Update(0));
			CHECK_EQ(service->MyName(), "");
			CHECK(service->Friends().empty());
			CHECK(Contains(service->Open(game, lobby).GetError().Message, "error in its code"));
			CHECK_FALSE(service->Connect());
			CHECK_FALSE(service->Invite("1"));
			CHECK_FALSE(service->TakeInvitation(game));
		}
	}
	SUBCASE("in what scripts call")
	{
		Use(s_Faulty);
		Run("Play.Start", R"({"Paused": true})");
		Run("Play.Step", R"({"Frames": 1})");
		const char* call = R"json({"Text": "Plugins['example.faulty'].Fail()"})json";
		Run("Script.Run", call);
		SetFault("Function");
		for (int i = 0; i < 2; i++)
			CHECK(Contains(FailureOf("Script.Run", call), "thrown in Function"));
		CHECK_EQ(StatusOf(s_Faulty).Failures.size(), 1);
		SetFault("");
		Run("Script.Run", call);
		Run("Play.Stop");
	}
	SetFault("");
	CHECK(IsActive(s_Buoys));
}

TEST_CASE_FIXTURE(PluginFixture, "Plugins are loaded and taken out again and again")
{
	std::shared_ptr<const void> held;
	for (int i = 0; i < 12; i++)
	{
		Use(s_Buoys);
		Use(s_Faulty);
		Run("example.buoys/PlaceRow");
		REQUIRE_EQ(CountCopies(), held ? 5 : 4);
		// An asset that somebody goes on using keeps the code it needs, and that alone.
		if (i % 3 == 0)
			held = *Editor->Assets().Load(FindAsset("example.faulty/Thing", "One"), "example.faulty/Thing");
		if (i % 4 == 1)
			Run("Play.Start", "{}"); // Its world has components of the plugin, and a system.
		if (i % 4 == 1)
			Run("Play.Stop");
		Use(s_Faulty, false);
		Use(s_Buoys, false);
		REQUIRE_EQ(CountCopies(), held ? 1 : 0);
		if (i % 3 == 1)
			held.reset();
		REQUIRE_EQ(CountCopies(), held ? 1 : 0);
	}
	Use(s_Buoys);
	Run("Play.Start");
	Editor.reset(); // In the middle of a game.
	CHECK_EQ(CountCopies(), 0);
}

TEST_CASE_FIXTURE(PluginFixture, "A plugin that ended the program is left out until somebody wants it again")
{
	// What is there when the program ended while it loaded the plugin. No program has this number.
	const std::filesystem::path marker = User / "PluginsBeingLoaded" / s_Buoys;
	REQUIRE(WriteTextFile(marker, "2147483644"));
	CHECK(Contains(WriteJson(Use(s_Buoys)), "the program crashed last time"));
	CHECK_FALSE(IsActive(s_Buoys));
	CHECK(Reload(s_Buoys).Find("Problems")->AsArray().empty());
	CHECK(IsActive(s_Buoys));
	CHECK_FALSE(std::filesystem::exists(marker));
}

TEST_CASE_FIXTURE(PluginFixture, "An agent has the tools of a plugin and is told when they come and go")
{
	McpServer mcp([this](std::string_view command, const Json& arguments) { return Editor->Run(command, arguments); });
	const auto call = [&](const std::string& name, const std::string& arguments = "{}")
	{
		return mcp.Answer(R"({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":")" + name +
						  R"(","arguments":)" + arguments + "}}");
	};
	const auto list = [&] { return mcp.Answer(R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})"); };
	mcp.Answer(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{"protocolVersion":"2025-11-25"}})");
	CHECK_FALSE(Contains(list(), "example_buoys_PlaceRow"));
	CHECK_EQ(mcp.TakeNotice(), "");
	call("Plugin_Use", R"({"Plugin": "example.buoys"})");
	CHECK(Contains(mcp.TakeNotice(), "notifications/tools/list_changed"));
	CHECK_EQ(mcp.TakeNotice(), ""); // Once is enough.
	CHECK(Contains(call("example_buoys_PlaceRow"), "Entities"));
	CHECK(Contains(list(), "example_buoys_PlaceRow"));
	CHECK_EQ(mcp.TakeNotice(), "");
	call("Edit_Undo");
	call("Edit_Undo");
	CHECK(Contains(mcp.TakeNotice(), "list_changed"));
}

TEST_CASE_FIXTURE(PluginFixture, "Saved settings that cannot be read are not lost")
{
	const std::filesystem::path file = User / "PluginSettings" / (s_Buoys + ".json");
	const std::string wrong = R"({"format": 1, "kind": "PluginSettings", "version": 1, "settings": {"Greeting": 7}})";
	REQUIRE(WriteTextFile(file, wrong));
	Run("Project.Set",
		R"({"Values": {"Plugins": [{"Id": "example.buoys", "Version": "1.0", "Settings": {"MostSides": "many"}}]}})");
	REQUIRE(IsActive(s_Buoys));
	const Json about = Run("Plugin.Read", R"({"Plugin": "example.buoys"})");
	CHECK_FALSE(about.Find("ForUser")->Find("Problem")->IsNull());
	CHECK_FALSE(about.Find("ForProject")->Find("Problem")->IsNull());
	CHECK(Contains(FailureOf("Plugin.SetForUser", R"({"Plugin": "example.buoys", "Values": {"Greeting": "a"}})"),
		"cannot be read and would be lost"));
	CHECK(Contains(FailureOf("Plugin.SetForProject", R"({"Plugin": "example.buoys", "Values": {"MostSides": 5}})"),
		"cannot be read and would be lost"));
	CHECK_EQ(*ReadTextFile(file), wrong);
}

TEST_SUITE_END();
