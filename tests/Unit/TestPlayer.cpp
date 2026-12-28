// What plays exported games, as far as it can be tried without one. The games themselves are in Editor/TestExport.cpp.
#include "Engine/Core/File.h"
#include "Engine/Game/EngineTypes.h"
#include "Engine/Platform/Folders.h"
#include "Engine/Platform/Process.h"
#include "Engine/Player/Recording.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

using namespace Engine;

TEST_SUITE_BEGIN("Player");

namespace
{

std::string FailureOf(const std::filesystem::path& folder, const char* recording)
{
	const std::filesystem::path file = folder / "Recording.json";
	REQUIRE(WriteTextFile(file, recording));
	const Result<Recording> read = LoadRecording(file);
	REQUIRE_FALSE(read);
	CHECK_EQ(read.GetError().File, PathToUtf8(file));
	return read.GetError().Message;
}

std::string RuntimeProgram()
{
#ifdef _WIN32
	return "Player/runtime.exe";
#else
	return "Player/runtime";
#endif
}

} // namespace

TEST_CASE("A recording with a mistake is refused with its place")
{
	const Tests::TemporaryFolder folder;
	CHECK_NE(
		FailureOf(folder.Path(), R"({"Input": [{"Control": "Spcae"}]})").find("Input[0].Control"), std::string::npos);
	CHECK_NE(FailureOf(folder.Path(), R"({"Steps": 0})").find("Steps"), std::string::npos);
	CHECK_EQ(FailureOf(folder.Path(), R"({"Input": [{"Step": 9, "Control": "A"}, {"Step": 5, "Control": "B"}]})"),
		"Input[1] is at step 5, after one at step 9. They have to be in the order in which they happen");
	CHECK_EQ(FailureOf(
				 folder.Path(), R"({"Steps": 7, "Input": [{"Step": 7, "Control": "A"}, {"Step": 8, "Control": "B"}]})"),
		"Input[1] is at step 8, but there are only 7 Steps");
	CHECK_EQ(FailureOf(folder.Path(), R"({"Pictures": [{"Step": 120, "File": "a.png"}]})"),
		"Pictures[0] is at step 120, but there are only 60 Steps");
	CHECK_FALSE(LoadRecording(folder / "None.json"));
}

TEST_CASE("What was recorded is pressed again at the step it is for")
{
	ProjectSettings settings;
	settings.Input.Actions = {{.Name = "Jump", .Bindings = {{InputControl::Space}}},
		{.Name = "Turn", .Kind = ActionKind::Axis, .Bindings = {{InputControl::MouseX}}}};
	ComponentRegistry registry;
	AddEngineComponents(registry);
	AssetDatabase assets;
	Simulation game(std::make_unique<World>(registry), assets, settings, {});
	CHECK(game.HoldsPointer()); // The mouse turns something, and no menu is open.

	Recording recording;
	recording.Steps = 6;
	recording.Input = {{.Step = 2, .Control = InputControl::Space, .Value = 1}, {.Step = 3, .Pointer = {30, 40}},
		{.Step = 4, .Control = InputControl::Space, .Value = 0}, {.Step = 5, .Pointer = {25, 40}}};
	std::string held;
	std::vector<float> turned;
	std::vector<vec2> pointers;
	REQUIRE(Replay(game, recording,
		[&](uint64_t) -> Result<void>
		{
			held += game.Input().Find("Jump")->IsDown ? '#' : '.';
			turned.push_back(game.Input().Find("Turn")->Value.x);
			pointers.push_back(game.Input().Pointer());
			return {};
		}));
	CHECK_EQ(game.StepCount(), 6);
	CHECK_EQ(held, ".##...");
	CHECK_EQ(turned, std::vector<float>{0, 0, 30, 0, -5, 0});
	CHECK_EQ(pointers[1], vec2(0, 0));
	CHECK_EQ(pointers[3], vec2(30, 40)); // A key does not move it.
	CHECK_EQ(pointers[5], vec2(25, 40));

	recording.Input = {{.Step = 2, .Click = *EntityId::Parse("00000000000000a4")}};
	const Result<void> failed = Replay(game, recording, [](uint64_t) { return Result<void>(); });
	REQUIRE_FALSE(failed);
	CHECK_EQ(failed.GetError().Message, "step 2: there is no entity 00000000000000a4 to click");
}

TEST_CASE("Another program is run to its end")
{
	const Result<ProgramEnd> good = RunToEnd(ProgramFolder() / RuntimeProgram(), {"--help"}, 60);
	REQUIRE_MESSAGE(good.IsOk(), good.GetError().Describe());
	CHECK_EQ(good->Code, 0);
	CHECK_NE(good->Output.find("--replay <file>"), std::string::npos);

	// With what is wrong, and with arguments that need care.
	const Result<ProgramEnd> wrong = RunToEnd(ProgramFolder() / RuntimeProgram(), {"--a \"b\" \\\"c\\"}, 60);
	REQUIRE(wrong);
	CHECK_EQ(wrong->Code, 1);
	CHECK_MESSAGE(wrong->Errors.find("there is no option --a \"b\" \\\"c\\,") != std::string::npos, wrong->Errors);

	const Result<ProgramEnd> none = RunToEnd(ProgramFolder() / "None.exe", {}, 60);
	REQUIRE_FALSE(none);
	CHECK_NE(none.GetError().Describe().find("None.exe"), std::string::npos);
}

TEST_SUITE_END();
