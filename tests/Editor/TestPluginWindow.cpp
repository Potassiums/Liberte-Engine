// What plugins have in the window besides panels: pages of the bottom bar, viewport parts and rows in Details. What all
// of it looks like, and the thumbnails of assets, are in tests/Render.
#include "Editor/PluginWindowFixture.h"

#include <algorithm>
#include <format>

using namespace Engine;
using namespace Engine::Editor;
using Tests::SetFault;

namespace
{

const std::string s_Wave = "example.buoys/Wave", s_SeaButton = "##shell/Waves###page example.buoys/Sea",
				  s_GeneralButton = "##shell/General###page General";

struct SeaWindow : PanelWindow
{
	// A buoy in the middle of the viewport, seen from the front.
	std::string PlaceBuoy(float height = 1, vec3 position = vec3(0))
	{
		const std::string id = Run("Entity.Create",
			WriteJson(Json::MakeObject({{"Name", "Buoy"},
				{"Components",
					Json::MakeObject({{"Transform", Json::MakeObject({{"Position", ToJson(position)}})},
						{"example.buoys/Buoy", Json::MakeObject({{"Height", static_cast<double>(height)}})}})}})))
								   .Find("Entity")
								   ->AsString();
		Run("View.Set", R"({"From": [0, 0, 8], "At": [0, 0, 0]})");
		Select({});
		return id;
	}
	void Select(const std::vector<std::string>& ids)
	{
		Json entities = Json::MakeArray();
		for (const std::string& id : ids)
			entities.Append(id);
		Run("Selection.Set", WriteJson(Json::MakeObject({{"Entities", std::move(entities)}})));
		Rest();
	}
	double Height(const std::string& id)
	{
		return Run("Entity.Read", With(R"({"Entities": [$1]})", {id}))
			.Find("Entities")
			->AsArray()[0]
			.Find("Components")
			->Find("example.buoys/Buoy")
			->Find("Height")
			->AsReal();
	}
	std::vector<std::string> Selected()
	{
		std::vector<std::string> ids;
		for (const EntityId id : Shared().Selected())
			ids.push_back(id.ToText());
		return ids;
	}
	// Another window with what this one leaves behind, as after a restart. This one cannot be used any more.
	void Restart(const std::function<void()>& meanwhile, const std::function<void(const std::function<void()>&)>& look)
	{
		Interface.MakeCurrent();
		Window->KeepLayout();
		Window.reset();
		meanwhile();
		Ui::Interface interface;
		Ui::Shell shell(*Editor);
		shell.Shared().Frame.HasCard = false;
		const auto rest = [&]
		{
			for (int i = 0; i < 12; i++)
			{
				interface.MakeCurrent();
				ImGui::GetIO().DisplaySize = Size;
				ImGui::GetIO().DeltaTime = Seconds;
				interface.Begin(1);
				shell.Draw();
				interface.End();
				interface.SkipDrawing();
			}
		};
		rest();
		look(rest);
	}
	void TurnOverlay(const std::string& name) // In the viewport's menu.
	{
		Click("Viewport/overlays");
		Rest();
		Click(name);
		Rest();
		Press(ImGuiKey_Escape);
		Rest();
	}
};

} // namespace

TEST_SUITE_BEGIN("PluginWindow");

// --- pages ---

TEST_CASE_FIXTURE(SeaWindow, "The page of a plugin is empty and ready, and the first change makes a file")
{
	CHECK_FALSE(Has(s_SeaButton));
	Use("example.buoys");
	REQUIRE(Has(s_SeaButton));
	CHECK(IsSeen("Content Browser"));
	CHECK_FALSE(IsSeen(s_Wave));
	Click(s_SeaButton);
	Rest();
	REQUIRE(IsSeen(s_Wave));
	CHECK_FALSE(IsThere("Content Browser"));
	CHECK(Has(s_Wave + "/New Wave"));

	// Given up with Esc it is no change.
	const ImVec2 length = PlaceOf(s_Wave + "/###Seconds");
	MoveTo(length);
	Button(true);
	MoveTo({length.x + 50, length.y});
	MoveTo({length.x + 100, length.y});
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK(Has(s_Wave + "/New Wave"));
	CHECK_FALSE(Editor->Assets().FindFile("Wave.wave"));

	const auto pull = [&]
	{
		const ImVec2 field = PlaceOf(s_Wave + "/###Seconds");
		Drag(field, {field.x + 100, field.y});
		Rest();
	};
	pull();
	CHECK_FALSE(Has(s_Wave + "/New Wave"));
	const AssetEntry* made = Editor->Assets().FindFile("Wave.wave");
	REQUIRE(made);
	const AssetId id = made->Id;
	const auto values = [&] { return WriteJson(Run("Asset.Read", With(R"({"Assets": [$1]})", {id.ToText()}))); };
	const std::string first = values();
	CHECK_EQ(first.find("\"Seconds\": 2,"), std::string::npos);
	const size_t steps = CountSteps();
	pull(); // The same one.
	CHECK_NE(values(), first);
	CHECK_EQ(CountSteps(), steps + 1); // All of the drag.
	Run("Edit.Undo");
	CHECK_EQ(values(), first);
}

