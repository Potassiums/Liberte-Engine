// Exported games as their players see them.
#include "Editor/Agent.h"
#include "Editor/ProjectFixture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/Base64.h"
#include "Engine/Core/Image.h"
#include "Engine/Core/Log.h"
#include "Engine/Platform/Process.h"
#include "Engine/Player/GamePicture.h"
#include "Engine/Player/Player.h"
#include "Render/ReferenceImage.h"
#include "Render/Stage.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <chrono>
#include <format>
#include <thread>

using namespace Engine;
using namespace Engine::Editor;

TEST_SUITE_BEGIN("ExportedGame");

namespace
{

Json StartGame(const std::string& program, const std::vector<std::string>& arguments)
{
	const Result<ProgramEnd> end = RunToEnd(PathFromUtf8(program), arguments, 200);
	REQUIRE_MESSAGE(end.IsOk(), end.GetError().Describe());
	REQUIRE_MESSAGE(end->Code == 0, end->Errors);
	return *ReadJson(end->Output);
}

// All but those that the editor has said here as well: the project Features writes some on purpose.
std::string ProblemsOf(const Json& answer)
{
	std::set<std::string> known;
	for (const LogEntry& entry : Log::ReadAfter(0))
		known.insert(entry.Source + ": " + entry.Message);
	std::string problems;
	for (const Json& line : answer.Find("Problems")->AsArray())
		if (!known.contains(line.AsString()))
			problems += line.AsString() + "\n";
	return problems;
}

} // namespace

#ifdef _WIN32
TEST_CASE_FIXTURE(
	SessionFixture, "A packed material draws the editor's resized BC7 image without reading source pixels")
{
	Tests::TemporaryFolder folder;
	Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(folder / "Project")}})));
	Image grid(311, 153);
	for (uint32_t y = 0; y < grid.Height; y++)
		for (uint32_t x = 0; x < grid.Width; x++)
		{
			uint8_t* pixel = grid.At(x, y);
			pixel[(x / 7 + y / 9) % 3] = 255;
			pixel[3] = 255;
		}
	const auto id = Editor->Assets().Create("Grid.png", EncodePng(grid)).Take();
	Run("Asset.Set", With(R"({"Asset":$1,"Values":{"MaxSize":144}})", {id.ToText()}));
	const auto material = Run(
		"Asset.Create", With(R"({"Path":"Grid.material","Values":{"ColorTexture":$1,"IsUnlit":true}})", {id.ToText()}))
							  .Find("Asset")
							  ->AsString();
	Run("Entity.Create",
		With(R"({"Name":"Box","Components":{"Transform":{},"MeshRenderer":{"Mesh":$1,"Materials":[$2]}}})",
			{BuiltInMesh("Cube").ToText(), material}));
	Run("Scene.Save", R"({"Path":"Scenes/Main.scene"})");
	Run("Project.Set", R"({"Values":{"StartScene":"Scenes/Main.scene"}})");
	Run("Project.Save");
	Run("Project.Export", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(folder / "Export")}})));
	const auto packed = PackedGame::Open(folder / "Export", folder / "User");
	REQUIRE(packed.IsOk());
	auto& assets = (*packed)->Assets();
	const auto here = Editor->Renderer();
	REQUIRE(here.IsOk());
	const auto there = SceneRenderer::Create(**Editor->Card(), assets);
	REQUIRE(there.IsOk());
	const auto scene = GatherScene(Editor->Scene(), (*here)->Animations());
	RenderView view;
	view.Eye.Position = {0, 0, 2};
	view.Dither = false;
	const auto first = (*here)->Picture(scene, view, {256, 256});
	const auto second = (*there)->Picture(scene, view, {256, 256});
	REQUIRE(first.IsOk());
	REQUIRE(second.IsOk());
	CHECK(Compare(*first, *second, 0).Share == 0);
	CHECK((*there)->TextureBytes() > 0);
	CHECK((*here)->TextureBytes() == (*there)->TextureBytes());
	CHECK_FALSE(assets.WasRead(id));
	CHECK((*Editor->Card())->ErrorCount() == 0);
}
#endif

