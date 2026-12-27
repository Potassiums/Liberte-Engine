#include "Editor/View/RagdollFigure.h"
#include "Editor/WindowFixture.h"
#include "Engine/Assets/Model.h"

#include <doctest/doctest.h>

using namespace Engine;
using namespace Engine::Editor;

TEST_SUITE_BEGIN("RagdollWindow");

namespace
{

// A character with a Ragdoll is selected, and the viewport looks at it from its front.
struct PartsFixture : WindowFixture
{
	PartsFixture()
		: WindowFixture(false, {1600, 2200}) // So high that all of Details is in sight.
	{
		MakeProject();
		const std::string source = PathToUtf8(PathFromUtf8(TESTS_FOLDER) / "Assets/Mannequin/Mannequin.glb");
		const Json imported = Run("Asset.Import", WriteJson(Json::MakeObject({{"Files", Json::MakeArray({source})}})));
		const std::string model = imported.Find("Assets")->AsArray().at(0).Find("Asset")->AsString();
		Figure = Run("Model.Place", With(R"({"Model": $1})", {model})).Find("Entity")->AsString();
		Run("Component.Add", With(R"({"Entities": [$1], "Component": "Ragdoll"})", {Figure}));
		Select(Figure);
		ViewCamera& view = Editor->View();
		view.LookAt({0, 1.1f, 3.2f}, {0, 1.0f, 0});
		Rest();
	}
	void Select(const std::string& entity)
	{
		Run("Selection.Set", With(R"({"Entities": [$1]})", {entity}));
		Rest();
	}
	const Ragdoll& Own(const std::string& entity) const { return *Editor->Scene().TryGet<Ragdoll>(Find(entity)); }
	std::string Kept(const std::string& entity) const // "Head: Radius; LeftHand: IsPart"
	{
		std::string out;
		for (const RagdollChange& change : Own(entity).Parts)
		{
			out += (out.empty() ? "" : "; ") + change.Joint + ":";
			for (const Json::Member& value : change.Values.AsObject())
				out += " " + value.Name;
		}
		return out;
	}
	std::string Kept() const { return Kept(Figure); }
	RagdollFigure Now() const
	{
		return FindRagdollFigure(
			Editor->Shown(), Editor->Assets(), Editor->Animations(), Editor->Shown().Find(*EntityId::Parse(Figure)))
			.Take();
	}
	RagdollPartValues Part(const std::string& joint) const
	{
		const RagdollFigure figure = Now();
		const int part = figure.Shape->Find(joint);
		REQUIRE_GE(part, 0);
		return ValuesOf(figure.Shape->Parts[size_t(part)]);
	}
	std::string Chosen()
	{
		const Ui::Workspace::RagdollChoice* choice = Shared().PartInUse();
		return choice ? choice->Joint : "none";
	}
	size_t Steps() const { return Editor->GetHistory().Position(); }
	ImVec2 OnScreen(const vec3& place)
	{
		const ImRect picture = Item("Viewport/picture").Place;
		const ViewPicture seen{Editor->View().Eye({}), {picture.GetWidth(), picture.GetHeight()}};
		const std::optional<vec2> at = seen.PointOf(place);
		REQUIRE(at);
		return {picture.Min.x + at->x, picture.Min.y + at->y};
	}
	vec3 MiddleOf(const std::string& joint)
	{
		const RagdollFigure figure = Now();
		return figure.PlaceOf(size_t(figure.Shape->Find(joint))).Position;
	}
	void ClickPart(const std::string& joint)
	{
		Click("Details/part " + joint);
		Rest();
	}
	// In the row of a value of the part.
	void PressIn(const std::string& value, std::string_view label)
	{
		const float y = PlaceOf("Details/" + value).y;
		for (const Ui::ItemBook::Item& item : Book.Items())
			if (item.Window == "Details" && item.Label == label && item.Place.Min.y < y && item.Place.Max.y > y)
			{
				ClickAt(item.Place.GetCenter());
				Rest();
				return;
			}
		FAIL("there is no " << std::string(label) << " in the row of " << value);
	}
	void TypeInto(const std::string& value, const char* text)
	{
		PressIn(value, "##value");
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(text);
		Press(ImGuiKey_Enter);
		Rest();
	}

	std::string Figure;
};

} // namespace