TEST_CASE_FIXTURE(SeaWindow, "The page of a plugin goes with it and comes back in front")
{
	Use("example.buoys");
	Click(s_SeaButton);
	Rest();
	Use("example.buoys", false);
	CHECK_FALSE(Has(s_SeaButton));
	CHECK_FALSE(IsThere(s_Wave));
	CHECK(IsSeen("Content Browser"));
	Use("example.buoys");
	CHECK(IsSeen(s_Wave));
	CHECK_FALSE(IsThere("Content Browser"));
	Reload("example.buoys");
	CHECK(IsSeen(s_Wave));
	Click(s_GeneralButton);
	Rest();
	CHECK(IsSeen("Content Browser"));
	CHECK_FALSE(IsThere(s_Wave));
	Use("example.buoys", false);
	Use("example.buoys");
	CHECK(IsSeen("Content Browser")); // Nobody was on it.

	// By the menu, and closing its last panel leaves the page.
	PickInMenu("Wave");
	CHECK(IsSeen(s_Wave));
	PickInMenu("Wave");
	CHECK_FALSE(IsThere(s_Wave));
	CHECK(IsSeen("Content Browser"));
	Click(s_SeaButton); // Which opens it again.
	Rest();
	CHECK(IsSeen(s_Wave));
	Shared().Actions.Run(Ui::ActionId::ResetLayout);
	Rest();
	CHECK(IsSeen("Content Browser"));
	CHECK_FALSE(IsThere(s_Wave));
}

TEST_CASE_FIXTURE(SeaWindow, "Another page is there at once: its dock is never empty and never has a wrong panel")
{
	Use("example.buoys");
	// What is seen below the viewport in this picture, and how many tabs there are.
	const auto seen = [&]
	{
		std::string names;
		size_t tabs = 0;
		for (const std::string& panel : std::initializer_list<std::string>{"Content Browser", "Output Log", "History",
				 "Shader Editor", "Timeline", "Animation Graph", "State Machine", "Interface", "VFX", s_Wave})
			if (const ImGuiWindow* window = WindowOf(panel); window && window->Active)
			{
				tabs = window->DockNode ? static_cast<size_t>(window->DockNode->Windows.Size) : 0;
				if (!window->Hidden)
					names += panel + " ";
			}
		return std::format("{}of {}", names, tabs);
	};
	const float height = Item("Viewport/picture").Place.GetHeight();
	const auto turn = [&](const std::string& button, const std::string& from, const std::string& to)
	{
		MoveTo(PlaceOf(button));
		Button(true);
		CHECK_EQ(seen(), from);
		Button(false);
		CHECK_EQ(seen().substr(0, from.rfind(' ')), from.substr(0, from.rfind(' '))); // The others come behind it.
		for (int i = 0; i < 6; i++)
		{
			Step();
			INFO(button, ", picture ", i);
			CHECK_EQ(seen(), to);
			CHECK_EQ(Item("Viewport/picture").Place.GetHeight(), height);
		}
	};
	const std::string animation = "##shell/Animation###page Animation",
					  shader = "##shell/Shader Editor###page Shader Editor";
	const auto round = [&](const std::string& general, const std::string& ofAnimation)
	{
		turn(animation, general, ofAnimation);
		turn(shader, ofAnimation, "Shader Editor of 1");
		turn(s_SeaButton, "Shader Editor of 1", s_Wave + " of 1");
		turn(s_GeneralButton, s_Wave + " of 1", general);
	};
	round("Content Browser of 3", "Timeline of 3");
	round("Content Browser of 3", "Timeline of 3"); // Now none of them is made for the first time.
	// The one that was in front there comes back, and not the first or the last.
	Show("Output Log");
	Click(animation);
	Rest();
	Show("Animation Graph");
	Click(s_GeneralButton);
	Rest();
	round("Output Log of 3", "Animation Graph of 3");
}

TEST_CASE_FIXTURE(SeaWindow, "General takes the place of a plugin's page, wherever one was before")
{
	Use("example.buoys");
	Click("##shell/Shader Editor###page Shader Editor");
	Rest();
	REQUIRE_FALSE(IsSeen("Content Browser"));
	Click(s_SeaButton);
	Rest();
	Use("example.buoys", false);
	CHECK(IsSeen("Content Browser"));
	CHECK_FALSE(IsSeen("Shader Editor"));
}

TEST_CASE_FIXTURE(SeaWindow, "The layout that is made anew has nothing left of the one before")
{
	Use("example.buoys");
	Show("Output Log");
	Click("##shell/Shader Editor###page Shader Editor");
	Rest();
	Click(s_SeaButton);
	Rest();
	ClickTab("Lighting");
	Rest();
	REQUIRE_FALSE(IsSeen("Details"));
	Shared().Actions.Run(Ui::ActionId::ResetLayout);
	Rest();
	CHECK(IsSeen("Content Browser")); // And not the log.
	CHECK(IsSeen("Details"));
	CHECK(Shared().InUse == Ui::PanelId::Viewport);
}

TEST_CASE_FIXTURE(SeaWindow, "The page of a plugin that is not there after a restart gives way to General")
{
	Use("example.buoys");
	Click(s_SeaButton);
	Rest();
	Restart([&] { Run("Plugin.Use", R"({"Plugin": "example.buoys", "IsUsed": false})"); },
		[&](const std::function<void()>& rest)
		{
			CHECK(IsSeen("Content Browser"));
			CHECK_FALSE(IsThere(s_Wave));
			Run("Plugin.Use", R"({"Plugin": "example.buoys"})");
			rest();
			CHECK(IsSeen(s_Wave));
			CHECK_FALSE(IsThere("Content Browser"));
		});
}

TEST_CASE_FIXTURE(SeaWindow, "The page of a plugin is in front again after a restart")
{
	Use("example.buoys");
	Click(s_SeaButton);
	Rest();
	Restart([] {},
		[&](const std::function<void()>&)
		{
			CHECK(IsSeen(s_Wave));
			CHECK_FALSE(IsThere("Content Browser"));
		});
}

TEST_CASE_FIXTURE(SeaWindow, "Where the buttons of all pages have no room they show their icons")
{
	Use("example.buoys");
	REQUIRE(Has(s_SeaButton));
	Size = {640, 700};
	Rest();
	const std::string sea = "##shell/###page example.buoys/Sea";
	CHECK_FALSE(Has(s_SeaButton));
	REQUIRE_MESSAGE(Has(sea), Book.ListOf());
	CHECK(Item(sea).Place.Max.x < Size.x - 110);
	Click(sea);
	Rest();
	CHECK(IsSeen(s_Wave));
	Size = {1600, 900};
	Rest();
	CHECK(Has(s_SeaButton));
}

