#include "Editor/Desktop.h"
#include "Editor/Preferences.h"
#include "Editor/SessionFixture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/File.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <fstream>
#include <thread>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct FileFixture : SessionFixture
{
	FileFixture()
	{
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder / "Game")}})));
		Editor->SetTrash(
			[this](const std::filesystem::path& path) -> Result<void>
			{
				if (IsTrashFull)
					return Error{"the bin is full", PathToUtf8(path)};
				std::filesystem::create_directories(Folder / "Trash");
				std::filesystem::rename(path, Folder / "Trash" / path.filename());
				return {};
			});
	}
	std::string Make(const char* path)
	{
		return Run("Asset.Create", WriteJson(Json::MakeObject({{"Path", path}}))).Find("Asset")->AsString();
	}
	bool IsThere(const char* path) const { return std::filesystem::exists(Folder / "Game" / path); }
	std::string PathOf(const std::string& asset) const
	{
		const AssetEntry* entry = Editor->Assets().Find(*AssetId::Parse(asset));
		return entry ? entry->Path : "none";
	}

	Tests::TemporaryFolder Folder;
	bool IsTrashFull = false;
};

} // namespace

TEST_SUITE_BEGIN("FileCommands");

#ifdef _WIN32
TEST_CASE("What somebody has open does not go to the Recycle Bin")
{
	const Tests::TemporaryFolder folder;
	const std::filesystem::path file = folder / "Things" / "a.txt";
	REQUIRE(WriteTextFile(file, "in use").IsOk());
	const std::ifstream open(file);
	for (const std::filesystem::path& path : {file, file.parent_path()})
	{
		const auto begin = std::chrono::steady_clock::now();
		const Result<void> result = MoveToTrash(path);
		CHECK(std::filesystem::exists(file));
		REQUIRE_FALSE(result.IsOk());
		CHECK_NE(result.GetError().Message.find("Another program may be using it"), std::string::npos);
		CHECK(std::chrono::steady_clock::now() - begin > std::chrono::milliseconds(900)); // It might be over soon.
	}
}
#endif

TEST_CASE_FIXTURE(FileFixture, "Folders are made and moved, and what is in them keeps its name for the scene")
{
	Run("File.MakeFolder", R"({"Path": "Things/Red"})");
	CHECK(IsThere("Things/Red"));
	CHECK(FailureOf("File.MakeFolder", R"({"Path": "Things/Red"})").find("already exists") != std::string::npos);

	const std::string red = Make("Things/Red/Paint.material");
	Run("File.Move", R"({"Path": "Things/Red/Paint.material", "To": "Things/Red/Rust.material"})");
	CHECK(PathOf(red) == "Things/Red/Rust.material");
	const uint32_t version = Editor->Assets().Find(*AssetId::Parse(red))->Version;
	Run("File.Move", R"({"Path": "Things", "To": "Old/Things"})");
	CHECK(PathOf(red) == "Old/Things/Red/Rust.material");
	CHECK_EQ(Editor->Assets().Find(*AssetId::Parse(red))->Version, version); // Nothing made of it is made anew.
	CHECK_FALSE(IsThere("Things"));

	const std::string blue = Make("Blue.material");
	CHECK_FALSE(FailureOf("File.Move", R"({"Path": "Blue.material", "To": "Old/Things/Red/Rust.material"})").empty());
	CHECK_FALSE(FailureOf("File.Move", R"({"Path": "Blue.material", "To": "Blue.txt"})").empty());
	CHECK_FALSE(FailureOf("File.Move", R"({"Path": "Old", "To": "Old/Things/Old"})").empty());
	CHECK_FALSE(FailureOf("File.Move", R"({"Path": "Blue.material", "To": "../Blue.material"})").empty());
	CHECK(PathOf(blue) == "Blue.material");
	CHECK(PathOf(red) == "Old/Things/Red/Rust.material");
}

TEST_CASE_FIXTURE(FileFixture, "The scene that is open and the start scene follow when they are moved")
{
	Run("Scene.Save", R"({"Path": "Levels/First.scene"})");
	Run("Project.Set", R"({"Values": {"StartScene": "Levels/First.scene"}})");
	Run("File.Move", R"({"Path": "Levels", "To": "Scenes"})");
	CHECK(Editor->NameFile(Editor->ScenePath()) == "Scenes/First.scene");
	CHECK(Editor->Project()->StartScene == "Scenes/First.scene");
	Create("Crate");
	Run("Scene.Save");
	CHECK_FALSE(IsThere("Levels"));
	Run("File.Move", R"({"Path": "Scenes/First.scene", "To": "Scenes/Begin.scene"})");
	CHECK(Editor->Project()->StartScene == "Scenes/Begin.scene");
	Run("Scene.Save");
	CHECK_FALSE(IsThere("Scenes/First.scene"));
}

