// Light that is baked in the editor, by commands and a little at a time. How right it is: TestGlobalIllumination.
#include "Editor/SessionFixture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/File.h"
#include "Engine/Render/BakedLight.h"
#include "Engine/Render/GlobalIllumination.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <chrono>
#include <functional>
#include <thread>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct BakingFixture : SessionFixture
{
	BakingFixture()
	{
		Editor = std::make_unique<Session>(Components, MakeEngineSystems());
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder / "Game")}})));
		Run("Scene.Save", R"({"Path": "Scenes/Hall.scene"})");
		Floor = Put(
			"Floor", R"({"Transform": {"Position": [0, -0.1, 0], "Scale": [6, 0.2, 6]}, "MeshRenderer": {"Mesh": ")" +
						 BuiltInMesh("Cube").ToText() + "\"}}");
		Lamp = Put("Lamp", R"({"Transform": {"Position": [0, 2, 0]}, "PointLight": {"Intensity": 20}})");
		Box = Put("Box", R"({"Transform": {"Position": [0, 1, 0]}, "GlobalIllumination": {"Size": [6, 3, 6]}})");
		CanTrace = (*Editor->Renderer())->CanTraceRays();
	}
	std::string Put(const std::string& name, const std::string& components)
	{
		return Run(
			"Entity.Create", "{\"Name\": \"" + name + "\", \"Parent\": null, \"Components\": " + components + "}")
			.Find("Entity")
			->AsString();
	}
	// As the editor does while its window is drawn.
	void Wait()
	{
		WaitUntil([&] { return !Editor->Baking().IsRunning(); });
	}
	void WaitUntil(const std::function<bool()>& isDone)
	{
		const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60);
		while (!isDone())
		{
			REQUIRE(std::chrono::steady_clock::now() < end);
			Editor->Poll();
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	}
	std::string BakedBy(const std::string& box) const
	{
		const AssetEntry* entry = Editor->Assets().Find(Get<GlobalIllumination>(box).Baked);
		return entry ? entry->Path : "none";
	}
	size_t Steps() const { return Editor->GetHistory().Steps().size(); }

	Tests::TemporaryFolder Folder;
	std::string Box, Lamp, Floor;
	bool CanTrace = false;
};

} // namespace

TEST_SUITE_BEGIN("LightBaking");

TEST_CASE_FIXTURE(BakingFixture, "Light is baked beside the scene while the editor goes on, as one step")
{
	if (!CanTrace)
	{
		CHECK_NE(FailureOf("GlobalIllumination.Bake").find("with ray tracing"), std::string::npos);
		return;
	}
	const std::string before = Text();
	const size_t steps = Steps();
	const Json answer = Run("GlobalIllumination.Bake");
	CHECK_EQ(answer.Find("Files")->AsArray()[0].Find("Path")->AsString(), "Scenes/Hall Box.bakedlight");
	CHECK_FALSE(answer.Find("IsDone")->AsBool());
	CHECK_EQ(Text(), before);
	CHECK_FALSE(Run("GlobalIllumination.Read", With(R"({"Entity": $1})", {Box})).Find("Baking")->IsNull());
	Run("Entity.Rename", With(R"({"Entity": $1, "Name": "Other"})", {Box})); // Nothing stands still meanwhile.
	Wait();
	CHECK_EQ(BakedBy(Box), "Scenes/Hall Box.bakedlight");
	CHECK_EQ(Get<GlobalIllumination>(Box).Mode, LightBounce::RealTime);
	CHECK_EQ(Steps(), steps + 2);
	const Json read = Run("GlobalIllumination.Read", With(R"({"Entity": $1})", {Box}));
	CHECK_EQ(read.Find("Baked")->Find("Probes")->AsInteger(), 6 * 3 * 6);
	CHECK(read.Find("Baking")->IsNull());

	// Again into the same file, which is no step: the scene stays as it is.
	const uint32_t version = Editor->Assets().Find(Get<GlobalIllumination>(Box).Baked)->Version;
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "PointLight", "Values": {"Intensity": 5}})", {Lamp}));
	CHECK(Run("GlobalIllumination.Bake", R"({"Waits": true})").Find("IsDone")->AsBool());
	CHECK_EQ(Steps(), steps + 3);
	CHECK_EQ(BakedBy(Box), "Scenes/Hall Box.bakedlight");
	CHECK_GT(Editor->Assets().Find(Get<GlobalIllumination>(Box).Baked)->Version, version);
	Run("Edit.Undo");

	Run("Edit.Undo");
	CHECK_EQ(BakedBy(Box), "none");
	Run("Edit.Redo");
	CHECK_EQ(BakedBy(Box), "Scenes/Hall Box.bakedlight");
}