TEST_CASE_FIXTURE(SeaWindow, "A new asset of a plugin's kind is called what people call it")
{
	Use("example.buoys");
	const ImRect files = WindowOf("Content Browser")->Rect();
	ClickAt({files.Max.x - 60, files.Max.y - 40}, 1);
	Rest();
	Click("New");
	Rest();
	Click("Wave");
	Rest();
	Press(ImGuiKey_Enter); // It can be given another name at once.
	Rest();
	CHECK(Editor->Assets().FindFile("New Wave.wave"));
}

TEST_CASE_FIXTURE(SeaWindow, "A double click on an asset turns to the page that is for its kind")
{
	Use("example.buoys");
	Run("Asset.Create", R"({"Path": "Slow.wave", "Values": {"Seconds": 9}})");
	Run("Asset.Create", R"({"Path": "Fast.wave", "Values": {"Seconds": 1}})");
	Rest();
	DoubleClick("Content Browser/Slow");
	Rest();
	REQUIRE(IsSeen(s_Wave));
	CHECK(Has(s_Wave + "/Slow"));
	Click(s_GeneralButton);
	Rest();
	DoubleClick("Content Browser/Fast");
	Rest();
	CHECK(Has(s_Wave + "/Fast"));
	CHECK_FALSE(Has(s_Wave + "/Slow"));
}

TEST_CASE_FIXTURE(SeaWindow, "A double click on an asset of a plugin opens it in the panel that says it can")
{
	Use("example.buoys");
	Rest();
	REQUIRE_FALSE(IsSeen("example.buoys/Buoys"));
	const auto search = [&](const char* name) // Below the folder of everything that the plugin provides.
	{
		Click("Content Browser/##search files");
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(name);
		Rest();
	};
	Click("Content Browser/Cones");
	Rest();
	search("Ring");
	Click("Content Browser/Ring"); // That only selects it.
	Rest();
	CHECK_FALSE(IsSeen("example.buoys/Buoys"));
	CHECK_EQ(Tree(), "");
	DoubleClick("Content Browser/Ring");
	Rest();
	CHECK(IsSeen("example.buoys/Buoys"));
	CHECK_EQ(Tree(), "Ring(Buoy Cone Cone Cone Cone)");
	// Nobody opens this one, so Details shows it.
	search("Shade");
	DoubleClick("Content Browser/Shade");
	Rest();
	CHECK(IsSeen("Details"));
	CHECK_EQ(Tree(), "Ring(Buoy Cone Cone Cone Cone)");
}

TEST_CASE_FIXTURE(SeaWindow, "Details lets go of an asset before the plugin goes that brought its kind")
{
	Use("example.buoys");
	const AssetId wave = *AssetId::Parse(
		Run("Asset.Create", R"({"Path": "Slow.wave", "Values": {"Seconds": 9}})").Find("Asset")->AsString());
	Shared().SelectedAssets = {wave};
	Shared().IsAssetInDetails = true;
	Rest();
	REQUIRE(Has("Details/Seconds"));
	Reload("example.buoys");
	CHECK(Has("Details/Seconds"));
	Use("example.buoys", false);
	CHECK_FALSE(Has("Details/Seconds"));
}

// --- the viewport ---

TEST_CASE_FIXTURE(SeaWindow, "An icon of a plugin in the viewport selects its entity")
{
	Use("example.buoys");
	const std::string left = PlaceBuoy(1, {-2, 0, 0}), right = PlaceBuoy(1, {2, 0, 0});
	const std::string icon = "Viewport/marker ";
	REQUIRE(Has(icon + left));
	CHECK_FALSE(Has("Viewport/handle " + left)); // Only what is selected has one.
	Click(icon + left);
	Rest();
	CHECK_EQ(Selected(), std::vector{left});
	CHECK(Has("Viewport/handle " + left));
	Hold(ImGuiMod_Ctrl, true);
	Click(icon + right);
	Hold(ImGuiMod_Ctrl, false);
	CHECK_EQ(Selected(), std::vector{left, right});
	const ImVec2 middle = PlaceOf("Viewport/picture");
	ClickAt({middle.x, middle.y - 150});
	CHECK(Selected().empty());

	// A press that ends elsewhere is no click, and does not select what is behind the icon either.
	const ImVec2 from = PlaceOf(icon + left);
	Drag(from, {from.x + 60, from.y + 30});
	CHECK(Selected().empty());

	Run("View.Hide", With(R"({"Entities": [$1]})", {left}));
	Rest();
	CHECK_FALSE(Has(icon + left));
	CHECK(Has(icon + right));
}

