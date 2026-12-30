// A project made into a game that is played without the editor: what is in its folder, that it is the same game, and
// what keeps it from being made.
#include "Editor/Export/Exporter.h"
#include "Editor/Export/ProgramResources.h"
#include "Editor/ProjectFixture.h"
#include "Editor/Window/Modelling/Modeller.h"
#include "Editor/WindowFixture.h"
#include "Engine/Assets/Material.h"
#include "Engine/Core/Product.h"
#include "Engine/Platform/Folders.h"
#include "Engine/Platform/Process.h"
#include "Engine/Player/PackedGame.h"
#include "Engine/Player/Recording.h"
#include "Engine/Plugin/PluginModule.h"
#include "Engine/PluginApi/PluginStamp.h"
#include "Engine/Render/KeptTextures.h"
#include "Engine/Terrain/GroundFile.h"
#include "Engine/Terrain/Terrain.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#ifdef _WIN32
#include <windows.h>
#endif

using namespace Engine;
using namespace Engine::Editor;

TEST_SUITE_BEGIN("Export");

namespace
{

#ifdef _WIN32
constexpr const char* s_Ending = ".exe";
#else
constexpr const char* s_Ending = "";
#endif

std::set<std::string> FilesIn(const std::filesystem::path& folder)
{
	std::set<std::string> files;
	std::error_code none;
	for (const auto& entry : std::filesystem::recursive_directory_iterator(folder, none))
		if (entry.is_regular_file())
			files.insert(PathToUtf8(entry.path().lexically_relative(folder)));
	return files;
}

// Of Release builds the C++ library as well, which may not be given away of others.
std::set<std::string> FilesOfPlayer(const std::string& program)
{
	std::set<std::string> files = {program + s_Ending, "Game.pack", "Licenses.txt"};
#if defined(_WIN32) && !defined(_DEBUG)
	files.insert({"msvcp140.dll", "msvcp140_atomic_wait.dll", "vcruntime140.dll", "vcruntime140_1.dll"});
#endif
#if defined(__SANITIZE_ADDRESS__)
	files.insert("clang_rt.asan_dynamic-x86_64.dll");
#endif
	return files;
}

std::vector<std::string> ProblemsOf(const Json& answer)
{
	std::vector<std::string> problems;
	for (const Json& problem : answer.Find("Problems")->AsArray())
	{
		const std::string text = problem.IsString() ? problem.AsString() : problem.Find("Message")->AsString();
		if (text.find("is a Debug build") == std::string::npos) // Which one these tests are is no problem of the game.
			problems.push_back(text);
	}
	return problems;
}

// The program of the game that was exported, with folders of its own for what belongs to a player.
Json StartGame(const std::filesystem::path& program, const std::vector<std::string>& arguments)
{
	const Result<ProgramEnd> end = RunToEnd(program, arguments, 200);
	REQUIRE_MESSAGE(end.IsOk(), end.GetError().Describe());
	REQUIRE_MESSAGE(end->Code == 0, end->Errors);
	const Result<Json> answer = ReadJson(end->Output);
	REQUIRE_MESSAGE(answer.IsOk(), end->Output);
	return *answer;
}

std::vector<std::string> LinesOf(const Json& list)
{
	std::vector<std::string> lines;
	for (const Json& line : list.AsArray())
		lines.push_back(line.AsString());
	return lines;
}

// Where the programs that are started find what belongs to their players: never the folder of whoever sits here.
void SetUserFolder(const std::filesystem::path& folder)
{
#ifdef _WIN32
	_wputenv_s(L"ENGINE_USER_FOLDER", folder.c_str());
#else
	folder.empty() ? unsetenv("ENGINE_USER_FOLDER") : setenv("ENGINE_USER_FOLDER", folder.c_str(), 1);
#endif
}

#ifdef _WIN32
// No folder for what is only needed for a moment, as where one was on a disk that is not there any more.
struct NoTemporaryFolder
{
	NoTemporaryFolder()
	{
		for (size_t i = 0; i < std::size(s_Names); i++)
		{
			if (const wchar_t* const value = _wgetenv(s_Names[i]))
				Before[i] = value;
			_wputenv_s(s_Names[i], L"C:/Not there");
		}
	}
	~NoTemporaryFolder()
	{
		for (size_t i = 0; i < std::size(s_Names); i++)
			_wputenv_s(s_Names[i], Before[i].c_str());
	}
	static constexpr const wchar_t* s_Names[] = {L"TMP", L"TEMP"};
	std::wstring Before[2];
};
#endif

// A folder that is really somewhere else. False: this system does not let everybody make one.
bool Link(const std::filesystem::path& at, std::filesystem::path to)
{
#ifdef _WIN32
	const Result<ProgramEnd> end = RunToEnd("C:/Windows/System32/cmd.exe",
		{"/c", "mklink", "/J", std::filesystem::path(at).make_preferred().string(), to.make_preferred().string()}, 60);
	return end && end->Code == 0;
#else
	std::error_code code;
	std::filesystem::create_directory_symlink(to, at, code);
	return !code;
#endif
}

struct ExportFixture : ProjectFixture
{
	explicit ExportFixture(const std::string& name)
		: ProjectFixture(name)
	{
		SetUserFolder(Player());
	}
	~ExportFixture() { SetUserFolder({}); }
	std::filesystem::path Player() const { return Temporary / "Player"; }
	std::filesystem::path Target() const { return Temporary / "Games" / "One"; }
	std::string ArgumentsFor(const std::filesystem::path& target, bool mayReplace = false) const
	{
		return WriteJson(Json::MakeObject({{"Folder", PathToUtf8(target)}, {"Overwrite", mayReplace}}));
	}
	Json Export(bool mayReplace = false) { return Run("Project.Export", ArgumentsFor(Target(), mayReplace)); }

	// --- played here, and written down on the way ---

