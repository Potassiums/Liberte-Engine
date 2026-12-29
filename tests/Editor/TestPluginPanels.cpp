// The panels of plugins in the editor's window: how they come and go, what they are made of, and what happens when one
// of them fails. The parts by themselves are drawn by panels without a plugin around them.
#include "Editor/PluginWindowFixture.h"

#include <algorithm>
#include <format>

using namespace Engine;
using namespace Engine::Editor;
using Tests::SetFault;

namespace
{

struct PluginSession : UserFolder, SessionFixture // For more than one window after another.
{
	PluginSession()
		: SessionFixture(MakeEngineSystems(), Plugins())
	{
		SetFault("");
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(User / "Project")}})));
	}
};

} // namespace

TEST_SUITE_BEGIN("PluginPanels");

TEST_CASE_FIXTURE(
	PanelWindow, "The panel of a plugin waits beside Details, and what is done in it is undone like all else")
{
	CHECK_FALSE(IsThere(s_Buoys));
	Use("example.buoys");
	REQUIRE(IsThere(s_Buoys));
	CHECK_EQ(WindowOf(s_Buoys)->DockId, WindowOf("Details")->DockId);
	CHECK(IsSeen("Details"));
	Show(s_Buoys);
	REQUIRE(IsSeen(s_Buoys));
	CHECK(Has(s_Buoys + "/No buoys"));

	ClickOn(s_Buoys, "Place Row");
	REQUIRE_EQ(Tree(), "Buoy 1 Buoy 2 Buoy 3");
	CHECK_FALSE(Has(s_Buoys + "/Raise")); // None is chosen.
	ClickOn(s_Buoys, "Buoy 2");
	size_t steps = CountSteps();
	ClickOn(s_Buoys, "Raise");
	CHECK_EQ(HeightOf(1), 1);
	CHECK_EQ(HeightOf(0), 0);
	CHECK_EQ(CountSteps(), steps + 1);
	ClickOn(s_Buoys, "Raise");
	CHECK_EQ(HeightOf(1), 2);
	CHECK_EQ(CountSteps(), steps + 2);
	Run("Edit.Undo");
	CHECK_EQ(HeightOf(1), 1);

	// The rows that Details has of the component. Its field is beside its name.
	const ImRect name = Item(s_Buoys + "/Height").Place;
	const ImVec2 field(name.Max.x + 40, name.GetCenter().y);
	steps = CountSteps();
	const std::string before = Text();
	Drag(field, {field.x + 60, field.y});
	CHECK_NE(Text(), before);
	CHECK_EQ(CountSteps(), steps + 1); // All of the drag.
	Run("Edit.Undo");
	CHECK_EQ(Text(), before);

	// While a game is played nothing can be changed.
	Run("Play.Start", R"({"Paused": true})");
	Rest();
	CHECK_FALSE(Item(s_Buoys + "/Raise").IsEnabled);
	CHECK_FALSE(Item(s_Buoys + "/Place Row").IsEnabled);
	Run("Play.Stop");
}

TEST_CASE_FIXTURE(PanelWindow, "The panel of a plugin goes with it and comes back to where it was")
{
	Use("example.buoys");
	Show(s_Buoys);
	Use("example.buoys", false);
	CHECK_FALSE(IsThere(s_Buoys));
	CHECK(IsSeen("Details"));
	Use("example.buoys");
	CHECK(IsSeen(s_Buoys)); // As before.
	Reload("example.buoys");
	CHECK(IsSeen(s_Buoys));
	CHECK(Has(s_Buoys + "/Place Row"));
	Show("Details");
	Use("example.buoys", false);
	Use("example.buoys");
	CHECK(IsThere(s_Buoys));
	CHECK(IsSeen("Details"));

	PutBelow(s_Buoys);
	Reload("example.buoys");
	CHECK_EQ(WindowOf(s_Buoys)->DockId, WindowOf("Content Browser")->DockId);
}