TEST_CASE_FIXTURE(SeaWindow, "A handle of a plugin is pulled along its line, as one step")
{
	Use("example.buoys");
	const std::string buoy = PlaceBuoy(1);
	Shared().Settings().Snapping.MovesInSteps = false;
	Select({buoy});
	const std::string handle = "Viewport/handle " + buoy;
	const size_t steps = CountSteps();
	const std::string before = Text();
	const ImVec2 from = PlaceOf(handle);
	CHECK(from.y < PlaceOf("Viewport/marker " + buoy).y);
	Drag(from, {from.x + 70, from.y - 60});
	const double height = Height(buoy);
	CHECK(height > 1.3);
	CHECK_EQ(CountSteps(), steps + 1);
	const ImVec2 now = PlaceOf(handle);
	CHECK(std::abs(now.y - (from.y - 60)) <= 2); // Where it was pulled to,
	CHECK(std::abs(now.x - from.x) <= 1);        // but only up.
	CHECK_EQ(Selected(), std::vector{buoy});
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(Text(), before);

	// A press that hardly moves changes nothing.
	Click(handle);
	CHECK_EQ(CountSteps(), steps);
	CHECK_EQ(Text(), before);

	// Esc while it is held puts it back.
	MoveTo(PlaceOf(handle));
	Button(true);
	MoveTo({from.x, from.y - 30});
	MoveTo({from.x, from.y - 60});
	Step();
	CHECK(Height(buoy) > 1.3);
	Press(ImGuiKey_Escape);
	Step();
	CHECK_EQ(Text(), before);
	CHECK_EQ(CountSteps(), steps);
	MoveTo({from.x, from.y - 90}); // It is not held any more.
	Step();
	CHECK_EQ(Text(), before);
	Button(false);
	Rest();
	CHECK_EQ(Text(), before);
	CHECK_EQ(Selected(), std::vector{buoy});

	// Steps, as the handles of the engine have them.
	Shared().Settings().Snapping.MovesInSteps = true;
	Shared().Settings().Snapping.MoveStep = 0.5f;
	Drag(from, {from.x, from.y - 60});
	CHECK_EQ(Height(buoy) * 2, std::round(Height(buoy) * 2));
	CHECK_NE(Height(buoy), 1);
}

TEST_CASE_FIXTURE(SeaWindow, "A drag of a handle that is given up with Esc was never there")
{
	Use("example.buoys");
	// From these a part calculates another height than the one it was given: 0.3 + 1.1 - 0.3 is not 1.1.
	const std::string buoy = PlaceBuoy(1.1f, {0, 0.3f, 0});
	Shared().Settings().Snapping.MovesInSteps = false;
	Select({buoy});
	Run("Scene.Save", R"({"Path": "Main.scene"})");
	const std::string before = Text(), handle = "Viewport/handle " + buoy;
	const size_t steps = CountSteps();
	REQUIRE_FALSE(Editor->IsModified());
	const ImVec2 from = PlaceOf(handle);
	const auto giveUp = [&]
	{
		MoveTo(from);
		Button(true);
		MoveTo({from.x, from.y - 30});
		MoveTo({from.x, from.y - 60});
		Step();
		CHECK(Height(buoy) > 1.5);
		CHECK(Editor->IsModified());
		Press(ImGuiKey_Escape);
		Step();
		CHECK_EQ(Text(), before);
		Button(false);
		Rest();
		CHECK_EQ(Text(), before);
		CHECK_EQ(CountSteps(), steps);
		CHECK_EQ(Editor->GetHistory().Steps().size(), steps); // Nor can it be redone.
		CHECK_FALSE(Editor->IsModified());
		CHECK_EQ(Selected(), std::vector{buoy});
	};
	giveUp();
	giveUp();
	// What was done before stays, though it was the same handle.
	Drag(from, {from.x, from.y - 30});
	const std::string higher = Text();
	CHECK_EQ(CountSteps(), steps + 1);
	const ImVec2 now = PlaceOf(handle);
	MoveTo(now);
	Button(true);
	MoveTo({now.x, now.y - 40});
	Step();
	CHECK_NE(Text(), higher);
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_EQ(Text(), higher);
	CHECK_EQ(CountSteps(), steps + 1);
}

TEST_CASE_FIXTURE(SeaWindow, "Esc gives up the drag of a handle before it lets go of a ragdoll's part")
{
	Use("example.buoys");
	const std::string buoy = PlaceBuoy(1);
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "Ragdoll"})", {buoy}));
	Select({buoy});
	Ui::Workspace& workspace = Shared();
	workspace.ChoosePart(*EntityId::Parse(buoy), "Head");
	Rest();
	REQUIRE(workspace.PartInUse());
	const std::string before = Text();
	const ImVec2 from = PlaceOf("Viewport/handle " + buoy);
	MoveTo(from);
	Button(true);
	MoveTo({from.x, from.y - 30});
	MoveTo({from.x, from.y - 60});
	Step();
	CHECK_NE(Text(), before);
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_EQ(Text(), before);
	CHECK(workspace.PartInUse());
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_FALSE(workspace.PartInUse());
}

TEST_CASE_FIXTURE(SeaWindow, "A press on a handle also finishes what was typed in Details")
{
	Use("example.buoys");
	const std::string buoy = PlaceBuoy(1);
	Shared().Settings().Snapping.MovesInSteps = false;
	Select({buoy});
	const std::string handle = "Viewport/handle " + buoy;
	const size_t steps = CountSteps();
	const auto typeHeight = [&](const char* height)
	{
		const float y = PlaceOf("Details/Height").y;
		const auto field = std::ranges::find_if(Book.Items(),
			[&](const Ui::ItemBook::Item& item)
			{
				return item.Window == "Details" && item.Label == "##value" &&
					   std::abs(item.Place.GetCenter().y - y) < 6;
			});
		REQUIRE(field != Book.Items().end());
		ClickAt(field->Place.GetCenter());
		Rest();
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(height);
	};
	typeHeight("2");
	const ImVec2 from = PlaceOf(handle);
	MoveTo(from);
	Button(true);
	Step();
	CHECK_EQ(Height(buoy), 2);
	MoveTo({from.x, from.y - 20});
	Step();
	CHECK(Height(buoy) > 2.1); // From where it is now, not from where it was pressed.
	CHECK(Height(buoy) < 2.8);
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_EQ(Height(buoy), 2);
	CHECK_EQ(CountSteps(), steps + 1);

	// Let go at once, only the text counts.
	typeHeight("1.5");
	MoveTo(PlaceOf(handle));
	Button(true);
	Button(false);
	Rest();
	CHECK_EQ(Height(buoy), 1.5);
	CHECK_EQ(CountSteps(), steps + 2);
}