TEST_CASE_FIXTURE(PartsFixture, "Details lists the parts of a Ragdoll, and those that are chosen can be changed")
{
	for (const RagdollPart& part : Now().Shape->Parts)
		CHECK(Has("Details/part " + Now().Shape->Bones->Joints[size_t(part.Joint)].Name));
	CHECK_FALSE(Has("Details/Parts")); // The list itself is not shown beside them.
	CHECK_FALSE(Has("Details/Radius"));
	ClickPart("LeftForearm");
	CHECK_EQ(Chosen(), "LeftForearm");
	CHECK(Has("Details/Radius"));
	CHECK(Has("Details/Twist"));
	CHECK_FALSE(Has("Details/Size")); // It is no box.

	const float found = Part("LeftForearm").Radius, across = Part("RightForearm").Radius;
	const size_t before = Steps();
	TypeInto("Radius", "0.09");
	CHECK_EQ(Kept(), "LeftForearm: Radius");
	CHECK_EQ(Part("LeftForearm").Radius, doctest::Approx(0.09));
	CHECK_EQ(Steps(), before + 1);
	PressIn("Radius", "##reset");
	CHECK_EQ(Kept(), "");
	CHECK_EQ(Part("LeftForearm").Radius, found);

	// On both sides, there and back, though the two are not quite the same.
	Click("Details/Both Sides##handles");
	Rest();
	TypeInto("Radius", "0.09");
	CHECK_EQ(Kept(), "LeftForearm: Radius; RightForearm: Radius");
	PressIn("Radius", "##reset");
	CHECK_EQ(Kept(), "");
	CHECK_EQ(Part("RightForearm").Radius, across);
	Click("Details/Both Sides##handles");
	Rest();

	// Its shape: what can be set of the other one appears.
	ClickPart("LeftForearm"); // Closes it.
	CHECK_EQ(Chosen(), "none");
	CHECK_FALSE(Has("Details/Radius"));
	ClickPart("Hips"); // Bends nowhere, and is the last one that could be left out.
	CHECK(Has("Details/Size"));
	CHECK_FALSE(Has("Details/Swing"));
	CHECK_FALSE(Has("Details/IsPart"));

	Run("Selection.Set", R"({"Entities": []})");
	Rest();
	Select(Figure);
	CHECK_EQ(Chosen(), "none"); // It was only one as long as the character was selected.
}

TEST_CASE_FIXTURE(PartsFixture, "Parts are left out, put back and added in Details")
{
	ClickPart("LeftHand");
	PressIn("IsPart", "##value");
	CHECK_EQ(Kept(), "LeftHand: IsPart");
	CHECK_FALSE(Has("Details/part LeftHand"));
	CHECK(Has("Details/other part LeftHand"));
	Click("Details/##reset part LeftHand");
	Rest();
	CHECK_EQ(Kept(), "");
	CHECK(Has("Details/part LeftHand"));

	const std::string menu = "Details/Add Part";
	if (!Has(menu) || PlaceOf(menu).y > Item("Details/filter").Place.Min.y + 700)
		Wheel(PlaceOf("Details/part Hips"), -50);
	Click(menu);
	Rest();
	Type("LeftIndex1");
	Rest();
	const Ui::ItemBook::Item* choice = nullptr;
	for (const Ui::ItemBook::Item& item : Book.Items())
		if (item.Label.find("###joint LeftIndex1") != std::string::npos)
			choice = &item;
	REQUIRE(choice);
	ClickAt(choice->Place.GetCenter());
	Rest();
	CHECK_EQ(Kept(), "LeftIndex1: IsPart");
	CHECK_EQ(Chosen(), "LeftIndex1");
	CHECK(Has("Details/part LeftIndex1"));

	Run("Component.Set", With(R"({"Entities": [$1], "Component": "Ragdoll", "Values": {"Parts": [{"Joint": "Tail",
			"Values": {"Radius": 1}}]}})",
							 {Figure}));
	Rest();
	Wheel(PlaceOf("Viewport/picture"), 0);
	Click("Details/##take out Tail");
	Rest();
	CHECK_EQ(Kept(), "");
}