	void Begin(uint64_t seed)
	{
		m_Before = Log::LastNumber();
		Start(seed);
		const Json picture = *Run("Play.Read").Find("Picture");
		m_Recording =
			Json::MakeObject({{"Seed", seed}, {"Width", picture.AsArray()[0]}, {"Height", picture.AsArray()[1]}});
	}
	void Press(const std::set<std::string>& keys)
	{
		for (const std::string& key : Held)
			if (!keys.contains(key))
				Write(Json::MakeObject({{"Control", key}, {"Value", 0}}));
		for (const std::string& key : keys)
			if (!Held.contains(key))
				Write(Json::MakeObject({{"Control", key}, {"Value", 1}}));
		Hold(keys);
	}
	void Point(int x, int y)
	{
		const Json place = Json::MakeArray({x, y});
		Write(Json::MakeObject({{"Pointer", place}}));
		Run("Play.MovePointer", WriteJson(Json::MakeObject({{"Position", place}})));
	}
	void Click(const std::string& button)
	{
		Write(Json::MakeObject({{"Click", button}}));
		Run("Play.Click", WriteJson(Json::MakeObject({{"Entity", button}})));
	}
	void Type(const std::string& field, const std::string& text)
	{
		Click(field);
		Write(Json::MakeObject({{"Text", text}}));
		Run("Play.Type", WriteJson(Json::MakeObject({{"Text", text}})));
	}
	void Go(int steps)
	{
		Step(steps);
		m_Steps += steps;
	}
	// By scripts, or whatever was not as it should be.
	std::vector<std::string> Said() const
	{
		return LinesIf([](const LogEntry& entry) { return entry.Level == LogLevel::Info && entry.Source == "Script"; });
	}
	std::vector<std::string> Warnings() const
	{
		return LinesIf([](const LogEntry& entry) { return entry.Level > LogLevel::Info; });
	}
	// The same in the exported game.
	Json PlayAgain(const std::filesystem::path& program)
	{
		m_Recording.Set("Steps", m_Steps);
		m_Recording.Set("Input", m_Input);
		const std::filesystem::path file = Temporary / "Recording.json";
		REQUIRE(WriteTextFile(file, WriteJson(m_Recording)));
		return StartGame(program, {"--replay", PathToUtf8(file)});
	}

private:
	template <class Test>
	std::vector<std::string> LinesIf(Test&& isWanted) const
	{
		std::vector<std::string> lines;
		for (const LogEntry& entry : Log::ReadAfter(m_Before))
			if (isWanted(entry))
				lines.push_back(entry.Source + ": " + entry.Message);
		return lines;
	}
	void Write(Json input)
	{
		input.Set("Step", m_Steps + 1);
		m_Input.Append(std::move(input));
	}

	uint64_t m_Before = 0;
	Json m_Recording, m_Input = Json::MakeArray();
	int64_t m_Steps = 0;
};

std::vector<std::string> SaidByScripts(const Json& answer)
{
	std::vector<std::string> lines;
	for (const std::string& line : LinesOf(*answer.Find("Said")))
		if (line.starts_with("Script: "))
			lines.push_back(line);
	return lines;
}

} // namespace

TEST_CASE("An exported game lies in a folder of its own and is the same game")
{
	ExportFixture stage("Lanterns");
	const std::set<std::string> before = FilesIn(stage.Folder());
	const Json exported = stage.Export();
	CHECK_EQ(exported.Find("Folder")->AsString(), PathToUtf8(std::filesystem::weakly_canonical(stage.Target())));
	CHECK_EQ(ProblemsOf(exported), std::vector<std::string>());
	CHECK_EQ(FilesIn(stage.Target()), FilesOfPlayer("Lanterns"));
	const Result<std::string> licenses = ReadTextFile(stage.Target() / "Licenses.txt");
	REQUIRE(licenses);
	for (const char* const name :
		{ProductName, "Inter", "Lua", "Twemoji", "https://creativecommons.org/licenses/by/4.0/"})
		CHECK_MESSAGE(licenses->find(name) != std::string::npos, name);
	CHECK_EQ(exported.Find("Files")->AsInteger(), static_cast<int64_t>(FilesOfPlayer("Lanterns").size()));
	CHECK_GT(exported.Find("Bytes")->AsInteger(), 1'000'000);
	CHECK_EQ(FilesIn(stage.Folder()), before); // Nothing was left in the project,
	CHECK_EQ(FilesIn(stage.Temporary / "Games").size(), FilesOfPlayer("Lanterns").size()); // nor beside the game.

	stage.Begin(3);
	for (const std::set<std::string>& keys : std::vector<std::set<std::string>>{
			 {"D"}, {"D", "S"}, {"A", "S"}, {"A"}, {"W"}, {"W", "D"}, {"D"}, {"S"}, {"A"}, {}, {"W"}, {"D"}})
	{
		stage.Press(keys);
		stage.Go(70);
	}
	stage.ExpectNoProblems();
	CHECK_GT(stage.Said().size(), 1);
	// Under another name, and with nothing left of the project.
	const std::filesystem::path program = stage.Target() / (std::string("Another name") + s_Ending);
	std::filesystem::rename(PathFromUtf8(exported.Find("Program")->AsString()), program);
	const std::filesystem::path away = stage.Temporary / "Away";
	std::filesystem::rename(stage.Folder(), away);
	const Json played = stage.PlayAgain(program);
	CHECK_EQ(played.Find("Steps")->AsInteger(), 12 * 70);
	CHECK_EQ(SaidByScripts(played), stage.Said());
	CHECK_EQ(played.Find("StoppedScripts")->AsInteger(), 0);
	CHECK_EQ(LinesOf(*played.Find("Problems")), std::vector<std::string>());
	std::filesystem::rename(away, stage.Folder());
#ifdef _WIN32
	const NoTemporaryFolder none;
	const Result<ProgramEnd> end = RunToEnd(program, {"--check"}, 200);
	REQUIRE(end.IsOk());
	CHECK_EQ(end->Code, 1);
	CHECK_MESSAGE(end->Errors.find("TEMP") != std::string::npos, end->Errors);
#endif
}