TEST_CASE_FIXTURE(SeaWindow, "A handle that is let go where it began has changed nothing")
{
	Use("example.buoys");
	const std::string buoy = PlaceBuoy(1.1f, {0, 0.3f, 0});
	Shared().Settings().Snapping.MovesInSteps = true;
	Shared().Settings().Snapping.MoveStep = 0.5f;
	Select({buoy});
	Run("Scene.Save", R"({"Path": "Main.scene"})");
	const std::string before = Text();
	const size_t steps = CountSteps();
	const ImVec2 from = PlaceOf("Viewport/handle " + buoy);
	Drag(from, {from.x, from.y - 6}); // Less than half of a step.
	CHECK_EQ(Text(), before);
	CHECK_EQ(CountSteps(), steps);
	CHECK_FALSE(Editor->IsModified());

	MoveTo(from);
	Button(true);
	MoveTo({from.x, from.y - 80});
	Step();
	CHECK(Height(buoy) > 1.5);
	MoveTo(from);
	Step();
	Button(false);
	Rest();
	CHECK_EQ(Text(), before);
	CHECK_EQ(CountSteps(), steps);
	CHECK_FALSE(Editor->IsModified());
}

TEST_CASE_FIXTURE(SeaWindow, "What a handle leads to in a group is one step as well, and Esc takes it back")
{
	const std::string thing = Run("Entity.Create", R"({"Name": "Thing"})").Find("Entity")->AsString();
	const auto draw = [&](ViewportView& view) -> Result<void>
	{
		const WorldView& scene = view.Scene();
		vec3 at(scene.PlaceOf(scene.Find(*EntityId::Parse(thing)))[3]);
		if (!view.Handle("a", at, {.Along = vec3(1, 0, 0)}))
			return {};
		view.Run("Edit.BeginGroup", Json::MakeObject({{"Label", "Pull"}}));
		view.Run("Component.Set", Json::MakeObject({{"Entities", Json::MakeArray({thing})}, {"Component", "Transform"},
									  {"Values", Json::MakeObject({{"Position.x", static_cast<double>(at.x)}})}}));
		view.Run("Entity.Rename", Json::MakeObject({{"Entity", thing}, {"Name", std::format("At {}", at.x)}}));
		view.Run("Edit.EndGroup");
		return {};
	};
	REQUIRE(Editor->ForWindow().AddViewportPart("test", {"Pull", "Pull", ""}, {}, draw));
	Run("View.Set", R"({"From": [0, 0, 8], "At": [0, 0, 0]})");
	Shared().Settings().Snapping.MovesInSteps = false;
	Select({});
	const std::string before = Text();
	const size_t steps = CountSteps();
	const ImVec2 from = PlaceOf("Viewport/handle a");
	Drag(from, {from.x + 80, from.y});
	const std::string after = Text();
	CHECK_NE(after, before);
	CHECK_EQ(CountSteps(), steps + 1);
	CHECK_EQ(Editor->GetHistory().Steps().back().Label, "Pull");

	const ImVec2 now = PlaceOf("Viewport/handle a");
	MoveTo(now);
	Button(true);
	MoveTo({now.x + 40, now.y});
	MoveTo({now.x + 90, now.y});
	Step();
	CHECK_NE(Text(), after);
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_EQ(Text(), after);
	CHECK_EQ(CountSteps(), steps + 1);
	Run("Edit.Undo");
	CHECK_EQ(Text(), before);
}

TEST_CASE_FIXTURE(SeaWindow, "Without a perspective a handle can be pulled wherever it lies")
{
	vec3 at(0, 0, 30); // Behind the place from which one looks.
	const auto draw = [&](ViewportView& view) -> Result<void>
	{
		view.Handle("a", at, {.Along = vec3(1, 0, 0)});
		return {};
	};
	REQUIRE(Editor->ForWindow().AddViewportPart("test", {"Pull", "Pull", ""}, {}, draw));
	Run("View.Set", R"({"From": [0, 0, 8], "At": [0, 0, 0], "IsOrthographic": true})");
	Shared().Settings().Snapping.MovesInSteps = false;
	Rest();
	const ImVec2 from = PlaceOf("Viewport/handle a");
	Drag(from, {from.x + 80, from.y});
	CHECK(at.x > 0.5f);
	CHECK_EQ(at.z, 30);
	CHECK(std::abs(PlaceOf("Viewport/handle a").x - (from.x + 80)) <= 2);
}

TEST_CASE_FIXTURE(SeaWindow, "What a plugin moves in the viewport does not keep the window awake")
{
	float size = 1;
	const auto draw = [&](ViewportView& view) -> Result<void>
	{
		size += 0.01f;
		view.Circle(vec3(0), {0, 0, 1}, size);
		view.Circle(vec3(0), {0, 1, 0}, size);
		view.DrawAgainIn(0.1);
		return {};
	};
	REQUIRE(Editor->ForWindow().AddViewportPart("test", {"Grow", "Grow", ""}, {}, draw));
	for (const char* view : {R"({"From": [0, 0, 8], "At": [0, 0, 0], "IsOrthographic": false})",
			 R"({"From": [0, 0, 8], "At": [0, 0, 0], "IsOrthographic": true})"})
	{
		Run("View.Set", view);
		Rest();
		CHECK_FALSE(Window->IsAwake());
		CHECK_EQ(Window->LongestRest(), 0.1);
	}
}