TEST_CASE_FIXTURE(PanelWindow, "The Window menu shows and closes the panels of plugins")
{
	Use("example.buoys");
	const std::vector<std::string>& closed = Editor->UserPreferences().ClosedPanels;
	PickInMenu("Buoys"); // It is open, but behind another one.
	CHECK(IsSeen(s_Buoys));
	PickInMenu("Buoys");
	CHECK_FALSE(IsThere(s_Buoys));
	REQUIRE_EQ(closed.size(), 1);
	CHECK_EQ(closed[0], s_Buoys);
	Reload("example.buoys");
	CHECK_FALSE(IsThere(s_Buoys));
	PickInMenu("Buoys");
	CHECK(IsSeen(s_Buoys));
	CHECK(closed.empty());

	PutBelow(s_Buoys);
	PickInMenu("Buoys");
	CHECK_FALSE(IsThere(s_Buoys));
	Shared().Actions.Run(Ui::ActionId::ResetLayout);
	Rest();
	CHECK(IsThere(s_Buoys));
	CHECK_EQ(WindowOf(s_Buoys)->DockId, WindowOf("Details")->DockId);
	CHECK(IsSeen("Details"));

	// Also of one that is away just then.
	PutBelow(s_Buoys);
	Use("example.buoys", false);
	Shared().Actions.Run(Ui::ActionId::ResetLayout);
	Rest();
	Use("example.buoys");
	CHECK(IsThere(s_Buoys));
	CHECK_EQ(WindowOf(s_Buoys)->DockId, WindowOf("Details")->DockId);
}

TEST_CASE_FIXTURE(PluginSession, "The place of a plugin's panel is remembered")
{
	const auto draw = [&](Ui::Interface& screen, Ui::Shell& shell)
	{
		for (int i = 0; i < 10; i++)
		{
			ImGui::GetIO().DisplaySize = {1600, 900};
			ImGui::GetIO().DeltaTime = 1.0f / 60;
			screen.Begin(1);
			shell.Draw();
			screen.End();
			screen.SkipDrawing();
		}
	};
	{
		Ui::Interface screen;
		Ui::Shell shell(*Editor);
		shell.Shared().Frame.HasCard = false;
		Run("Plugin.Use", R"({"Plugin": "example.buoys"})");
		draw(screen, shell);
		ImGui::DockBuilderDockWindow(("###" + s_Buoys).c_str(), WindowOf("Content Browser")->DockId);
		draw(screen, shell);
		shell.KeepLayout();
	}
	Run("Plugin.Use", R"({"Plugin": "example.buoys", "IsUsed": false})");
	Ui::Interface screen;
	Ui::Shell shell(*Editor);
	shell.Shared().Frame.HasCard = false;
	draw(screen, shell);
	CHECK_FALSE(IsThere(s_Buoys));
	shell.KeepLayout(); // It is not forgotten because it is not there.
	Run("Plugin.Use", R"({"Plugin": "example.buoys"})");
	draw(screen, shell);
	REQUIRE(IsThere(s_Buoys));
	CHECK_EQ(WindowOf(s_Buoys)->DockId, WindowOf("Content Browser")->DockId);
}

TEST_CASE_FIXTURE(PanelWindow, "A panel that throws says so in its place, and all others go on")
{
	Use("example.buoys");
	Use("example.faulty");
	Show(s_Faulty);
	const std::string button = s_Faulty + "/Raise", again = s_Faulty + "/Try Again";
	for (const char* place : {"Panel", "PanelEntry"}) // The other one is in the middle of a list.
	{
		INFO(place);
		REQUIRE(Has(button));
		SetFault(place);
		Rest();
		CHECK_FALSE(Has(button));
		Click(again);
		Rest();
		CHECK_FALSE(Has(button)); // It is no better.
		Show(s_Buoys);
		CHECK(Has(s_Buoys + "/Place Row"));
		Show(s_Faulty);
		SetFault("");
		Rest();
		CHECK_FALSE(Has(button)); // Nobody tries it by themself.
		Click(again);
		Rest();
		CHECK(Has(button));
	}
	const LoadedPlugin* plugin = Editor->Plugins().Find("example.faulty");
	REQUIRE(plugin);
	const std::vector<std::string> failures = plugin->Guard->Failures();
	REQUIRE_EQ(failures.size(), 1); // The last one of this part.
	CHECK_NE(failures[0].find("the panel Buoys"), std::string::npos);
	CHECK_NE(failures[0].find("thrown in PanelEntry"), std::string::npos);

	// Loaded anew it is tried once more.
	SetFault("Panel");
	Rest();
	CHECK(Has(again));
	SetFault("");
	Reload("example.faulty");
	CHECK(Has(button));
}