TEST_CASE("Everything that is said in a long recording is told")
{
	ExportFixture stage("Lanterns");
	REQUIRE(WriteTextFile(stage.Folder() / "Scripts/Chatty.lua", R"(local Chatty = {}
function Chatty:FixedUpdate()
	Shared.Count = (Shared.Count or 0) + 1 -- The game begins its scene anew now and then.
	if Shared.Count == 2 then Log.Warning("early") end
	for i = 1, 5 do print("Chat " .. Shared.Count .. " " .. i) end
end
return Chatty
)"));
	const std::string entity = stage.Create("Chatty");
	stage.Run("Asset.Refresh");
	stage.Run("Script.Attach",
		WriteJson(Json::MakeObject({{"Entities", Json::MakeArray({entity})}, {"Script", "Scripts/Chatty.lua"}})));
	stage.Run("Scene.Save");
	const Json exported = stage.Export();
	constexpr int steps = 2 * static_cast<int>(Log::MostEntries) / 5;
	REQUIRE(WriteTextFile(stage.Temporary / "Long.json", std::format(R"({{"Steps": {}}})", steps)));
	const Json played = StartGame(
		PathFromUtf8(exported.Find("Program")->AsString()), {"--replay", PathToUtf8(stage.Temporary / "Long.json")});
	std::vector<std::string> said = SaidByScripts(played);
	std::erase_if(said, [](const std::string& line) { return !line.starts_with("Script: Chat "); });
	CHECK_GT(said.size(), Log::MostEntries * 3 / 2);
	REQUIRE_EQ(said.size() % 5, 0);
	for (size_t i = 0; i < said.size(); i++)
		if (said[i] != std::format("Script: Chat {} {}", i / 5 + 1, i % 5 + 1))
			FAIL("line ", i, " is ", said[i]);
	CHECK_EQ(LinesOf(*played.Find("Problems")), std::vector<std::string>{"Script: early"});
}

TEST_CASE("Everything there is works in an exported game")
{
	ExportFixture stage("Features");
	// One script waits for its file to be changed, which nobody can do to an exported game.
	const std::filesystem::path course = stage.Folder() / "Scripts/Course.lua";
	std::string text = *ReadTextFile(course);
	const std::string waiting = "use.Script.Name ~= \"Course\"";
	REQUIRE_NE(text.find(waiting), std::string::npos);
	text.replace(text.find(waiting), waiting.size(), waiting + " and use.Script.Name ~= \"Changed\"");
	REQUIRE(WriteTextFile(course, text));
	stage.ExpectNobodyElse();
	const Json exported = stage.Export();
	CHECK_EQ(ProblemsOf(exported), std::vector<std::string>());

	stage.Begin(1);
	stage.Go(20);
	stage.Press({"Space"});
	stage.Go(2);
	stage.Point(30, 40);
	stage.Press({"Space", "D", "W"});
	stage.Go(2);
	stage.Press({"D", "W"});
	stage.Go(10);
	bool isClicked = false, isTyped = false;
	for (int i = 0; i < 60 && !stage.Editor->Game()->WantsToQuit(); i++)
	{
		stage.Go(10);
		if (const Json field = isTyped ? Json() : stage.Ask("Shared.WantsText"); !field.IsNull())
		{
			stage.Type(field.AsString(), "Yes");
			stage.Press({"D", "W", "Enter"});
			stage.Press({"D", "W"});
			isTyped = true;
		}
		const Json button = isClicked ? Json() : stage.Ask("Shared.WantsClick");
		if (button.IsNull())
			continue;
		stage.Click(button.AsString());
		isClicked = true;
	}
	stage.ExpectNoProblems();
	REQUIRE(stage.Editor->Game()->WantsToQuit());

	const Json played = stage.PlayAgain(PathFromUtf8(exported.Find("Program")->AsString()));
	// One of the scripts keeps other keys. A recording is played with those of the project, whoever sits there.
	CHECK_FALSE(std::filesystem::exists(stage.Player()));
	CHECK(played.Find("HasEnded")->AsBool());
	CHECK_EQ(played.Find("Scene")->AsString(), "Scenes/Other.scene");
	CHECK_EQ(played.Find("StoppedScripts")->AsInteger(), 0);
	CHECK_EQ(LinesOf(*played.Find("Problems")), stage.Warnings()); // Some scripts write a warning on purpose.
	CHECK_EQ(SaidByScripts(played), stage.Said());
}

#ifdef _WIN32
TEST_CASE("A pack carries each texture use alongside the unmodified pictures")
{
	ExportFixture stage("Features");
	AssetDatabase& assets = stage.Editor->Assets();
	const auto bytes = EncodePng(Image(260, 130));
	const AssetId id = assets.Create("Shared.png", bytes).Take();
	const AssetId sprite = assets.Create("ForScripts.png", bytes).Take();
	TextureSettings settings;
	settings.Compression = TextureCompression::Never;
	settings.MaxSize = 64;
	REQUIRE(assets.WriteValues(sprite, AnyValue(TypeOf<TextureSettings>(), &settings)).IsOk());
	Material material;
	material.Detail = MaterialDetail::Mix;
	material.NormalTexture = material.DetailTexture = material.DetailMask = id;
	REQUIRE(SaveMaterialFile(stage.Folder() / "Uses.material", material).IsOk());
	stage.Export();
	const auto pack = Pack::Open(stage.Target() / s_GamePackName);
	REQUIRE(pack.IsOk());
	CHECK((*pack)->Read("Shared.png").Take() == bytes);
	for (const TextureUse use : {TextureUse::Color, TextureUse::Normal, TextureUse::Data})
	{
		const auto path = TexturePath({}, {id, use});
		REQUIRE((*pack)->Has(path));
		CHECK((*pack)->Read(path).Take() == ReadFile(stage.Folder() / path).Take());
	}
	const auto game = PackedGame::Open(stage.Target(), stage.Temporary / "User");
	REQUIRE(game.IsOk());
	KeptTextures kept((*game)->Assets());
	const auto resized = kept.Find({sprite, TextureUse::Sprite});
	REQUIRE(resized.Picture);
	CHECK(resized.Picture->Description.Size == uvec2(64, 32));
	CHECK(resized.Picture->Description.Format == TextureFormat::Rgba8);
	CHECK(kept.Find({id, TextureUse::Normal}).Is == CompressedTextures::State::Ready);
	CHECK(kept.Find({id, TextureUse::Sprite}).Is == CompressedTextures::State::None);
	CHECK_FALSE((*game)->Assets().WasRead(id));
}
#endif

TEST_CASE("What a pack has is what the project had")
{
	ExportFixture stage("Features");
	stage.Export();
	const Result<std::unique_ptr<PackedGame>> game = PackedGame::Open(stage.Target(), stage.Temporary / "User");
	REQUIRE_MESSAGE(game.IsOk(), game.GetError().Describe());
	const auto listOf = [](const AssetView& assets)
	{
		std::vector<std::string> all;
		for (const AssetEntry* entry : assets.All())
			all.push_back(std::format("{} {} {} {}", entry->Id.ToText(), entry->Kind, entry->Name, entry->Path));
		return all;
	};
	CHECK_EQ(listOf((*game)->Assets()), listOf(stage.Editor->Assets()));
	CHECK_EQ(ToJson((*game)->Settings()), ToJson(*stage.Editor->Project()));
	const std::vector<Error> problems = (*game)->Check();
	for (const Error& problem : problems)
		FAIL_CHECK(problem.Describe());

	// Of scripts there is only what Lua made of them, and nothing of the editor.
	const Result<std::shared_ptr<const Pack>> pack = Pack::Open(stage.Target() / s_GamePackName);
	REQUIRE(pack.IsOk());
	for (const std::string& path : (*pack)->Paths())
	{
		CHECK_FALSE(path.ends_with(".asset"));
		if (path.ends_with(".lua"))
			CHECK(ReadTextFile(path, pack->get())->starts_with("\x1bLua"));
	}
	const std::string program = *ReadTextFile(stage.Target() / (std::string("Features") + s_Ending));
	for (const char* ofEditor : {"Entity.Create", "Edit.Undo", "tools/list", "ImGui"})
		CHECK_MESSAGE(program.find(ofEditor) == std::string::npos, ofEditor);
}

TEST_CASE("A terrain goes along with its ground and the materials of its layers, and is the same for scripts")
{
	ExportFixture stage("Lanterns");
	const Ground flat({2, 1});
	const Ground hills =
		flat.WithHeights(ivec2(0), flat.Cells(), [](ivec2 corner, float)
				{ return 9 * std::sin(static_cast<float>(corner.x) * 0.07f + static_cast<float>(corner.y) * 0.2f); })
			.WithShares({128, 0}, {255, 127}, [](ivec2, LayerShares) { return LayerShares{5, 50, 200, 0}; });
	REQUIRE(SaveGroundFile(stage.Folder() / "Terrains/Hills.terrain", hills));
	REQUIRE(WriteTextFile(stage.Folder() / "Scripts/Surveyor.lua", R"(local Surveyor = {}
function Surveyor:Update()
	if Game.Step() > 4 then return end
	local place = Vec3(90, 0, 10)
	Log.Info(string.format("Ground %.17g %d", Terrain.HeightAt(place), Terrain.LayerAt(place)))
	Terrain.Raise(place, 5, -1.25)
	Terrain.Paint(place, 5, 4, 0.3)
end
return Surveyor
)"));
	stage.Run("Asset.Refresh");
	const AssetId ground = stage.Editor->Assets().FindFile("Terrains/Hills.terrain")->Id;
	const std::string moss =
		stage.Run("Asset.Create", R"({"Path": "Materials/Moss.material"})").Find("Asset")->AsString();
	const std::string land =
		stage
			.Run("Entity.Create", stage.With(R"({"Name": "Land", "Components": {"Transform": {"Position": [0, -40, 0]},
			"Terrain": {"TerrainData": $1, "Layer3": {"Material": $2}}}})",
									  {ground.ToText(), moss}))
			.Find("Entity")
			->AsString();
	stage.Run("Script.Attach", stage.With(R"({"Entities": [$1], "Script": "Scripts/Surveyor.lua"})", {land}));
	stage.Run("Scene.Save");
	// Changed so recently that it is in no file yet.
	stage.Run("Terrain.Sculpt",
		stage.With(R"({"Entity": $1, "Tool": "Raise", "Points": [[90, 0, 10]], "Radius": 10, "Amount": 5})", {land}));
	const std::shared_ptr<const Ground> edited = stage.Editor->Assets().Kept<GroundBook>().Find(ground);
	REQUIRE(edited);
	REQUIRE_FALSE(*edited == hills);
	const Json exported = stage.Export();
	CHECK_EQ(ProblemsOf(exported), std::vector<std::string>());
	{
		const Result<std::unique_ptr<PackedGame>> game = PackedGame::Open(stage.Target(), stage.Temporary / "User");
		REQUIRE_MESSAGE(game.IsOk(), game.GetError().Describe());
		const std::shared_ptr<const Ground> packed = (*game)->Assets().Kept<GroundBook>().Find(ground);
		REQUIRE(packed);
		CHECK(*packed == *edited);
		CHECK((*game)->Assets().Load<Material>(*AssetId::Parse(moss)).IsOk());
		for (const Error& problem : (*game)->Check())
			FAIL_CHECK(problem.Describe());
	}

	stage.Begin(1);
	stage.Go(30);
	stage.ExpectNoProblems();
	const Json played = stage.PlayAgain(PathFromUtf8(exported.Find("Program")->AsString()));
	CHECK_EQ(played.Find("StoppedScripts")->AsInteger(), 0);
	CHECK_EQ(LinesOf(*played.Find("Problems")), std::vector<std::string>());
	CHECK_EQ(SaidByScripts(played), stage.Said());
	std::vector<std::string> said = SaidByScripts(played);
	std::erase_if(said, [](const std::string& line) { return !line.starts_with("Script: Ground "); });
	REQUIRE_EQ(said.size(), 4);
	CHECK(said[0].ends_with(" 3"));
	CHECK(said[3].ends_with(" 4")); // Three times 30 % of the way.
	CHECK_NE(said[0], said[1]);
}