TEST_CASE_FIXTURE(BakingFixture, "Several boxes are baked one after the other, also before the scene was saved")
{
	if (!CanTrace)
		return;
	Run("Scene.New", R"({"DiscardChanges": true})");
	const std::string one = Put("Box", R"({"Transform": {}, "GlobalIllumination": {"Size": [2, 2, 2]}})");
	const std::string other = Put("Box", R"({"Transform": {}, "GlobalIllumination": {"Size": [3, 3, 3]}})");
	const std::string gone = Put("Gone", R"({"Transform": {}, "GlobalIllumination": {"Size": [3, 3, 3]}})");
	Run("GlobalIllumination.Bake");
	CHECK_EQ(Editor->Baking().Left(), 3);
	Run("Entity.Delete", With(R"({"Entities": [$1]})", {gone}));
	Wait();
	CHECK_EQ(BakedBy(one), "Scene Box.bakedlight");
	CHECK_EQ(BakedBy(other), "Scene Box 2.bakedlight");
	CHECK_FALSE(Editor->Assets().FindFile("Scene Gone.bakedlight"));
}

TEST_CASE_FIXTURE(BakingFixture, "Baking waits for the end of a game and stops with the scene")
{
	if (!CanTrace)
		return;
	Run("GlobalIllumination.Bake");
	Run("Play.Start");
	WaitUntil([&] { return Editor->Baking().IsWaiting(); });
	for (int i = 0; i < 10; i++)
		Editor->Poll();
	CHECK(Editor->Baking().IsRunning());
	CHECK_EQ(Editor->Baking().ShareOf(*EntityId::Parse(Box)), 1.0f);
	CHECK_EQ(BakedBy(Box), "none");
	Run("Play.Stop");
	Wait();
	CHECK_EQ(BakedBy(Box), "Scenes/Hall Box.bakedlight");

	Run("GlobalIllumination.Bake");
	Run("GlobalIllumination.StopBaking");
	CHECK_FALSE(Editor->Baking().IsRunning());
	// While something is dragged, which is to stay a single step.
	Run("GlobalIllumination.Bake");
	Editor->Baking().Hold(true);
	WaitUntil([&] { return Editor->Baking().IsWaiting(); });
	Editor->Baking().Hold(false);
	Wait();
	Run("GlobalIllumination.Bake");
	Run("Scene.New", R"({"DiscardChanges": true})");
	CHECK_FALSE(Editor->Baking().IsRunning());
}