TEST_CASE_FIXTURE(PanelWindow, "Parts of the same name in two panels do not disturb each other")
{
	Use("example.buoys");
	Use("example.faulty");
	Show(s_Buoys);
	PutBelow(s_Faulty);
	ClickOn(s_Buoys, "Place Row");
	ClickOn(s_Buoys, "Buoy 1");
	ClickOn(s_Faulty, "Raise");
	ClickOn(s_Faulty, "Raise");
	CHECK(Has(s_Faulty + "/2 times"));
	CHECK_EQ(HeightOf(0), 0);
	ClickOn(s_Buoys, "Raise");
	CHECK_EQ(HeightOf(0), 1);
	CHECK(Has(s_Faulty + "/2 times"));
}

TEST_CASE_FIXTURE(PanelWindow, "A plugin can go by a button in its own panel")
{
	for (const char* button : {"Leave", "Leave Now"}) // The other one while it is being drawn.
	{
		INFO(button);
		Use("example.faulty");
		Show(s_Faulty);
		ClickOn(s_Faulty, button);
		Editor->Poll(); // No command is running any more.
		Rest();
		CHECK_FALSE(Editor->Plugins().Find("example.faulty"));
		CHECK_FALSE(IsThere(s_Faulty));
	}
}

TEST_CASE_FIXTURE(PanelWindow, "What a panel runs waits until all panels are drawn, and is one step")
{
	std::vector<std::string> meanwhile;
	Add("Later",
		[&](PanelView& view)
		{
			if (!view.Button("Make", "Make"))
				return;
			for (const char* name : {"a", "b"})
			{
				view.Run("Entity.Create", Json::MakeObject({{"Name", name}}));
				meanwhile.push_back(Tree());
			}
			view.Run("Entity.Nothing"); // The user is told, and that is all.
		});
	const size_t steps = CountSteps();
	Click("test/Later/Make");
	REQUIRE_EQ(meanwhile.size(), 2);
	CHECK(meanwhile[0].empty());
	CHECK(meanwhile[1].empty());
	CHECK_EQ(Tree(), "a b");
	CHECK_EQ(CountSteps(), steps + 1);
	Click("test/Later/Make");
	CHECK_EQ(CountSteps(), steps + 2);

	// What it asked for before it threw is not done.
	Add("Thrown",
		[](PanelView& view)
		{
			if (!view.Button("Make", "Make"))
				return;
			view.Run("Entity.Create", Json::MakeObject({{"Name", "c"}}));
			throw std::runtime_error("no more");
		});
	ClickOn("test/Thrown", "Make");
	CHECK_EQ(Tree(), "a b a b");
	CHECK(Has("test/Thrown/Try Again"));
}

TEST_CASE_FIXTURE(PanelWindow, "A panel that opens a scene does not lose what has not been saved")
{
	Run("Scene.Create", R"({"Path": "Scenes/Hall.scene"})");
	Add("Scenes",
		[](PanelView& view)
		{
			if (view.Button("Open", "Open"))
				view.Run("Scene.Open", Json::MakeObject({{"Path", "Scenes/Hall.scene"}}));
			if (view.Button("Fill", "Fill"))
			{
				view.Run("Entity.Create", Json::MakeObject({{"Name", "before"}}));
				view.Run("Scene.Open", Json::MakeObject({{"Path", "Scenes/Hall.scene"}}));
				view.Run("Entity.Create", Json::MakeObject({{"Name", "after"}}));
			}
			for (const char* const path : {"", "Scenes/Gone.scene"})
				if (view.Button(*path ? "Gone" : "Nowhere", *path ? "Gone" : "Nowhere"))
				{
					view.Run("Scene.Open", Json::MakeObject({{"Path", path}}));
					view.Run("Entity.Create", Json::MakeObject({{"Name", "lost"}}));
				}
		});
	Run("Project.Set", R"({"Values": {"StartScene": "Scenes/Hall.scene"}})");
	// The settings of the project stay, also those that are not saved: there is nothing to ask.
	CHECK(Editor->IsProjectModified());
	ClickOn("test/Scenes", "Open");
	CHECK_FALSE(Has("unsaved/Don't Save"));
	CHECK_EQ(Editor->NameFile(Editor->ScenePath()), "Scenes/Hall.scene");
	CHECK(Editor->IsProjectModified());
	Run("Scene.New");

	Run("Entity.Create", R"({"Name": "a"})");
	ClickOn("test/Scenes", "Open");
	REQUIRE(Has("unsaved/Don't Save"));
	CHECK_EQ(Tree(), "a");
	Click("unsaved/Don't Save");
	Rest();
	CHECK_EQ(Tree(), "");
	CHECK_EQ(Editor->NameFile(Editor->ScenePath()), "Scenes/Hall.scene");

	// What it runs after that is meant for the scene that it opens, and only for that.
	Run("Scene.New");
	ClickOn("test/Scenes", "Fill");
	REQUIRE(Has("unsaved/Cancel"));
	CHECK_EQ(Tree(), "before");
	Click("unsaved/Cancel");
	Rest();
	CHECK_EQ(Tree(), "before");
	ClickOn("test/Scenes", "Open");
	Click("unsaved/Don't Save");
	Rest();
	CHECK_EQ(Tree(), "");
	Run("Scene.New");
	ClickOn("test/Scenes", "Fill");
	Click("unsaved/Don't Save");
	Rest();
	CHECK_EQ(Tree(), "after");
	CHECK_EQ(Editor->NameFile(Editor->ScenePath()), "Scenes/Hall.scene");

	// If there is no such scene it is meant for none, neither for this one nor for the next.
	for (const std::string button : {"Nowhere", "Gone"})
	{
		CAPTURE(button);
		Run("Scene.New", R"({"DiscardChanges": true})");
		ClickOn("test/Scenes", button);
		Rest();
		CHECK_EQ(Tree(), "");
		Shared().SceneToOpen = "Scenes/Hall.scene"; // As the Content Browser does.
		Rest();
		CHECK_EQ(Editor->NameFile(Editor->ScenePath()), "Scenes/Hall.scene");
		CHECK_EQ(Tree(), "");
	}
}