TEST_CASE("What scripts save is kept for whoever plays an exported game, and only for them")
{
	ExportFixture stage("Features");
	stage.Export();
	const std::filesystem::path saved = stage.Temporary / "User/Saves/Times.json"; // By Times.lua.
	for (const bool hasPlayer : {false, true})
	{
		CAPTURE(hasPlayer);
		const Result<std::unique_ptr<PackedGame>> game = PackedGame::Open(stage.Target(), stage.Temporary / "User");
		REQUIRE_MESSAGE(game.IsOk(), game.GetError().Describe());
		REQUIRE((*game)->Begin(1, hasPlayer).IsOk());
		for (int i = 0; i < 2 * (*game)->Settings().StepsPerSecond; i++)
			(*game)->Game().Step();
		CHECK_EQ(std::filesystem::exists(saved), hasPlayer);
	}
}

TEST_CASE("What keeps a project from being exported is said, and nothing is changed")
{
	ExportFixture stage("Lanterns");
	const auto failure = [&] { return stage.FailureOf("Project.Export", stage.ArgumentsFor(stage.Target())); };
	const auto contains = [](const std::string& text, std::string_view part)
	{ CHECK_MESSAGE(text.find(part) != std::string::npos, text, " does not say ", part); };

	stage.Start();
	contains(failure(), "Play.Stop");
	stage.Run("Play.Stop");
	const std::string entity = stage.Create("New");
	contains(failure(), "Scene.Save");
	stage.Run("Scene.Save");
	stage.Run("Project.Set", R"({"Values": {"StartScene": "Scenes/Gone.scene"}})");
	contains(failure(), "Project.Save");
	stage.Run("Project.Save");
	contains(failure(), "Scenes/Gone.scene");
	stage.Run("Project.Set", R"({"Values": {"StartScene": ""}})");
	stage.Run("Project.Save");
	contains(failure(), "no start scene");
	stage.Run("Project.Set", R"({"Values": {"StartScene": "Scenes/Main.scene"}})");
	stage.Run("Project.Save");

	// All mistakes at once.
	REQUIRE(WriteTextFile(stage.Folder() / "Scripts/First.lua", "local a = \n"));
	REQUIRE(WriteTextFile(stage.Folder() / "Scripts/Second.lua", "return {}\nend\n"));
	const std::string both = failure();
	contains(both, "Scripts/First.lua:");
	contains(both, "Scripts/Second.lua:2");
	// Lua believes whatever it is given in its own form, so a file must not have that.
	REQUIRE(WriteTextFile(stage.Folder() / "Scripts/First.lua", "\x1bLua"));
	REQUIRE(WriteTextFile(stage.Folder() / "Scripts/Second.lua", "return {}\n"));
	contains(failure(), "Scripts/First.lua");
	REQUIRE(WriteTextFile(stage.Folder() / "Scripts/First.lua", "return {}\n"));
	// Nothing else would ever say that this script is not in the game.
	const std::filesystem::path label = stage.Folder() / "Scripts/Second.lua.asset";
	const std::string good = *ReadTextFile(label);
	REQUIRE(WriteTextFile(label, "<<<<<<< HEAD\n" + good));
	contains(failure(), "Scripts/Second.lua.asset");
	REQUIRE(WriteTextFile(label, good));

	const auto failureAt = [&](const std::filesystem::path& folder)
	{ return stage.FailureOf("Project.Export", stage.ArgumentsFor(folder)); };
	contains(failureAt("Games"), "a full path");
	contains(failureAt(stage.Folder()), "can be inside the other");
	contains(failureAt(stage.Folder() / "Games"), "can be inside the other");
	contains(failureAt(stage.Temporary.Path()), "can be inside the other");
	contains(failureAt(ProgramFolder() / "Games"), "overlaps the editor's folder");
	contains(failureAt(stage.Temporary.Path().root_path()), "whole drive");
	REQUIRE(WriteTextFile(stage.Temporary / "File", "a"));
	contains(failureAt(stage.Temporary / "File"), "is a file");
	REQUIRE(WriteTextFile(stage.Temporary / "Letters/Mine.txt", "a"));
	contains(failureAt(stage.Temporary / "Letters"), "contains other files");
	CHECK_EQ(FilesIn(stage.Temporary / "Letters"), std::set<std::string>{"Mine.txt"});
	CHECK_FALSE(std::filesystem::exists(stage.Target()));

	// And now nothing does. A model without its picture is a model all the same, and that it misses one is said.
	std::filesystem::create_directories(stage.Target());
	CHECK_EQ(ProblemsOf(stage.Export()), std::vector<std::string>());
	REQUIRE(WriteTextFile(stage.Folder() / "Models/Painted.gltf",
		R"({"asset": {"version": "2.0"}, "images": [{"uri": "Gone.png"}], "textures": [{"source": 0}],
			"materials": [{"name": "Paint", "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}]})"));
	const std::vector<std::string> problems = ProblemsOf(stage.Export(true));
	REQUIRE_FALSE(problems.empty());
	contains(problems[0], "Gone.png");
}

// Of another program, say, whose files are its maker's.
struct Borrowed : AssetProvider
{
	std::string Name() const override { return "Library"; }
	Result<std::vector<ProvidedAsset>> List() override
	{
		std::vector<ProvidedAsset> all;
		for (const char* const name : {"Rust", "Moss", "Bark", "Clay", "Sand", "Snow", "Unused"})
			all.push_back({name, Material::s_AssetKind, std::string("Walls/") + name});
		return all;
	}
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset&) override
	{
		return std::shared_ptr<const void>(std::make_shared<Material>());
	}
};

TEST_CASE("Whoever exports a game learns which of its assets may not be given away")
{
	ExportFixture stage("Lanterns");
	stage.Editor->Assets().AddProvider(std::make_shared<Borrowed>(), "Tests");
	REQUIRE(stage.Editor->Assets().Refresh().empty());
	const auto use = [&](const char* material)
	{
		const AssetId id = ProvidedId("Tests", "Library", Material::s_AssetKind, material);
		REQUIRE(stage.Editor->Assets().Find(id));
		stage.Run("Entity.Create",
			WriteJson(Json::MakeObject({{"Name", material},
				{"Components", Json::MakeObject({{"MeshRenderer",
								   Json::MakeObject({{"Materials", Json::MakeArray({id.ToText()})}})}})}})));
	};
	const auto nameThem = [&]
	{
		stage.Run("Scene.Save");
		for (const std::string& problem : ProblemsOf(stage.Export(true)))
			if (problem.find("may not be redistributed") != std::string::npos)
				return problem.substr(0, problem.find('.'));
		return std::string();
	};
	use("Moss");
	CHECK_EQ(nameThem(), "1 asset of Tests/Library is used, which may not be redistributed: Walls/Moss");
	for (const char* const material : {"Rust", "Bark", "Clay", "Sand"})
		use(material);
	stage.Run("Entity.Create", // Painted on the ground it is used as well.
		stage.With(R"({"Name": "Land", "Components": {"Terrain": {"Layer4": {"Material": $1}}}})",
			{ProvidedId("Tests", "Library", Material::s_AssetKind, "Snow").ToText()}));
	CHECK_EQ(nameThem(),
		"6 assets of Tests/Library are used, which may not be redistributed: Walls/Bark, Walls/Clay, Walls/Moss, "
		"Walls/Rust, Walls/Sand and 1 more");

	// What stands in no scene counts too: a script may put a prefab there.
	use("Unused");
	const std::string entity =
		stage.Run("Entity.Find", R"({"Name": "Unused"})").Find("Entities")->AsArray()[0].Find("Entity")->AsString();
	stage.Run("Prefab.Create", WriteJson(Json::MakeObject({{"Entity", entity}, {"Path", "Prefabs/Unused.prefab"}})));
	stage.Run("Entity.Delete", WriteJson(Json::MakeObject({{"Entities", Json::MakeArray({entity})}})));
	CHECK_EQ(nameThem(),
		"7 assets of Tests/Library are used, which may not be redistributed: Walls/Bark, Walls/Clay, Walls/Moss, "
		"Walls/Rust, Walls/Sand and 2 more");
}

TEST_CASE("A copy of what may not be given away is told by what it was copied from, and replaces it in the game")
{
	ExportFixture stage("Lanterns");
	stage.Editor->Assets().AddProvider(std::make_shared<Borrowed>(), "Tests");
	REQUIRE(stage.Editor->Assets().Refresh().empty());
	const std::string moss = ProvidedId("Tests", "Library", Material::s_AssetKind, "Moss").ToText();
	stage.Run("Entity.Create",
		stage.With(R"({"Name": "Wall", "Components": {"MeshRenderer": {"Materials": [$1]}}})", {moss}));
	const std::string copy = stage.Run("Asset.MakeEditable", stage.With(R"({"Assets": [$1]})", {moss}))
								 .Find("Assets")
								 ->AsArray()[0]
								 .Find("Asset")
								 ->AsString();
	stage.Run("Asset.Set", stage.With(R"({"Asset": $1, "Values": {"Roughness": 0.125}})", {copy}));
	stage.Run("Scene.Save");
	stage.Run("Project.Save");
	// Nothing else: the game does without the library, since it has the copy.
	CHECK_EQ(ProblemsOf(stage.Export()),
		std::vector<std::string>{"1 asset of the project is copied from Tests/Library, which may not be "
								 "redistributed: Materials/Moss.material. They are part of the game"});
	{
		const Result<std::unique_ptr<PackedGame>> game = PackedGame::Open(stage.Target(), stage.Temporary / "User");
		REQUIRE_MESSAGE(game.IsOk(), game.GetError().Describe());
		const auto material = (*game)->Assets().Load<Material>(*AssetId::Parse(moss));
		REQUIRE_MESSAGE(material.IsOk(), material.GetError().Describe());
		CHECK_EQ((*material)->Roughness, 0.125f);
	}
	stage.Run("Asset.Replace", stage.With(R"({"Assets": [$1]})", {moss}));
	CHECK_EQ(stage.Editor->Assets().Find(*AssetId::Parse(copy))->Path, "Materials/Moss.material");
}

TEST_CASE("The shaders that a plugin provides go along compiled")
{
	struct Shaders : AssetProvider
	{
		std::string Name() const override { return "Shaders"; }
		Result<std::vector<ProvidedAsset>> List() override
		{
			return std::vector<ProvidedAsset>{{"Plain", ShaderGraph::s_AssetKind, "Plain"}};
		}
		Result<std::shared_ptr<const void>> Read(const ProvidedAsset&) override
		{
			return std::shared_ptr<const void>(std::make_shared<ShaderGraph>());
		}
	};
	ExportFixture stage("Lanterns");
	stage.Editor->Assets().AddProvider(std::make_shared<Shaders>(), "Tests");
	REQUIRE(stage.Editor->Assets().Refresh().empty());
	CHECK_EQ(ProblemsOf(stage.Export()), std::vector<std::string>());
	const Result<std::shared_ptr<const Pack>> pack = Pack::Open(stage.Target() / s_GamePackName);
	REQUIRE(pack.IsOk());
	const AssetId id = ProvidedId("Tests", "Shaders", ShaderGraph::s_AssetKind, "Plain");
	CHECK((*pack)->Has(PathToUtf8(CompiledShaderPath({}, id))));
}

TEST_CASE("Whoever exports a game learns which of its assets cannot be read")
{
	ExportFixture stage("Lanterns");
	REQUIRE(WriteTextFile(stage.Folder() / "Waves/High.wave", "high"));
	REQUIRE(WriteTextFile(stage.Folder() / "Waves/High.wave.asset",
		R"({"format": 1, "kind": "Asset", "id": "0123456789abcdef", "size": 4, "hash": "0000000000000001"})"));
	const Json exported = stage.Export();
	const std::vector<std::string> problems = ProblemsOf(exported);
	REQUIRE_EQ(problems.size(), 1);
	CHECK_NE(problems[0].find("cannot be read"), std::string::npos);
	CHECK_NE(WriteJson(exported).find("Waves/High.wave"), std::string::npos);
}

TEST_CASE("A game takes the place of an earlier one and leaves what others put beside it")
{
	ExportFixture stage("Lanterns");
	stage.Export();
	REQUIRE(WriteTextFile(stage.Target() / "Read me.txt", "mine"));
	REQUIRE(WriteTextFile(stage.Target() / "Music/Song.txt", "mine"));
	std::filesystem::create_directories(stage.Target() / "Saves/First"); // Empty.
	REQUIRE(WriteTextFile(stage.Temporary / "Elsewhere/Mod.txt", "mine"));
	const bool hasLink = Link(stage.Target() / "Mods", stage.Temporary / "Elsewhere");
	CHECK_NE(
		stage.FailureOf("Project.Export", stage.ArgumentsFor(stage.Target())).find("Overwrite"), std::string::npos);

	// Not every name can be that of a file, and nobody has to write a path in the letters that it has on the disk.
	stage.Run("Project.Set", R"({"Values": {"Name": "Lights: On?", "StartScene": "scenes/main.scene"}})");
	stage.Run("Project.Save");
	{
		// As if it were being played.
		const std::ifstream open(stage.Target() / s_GamePackName);
#ifdef _WIN32
		const std::string failure = stage.FailureOf("Project.Export", stage.ArgumentsFor(stage.Target(), true));
		CHECK_NE(failure.find("may be running"), std::string::npos);
		CHECK(FilesIn(stage.Target()).contains("Lanterns.exe"));
#endif
	}
	const Json exported = stage.Export(true);
	const std::string name = PathToUtf8(PathFromUtf8(exported.Find("Program")->AsString()).stem());
	CHECK_EQ(name, FileNameFrom("Lights: On?", ""));
	std::set<std::string> files = FilesOfPlayer(name);
	files.insert({"Read me.txt", "Music/Song.txt"});
	CHECK_EQ(FilesIn(stage.Target()), files);
	CHECK_EQ(FilesIn(stage.Temporary / "Games").size(), files.size());
	CHECK(std::filesystem::is_directory(stage.Target() / "Saves/First"));
	CHECK_EQ(std::filesystem::exists(stage.Target() / "Mods/Mod.txt"), hasLink);
	CHECK(std::filesystem::exists(stage.Temporary / "Elsewhere/Mod.txt"));

	// The program is still the game's own when somebody has renamed it. As the old one it would not fit to the new
	// pack.
	const std::filesystem::path program = PathFromUtf8(exported.Find("Program")->AsString());
	for (const std::string& other :
		{std::string("Play") + s_Ending, "LIGHTS" + PathToUtf8(program.filename()).substr(6)})
	{
		std::filesystem::rename(program, stage.Target() / PathFromUtf8(other));
		CHECK_EQ(ProblemsOf(stage.Export(true)), std::vector<std::string>());
		CHECK_EQ(FilesIn(stage.Target()), files);
		CHECK_EQ(FilesIn(stage.Temporary / "Games").size(), files.size());
	}

	// Whoever starts a game may give it something that is not for it: a file that was dropped onto it, for example.
	REQUIRE(WriteTextFile(stage.Temporary / "Short.json", R"({"Steps": 2})"));
	const Json played = StartGame(PathFromUtf8(exported.Find("Program")->AsString()),
		{"-windowed", "--replay", PathToUtf8(stage.Temporary / "Short.json"), "C:/Pictures/Me.png"});
	CHECK_EQ(played.Find("Scene")->AsString(), "Scenes/Main.scene");
}

TEST_CASE("Only the part of a plugin that is for games goes along")
{
	struct Stage : SessionFixture
	{
		Stage(const std::filesystem::path& user, const std::filesystem::path& more)
			: SessionFixture(MakeEngineSystems(), {.Places = {more}, .User = user})
		{
		}
	};
	const Tests::TemporaryFolder folder;
	const std::filesystem::path project = folder / "Floating", target = folder / "Game";
	SetUserFolder(folder / "Player");
	// One that needs another, which is only for the editor, and takes files along. Its folder is not named as shortly
	// as it could be, as that of a user who wrote it by hand.
	std::filesystem::create_directories(folder / "More");
	std::filesystem::copy(
		PathFromUtf8(TEST_PLUGINS) / "Example", folder / "More/Example", std::filesystem::copy_options::recursive);
	const auto add = [&](const std::string& id, const std::string& from, const std::string& manifest)
	{
		std::filesystem::create_directories(folder / "More" / id);
		std::filesystem::copy(PathFromUtf8(TEST_PLUGINS) / from / "bin", folder / "More" / id / "bin",
			std::filesystem::copy_options::recursive);
		REQUIRE(WriteTextFile(folder / "More" / id / "Plugin.json",
			R"({"format": 1, "kind": "Plugin", "version": 1, "plugin": {"Name": "A", "EngineApi": "1.0", "Id": ")" +
				id + R"(", "Version": "1.0", )" + manifest + "}}"));
	};
	add("a.tools", "Example", R"("Editor": "Example.Editor")");
	add("example.faulty", "Faulty",
#ifdef _WIN32 // Which finds a file in whatever letters it is written.
		R"("Runtime": "faulty.runtime", "Editor": "faulty.editor", )"
#else
		R"("Runtime": "Faulty.Runtime", "Editor": "Faulty.Editor", )"
#endif
		R"("GameFiles": ["Data", "bin/<platform>"], "Requires": [{"Id": "a.tools", "Version": "1.0"}])");
	REQUIRE(WriteTextFile(folder / "More/example.faulty/Data/Small/Rocks.txt", "rocks"));
	Stage stage(folder / "User", folder / "More/../More");
	stage.Run("Project.Create",
		WriteJson(Json::MakeObject({{"Folder", PathToUtf8(project)}, {"Name", "Floating"}, {"Scene", "PlayArea"}})));
	for (const char* id : {"example.buoys", "a.tools", "example.faulty"})
		stage.Run("Plugin.Use", WriteJson(Json::MakeObject({{"Plugin", id}, {"IsUsed", true}})));
	stage.Run("Asset.Create", R"({"Path": "Waves/High.wave", "Values": {}})");
	const std::string buoy = stage.Create("Buoy");
	stage.Run(
		"Component.Add", SessionFixture::With(R"({"Entities": [$1], "Component": "example.buoys/Buoy"})", {buoy}));
	std::string cone;
	for (const AssetEntry* entry : stage.Editor->Assets().All())
		if (entry->Provider == "example.buoys/Cones" && entry->Kind == "Mesh")
			cone = entry->Id.ToText();
	REQUIRE_FALSE(cone.empty());
	stage.Run("Component.Add",
		SessionFixture::With(
			R"({"Entities": [$1], "Component": "MeshRenderer", "Fields": {"Mesh": $2}})", {buoy, cone}));
	stage.Run("Scene.Save");
	stage.Run("Project.Save");
	const Json exported = stage.Run("Project.Export", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(target)}})));
	CHECK_EQ(ProblemsOf(exported), std::vector<std::string>());

	std::set<std::string> plugins;
	for (const std::string& file : FilesIn(target))
		if (file.starts_with("Plugins/"))
			plugins.insert(file);
	const auto moduleOf = [&](const std::string& id, const std::string& name)
	{ return PathToUtf8(PluginModule::FileOf(PathFromUtf8("Plugins/" + id), name)); };
	CHECK_EQ(plugins, std::set<std::string>{"Plugins/example.buoys/Plugin.json",
						  moduleOf("example.buoys", "Example.Runtime"), "Plugins/example.faulty/Plugin.json",
						  moduleOf("example.faulty", "Faulty.Runtime"), "Plugins/example.faulty/Data/Small/Rocks.txt"});
	CHECK_EQ(FilesIn(folder / "More/example.faulty/Data"), std::set<std::string>{"Small/Rocks.txt"});

	REQUIRE(WriteTextFile(folder / "Recording.json", R"({"Steps": 30})"));
	const Json played = StartGame(
		PathFromUtf8(exported.Find("Program")->AsString()), {"--replay", PathToUtf8(folder / "Recording.json")});
	CHECK_EQ(played.Find("Steps")->AsInteger(), 30);
	CHECK_EQ(LinesOf(*played.Find("Problems")), std::vector<std::string>());
	CHECK_FALSE(std::filesystem::exists(folder / "Player")); // Though the plugin keeps something there.

	// Without its module the game says so and does not begin.
	std::filesystem::remove_all(target / "Plugins/example.buoys/bin");
	const Result<ProgramEnd> end = RunToEnd(PathFromUtf8(exported.Find("Program")->AsString()), {"--check"}, 200);
	REQUIRE(end.IsOk());
	CHECK_EQ(end->Code, 1);
	CHECK_NE(end->Errors.find("example.buoys"), std::string::npos);
	SetUserFolder({});
}