TEST_CASE_FIXTURE(FileFixture, "Steps that only changed a file are passed over once it is deleted")
{
	const std::string red = Make("Red.material");
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Roughness": 0.25}})", {red}));
	const std::string crate = Create("Crate");
	Run("File.Delete", R"({"Paths": ["Red.material"]})");
	Run("Edit.Undo");
	Run("Edit.Undo");
	CHECK(Editor->Scene().Count() == 0);
	Run("Edit.Redo");
	Run("Edit.Redo");
	CHECK(Editor->Scene().Find(*EntityId::Parse(crate)) != Entity::None);
}

TEST_CASE_FIXTURE(FileFixture, "A copy is an asset of its own")
{
	const std::string red = Make("Red.material");
	Run("File.Copy", R"({"Path": "Red.material", "To": "Copies/Red.material"})");
	CHECK(PathOf(red) == "Red.material");
	const AssetEntry* copy = Editor->Assets().FindFile("Copies/Red.material");
	REQUIRE(copy);
	CHECK(copy->Id.ToText() != red);
	CHECK_FALSE(FailureOf("File.Copy", R"({"Path": "Red.material", "To": "Copies/Red.material"})").empty());
	CHECK_FALSE(FailureOf("File.Copy", R"({"Path": "Copies", "To": "Copies/Again"})").empty());
	Run("File.Copy", R"({"Path": "Copies", "To": "More"})");
	REQUIRE(Editor->Assets().FindFile("More/Red.material"));
	CHECK(Editor->Assets().FindFile("More/Red.material")->Id != Editor->Assets().FindFile("Copies/Red.material")->Id);
}

TEST_CASE_FIXTURE(FileFixture, "What is deleted can be taken back, and the scene that is open stays")
{
	const std::string red = Make("Things/Red.material");
	Make("Things/Blue.material");
	Run("Scene.Save", R"({"Path": "Levels/First.scene"})");
	CHECK_FALSE(FailureOf("File.Delete", R"({"Paths": ["Things", "Levels"]})").empty());
	CHECK_FALSE(FailureOf("File.Delete", R"({"Paths": ["Project.json"]})").empty());
	CHECK_FALSE(FailureOf("File.Delete", R"({"Paths": ["../Game"]})").empty());
	CHECK(IsThere("Things/Red.material"));

	IsTrashFull = true;
	CHECK(FailureOf("File.Delete", R"({"Paths": ["Things/Red.material"]})").find("full") != std::string::npos);
	CHECK(IsThere("Things/Red.material")); // Nothing is ever deleted for good instead.
	IsTrashFull = false;
	Run("File.Delete", R"({"Paths": ["Things/Red.material", "Things"]})"); // The second takes the first along.
	CHECK_FALSE(IsThere("Things"));
	CHECK(PathOf(red) == "none");
	CHECK(std::filesystem::exists(Folder / "Trash/Red.material"));
	CHECK(std::filesystem::exists(Folder / "Trash/Things/Blue.material"));
}

TEST_CASE("Editors that are open at the same time leave alone what another one has set")
{
	const Tests::TemporaryFolder folder;
	const std::filesystem::path file = folder / "Editor.json";
	REQUIRE(WriteTextFile(file, R"({"TileSize": 100, "Future": 1, "Interface": {"Later": 2}})").IsOk());
	SessionFixture one, other;
	Preferences &first = one.Editor->UserPreferences(), &second = other.Editor->UserPreferences();
	const auto save = [](const SessionFixture& editor) { REQUIRE(editor.Editor->SavePreferences().IsOk()); };
	one.Editor->LoadPreferencesFrom(file);
	other.Editor->LoadPreferencesFrom(file);
	first.MutesGames = true;
	first.Overlays.Grid = false;
	first.Remember(folder / "A", "First");
	save(one);
	second.TileSize = 120;
	second.Overlays.Compass = false;
	second.Remember(folder / "B", "Second");
	save(other);
	first.Remember(folder / "A", "First").LastScene = "Scenes/Main.scene";
	save(one);
	Preferences read = LoadPreferences(file);
	CHECK(read.MutesGames);
	CHECK_FALSE(read.Overlays.Grid);
	CHECK(read.TileSize == 120);
	CHECK_FALSE(read.Overlays.Compass);
	REQUIRE(read.Projects.size() == 2);
	CHECK(std::ranges::count(read.Projects, "Scenes/Main.scene", &KnownProject::LastScene) == 1);
	// Nor what only a newer editor knows.
	const Json text = ReadJsonFile(file).Value();
	CHECK(text.Find("Future"));
	CHECK(text.Find("Interface")->Find("Later"));

	first.MutesGames = false; // What is set back is a change, too, and so is what is taken off the list.
	std::erase_if(first.Projects, [](const KnownProject& project) { return project.Name == "First"; });
	save(one);
	read = LoadPreferences(file);
	CHECK_FALSE(read.MutesGames);
	REQUIRE(read.Projects.size() == 1);
	CHECK(read.Projects[0].Name == "Second");
}