TEST_CASE_FIXTURE(BakingFixture, "A copy of a box gets a file of its own, and nothing begins if one of them is wrong")
{
	if (!CanTrace)
		return;
	Run("GlobalIllumination.Bake", R"({"Waits": true})");
	const std::string copy =
		Run("Entity.Duplicate", With(R"({"Entities": [$1]})", {Box})).Find("Entities")->AsArray()[0].AsString();
	CHECK_EQ(BakedBy(copy), "Scenes/Hall Box.bakedlight");
	const uint32_t version = Editor->Assets().Find(Get<GlobalIllumination>(Box).Baked)->Version;
	Run("GlobalIllumination.Bake", With(R"({"Entities": [$1], "Waits": true})", {copy}));
	CHECK_EQ(BakedBy(Box), "Scenes/Hall Box.bakedlight");
	CHECK_EQ(Editor->Assets().Find(Get<GlobalIllumination>(Box).Baked)->Version, version);
	const std::string other = BakedBy(copy);
	CHECK_NE(other, "Scenes/Hall Box.bakedlight");
	CHECK(other.starts_with("Scenes/Hall Box"));

	// Both at once: one of them keeps the file that they share.
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "GlobalIllumination", "Values": {"Baked": $2}})",
							 {copy, Get<GlobalIllumination>(Box).Baked.ToText()}));
	Run("GlobalIllumination.Bake", R"({"Waits": true})");
	CHECK_NE(BakedBy(Box), BakedBy(copy));
	CHECK((BakedBy(Box) == "Scenes/Hall Box.bakedlight" || BakedBy(copy) == "Scenes/Hall Box.bakedlight"));

	const std::string plain = Put("Plain", R"({"Transform": {}})");
	CHECK_NE(FailureOf("GlobalIllumination.Bake", With(R"({"Entities": [$1, $2]})", {Box, plain}))
				 .find("\"Plain\" has no GlobalIllumination"),
		std::string::npos);
	CHECK_FALSE(Editor->Baking().IsRunning());

	// Stopping one of them leaves the other alone.
	Run("GlobalIllumination.Bake");
	CHECK_EQ(Editor->Baking().Left(), 2);
	Run("GlobalIllumination.StopBaking", With(R"({"Entities": [$1]})", {copy}));
	CHECK_EQ(Editor->Baking().Left(), 1);
	CHECK(Editor->Baking().ShareOf(*EntityId::Parse(Box)).has_value());
	Wait();
}

TEST_CASE_FIXTURE(BakingFixture, "A box that shows light from a plugin gets a file of its own when it is baked")
{
	if (!CanTrace)
		return;
	struct Lights : AssetProvider
	{
		std::string Name() const override { return "Lights"; }
		Result<std::vector<ProvidedAsset>> List() override
		{
			return std::vector<ProvidedAsset>{{"Hall", BakedLight::s_AssetKind, "Lights/Hall"}};
		}
		Result<std::shared_ptr<const void>> Read(const ProvidedAsset&) override
		{
			const auto light = std::make_shared<BakedLight>(BakedLight{.Count = uvec3(1), .Spacing = vec3(6)});
			MakeRoom(*light);
			return std::shared_ptr<const void>(light);
		}
	};
	Editor->Assets().AddProvider(std::make_shared<Lights>(), "Tests");
	Editor->Assets().Refresh();
	const AssetId provided = ProvidedId("Tests", "Lights", BakedLight::s_AssetKind, "Hall");
	REQUIRE(Editor->Assets().Find(provided));
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "GlobalIllumination", "Values": {"Baked": $2}})",
							 {Box, provided.ToText()}));
	Run("GlobalIllumination.Bake", R"({"Waits": true})");
	CHECK_EQ(BakedBy(Box), "Scenes/Hall Box.bakedlight");
	Run("Edit.Undo");
	CHECK_EQ(Get<GlobalIllumination>(Box).Baked, provided);
}

TEST_CASE_FIXTURE(BakingFixture, "A file that gets another name while it is baked anew stays the same asset")
{
	if (!CanTrace)
		return;
	Run("GlobalIllumination.Bake", R"({"Waits": true})");
	const AssetId baked = Get<GlobalIllumination>(Box).Baked;
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "PointLight", "Values": {"Intensity": 5}})", {Lamp}));
	Run("GlobalIllumination.Bake");
	Editor->Poll();
	Run("Asset.Move", With(R"({"Asset": $1, "Path": "Scenes/Evening.bakedlight"})", {baked.ToText()}));
	const uint32_t version = Editor->Assets().Find(baked)->Version;
	Wait();
	CHECK_EQ(Get<GlobalIllumination>(Box).Baked, baked);
	CHECK_EQ(BakedBy(Box), "Scenes/Evening.bakedlight");
	CHECK_GT(Editor->Assets().Find(baked)->Version, version);
	CHECK_FALSE(Editor->Assets().FindFile("Scenes/Hall Box.bakedlight"));
}