TEST_CASE_FIXTURE(PanelWindow, "What a panel runs after it opens something is not done where that is refused")
{
	std::string command;
	Add("Opener",
		[&](PanelView& view)
		{
			if (!view.Button("Go", "Go"))
				return;
			view.Run(command,
				command.starts_with("Project") ? Json::MakeObject({{"Folder", "nowhere/at all"}}) : Json::MakeObject());
			view.Run("Entity.Create", Json::MakeObject({{"Name", "b"}}));
		});
	Run("Entity.Create", R"({"Name": "a"})"); // Which is not saved, so all of these are refused.
	for (const char* const each : {"Scene.New", "Project.Open", "Project.Create"})
	{
		command = each;
		CAPTURE(command);
		ClickOn("test/Opener", "Go");
		CHECK_EQ(Tree(), "a");
	}
	// What only fails for itself does not stop the others.
	command = "Entity.Nothing";
	ClickOn("test/Opener", "Go");
	CHECK_EQ(Tree(), "a b");
}

TEST_CASE_FIXTURE(PanelWindow, "A value that is typed and finished by the press on a button is a step of its own")
{
	int number = 1;
	Add("Typed",
		[&](PanelView& view)
		{
			if (view.Number("Number", "Number", number))
				view.Run("Entity.Create", Json::MakeObject({{"Name", "typed"}}));
			if (view.Button("Press", "Press"))
				view.Run("Entity.Create", Json::MakeObject({{"Name", "pressed"}}));
		});
	const size_t steps = CountSteps();
	Click("test/Typed/Number");
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("7");
	ClickOn("test/Typed", "Press");
	CHECK_EQ(number, 7);
	CHECK_EQ(Tree(), "typed pressed");
	CHECK_EQ(CountSteps(), steps + 2);
}