TEST_CASE_FIXTURE(SeaWindow, "A handle of a plugin is moved on its plane")
{
	Use("example.buoys");
	const std::string buoy = PlaceBuoy(1, {0, 0.25f, 0});
	Run("View.Set", R"({"From": [0, 6, 8], "At": [0, 0, 0]})");
	Shared().Settings().Snapping.MovesInSteps = false;
	Select({buoy});
	const std::string handle = "Viewport/handle " + buoy + " place";
	REQUIRE_MESSAGE(Has(handle), Book.ListOf());
	const size_t steps = CountSteps();
	const ImVec2 from = PlaceOf(handle);
	Drag(from, {from.x + 70, from.y - 40});
	CHECK(std::abs(PlaceOf(handle).x - (from.x + 70)) <= 2);
	CHECK(std::abs(PlaceOf(handle).y - (from.y - 40)) <= 2);
	const World& scene = Editor->Scene();
	const vec3 at = scene.TryGet<Transform>(scene.Find(*EntityId::Parse(buoy)))->Position;
	CHECK_EQ(at.y, 0.25f);
	CHECK(at.x > 0.3f);
	CHECK(at.z < -0.3f);
	CHECK_EQ(Height(buoy), 1);
	CHECK_EQ(CountSteps(), steps + 1);
}

TEST_CASE_FIXTURE(SeaWindow, "Where a handle of a plugin lies on an arrow of the engine it comes first")
{
	Use("example.buoys");
	const std::string buoy = PlaceBuoy(1);
	Shared().Settings().Snapping.MovesInSteps = false;
	Shared().Settings().Tool = GizmoTool::Move;
	Select({buoy});
	const std::string handle = "Viewport/handle " + buoy;
	const auto position = [&]
	{
		const World& scene = Editor->Scene();
		return scene.TryGet<Transform>(scene.Find(*EntityId::Parse(buoy)))->Position;
	};
	const ImVec2 middle = PlaceOf("Viewport/marker " + buoy), from = PlaceOf(handle);
	CAPTURE(middle.y - from.y);
	Drag(from, {from.x, from.y - 60});
	CHECK(Height(buoy) > 1.3);
	CHECK_EQ(position(), vec3(0));

	// The arrow can be pulled wherever the handle does not lie.
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "example.buoys/Buoy", "Values": {"Height": 3}})", {buoy}));
	Rest();
	REQUIRE(middle.y - PlaceOf(handle).y > 120);
	Drag({middle.x, middle.y - 55}, {middle.x, middle.y - 105});
	CHECK(position().y > 0.3f);
	CHECK_EQ(Height(buoy), 3);
}

TEST_CASE_FIXTURE(SeaWindow, "While a game is played the handles of plugins stay where they are")
{
	Use("example.buoys");
	const std::string buoy = PlaceBuoy(1), above = PlaceBuoy(1, {0, 1, 0});
	Select({buoy});
	Run("Play.Start", R"({"Paused": true})");
	Rest();
	const std::string handle = "Viewport/handle " + buoy;
	REQUIRE(Has(handle));
	const ImVec2 from = PlaceOf(handle);
	const std::string remark = Shared().LastRemark.Text;
	MoveTo(from);
	Button(true);
	MoveTo({from.x, from.y - 30});
	MoveTo({from.x, from.y - 60});
	Step();
	CHECK_EQ(PlaceOf(handle).y, from.y);
	Button(false);
	Rest();
	CHECK_EQ(Shared().LastRemark.Text, remark); // Nor did it try and was refused.
	// What cannot be pulled does not cover what can be clicked.
	Click("Viewport/marker " + above);
	Rest();
	CHECK_EQ(Selected(), std::vector{above});
	Run("Play.Stop");
	Rest();
	CHECK_EQ(Height(buoy), 1);
}

TEST_CASE_FIXTURE(SeaWindow, "What the game's camera sees has nothing of plugins in it")
{
	Use("example.buoys");
	const std::string buoy = PlaceBuoy();
	Run("Entity.Create", R"({"Name": "Camera", "Components": {"Transform": {"Position": [0, 0, 8]}, "Camera": {}}})");
	Select({buoy});
	const std::string icon = "Viewport/marker " + buoy, handle = "Viewport/handle " + buoy;
	REQUIRE(Has(icon));
	REQUIRE(Has(handle));
	Shared().Actions.Run(Ui::ActionId::Play);
	Rest();
	REQUIRE(Shared().IsPlaying());
	CHECK_FALSE(Has(icon));
	CHECK_FALSE(Has(handle));
	Run("Play.Stop");
	Rest();
	CHECK(Has(icon));
	CHECK(Has(handle));
}

TEST_CASE_FIXTURE(SeaWindow, "What a plugin shows in the viewport can be switched off")
{
	Use("example.buoys");
	const std::string icon = "Viewport/marker " + PlaceBuoy();
	REQUIRE(Has(icon));
	TurnOverlay("Buoys");
	CHECK_FALSE(Has(icon));
	CHECK_EQ(Shared().Settings().Overlays.HiddenParts, std::vector<std::string>{"example.buoys/Swing"});
	Reload("example.buoys");
	CHECK_FALSE(Has(icon));
	TurnOverlay("Buoys");
	CHECK(Has(icon));
	CHECK(Shared().Settings().Overlays.HiddenParts.empty());
	Shared().Settings().Overlays.Handles = false; // With all others.
	Rest();
	CHECK_FALSE(Has(icon));
}

TEST_CASE_FIXTURE(SeaWindow, "A viewport part that throws is left out until somebody tries it again")
{
	Use("example.buoys");
	Use("example.faulty");
	const std::string buoy = "Viewport/marker " + PlaceBuoy();
	const std::string press = "Viewport/marker Press", pull = "Viewport/handle Pull";
	REQUIRE(Has(press));
	CHECK(Has("Viewport/0"));
	Click(press); // It has nothing to select, so its part is told.
	Rest();
	CHECK(Has("Viewport/1"));
	const ImVec2 from = PlaceOf(pull);
	Drag(from, {from.x - 40, from.y + 50});
	CHECK(std::abs(PlaceOf(pull).x - (from.x - 40)) <= 2);
	CHECK(std::abs(PlaceOf(pull).y - (from.y + 50)) <= 2);

	const std::string before = Text();
	SetFault("EditInViewport");
	Rest();
	CHECK_EQ(Text(), before);
	CHECK(Has(press)); // It was refused, which is no reason to stop.
	for (const auto& [place, problem] :
		{std::pair("ViewportPart", "thrown in ViewportPart"), std::pair("TooManyLines", "more than 500000 lines")})
	{
		INFO(place);
		SetFault(place);
		Rest();
		CHECK_FALSE(Has(press));
		CHECK(Has(buoy));
		CHECK_MESSAGE(Shared().LastRemark.Text.find(problem) != std::string::npos, Shared().LastRemark.Text);
		SetFault("");
		Rest();
		CHECK_FALSE(Has(press)); // Nobody tries it by themself.
		TurnOverlay("Faults");
		CHECK(Has(press));
	}
}