TEST_CASE_FIXTURE(PartsFixture, "The handles in the viewport move, turn and size the part that is chosen")
{
	ClickPart("LeftForearm");
	const Json whole = ToJson(*Editor->Scene().TryGet<Transform>(Find(Figure)));
	const RagdollPartValues before = Part("LeftForearm");
	const vec3 middle = MiddleOf("LeftForearm");
	const size_t steps = Steps();

	MoveTo(PlaceOf("Viewport/picture")); // Keys are for the panel that is in use.
	Click("Viewport/Move");
	Rest();
	const ImVec2 arrow = PlaceOf("Viewport/Move Y");
	Drag(arrow, {arrow.x, arrow.y - 40});
	Rest();
	CHECK_EQ(Kept(), "LeftForearm: Position");
	CHECK_EQ(Steps(), steps + 1);
	const vec3 moved = MiddleOf("LeftForearm") - middle;
	CHECK_GT(moved.y, 0.05f);
	CHECK_LT(std::hypot(moved.x, moved.z), 0.002f); // In the world, however its joint is turned.
	CHECK(ToJson(*Editor->Scene().TryGet<Transform>(Find(Figure))) == whole);
	Run("Edit.Undo");
	Rest();
	CHECK_EQ(Kept(), "");

	Click("Viewport/Rotate");
	Rest();
	const ImVec2 ring = PlaceOf("Viewport/Rotate Y");
	Drag(ring, {ring.x + 60, ring.y});
	Rest();
	CHECK_EQ(Kept(), "LeftForearm: Rotation");
	CHECK_LT(glm::distance(MiddleOf("LeftForearm"), middle), 1e-4f);
	Run("Edit.Undo");

	Click("Viewport/Scale");
	Rest();
	const ImVec2 cube = PlaceOf("Viewport/Scale Y");
	const ImVec2 origin = OnScreen(middle);
	Drag(cube, {cube.x + (cube.x - origin.x) * 0.5f, cube.y + (cube.y - origin.y) * 0.5f});
	Rest();
	CHECK_EQ(Kept(), "LeftForearm: Height");
	CHECK_GT(Part("LeftForearm").Height, before.Height * 1.2f);
	CHECK_EQ(Part("LeftForearm").Radius, before.Radius);
	CHECK_EQ(Steps(), steps + 1);
	Run("Edit.Undo");
	Rest();

	// Esc takes it back, with nothing left of it; another Esc is done with the part.
	const ImVec2 again = PlaceOf("Viewport/Scale Y");
	MoveTo(again);
	Button(true);
	MoveTo({again.x + 30, again.y + 30});
	MoveTo({again.x + 60, again.y + 60});
	CHECK_NE(Kept(), "");
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_EQ(Kept(), "");
	CHECK_EQ(Steps(), steps);
	CHECK_EQ(Chosen(), "LeftForearm");
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_EQ(Chosen(), "none");

	// What the joint can do, on both sides at once.
	ClickPart("LeftUpperArm");
	Click("Details/Bend##handles");
	Click("Details/Both Sides##handles");
	Rest();
	const RagdollPartValues left = Part("LeftUpperArm"), right = Part("RightUpperArm");
	const ImVec2 bend = PlaceOf("Viewport/Rotate Z");
	Drag(bend, {bend.x + 30, bend.y + 50});
	Rest();
	CHECK_EQ(Kept(), "LeftUpperArm: Towards; RightUpperArm: Towards");
	CHECK_LT(std::abs(glm::dot(Part("LeftUpperArm").Towards, left.Towards)), 0.999f);
	CHECK_LT(std::abs(glm::dot(Part("RightUpperArm").Towards, right.Towards)), 0.999f);
	CHECK_EQ(Part("LeftUpperArm").Position, left.Position);
	CHECK_EQ(Steps(), steps + 1);
}