TEST_CASE("An exported game looks as in the editor")
{
	for (const char* name : {"Lanterns", "Features"})
	{
		CAPTURE(name);
		ProjectFixture stage(name);
		const std::filesystem::path target = stage.Temporary / "Game";
		if (stage.Name == "Features")
			stage.ExpectNobodyElse();
		const Json exported =
			stage.Run("Project.Export", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(target)}})));
		const std::string program = exported.Find("Program")->AsString();

		stage.Start(5);
		stage.Step(50);
		const Json answer = stage.Run("Render.Screenshot", R"({"Width": 640, "Height": 360})");
		const Result<Image> here = DecodePng(*DecodeBase64(answer.Find("Picture")->Find("Data")->AsString()));
		REQUIRE(here.IsOk());

		REQUIRE(WriteTextFile(stage.Temporary / "Recording.json",
			R"({"Seed": 5, "Steps": 50, "Width": 640, "Height": 360, "Pictures": [{"Step": 50, "File": "There.png"}]})"));
		const Json played = StartGame(program, {"--replay", PathToUtf8(stage.Temporary / "Recording.json")});
		CHECK_EQ(ProblemsOf(played), "");
		const Result<Image> there = LoadPng(stage.Temporary / "There.png");
		REQUIRE_MESSAGE(there.IsOk(), there.GetError().Describe());
		const ImageDifference difference = Compare(*here, *there, 6);
		CHECK_LT(difference.Share, 0.002);
		if (difference.Share >= 0.002) // To look at them.
		{
			CHECK(SavePng(PathFromUtf8(OUTPUT_FOLDER) / std::format("Exported{}Editor.png", name), *here));
			CHECK(SavePng(PathFromUtf8(OUTPUT_FOLDER) / std::format("Exported{}Game.png", name), *there));
		}

		// The real window with its pictures, which only is not shown.
		const Json hidden = StartGame(program, {"--hidden", "--rounds", "40"});
		CHECK_EQ(hidden.Find("Rounds")->AsInteger(), 40);
		CHECK_GT(hidden.Find("Steps")->AsInteger(), 0);
		CHECK_EQ(hidden.Find("GraphicsErrors")->AsInteger(), 0);
		CHECK_EQ(ProblemsOf(hidden), "");
	}
}

TEST_CASE("A new play area has its lines from the first picture on, and in the exported game")
{
	const Tests::TemporaryFolder folder;
	const std::filesystem::path project = folder / "Area", target = folder / "Game";
	SessionFixture stage(MakeEngineSystems());
	stage.Run("Project.Create",
		WriteJson(Json::MakeObject({{"Folder", PathToUtf8(project)}, {"Name", "Area"}, {"Scene", "PlayArea"}})));
	const auto picture = [&](const char* arguments)
	{
		const Json answer = stage.Run("Render.Screenshot", arguments);
		Result<Image> image = DecodePng(*DecodeBase64(answer.Find("Picture")->Find("Data")->AsString()));
		REQUIRE(image.IsOk());
		return image.Take();
	};
	// The build has compiled its shader, so there is nothing to wait for.
	stage.Editor->Shaders().Poll();
	CHECK_FALSE(stage.Editor->Shaders().IsBusy());
	CHECK_EQ(
		Tests::CheckAgainstReference("PlayArea",
			picture(
				R"({"Width": 960, "Height": 540, "From": [15, 9.5, 19], "At": [-1.1, 0.4, -5], "FieldOfView": 40})")),
		"");
	CHECK_EQ(
		Tests::CheckAgainstReference("PlayAreaRamps",
			picture(
				R"({"Width": 960, "Height": 540, "From": [-3.5, 2.6, -1.5], "At": [-6.5, 0.7, -8.5], "FieldOfView": 55})")),
		"");

	const Json exported = stage.Run("Project.Export", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(target)}})));
	stage.Run("Play.Start", R"({"Paused": true, "Seed": 5})");
	stage.Run("Play.Step", R"({"Frames": 20})");
	const Image here = picture(R"({"Width": 640, "Height": 360})");
	REQUIRE(WriteTextFile(folder / "Recording.json",
		R"({"Seed": 5, "Steps": 20, "Width": 640, "Height": 360, "Pictures": [{"Step": 20, "File": "There.png"}]})"));
	const Json played =
		StartGame(exported.Find("Program")->AsString(), {"--replay", PathToUtf8(folder / "Recording.json")});
	CHECK_EQ(ProblemsOf(played), "");
	const Result<Image> there = LoadPng(folder / "There.png");
	REQUIRE_MESSAGE(there.IsOk(), there.GetError().Describe());
	CHECK_LT(Compare(here, *there, 6).Share, 0.002);
	CHECK_EQ((*stage.Editor->Card())->ErrorCount(), 0);
}