TEST_CASE("Two editors with the same project open keep what each of them knows of it")
{
	const Tests::TemporaryFolder folder;
	const std::filesystem::path file = folder / "Editor.json";
	const AssetId cube = BuiltInMesh("Cube"), sphere = BuiltInMesh("Sphere"), plane = BuiltInMesh("Plane");
	SessionFixture one, other;
	Preferences &first = one.Editor->UserPreferences(), &second = other.Editor->UserPreferences();
	const auto save = [](const SessionFixture& editor) { REQUIRE(editor.Editor->SavePreferences().IsOk()); };
	one.Editor->LoadPreferencesFrom(file);
	KnownProject* project = &first.Remember(folder / "A", "A");
	project->Favorites = {cube};
	project->Marks = {{.Folder = "Art", .Color = "#c86432"}};
	first.LockedClips = {{.Folder = project->Folder, .Clip = cube}};
	save(one);
	other.Editor->LoadPreferencesFrom(file);

	project->Favorites.push_back(sphere);
	project->Marks.push_back({.Folder = "Sounds", .Icon = "Music"});
	project->ExportFolder = "D:/Out";
	project->Opened += 10;
	first.LockedClips.push_back({.Folder = project->Folder, .Clip = sphere});
	first.ClosedPanels = {"one/Panel"};
	first.Overlays.HiddenParts = {"one/Part"};
	first.Window.X = -1800;
	save(one);
	project = &second.Projects.at(0);
	std::erase(project->Favorites, cube);
	project->Marks.at(0).Icon = "Star";
	project->RecentAssets = {plane};
	project->LastScene = "Scenes/Main.scene";
	second.LockedClips = {{.Folder = project->Folder, .Clip = plane}};
	second.ClosedPanels = {"other/Panel"};
	second.Overlays.HiddenParts = {"other/Part"};
	second.Window.Width = 1900;
	save(other);

	const Preferences read = LoadPreferences(file);
	REQUIRE(read.Projects.size() == 1);
	const KnownProject& both = read.Projects[0];
	CHECK(both.Favorites == std::vector{sphere});
	REQUIRE(both.Marks.size() == 2);
	CHECK(both.Marks[0].Color == "#c86432");
	CHECK(both.Marks[0].Icon == "Star");
	CHECK(both.Marks[1].Icon == "Music");
	CHECK(both.ExportFolder == "D:/Out");
	CHECK(both.LastScene == "Scenes/Main.scene");
	CHECK(both.RecentAssets == std::vector{plane});
	CHECK(both.Opened == first.Projects.at(0).Opened);
	CHECK(read.LockedClips.size() == 2); // Each has locked one, and one of them has unlocked the first.
	CHECK(std::ranges::count(read.LockedClips, cube, &LockedClip::Clip) == 0);
	CHECK(read.ClosedPanels == std::vector<std::string>{"other/Panel", "one/Panel"});
	CHECK(read.Overlays.HiddenParts == std::vector<std::string>{"other/Part", "one/Part"});
	CHECK(read.Window.X == second.Window.X); // The place of one window, not half of each.
	CHECK(read.Window.Width == 1900);
}