// --- Details ---

TEST_CASE_FIXTURE(SeaWindow, "Rows of a plugin lie below the fields of its component")
{
	Use("example.buoys");
	const std::string low = PlaceBuoy(1), high = PlaceBuoy(3, {3, 0, 0});
	const std::string button = "Details/Double Height";
	Select({low});
	REQUIRE_MESSAGE(Has(button), Book.ListOf());
	CHECK(PlaceOf(button).y > PlaceOf("Details/Splash").y);
	size_t steps = CountSteps();
	Click(button);
	Rest();
	CHECK_EQ(Height(low), 2);
	CHECK_EQ(CountSteps(), steps + 1);

	Select({low, high});
	steps = CountSteps();
	Click(button);
	Rest();
	CHECK_EQ(Height(low), 4);
	CHECK_EQ(Height(high), 6);
	CHECK_EQ(CountSteps(), steps + 1); // Of all of them.
	Run("Edit.Undo");
	CHECK_EQ(Height(low), 2);
	CHECK_EQ(Height(high), 3);

	Run("Play.Start", R"({"Paused": true})");
	Rest();
	CHECK_FALSE(Item(button).IsEnabled);
	Run("Play.Stop");
	Rest();
	Use("example.buoys", false);
	CHECK_FALSE(Has(button));
}

TEST_CASE_FIXTURE(SeaWindow, "Rows of a plugin lie below what can be set of an asset")
{
	Use("example.buoys");
	const std::string wave =
		Run("Asset.Create", R"({"Path": "Slow.wave", "Values": {"Seconds": 9}})").Find("Asset")->AsString();
	const std::string buoy = PlaceBuoy();
	Shared().SelectedAssets = {*AssetId::Parse(wave)};
	Shared().IsAssetInDetails = true;
	Rest();
	CHECK(Has("Details/Seconds"));
	REQUIRE(Has("Details/0")); // So many buoys have it.
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "example.buoys/Buoy", "Values": {"Wave": $2}})", {buoy, wave}));
	Rest();
	CHECK(Has("Details/1"));
}

TEST_CASE_FIXTURE(SeaWindow, "Rows that throw say so in their place, and all others go on")
{
	Use("example.buoys");
	Use("example.faulty");
	const std::string buoy = PlaceBuoy();
	Select({buoy});
	REQUIRE(Has("Details/1 in all"));
	SetFault("DetailsPart");
	Rest();
	CHECK_FALSE(Has("Details/1 in all"));
	CHECK(Has("Details/Double Height"));
	CHECK(Has("Details/Position"));
	SetFault("");
	Rest();
	CHECK_FALSE(Has("Details/1 in all"));
	Click("Details/Try Again");
	Rest();
	CHECK(Has("Details/1 in all"));
}

TEST_CASE_FIXTURE(SeaWindow, "Rows in Details can only read while they are drawn")
{
	Use("example.faulty");
	Select({Create("Box")});
	const std::string before = Text();
	SetFault("EditInDetails");
	Rest();
	CHECK_EQ(Text(), before);
	CHECK(Has("Details/1 in all"));
}

TEST_CASE_FIXTURE(SeaWindow, "Rows of a plugin are there also where the engine shows a component in another way")
{
	const std::string canvas = Run("Interface.Create", R"({"Kind": "Canvas"})").Find("Entity")->AsString();
	const std::string text =
		Run("Interface.Create", With(R"({"Kind": "Text", "Parent": $1})", {canvas})).Find("Entity")->AsString();
	REQUIRE(Editor->ForWindow().AddDetailsPart("test", {.Id = "Under", .Component = "Text"}, {},
		[](PanelView& view, const DetailsSubject&) -> Result<void>
		{
			view.Value("Letters", "twelve");
			return {};
		}));
	Size = {1600, 2400}; // Room for all that a text has in Details.
	Select({text});
	CHECK_MESSAGE(Has("Details/twelve"), Book.ListOf("Details"));
	Select({canvas});
	CHECK_FALSE(Has("Details/twelve"));
}

// --- what plugins may add ---