#ifdef _WIN32

namespace
{

const wchar_t* const s_IconType = MAKEINTRESOURCEW(3);
const wchar_t* const s_IconListType = MAKEINTRESOURCEW(14);
const wchar_t* const s_VersionType = MAKEINTRESOURCEW(16);

std::vector<std::byte> ResourceOf(const std::filesystem::path& program, const wchar_t* type, const wchar_t* name)
{
	std::vector<std::byte> bytes;
	const HMODULE module = LoadLibraryExW(program.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
	REQUIRE(module);
	if (const HRSRC found = FindResourceW(module, name, type))
	{
		const auto* const at = static_cast<const std::byte*>(LockResource(LoadResource(module, found)));
		bytes.assign(at, at + SizeofResource(module, found));
	}
	FreeLibrary(module);
	return bytes;
}

bool HasText(const std::vector<std::byte>& bytes, std::wstring_view text)
{
	const std::wstring_view all(reinterpret_cast<const wchar_t*>(bytes.data()), bytes.size() / sizeof(wchar_t));
	return all.find(text) != std::wstring_view::npos;
}

// The names of the libraries that a program cannot start without, as its file lists them.
std::set<std::string> LibrariesOf(const std::filesystem::path& program)
{
	std::set<std::string> names;
	const HMODULE module = LoadLibraryExW(program.c_str(), nullptr, DONT_RESOLVE_DLL_REFERENCES);
	REQUIRE(module);
	const auto* const base = reinterpret_cast<const std::byte*>(module);
	const auto* const dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
	const auto* const headers = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
	const IMAGE_DATA_DIRECTORY& list = headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
	for (auto at = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + list.VirtualAddress); at->Name; at++)
	{
		std::string name = reinterpret_cast<const char*>(base + at->Name);
		std::ranges::transform(name, name.begin(), [](char c) { return char(std::tolower(c)); });
		names.insert(name);
	}
	FreeLibrary(module);
	return names;
}

} // namespace