TEST_CASE_FIXTURE(BakingFixture, "What can never be baked is said instead of waited for")
{
	if (!CanTrace)
		return;
	// Eight boxes show their files, and there is no room for a ninth.
	Run("GlobalIllumination.Bake", R"({"Waits": true})");
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "GlobalIllumination", "Values": {"Mode": "Baked"}})", {Box}));
	for (int i = 0; i < 7; i++)
		Run("Entity.Duplicate", With(R"({"Entities": [$1]})", {Box}));
	const std::string last =
		Put("Last", R"({"Transform": {}, "GlobalIllumination": {"Size": [9, 9, 9], "Spacing": 3}})");
	const std::string bakes = With(R"({"Entities": [$1], "Waits": true})", {last});
	CHECK_NE(FailureOf("GlobalIllumination.Bake", bakes).find("too many or too large GlobalIllumination boxes"),
		std::string::npos);
	CHECK_FALSE(Editor->Baking().IsRunning());
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "Transform", "Values": {"Scale": [1e20, 1e20, 1e20]}})", {last}));
	CHECK_NE(FailureOf("GlobalIllumination.Bake", bakes).find("check its Transform"), std::string::npos);
	CHECK_FALSE(Editor->Baking().IsRunning());
}

TEST_CASE_FIXTURE(BakingFixture, "Ground that is shaped while light is baked is in the file as it was when that began")
{
	if (!CanTrace)
		return;
	Run("Entity.Delete", With(R"({"Entities": [$1]})", {Floor}));
	const std::string land =
		Run("Terrain.Create", R"({"Width": 128, "Depth": 128, "Spacing": 0.25})").Find("Entity")->AsString();
	const auto words = [&]
	{ return Editor->Assets().Load<BakedLight>(Get<GlobalIllumination>(Box).Baked).Take()->Words; };
	const auto raise = [&]
	{
		Run("Terrain.Sculpt",
			With(R"({"Entity": $1, "Tool": "Raise", "Points": [[1.5, 0, 0]], "Radius": 1.5, "Amount": 1.5})", {land}));
	};
	Run("GlobalIllumination.Bake", R"({"Waits": true})");
	const std::vector<uint32_t> flat = words();
	Run("GlobalIllumination.Bake");
	WaitUntil([&] { return Editor->Baking().ShareOf(*EntityId::Parse(Box)).value_or(1) > 0.1f; });
	raise();
	CHECK(Editor->Baking().IsRunning());
	Wait();
	CHECK_EQ(words(), flat);
	Run("GlobalIllumination.Bake", R"({"Waits": true})");
	CHECK_NE(words(), flat);
}

TEST_CASE_FIXTURE(BakingFixture, "A material that changes while light is baked is in all of the file or in none")
{
	if (!CanTrace)
		return;
	const std::string paint = Run("Asset.Create", R"({"Path": "Paint.material", "Values": {"Color": [1, 0, 0, 1]}})")
								  .Find("Asset")
								  ->AsString();
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "MeshRenderer", "Values": {"Materials": [$2]}})", {Floor, paint}));
	const auto baked = [&]
	{
		const Result<std::vector<std::byte>> bytes = ReadFile(Folder / "Game" / PathFromUtf8(BakedBy(Box)));
		REQUIRE(bytes.IsOk());
		return *bytes;
	};
	Run("GlobalIllumination.Bake", R"({"Waits": true})");
	const std::vector<std::byte> red = baked();
	Run("GlobalIllumination.Bake");
	WaitUntil([&] { return Editor->Baking().ShareOf(*EntityId::Parse(Box)).value_or(1) > 0.4f; });
	REQUIRE(Editor->Baking().IsRunning());
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Color": [0, 0, 1, 1]}})", {paint}));
	Wait();
	const std::vector<std::byte> changed = baked();
	Run("GlobalIllumination.Bake", R"({"Waits": true})");
	CHECK(changed == baked());
	CHECK(changed != red);
}

TEST_SUITE_END();