TEST_CASE("What a plugin adds to the window is checked when it comes")
{
	WindowRegistry window;
	const auto messageOf = [](const Result<void>& good) { return good ? std::string() : good.GetError().Message; };
	const auto has = [](const std::string& text, std::string_view part)
	{
		CAPTURE(text);
		return text.find(part) != std::string::npos;
	};
	const auto page = [&](const PageText& text) { return messageOf(window.AddPage("a", text)); };
	CHECK_EQ(page({.Id = "Sea", .Label = "Sea", .Opens = "a/Wave"}), "");
	CHECK(has(page({.Id = "Sea", .Label = "Other"}), "there is already a page 'a/Sea'"));
	CHECK(has(page({.Id = "My sea", .Label = "Sea"}), "letters and digits"));
	CHECK(has(page({.Id = "Paint", .Label = "Paint", .Opens = "Texture"}),
		"cannot open 'Texture', which belongs to the engine"));
	CHECK(has(page({.Id = "Paint", .Label = "Paint", .Opens = "Txture"}), "there is no asset kind 'Txture'"));

	const auto panel = [&](std::string_view owner, std::string_view id, std::string_view on)
	{ return messageOf(window.AddPanel(owner, {.Id = id, .Label = id, .Page = on}, {}, {})); };
	CHECK_FALSE(window.FindPage("a/Sea")); // There is nothing on it.
	CHECK_EQ(panel("a", "Waves", "Sea"), "");
	REQUIRE(window.FindPage("a/Sea"));
	CHECK(has(panel("a", "Fish", "River"), "the page 'River', which does not exist"));
	CHECK(has(panel("b", "Fish", "Sea"), "the page 'Sea', which does not exist")); // Each has its own.
	CHECK_EQ(window.PageFor("a/Wave"), window.FindPage("a/Sea"));
	CHECK_FALSE(window.PageFor("b/Wave"));
	// Another one may name the same kind, but the first one keeps it for as long as it is there.
	CHECK_EQ(messageOf(window.AddPage("b", {.Id = "Pool", .Label = "Pool", .Opens = "a/Wave"})), "");
	CHECK_EQ(panel("b", "Drops", "Pool"), "");
	CHECK(has(messageOf(window.AddPage("b", {.Id = "Pond", .Label = "Pond", .Opens = "a/Wave"})), "another page of b"));
	CHECK_EQ(window.PageFor("a/Wave"), window.FindPage("a/Sea"));
	CHECK(has(page({.Id = "Lake", .Label = "Lake", .Opens = "a/Wave"}), "another page of a already does"));

	const auto rows = [&](const DetailsPartText& text) { return messageOf(window.AddDetailsPart("a", text, {}, {})); };
	CHECK_EQ(rows({.Id = "One", .Component = "Transform"}), "");
	CHECK_EQ(rows({.Id = "Two", .AssetKind = "Texture"}), "");
	CHECK(has(rows({.Id = "Three"}), "either a Component or an AssetKind"));
	CHECK(has(rows({.Id = "Three", .Component = "Transform", .AssetKind = "Texture"}), "either"));
	CHECK(has(rows({.Id = "Three", .AssetKind = "Script"}), "would never be shown"));

	const auto picture = [&](std::string_view owner, std::string_view kind)
	{ return messageOf(window.AddThumbnail(owner, kind, {})); };
	CHECK_EQ(picture("a", "a/Wave"), "");
	CHECK(has(picture("a", "a/Wave"), "this plugin already makes the thumbnails of 'a/Wave'"));
	CHECK_EQ(picture("b", "a/Wave"), ""); // As with pages.
	CHECK(has(picture("b", "a/Wave"), "this plugin already makes the thumbnails of 'a/Wave'"));
	REQUIRE(window.ThumbnailFor("a/Wave"));
	CHECK_EQ(window.ThumbnailFor("a/Wave")->Owner, "a");
	CHECK(has(picture("a", "Texture"), "the engine itself makes"));
	CHECK_EQ(picture("a", "Sound"), "");
	CHECK(window.ThumbnailFor("a/Wave"));
	CHECK_FALSE(window.ThumbnailFor("Texture"));
	// The table of the engine's kinds is written by hand.
	const ComponentRegistry components;
	const AssetDatabase assets;
	for (const AssetImporter& importer : assets.Importers())
		CHECK(has(messageOf(window.AddPage("c", {.Id = "Any", .Label = "Any", .Opens = importer.Kind})),
			"cannot open '" + importer.Kind + "', which belongs to the engine"));

	CHECK_EQ(messageOf(window.AddIcon("a", "a/Buoy", ViewIcon::Drop)), "");
	CHECK(has(messageOf(window.AddIcon("a", "Transform", ViewIcon::Drop)), "'Transform' cannot have an icon"));
	CHECK(has(messageOf(window.AddIcon("a", "a/My buoy", ViewIcon::Drop)), "cannot have an icon"));
	CHECK(has(messageOf(window.AddIcon("a", "/Buoy", ViewIcon::Drop)), "cannot have an icon"));
	CHECK(has(messageOf(window.AddIcon("a", "a/Buoy", ViewIcon::Curve)), "already gives an icon to 'a/Buoy'"));
	CHECK_EQ(messageOf(window.AddIcon("b", "a/Buoy", ViewIcon::Curve)), "");
	CHECK(has(messageOf(window.AddIcon("b", "a/Buoy", ViewIcon::Curve)), "already gives an icon to 'a/Buoy'"));
	CHECK(window.IconFor("a/Buoy") == ViewIcon::Drop);

	window.RemoveOwner("a");
	REQUIRE(window.PageFor("a/Wave"));
	CHECK_EQ(window.PageFor("a/Wave")->Id, "b/Pool");
	REQUIRE(window.ThumbnailFor("a/Wave"));
	CHECK_EQ(window.ThumbnailFor("a/Wave")->Owner, "b");
	CHECK(window.IconFor("a/Buoy") == ViewIcon::Curve);
	window.RemoveOwner("b");
	CHECK(window.Pages().empty());
	CHECK(window.Panels().empty());
	CHECK(window.DetailsParts().empty());
	CHECK_FALSE(window.ThumbnailFor("a/Wave"));
	CHECK(window.IconFor("a/Buoy") == ViewIcon::None);
}

TEST_CASE_FIXTURE(SeaWindow, "A plugin gives its component an icon in the Outliner")
{
	Use("example.buoys");
	PlaceBuoy();
	const Entity buoy = Editor->Scene().ChildrenOf(Entity::None).at(0);
	CHECK(Ui::IconOfEntity(Editor->Scene(), buoy) == Ui::Icon::Drop);
	CHECK_EQ(Ui::KindOfEntity(Editor->Scene(), buoy), "Buoy");
	Use("example.buoys", false);
	CHECK(Ui::IconOfEntity(Editor->Scene(), buoy) != Ui::Icon::Drop);
}

TEST_SUITE_END();