TEST_CASE("An exported program needs nothing that Windows does not have")
{
	const std::filesystem::path player = ProgramFolder() / "Player";
	const std::set<std::string> ofWindows = {"kernel32.dll", "user32.dll", "gdi32.dll", "shell32.dll", "ole32.dll",
		"oleaut32.dll", "advapi32.dll", "winmm.dll", "ws2_32.dll", "ntdll.dll", "shcore.dll", "dwmapi.dll"};
	std::string missing;
	for (const auto& entry : std::filesystem::directory_iterator(player))
	{
		if (entry.path().extension() != ".exe" && entry.path().extension() != ".dll")
			continue;
		for (const std::string& name : LibrariesOf(entry.path()))
			if (!std::filesystem::exists(player / name) && !name.starts_with("api-ms-win-") &&
				!ofWindows.contains(name))
				missing += PathToUtf8(entry.path().filename()) + " needs " + name + "\n";
	}
#ifdef _DEBUG
	CHECK_NE(missing.find("msvcp140d.dll"), std::string::npos); // Which is why the export warns about these.
#else
	CHECK_EQ(missing, "");
#endif
}

TEST_CASE("A program gets the picture and the name of its game")
{
	const Tests::TemporaryFolder folder;
	const std::filesystem::path program = folder / "Game.exe";
	std::filesystem::copy_file(ProgramFolder() / "Player/runtime.exe", program);
	for (const auto& entry : std::filesystem::directory_iterator(ProgramFolder() / "Player"))
		if (entry.path().extension() == ".dll") // AddressSanitizer's, without which it does not start.
			std::filesystem::copy_file(entry.path(), folder / PathToUtf8(entry.path().filename()));
	CHECK_GT(ResourceOf(program, s_IconListType, L"GLFW_ICON").size(), 0);
	Image picture(100, 80);
	for (uint32_t y = 0; y < picture.Height; y++)
		for (uint32_t x = 0; x < picture.Width; x++)
			std::ranges::copy(std::array<uint8_t, 4>{255, 0, 0, 255}, picture.At(x, y));
	const std::string name = "L\xC3\xBC"
							 "fte & Lichter";
	const Result<void> dressed = DressProgram(program, name, &picture);
	REQUIRE_MESSAGE(dressed.IsOk(), dressed.GetError().Describe());

	const std::vector<std::byte> list = ResourceOf(program, s_IconListType, L"GLFW_ICON");
	REQUIRE_EQ(list.size(), 6 + 6 * 14);
	WORD count = 0;
	std::memcpy(&count, list.data() + 4, sizeof(count));
	CHECK_EQ(count, 6);
	for (int id = 1; id <= 6; id++)
	{
		const std::vector<std::byte> icon = ResourceOf(program, s_IconType, MAKEINTRESOURCEW(id));
		DWORD size = 0;
		std::memcpy(&size, list.data() + 6 + size_t(id - 1) * 14 + 8, sizeof(size));
		CHECK_EQ(icon.size(), size);
		HICON made = CreateIconFromResourceEx(const_cast<BYTE*>(reinterpret_cast<const BYTE*>(icon.data())),
			static_cast<DWORD>(icon.size()), TRUE, 0x00030000, 0, 0, LR_DEFAULTCOLOR);
		CHECK(made);
		DestroyIcon(made);
	}
	CHECK(ResourceOf(program, s_IconType, MAKEINTRESOURCEW(7)).empty()); // None is left of the engine's.
	const std::vector<std::byte> version = ResourceOf(program, s_VersionType, MAKEINTRESOURCEW(VS_VERSION_INFO));
	CHECK(HasText(version, L"FileDescription"));
	CHECK(HasText(version, PathFromUtf8(name).wstring()));

	// It starts as before.
	const Result<ProgramEnd> end = RunToEnd(program, {"--version"}, 60);
	REQUIRE(end.IsOk());
	CHECK_NE(end->Output.find(ProductVersion), std::string::npos);
	CHECK_EQ(end->Code, 0);
}