TEST_CASE("A game whose window is put away waits, unless others play in it")
{
	const Tests::TemporaryFolder folder;
	{
		ProjectFixture stage("Lanterns");
		stage.Run("Project.Export", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(folder / "Game")}})));
	}
	Result<std::unique_ptr<PackedGame>> packed = PackedGame::Open(folder / "Game", folder / "User");
	REQUIRE_MESSAGE(packed.IsOk(), packed.GetError().Describe());
	REQUIRE((*packed)->Begin(1, false, true).IsOk());
	const Result<std::unique_ptr<Player>> player = Player::Open(packed.Take(), false);
	REQUIRE_MESSAGE(player.IsOk(), player.GetError().Describe());
	Simulation& game = (*player)->Game();
	const auto play = [&]
	{
		const uint64_t before = game.StepCount();
		for (int i = 0; i < 10; i++)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(20));
			REQUIRE((*player)->Round());
		}
		return game.StepCount() - before;
	};
	CHECK_GT(play(), 0);
	int width = 0, height = 0;
	GLFWwindow* const window = (*player)->Screen().Native();
	glfwGetWindowSize(window, &width, &height);
	glfwSetWindowSize(window, width, 0); // Is to the game what a minimized one is.
	REQUIRE_EQ((*player)->Screen().PixelSize().y, 0);
	CHECK_EQ(play(), 0);
	REQUIRE(game.Network().BeginFromOutside(true, "memory:away", {}).IsOk());
	CHECK_EQ(play(), 0); // It hears of that in its next step,
	glfwSetWindowSize(window, width, height);
	CHECK_GT(play(), 0);
	glfwSetWindowSize(window, width, 0);
	CHECK_GT(play(), 0);
	game.Network().LeaveFromOutside();
	play();
	CHECK_EQ(play(), 0);
	CHECK_EQ((*player)->Card().ErrorCount(), 0);
}