TEST_CASE_FIXTURE(PanelWindow, "The fields of a panel tell what was done to them")
{
	const std::vector<std::string> names = {"Low", "Middle", "High", "Highest"};
	bool isOn = false;
	int count = 3, index = 1, changes = 0, ends = 0;
	uint8_t small = 250;
	float share = 0.5f;
	std::string text = "old", words;
	vec3 color(0.5f);
	Add("Fields",
		[&](PanelView& view)
		{
			const auto note = [&](const ViewEdit& edit)
			{
				changes += edit.IsChanged;
				ends += edit.IsDone;
			};
			changes += view.CheckBox("On", "Same", isOn);
			note(view.Number("Count", "Same", count, {.Low = 0, .High = 10}));
			note(view.Number("Small", "Same", small));
			note(view.Number("Share", "Same", share, {.Low = 0, .High = 1, .HasBar = true}));
			note(view.TextField("Text", "Same", text));
			changes += view.Choice("Index", "Same", index, names);
			note(view.Color("Color", "Same", color));
			changes += view.Search("Words", words);
			view.Number("Locked", "Locked", count, {.IsEnabled = false});
		});
	const auto write = [&](const char* field, const char* what)
	{
		Click(std::string("test/Fields/") + field);
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(what);
		Press(ImGuiKey_Enter);
		Rest();
	};
	ClickOn("test/Fields", "On");
	CHECK(isOn);
	CHECK_EQ(changes, 1);
	write("Count", "7");
	CHECK_EQ(count, 7);
	CHECK_EQ(changes, 2);
	CHECK_EQ(ends, 1);
	write("Count", "70"); // It stays between its limits,
	CHECK_EQ(count, 10);
	write("Small", "300"); // which its type has by itself.
	CHECK_EQ(small, 255);
	write("Text", "new");
	CHECK_EQ(text, "new");
	ClickOn("test/Fields", "Index");
	ClickOn("##Combo_00", "Highest");
	CHECK_EQ(index, 3);
	write("##Words", "abc");
	CHECK_EQ(words, "abc");

	// A drag changes it again and again and ends once.
	changes = ends = 0;
	const ImRect bar = Item("test/Fields/Share").Place;
	Drag({bar.Min.x + 4, bar.GetCenter().y}, {bar.Min.x + 104, bar.GetCenter().y});
	CHECK_GT(share, 0.5f);
	CHECK_GT(changes, 1);
	CHECK_EQ(ends, 1);
	CHECK_FALSE(Item("test/Fields/Locked").IsEnabled);

	// So it does in the colours, also when Esc closes them before the button is let go.
	ClickOn("test/Fields", "Color");
	const ImVec2 wheel = PlaceOf("hsv");
	changes = ends = 0;
	Drag(wheel, {wheel.x + 20, wheel.y});
	Rest();
	CHECK_GT(changes, 1);
	CHECK_EQ(ends, 1);
	changes = ends = 0;
	DragUntilEsc("hsv");
	CHECK_FALSE(Has("hsv"));
	CHECK_GT(changes, 1);
	CHECK_EQ(ends, 1);
}

TEST_CASE_FIXTURE(PanelWindow, "Of two choices that are called the same each can be chosen")
{
	const std::vector<std::string> names = {"Tree", "Rock", "Rock"};
	int index = 0;
	Add("Same", [&](PanelView& view) { view.Choice("Which", "Which", index, names); });
	const ImRect tree = Item("test/Same/Tree").Place;
	ClickAt({tree.Max.x + tree.GetWidth() * 1.5f, tree.GetCenter().y}); // They are about equally wide.
	CHECK_EQ(index, 2);
	ClickAt({tree.Max.x + tree.GetWidth() * 0.5f, tree.GetCenter().y});
	CHECK_EQ(index, 1);
}

TEST_CASE_FIXTURE(PanelWindow, "Two parts of a panel with one id are still two")
{
	int first = 0, second = 0;
	Add("Twins",
		[&](PanelView& view)
		{
			view.SideBySide(3, PanelView::s_IconButton);
			first += view.Button("Go", "Left");
			second += view.Button("Go", "Right");
			if (view.Section("Go", "Group"))
				view.Text("inside");
			view.SideBySide(2); // Nothing comes to be beside it.
		});
	ClickOn("test/Twins", "Right");
	CHECK_EQ(first, 0);
	CHECK_EQ(second, 1);
	ClickOn("test/Twins", "Left");
	CHECK_EQ(first, 1);
	CHECK_LT(Item("test/Twins/Left").Place.Max.x, Item("test/Twins/Right").Place.Min.x);
	CHECK_EQ(Item("test/Twins/Left").Place.Min.y, Item("test/Twins/Right").Place.Min.y);

	CHECK(Has("test/Twins/inside"));
	ClickOn("test/Twins", "Group");
	CHECK_FALSE(Has("test/Twins/inside"));
	Show("Details");
	Show("test/Twins");
	CHECK_FALSE(Has("test/Twins/inside")); // It stays folded.
}