TEST_CASE_FIXTURE(PartsFixture, "A click in the viewport chooses the part that is seen there")
{
	const auto clickOn = [&](const char* joint)
	{
		ClickAt(OnScreen(MiddleOf(joint)));
		Rest();
	};
	clickOn("Head"); // Its parts are not shown, so it is about what is seen: the figure's mesh.
	CHECK_EQ(Chosen(), "none");
	Select(Figure);
	Shared().Settings().Overlays.Colliders = true;
	Rest();
	clickOn("Head");
	CHECK_EQ(Chosen(), "Head");
	CHECK_EQ(Shared().Selected().size(), 1);
	CHECK_EQ(Shared().Selected()[0].ToText(), Figure);
	clickOn("LeftShin");
	CHECK_EQ(Chosen(), "LeftShin");
	Shared().Settings().Overlays.Colliders = false; // They stay as long as one of them is worked on.
	Shared().Settings().Tool = GizmoTool::Select;
	Rest();
	clickOn("RightForearm");
	CHECK_EQ(Chosen(), "RightForearm");
	CHECK(Has("Details/Radius"));

	ClickAt(OnScreen({0.9f, 1.9f, 0})); // Beside it: nothing.
	Rest();
	CHECK_EQ(Chosen(), "none");
	CHECK(Shared().Selected().empty());
	ClickAt(OnScreen({0.9f, 1.9f, 0})); // Again, now that there is nobody whose part it could be.
	Rest();
	CHECK(Shared().Selected().empty());

	Select(Figure);
	ClickPart("Head");
	Run("Entity.Delete", With(R"({"Entities": [$1]})", {Figure}));
	Rest();
	CHECK_EQ(Chosen(), "none");
	Run("Edit.Undo");
	Rest();
	CHECK_EQ(Chosen(), "none");
}

TEST_CASE_FIXTURE(PartsFixture, "A copy of a prefab has its parts by what the prefab says")
{
	Run("Ragdoll.SetPart", With(R"({"Entity": $1, "Joint": "Head", "Values": {"Radius": 0.15}})", {Figure}));
	Run("Prefab.Create", With(R"({"Entity": $1, "Path": "Hero.prefab"})", {Figure}));
	const std::string copy =
		Run("Prefab.Place", With(R"({"Prefab": $1})", {Editor->Assets().FindFile("Hero.prefab")->Id.ToText()}))
			.Find("Entity")
			->AsString();
	Select(copy);
	CHECK_EQ(Kept(copy), "Head: Radius");
	CHECK(Run("Prefab.Changes", With(R"({"Entity": $1})", {copy})).Find("Changes")->AsArray().empty());
	ClickPart("Head");
	TypeInto("Twist", "20");
	CHECK_EQ(Kept(copy), "Head: Radius Twist");
	CHECK_EQ(Kept(), "Head: Radius");
	Click("Details/changes");
	Rest();
	CHECK(Has("Ragdoll, Head"));
	Press(ImGuiKey_Escape);
	Rest();
	CHECK_EQ(Chosen(), "Head");
	Click("Details/##reset part Head"); // As the prefab has it, not as it was found.
	Rest();
	CHECK_EQ(Kept(copy), "Head: Radius");
	CHECK(Run("Prefab.Changes", With(R"({"Entity": $1})", {copy})).Find("Changes")->AsArray().empty());
	Click("Details/##reset part Head"); // Now there is nothing but what the prefab says to be taken back.
	Rest();
	CHECK_EQ(Kept(copy), "");
	Click("Details/##reset part Head");
	Rest();
	CHECK_EQ(Kept(copy), "Head: Radius");
}

TEST_CASE_FIXTURE(PartsFixture, "Parts are looked at while a game is played, and nothing is changed")
{
	ClickPart("Head");
	const std::string before = Text();
	Run("Play.Start", R"({"Paused": true})");
	Rest();
	CHECK(Has("Details/part Head"));
	CHECK_FALSE(Has("Viewport/Move Y"));
	Press(ImGuiKey_Escape); // Is for the game, and not for the part.
	Rest();
	CHECK_FALSE(Shared().IsPlaying());
	CHECK_EQ(Chosen(), "Head");
	CHECK_EQ(Text(), before);

	// What cannot fall says why instead.
	Run("Component.Remove", With(R"({"Entities": [$1], "Component": "Animator"})", {Figure}));
	Rest();
	CHECK_FALSE(Has("Details/part Head"));
	CHECK(Has("Details/ragdoll parts"));
	CHECK_EQ(Chosen(), "Head"); // Its Ragdoll is still there, so it is again once it can fall.
	Run("Component.Remove", With(R"({"Entities": [$1], "Component": "Ragdoll"})", {Figure}));
	Rest();
	CHECK_EQ(Chosen(), "none");
}

TEST_SUITE_END();