TEST_CASE("A picture between two steps of a game shows everything halfway")
{
	Tests::Stage stage;
	const Entity cube =
		stage.Put("Cube", "Cube", {.Color = vec4(0.7f, 0.1f, 0.05f, 1)}, vec3(-1, 0, 0), vec3(0, 20, 0));
	stage.Put("Floor", "Cube", {.Color = vec4(0.4f, 0.4f, 0.4f, 1)}, vec3(0, -2, 0), vec3(0), vec3(8, 1, 8));
	const Entity sun = stage.Put("Sun", vec3(0), vec3(-50, 30, 0));
	stage.Scene->Add<DirectionalLight>(sun);
	const Entity eye = stage.Put("Eye", vec3(0, 1, 6));
	stage.Scene->Add<Camera>(eye);
	const EntityId moved = stage.Scene->IdOf(cube), seen = stage.Scene->IdOf(eye);
	const auto place = [&](World& world, float share)
	{
		world.TryGet<Transform>(world.Find(moved))->Position.x = -1 + 0.8f * share;
		world.TryGet<Transform>(world.Find(seen))->Position.y = 1 + 0.6f * share;
	};
	const auto play = [&](float first, float second, double share)
	{
		Simulation game(stage.Scene->Copy(), stage.Assets, ProjectSettings(),
			{{"Move", "test", [&](StepContext& step) { place(step.Content, step.Step == 1 ? first : second); }}});
		GamePicture picture(*stage.Renderer);
		game.Step();
		REQUIRE(picture.Take(*stage.Card, game, {320, 180}).IsOk());
		game.Step();
		Result<Image> taken = picture.Take(*stage.Card, game, {320, 180}, share);
		REQUIRE_MESSAGE(taken.IsOk(), taken.GetError().Describe());
		return taken.Take();
	};
	const Image between = play(0, 1, 0.5);
	CHECK_LT(Compare(between, play(0.5f, 0.5f, 1), 2).Share, 0.001);
	CHECK_GT(Compare(between, play(1, 1, 1), 2).Share, 0.02);
	CHECK_EQ(Compare(play(0, 1, 1), play(1, 1, 1), 0).Share, 0);
}

TEST_CASE("Clouds of a game stay where they are when its wind stops")
{
	Tests::Stage stage;
	stage.Scene->Add<Camera>(stage.Put("Eye", vec3(0, 2, 0), vec3(40, 0, 0)));
	const Entity sky = stage.Scene->Create("Sky");
	const EntityId air = stage.Scene->IdOf(sky);
	stage.Scene->Add<Atmosphere>(sky, {.Time = 12, .HighClouds = 0, .CloudCover = 0.5f});
	const auto play = [&](float first, float last)
	{
		Simulation game(stage.Scene->Copy(), stage.Assets, ProjectSettings(),
			{{"Wind", "test", [&](StepContext& step)
				{
					step.Content.TryGet<Atmosphere>(step.Content.Find(air))->WindSpeed = step.Step < 60 ? first : last;
				}}});
		for (int i = 0; i < 60; i++)
			game.Step();
		GamePicture picture(*stage.Renderer);
		Result<Image> taken = picture.Take(*stage.Card, game, {320, 180});
		REQUIRE_MESSAGE(taken.IsOk(), taken.GetError().Describe());
		return taken.Take();
	};
	const Image blown = play(1000, 1000);
	CHECK_EQ(Compare(blown, play(1000, 0), 0).Share, 0);
	CHECK_GT(Compare(blown, play(0, 0), 6).Share, 0.1);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_SUITE_END();

namespace
{

// The game stays in the output's folder, where one can play it.
void CheckPicture(const std::string& name, int64_t step)
{
	ProofGame game(name);
	const std::string program = game.Export(PathFromUtf8(OUTPUT_FOLDER) / "Games" / name);
	const Json moment = Json::MakeArray({Json::MakeObject({{"Step", step}, {"File", "Moment.png"}})});
	CHECK_EQ(game.Play(program, moment), game.Expected());
	const Result<Image> picture = LoadPng(game.Temporary / "Moment.png");
	REQUIRE_MESSAGE(picture.IsOk(), picture.GetError().Describe());
	CHECK_EQ(Tests::CheckAgainstReference("Game" + name, *picture), "");
}

} // namespace

// Each a suite of its own, as in tests/Editor/TestProofGames.cpp.
TEST_CASE("The falling blocks of an agent look as they did" * doctest::test_suite("ProofBlocks"))
{
	CheckPicture("Blocks", 299);
}

TEST_CASE("The islands of an agent look as they did" * doctest::test_suite("ProofIslands"))
{
	CheckPicture("Islands", 1413);
}

TEST_CASE("The fox of an agent looks as it did" * doctest::test_suite("ProofAcorns"))
{
	CheckPicture("Acorns", 1043);
}