TEST_CASE("A project is opened as another editor has left it")
{
	const Tests::TemporaryFolder folder;
	const std::filesystem::path file = folder / "Editor.json";
	const std::string game = WriteJson(Json::MakeObject({{"Folder", PathToUtf8(folder / "Game")}}));
	SessionFixture one, other;
	one.Editor->LoadPreferencesFrom(file);
	other.Editor->LoadPreferencesFrom(file);
	one.Run("Project.Create", game);
	KnownProject& project = one.Editor->UserPreferences().Projects.at(0);
	project.LastScene = "Scenes/Main.scene";
	project.Favorites = {BuiltInMesh("Cube")};
	REQUIRE(one.Editor->SavePreferences().IsOk());
	other.Run("Project.Open", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(folder / "Game")}})));
	REQUIRE(other.Editor->UserPreferences().Projects.size() == 1);
	CHECK(other.Editor->UserPreferences().Projects[0].LastScene == "Scenes/Main.scene");
	CHECK(other.Editor->UserPreferences().Projects[0].Favorites.size() == 1);
}

TEST_CASE("The list of projects stays as short as it should be, and loses none that was just opened")
{
	const Tests::TemporaryFolder folder;
	const std::filesystem::path file = folder / "Editor.json";
	SessionFixture one, other;
	Preferences &first = one.Editor->UserPreferences(), &second = other.Editor->UserPreferences();
	for (size_t i = 0; i < Preferences::MostProjects; i++)
		first.Projects.push_back({.Folder = std::to_string(i), .Opened = 1000 - int64_t(i)});
	REQUIRE(SavePreferences(file, first).IsOk());
	one.Editor->LoadPreferencesFrom(file);
	other.Editor->LoadPreferencesFrom(file);
	const std::string oldest = second.Projects.back().Folder;
	second.Remember(oldest, "Oldest");
	REQUIRE(other.Editor->SavePreferences().IsOk());
	first.Remember("New", "New"); // That one falls off this editor's own list.
	CHECK(std::ranges::count(first.Projects, oldest, &KnownProject::Folder) == 0);
	REQUIRE(one.Editor->SavePreferences().IsOk());
	const Preferences read = LoadPreferences(file);
	CHECK(read.Projects.size() == Preferences::MostProjects);
	CHECK(std::ranges::count(read.Projects, oldest, &KnownProject::Folder) == 1);
	CHECK(std::ranges::count(read.Projects, "New", &KnownProject::Folder) == 1);
}

TEST_CASE("A setting that is wrong is replaced the next time the settings are saved")
{
	Log::SetEcho(false);
	const Tests::TemporaryFolder folder;
	const std::filesystem::path file = folder / "Editor.json";
	REQUIRE(WriteTextFile(file, R"({"FlightSpeed": "fast", "Interface": {"GridStep": "wide", "Snap": false},
		"Projects": [{"Folder": "A", "Name": "First"}, {"Folder": "B", "Name": 5}, 7], "ClosedPanels": 3})")
			.IsOk());
	uint64_t before = Log::LastNumber();
	SessionFixture fixture;
	fixture.Editor->LoadPreferencesFrom(file);
	CHECK(Log::LastNumber() == before + 5);
	REQUIRE(fixture.Editor->SavePreferences().IsOk());
	before = Log::LastNumber();
	Preferences read = LoadPreferences(file);
	CHECK(Log::LastNumber() == before);
	CHECK_FALSE(read.Interface.Snap);
	REQUIRE(read.Projects.size() == 1);
	CHECK(read.Projects[0].Name == "First");
	// As slow as the wheel goes is no mistake, though 0.2 is less than 0.2f.
	fixture.Editor->UserPreferences().FlightSpeed = Preferences::SlowestFlight;
	REQUIRE(fixture.Editor->SavePreferences().IsOk());
	CHECK(LoadPreferences(file).FlightSpeed == Preferences::SlowestFlight);
	CHECK(Log::LastNumber() == before);
}

TEST_CASE("Settings that cannot be read are not written over, and a lock that was left behind stops nobody")
{
	const Tests::TemporaryFolder folder;
	const std::filesystem::path file = folder / "Editor.json", lock = folder / "Editor.json.lock";
	Preferences preferences;
	const Json before = ToJson(preferences);
	preferences.MutesGames = true;
	std::filesystem::create_directory(file); // Whatever the reason is.
	CHECK_FALSE(SaveChangedPreferences(file, ToJson(preferences), before).IsOk());
	CHECK(std::filesystem::is_directory(file));
	CHECK_FALSE(std::filesystem::exists(lock));
	std::filesystem::remove(file);

	std::filesystem::create_directory(lock);
	std::filesystem::last_write_time(lock, std::filesystem::file_time_type::clock::now() - std::chrono::minutes(1));
	CHECK(SaveChangedPreferences(file, ToJson(preferences), before).IsOk());
	CHECK(LoadPreferences(file).MutesGames);
	CHECK_FALSE(std::filesystem::exists(lock));
}