#endif

TEST_CASE("The window exports a game")
{
	WindowFixture stage(false, {1600, 900}, 1, MakeEngineSystems());
	stage.MakeProject("Small");
	stage.Run("Scene.Save", R"({"Path": "Scenes/Main.scene"})");
	stage.Run("Project.Set", R"({"Values": {"StartScene": "Scenes/Main.scene"}})");
	stage.Rest();
	std::filesystem::path shown;
	stage.Shared().Dialogs.Reveal = [&](const std::filesystem::path& path) { shown = path; };
	stage.Shared().Dialogs.AskForFolder = [&](const std::string&) { return stage.Folder / "Out"; };
	// Never the folder with the documents of whoever sits here, whatever goes wrong.
	stage.Shared().Known()->ExportFolder = PathToUtf8(stage.Folder / "Before");

	stage.Shared().Actions.Run(Ui::ActionId::Export);
	stage.Rest();
	stage.Click("export/##choose folder");
	stage.Rest();
	stage.Click("export/Save and Export"); // The start scene was only set, and not saved yet.
	stage.Rest();
	CHECK_FALSE(stage.Editor->IsProjectModified());
	CHECK(HoldsExportedGame(stage.Folder / "Out"));
	CHECK_FALSE(std::filesystem::exists(stage.Folder / "Before"));
	CHECK_EQ(stage.Shared().Known()->ExportFolder, PathToUtf8(stage.Folder / "Out"));
	CHECK_FALSE(stage.Has("export/Export"));
	stage.Click("exported/Show in Explorer");
	stage.Rest();
	CHECK_EQ(shown, std::filesystem::weakly_canonical(stage.Folder / "Out") / (std::string("Small") + s_Ending));

	// The folder is known now. What is wrong is said where it was asked.
	REQUIRE(WriteTextFile(stage.Folder / "Small/Wrong.lua", "local ="));
	stage.Shared().Actions.Run(Ui::ActionId::Export);
	stage.Rest();
	stage.Click("export/Export");
	stage.Rest();
	CHECK(stage.Has("export/Export"));
	stage.Click("export/Cancel");
	stage.Rest();
	CHECK_FALSE(stage.Has("export/Export"));
	CHECK_FALSE(stage.Has("exported/Close"));
	std::filesystem::remove(stage.Folder / "Small/Wrong.lua");

	// A shape that nobody has accepted yet is not in the scene, so it has to be saved as well.
	stage.Press(ImGuiMod_Shift | ImGuiKey_5);
	stage.Rest();
	stage.Editor->View().LookAt({4, 6, 8}, {0, 0, 0});
	stage.Rest();
	stage.Click("Modeling/Box");
	stage.ClickAt(stage.Item("Viewport/picture").Place.GetCenter());
	REQUIRE(stage.Shared().ModelTools().IsReady());
	REQUIRE_FALSE(stage.Editor->IsModified());
	stage.Shared().Actions.Run(Ui::ActionId::Export);
	stage.Rest();
	stage.Click("export/Save and Export");
	stage.Rest();
	CHECK_FALSE(stage.Shared().ModelTools().IsReady());
	CHECK_FALSE(stage.Editor->IsModified());
	CHECK(stage.Has("exported/Close"));
	CHECK_NE(ReadTextFile(stage.Folder / "Small/Scenes/Main.scene")->find("Box"), std::string::npos);
	stage.Click("exported/Close");
	stage.Rest();

	// It asks about one project. An agent may open another one meanwhile.
	stage.Shared().Actions.Run(Ui::ActionId::Export);
	stage.Rest();
	REQUIRE(stage.Has("export/Export"));
	stage.MakeProject("Other");
	stage.Rest();
	CHECK_FALSE(stage.Has("export/Export"));
	CHECK_FALSE(stage.Has("export/Save and Export"));
}

TEST_SUITE_END();