TEST_CASE_FIXTURE(PanelWindow, "A long list is only asked for what can be seen of it")
{
	std::optional<size_t> chosen;
	size_t asked = 0, opened = 0;
	Add("Long",
		[&](PanelView& view)
		{
			const auto entry = [&](size_t index) -> ViewEntry
			{
				asked++;
				return {.Label = std::format("Row {}", index)};
			};
			opened += view.List("Rows", 10000, entry, chosen).IsOpened;
		});
	asked = 0;
	Step();
	CHECK_GT(asked, 5);
	CHECK_LT(asked, 60);

	ClickOn("test/Long", "Row 3");
	CHECK(chosen == size_t{3});
	Press(ImGuiKey_DownArrow);
	CHECK(chosen == size_t{4});
	Press(ImGuiKey_End);
	Rest();
	CHECK(chosen == size_t{9999});
	CHECK(Has("test/Long/Row 9999"));
	CHECK_FALSE(Has("test/Long/Row 4"));
	CHECK_EQ(opened, 0);
	Press(ImGuiKey_Enter);
	CHECK_EQ(opened, 1);
	DoubleClick("test/Long/Row 9998");
	CHECK_EQ(opened, 2);
	CHECK(chosen == size_t{9998});

	// What the panel chooses by itself is shown as well.
	chosen = 5000;
	Rest();
	CHECK(Has("test/Long/Row 5000"));
}

TEST_CASE_FIXTURE(PanelWindow, "A tree is unfolded by its arrows and by keys")
{
	uint64_t chosen = 0;
	Add("Tree",
		[&](PanelView& view)
		{
			const auto children = [](uint64_t parent) -> std::vector<uint64_t>
			{
				switch (parent)
				{
				case 0:
					return {1, 2};
				case 1:
					return {10, 11};
				case 10:
					return {1, 12}; // The first is around it already.
				default:
					return {};
				}
			};
			const auto entry = [](uint64_t number) -> ViewEntry { return {.Label = std::format("Entry {}", number)}; };
			view.Tree("Entries", children, entry, chosen);
		});
	const auto has = [&](int number) { return Has(std::format("test/Tree/Entry {}", number)); };
	CHECK(has(1));
	CHECK(has(2));
	CHECK_FALSE(has(10));
	CHECK_FALSE(Has("test/Tree/fold Entry 2")); // Nothing is in it.
	ClickOn("test/Tree", "fold Entry 1");
	CHECK(has(10));
	CHECK(has(11));
	CHECK_EQ(chosen, 0);
	ClickOn("test/Tree", "Entry 10");
	CHECK_EQ(chosen, 10);
	Press(ImGuiKey_RightArrow);
	Rest();
	CHECK(has(12));
	Press(ImGuiKey_UpArrow);
	CHECK_EQ(chosen, 1);
	Press(ImGuiKey_LeftArrow);
	Rest();
	CHECK_FALSE(has(10));
	CHECK(has(2));
}

TEST_CASE_FIXTURE(PanelWindow, "A picture whose pixels do not fit its size is a mistake of the panel")
{
	Image image(4, 2);
	int clicks = 0;
	Add("Pictures", [&](PanelView& view) { clicks += view.Picture("Small", image, 60); });
	const ImRect place = Item("test/Pictures/Small").Place;
	CHECK_EQ(place.GetHeight(), 60);
	CHECK_EQ(place.GetWidth(), 120); // Its own shape.
	ClickOn("test/Pictures", "Small");
	CHECK_EQ(clicks, 1);
	image.Width = 5;
	Rest();
	CHECK_FALSE(Has("test/Pictures/Small"));
	CHECK(Has("test/Pictures/Try Again"));
}

TEST_CASE("A panel needs a name of its own")
{
	WindowRegistry window;
	const auto add = [&](std::string_view owner, std::string_view id, std::string_view label)
	{
		const Result<void> good = window.AddPanel(owner, {.Id = id, .Label = label}, {}, {});
		return good ? std::string() : good.GetError().Message;
	};
	CHECK_EQ(add("a", "Rocks", "Rocks"), "");
	CHECK_EQ(add("b", "Rocks", "Rocks"), "");
	CHECK_NE(add("a", "Rocks", "Others").find("there is already a panel 'a/Rocks'"), std::string::npos);
	CHECK_NE(add("a", "My rocks", "Rocks").find("letters and digits"), std::string::npos);
	CHECK_NE(add("a", "Trees", "").find("a/Trees needs a Label"), std::string::npos);
	REQUIRE_EQ(window.Panels().size(), 2);
	const uint64_t number = window.Panels()[0].Number;
	window.RemoveOwner("a");
	REQUIRE_EQ(window.Panels().size(), 1);
	CHECK_EQ(window.Panels()[0].Id, "b/Rocks");
	CHECK_EQ(add("a", "Rocks", "Rocks"), "");
	CHECK_NE(window.Panels()[1].Number, number); // So that whoever remembers the old one sees that it is another.
}

TEST_SUITE_END();