TEST_CASE("Editors that save at the same moment lose nothing")
{
	const Tests::TemporaryFolder folder;
	const std::filesystem::path file = folder / "Editor.json";
	std::atomic<int> failures = 0;
	const auto work = [&](const std::string& name)
	{
		Preferences own;
		Json before = ToJson(own);
		for (int i = 0; i < 25; i++)
		{
			own.ClosedPanels.push_back(name + std::to_string(i));
			Json now = ToJson(own);
			if (!SaveChangedPreferences(file, now, before))
				failures++;
			before = std::move(now);
		}
	};
	{
		const std::jthread one(work, "one/"), other(work, "other/");
	}
	CHECK(failures == 0);
	CHECK(LoadPreferences(file).ClosedPanels.size() == 50);
}

TEST_CASE("What a user has set is kept, and one setting that is wrong takes no other with it")
{
	Log::SetEcho(false);
	const Tests::TemporaryFolder folder;
	const std::filesystem::path file = folder / "Editor.json";
	Preferences set;
	set.FlightSpeed = 12;
	set.Overlays.Grid = false;
	set.Overlays.CameraPreviewWidth = 0.7f; // The most there is.
	set.Overlays.CameraPreviewShape = 0.5625f;
	set.Window = {.X = -1200, .Y = 40, .Width = 1500, .Height = 900, .IsMaximized = false};
	set.Remember(folder / "A", "First");
	set.Remember(folder / "B", "Second").LastScene = "Scenes/Main.scene";
	set.Remember(folder / "A", "First");
	REQUIRE(SavePreferences(file, set).IsOk());
	Preferences read = LoadPreferences(file);
	CHECK(ToJson(read) == ToJson(set));
	REQUIRE(read.Projects.size() == 2);
	CHECK(read.Projects[0].Name == "First"); // The one that was open last.
	CHECK(read.Projects[1].LastScene == "Scenes/Main.scene");

	REQUIRE(WriteTextFile(file, R"({"FlightSpeed": "fast", "TileSize": 120, "Future": 1})").IsOk());
	read = LoadPreferences(file);
	CHECK(read.FlightSpeed == Preferences().FlightSpeed);
	CHECK(read.TileSize == 120);
	// Nor those that belong together with it: these are from an older editor.
	const char* older = R"({"Interface": {"Side": false, "Outline": false, "Ground": "Light", "Links": false,
		"Snap": false, "GridStep": 16}, "TileSize": 120})";
	REQUIRE(WriteTextFile(file, older).IsOk());
	const uint64_t before = Log::LastNumber();
	read = LoadPreferences(file);
	CHECK(Log::LastNumber() == before); // Nothing that the user has to hear of.
	CHECK_FALSE(read.Interface.Snap);
	CHECK(read.Interface.GridStep == 16);
	CHECK(read.Interface.SnapItems);
	CHECK(read.Interface.SnapCanvas);
	CHECK_FALSE(read.Interface.SnapGrid);
	CHECK(read.TileSize == 120);
	// Nor in the list of projects: of one that a newer editor wrote only that is left out.
	const char* newer = R"({"Projects": [{"Folder": "A", "Name": "First", "Future": [1], "Marks": [{"Folder": "Art",
		"Color": "#c86432", "Later": true}]}, {"Folder": "B", "Name": 5}, {"Folder": "C", "Name": "Third"}]})";
	REQUIRE(WriteTextFile(file, newer).IsOk());
	read = LoadPreferences(file);
	REQUIRE(read.Projects.size() == 2); // One of them was wrong.
	CHECK(read.Projects[0].Name == "First");
	CHECK(read.Projects[0].Marks.at(0).Color == "#c86432");
	CHECK(read.Projects[1].Name == "Third");
	REQUIRE(WriteTextFile(file, "{ half a file").IsOk());
	CHECK(ToJson(LoadPreferences(file)) == ToJson(Preferences()));
	CHECK(ToJson(LoadPreferences(folder / "None.json")) == ToJson(Preferences()));

	for (size_t i = 0; i < Preferences::MostProjects + 5; i++)
		read.Remember(folder / std::to_string(i), std::to_string(i));
	CHECK(read.Projects.size() == Preferences::MostProjects);
}

TEST_SUITE_END();
