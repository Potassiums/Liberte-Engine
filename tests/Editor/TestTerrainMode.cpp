#include "Editor/Window/CreateMenu.h"
#include "Editor/Window/Terrain/TerrainTools.h"
#include "Editor/WindowFixture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/Image.h"

#include <cmath>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

constexpr ImGuiKeyChord TerrainMode = ImGuiMod_Shift | ImGuiKey_2;

// An empty project, seen from above at an angle, and the mode begun. About 100 m of the ground can be seen, and a pixel
// is 15 cm of it.
struct TerrainFixture : WindowFixture
{
	explicit TerrainFixture(bool hasTerrain = false)
		: WindowFixture(false, {1600, 1100})
	{
		MakeProject();
		Editor->View().LookAt({0, 60, 60}, {0, 0, 0});
		Rest();
		if (hasTerrain)
		{
			Run("Terrain.Create");
			Shared().Select({});
		}
		Press(TerrainMode);
		Rest();
	}

	ViewPicture Seen() const
	{
		const ImRect place = Item("Viewport/picture").Place;
		return {Editor->View().Eye(Bounds()), {place.GetWidth(), place.GetHeight()}};
	}
	ImVec2 OnScreen(vec3 place) const // A whole pixel, as those of a mouse are.
	{
		const std::optional<vec2> at = Seen().PointOf(place);
		REQUIRE(at);
		const ImRect picture = Item("Viewport/picture").Place;
		return {std::floor(picture.Min.x + at->x), std::floor(picture.Min.y + at->y)};
	}
	vec3 Under(ImVec2 pointer) const // Where that is on a flat ground.
	{
		const ImRect picture = Item("Viewport/picture").Place;
		const Ray ray = Seen().RayAt({pointer.x - picture.Min.x, pointer.y - picture.Min.y});
		return ray.From - ray.Direction * (ray.From.y / ray.Direction.y);
	}

	Ui::TerrainTools& Tools() { return Shared().TerrainPainter(); }
	TerrainSettings& Settings() { return Editor->UserPreferences().Terrain; }
	std::vector<EntityId> All() const
	{
		std::vector<EntityId> all;
		for (const World::OutlineEntry& entry : Editor->Scene().Outline())
			if (Editor->Scene().Has<Terrain>(entry.At))
				all.push_back(Editor->Scene().IdOf(entry.At));
		return all;
	}
	const Terrain& Of(EntityId id) const { return *Editor->Scene().TryGet<Terrain>(Editor->Scene().Find(id)); }
	const Terrain& Only() const
	{
		REQUIRE_EQ(All().size(), 1);
		return Of(All()[0]);
	}
	PlacedGround Placed(EntityId id) const
	{
		std::optional<PlacedGround> ground =
			PlaceGround(Of(id), Editor->Assets(), WorldMatrix(Editor->Scene(), Editor->Scene().Find(id)));
		REQUIRE(ground);
		return *ground;
	}
	PlacedGround Placed() const
	{
		REQUIRE_EQ(All().size(), 1);
		return Placed(All()[0]);
	}
	static float HeightAt(const PlacedGround& ground, float x, float z)
	{
		const std::optional<vec3> at = ground.PlaceAt({x, 0, z});
		REQUIRE(at);
		return at->y;
	}
	float HeightAt(float x, float z) const { return HeightAt(Placed(), x, z); }
	int LayerAt(float x, float z) const
	{
		const std::optional<LayerShares> shares = Placed().SharesAt({x, 0, z});
		REQUIRE(shares);
		return StrongestLayer(*shares);
	}
	vec3 PositionOf(EntityId id) const { return Editor->Scene().TryGet<Transform>(Editor->Scene().Find(id))->Position; }

	size_t StepsDone() const { return Editor->GetHistory().Position(); }
	std::string Remark() { return Shared().LastRemark.Text; }
	std::string LastStep() const { return StepsDone() == 0 ? "" : Editor->GetHistory().Steps()[StepsDone() - 1].Label; }
	void HoldChord(ImGuiKey mod, bool isDown)
	{
		Interface.MakeCurrent();
		ImGui::GetIO().AddKeyEvent(mod, isDown);
		Step();
	}
	// Presses there and stays for so many pictures.
	void Stay(vec3 place, int pictures)
	{
		MoveTo(OnScreen(place));
		Button(true);
		for (int i = 0; i < pictures; i++)
			Step();
		Button(false);
		Step();
	}
	// A hill at this place that is as high as it says, made without the mouse.
	void Pile(vec3 at, float radius)
	{
		Run("Terrain.Sculpt",
			WriteJson(Json::MakeObject({{"Entity", All()[0].ToText()}, {"Tool", "Raise"},
				{"Points", ToJson(std::vector{vec3(at.x, 0, at.z)})}, {"Radius", radius}, {"Amount", at.y}})));
		REQUIRE_EQ(HeightAt(at.x, at.z), doctest::Approx(at.y).epsilon(0.02));
	}
	std::string MakeMaterial(const char* name)
	{
		const std::string id = Run("Asset.Create",
			WriteJson(Json::MakeObject(
				{{"Path", std::string("Materials/") + name + ".material"}, {"Values", Json::MakeObject()}})))
								   .Find("Asset")
								   ->AsString();
		Rest();
		return id;
	}
	size_t CountGrounds() const
	{
		size_t count = 0;
		for (const AssetEntry* entry : Editor->Assets().All())
			count += entry->Kind == Ground::s_AssetKind;
		return count;
	}
	void Ask(const char* button)
	{
		Click(std::string("Terrain/") + button);
		Rest();
	}
	void Answer(const char* button)
	{
		Click(std::string("terrain question/") + button);
		Rest();
	}
	void TypeInto(const std::string& field, const char* text)
	{
		Click(field);
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(text);
	}
};
struct LandFixture : TerrainFixture // There is a flat one already, and nothing is selected.
{
	LandFixture()
		: TerrainFixture(true)
	{
	}
};

} // namespace

TEST_SUITE_BEGIN("TerrainMode");

// --- the first stroke ---

TEST_CASE_FIXTURE(TerrainFixture, "The mode is ready to work at once: the first stroke makes the terrain")
{
	CHECK(Shared().ModeNow() == EditMode::Terrain);
	for (const char* name : {"##Raise", "##Paint", "Size", "Layer 1", "Layer 4", "Generate..."})
		CHECK(Has(std::string("Terrain/") + name));
	CHECK_FALSE(Has("Viewport/Move"));
	CHECK(Item("Terrain/Generate...").IsEnabled);
	CHECK_FALSE(Item("Terrain/Resize...").IsEnabled); // There is nothing that could get another size.
	CHECK_EQ(Tree(), "");
	const size_t before = StepsDone();

	Stay({10, 0, 5}, 10);
	CHECK_EQ(Tree(), "Terrain");
	CHECK_GT(HeightAt(10, 5), 0.1f);
	CHECK_EQ(HeightAt(-30, 5), 0);
	CHECK_EQ(StepsDone(), before + 1); // The terrain with its first hill.
	CHECK_EQ(LastStep(), "Raise terrain");
	CHECK(Placed().Cells->Cells() == ivec2(512));
	CHECK(PositionOf(All()[0]) == vec3(0));
	CHECK(Shared().Selected() == All());
	CHECK(Item("Terrain/Resize...").IsEnabled);

	const AssetId file = Only().TerrainData;
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_EQ(Tree(), "");
	CHECK_EQ(StepsDone(), before);
	// Whoever tries it out again and again gets no heap of files.
	Stay({-10, 0, 0}, 10);
	CHECK(Only().TerrainData == file);
	CHECK_EQ(CountGrounds(), 1);
	CHECK_GT(HeightAt(-10, 0), 0.1f);
	CHECK_EQ(HeightAt(10, 5), 0);
}

TEST_CASE_FIXTURE(TerrainFixture, "A file that a stroke made is only used again if nobody has it and nothing is in it")
{
	Stay({0, 0, 0}, 5);
	const AssetId first = Only().TerrainData;
	Run("Entity.Delete", With(R"({"Entities": [$1]})", {All()[0].ToText()}));
	Stay({0, 0, 0}, 5); // There is a hill in the old one, which can still be undone.
	CHECK(Only().TerrainData != first);

	const AssetId second = Only().TerrainData;
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	REQUIRE_EQ(Tree(), "");
	const EntityId one = Tools().Make("One", vec3(0));
	Shared().EndDrag();
	CHECK(Of(one).TerrainData == second);
	const EntityId other = Tools().Make("Other", vec3(0));
	Shared().EndDrag();
	CHECK(Of(other).TerrainData != second);
	CHECK_EQ(CountGrounds(), 3);

	Editor->Hide(one, true);
	Editor->Hide(other, true);
	Rest();
	Stay({0, 0, 0}, 5); // Nor is another one made while there are some that only cannot be seen.
	CHECK_EQ(All().size(), 2);
	CHECK(Shared().LastRemark.Text.find("hidden") != std::string::npos);
	CHECK_EQ(Placed(one).Cells->Whole().Highest, 0);
	CHECK_EQ(Placed(other).Cells->Whole().Highest, 0);
}

TEST_CASE_FIXTURE(TerrainFixture, "The file that a stroke made is not used again once a scene is saved with it")
{
	Stay({0, 0, 0}, 5);
	const AssetId first = Only().TerrainData;
	Run("Scene.Save", R"({"Path": "Main.scene"})");
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	REQUIRE_EQ(Tree(), "");
	Stay({0, 0, 0}, 5);
	CHECK(Only().TerrainData != first);
}

TEST_CASE_FIXTURE(LandFixture, "A terrain that cannot be written keeps nothing else from being saved")
{
	using std::filesystem::perms;
	Run("Scene.Save", R"({"Path": "Main.scene"})");
	Rest();
	Run("Entity.Create", R"({"Name": "Hut"})");
	Run("Project.Set", R"({"Values": {"Name": "Island"}})");
	REQUIRE(Editor->IsProjectModified());
	Stay({0, 0, 0}, 5);
	const std::filesystem::path file = *Editor->Assets().FileToChange(Only().TerrainData);
	const auto protect = [&](const std::filesystem::path& path, bool isProtected)
	{
		std::filesystem::permissions(path, perms::owner_write | perms::group_write | perms::others_write,
			isProtected ? std::filesystem::perm_options::remove : std::filesystem::perm_options::add);
	};
	protect(file, true);
	if (!Editor->SaveGrounds()) // Not where a file can be replaced though it is protected.
	{
		Press(ImGuiMod_Ctrl | ImGuiKey_S);
		CHECK_FALSE(Editor->IsModified());
		CHECK_FALSE(Editor->IsProjectModified());
		CHECK(Remark().find("Terrain.terrain") != std::string::npos);

		// Nor does the project's own file, and what cannot be saved is not left behind unasked.
		const std::filesystem::path project = Editor->ProjectFolder() / "Project.json";
		REQUIRE(std::filesystem::exists(project));
		protect(project, true);
		Run("Entity.Create", R"({"Name": "Boat"})");
		Run("Project.Set", R"({"Values": {"Name": "Islands"}})");
		Press(ImGuiMod_Ctrl | ImGuiKey_S);
		CHECK_FALSE(Editor->IsModified());
		CHECK(Editor->IsProjectModified());
		protect(project, false);

		// Nor does the file of a scene in which nothing has changed.
		protect(Editor->ScenePath(), true);
		Press(ImGuiMod_Ctrl | ImGuiKey_S);
		CHECK_FALSE(Editor->IsProjectModified());
		CHECK(Remark().find("Terrain.terrain") != std::string::npos);
		protect(Editor->ScenePath(), false);

		// A scene that has no name yet is asked for one, and has it then.
		const std::string ground = Only().TerrainData.ToText();
		Run("Scene.New", R"({"DiscardChanges": true})");
		Rest();
		Run("Terrain.Create", With(R"({"TerrainData": $1})", {ground}));
		Press(ImGuiMod_Ctrl | ImGuiKey_S);
		Rest();
		REQUIRE(Has("save as/Save"));
		Click("save as/Save");
		Rest();
		CHECK_FALSE(Has("save as/Save"));
		CHECK_FALSE(Editor->IsModified());
		CHECK_FALSE(Editor->ScenePath().empty());
		CHECK(Remark().find("Terrain.terrain") != std::string::npos);

		// But not an empty one, if it is only for the terrain.
		Run("Scene.New", R"({"DiscardChanges": true})");
		Rest();
		Press(ImGuiMod_Ctrl | ImGuiKey_S);
		Rest();
		CHECK_FALSE(Has("save as/Save"));
		CHECK(Remark().find("Terrain.terrain") != std::string::npos);
	}
	protect(file, false);
	Press(ImGuiMod_Ctrl | ImGuiKey_S);
	CHECK_EQ(Remark(), "Saved");
	const Result<Ground> written = LoadGroundFile(file);
	REQUIRE(written);
	CHECK_GT(written->Whole().Highest, 0);
}

TEST_CASE_FIXTURE(TerrainFixture, "The first terrain lies around the stroke if that is far off")
{
	Editor->View().LookAt({1003, 60, -441}, {1003, 0, -501});
	Rest();
	Stay({1003, 0, -501}, 5);
	CHECK(PositionOf(All()[0]) == vec3(1000, 0, -504));
	CHECK_GT(HeightAt(1003, -501), 0.05f);
}

TEST_CASE_FIXTURE(TerrainFixture, "The first terrain does not flicker through a floor that lies at the same height")
{
	const auto add = [&](const char* shape, vec3 at, vec3 scale)
	{
		Transform transform;
		transform.Position = at;
		transform.Scale = scale;
		return Run("Entity.Create",
			WriteJson(Json::MakeObject({{"Name", shape},
				{"Components", Json::MakeObject({{"Transform", ToJson(transform)},
								   {"MeshRenderer", Json::MakeObject({{"Mesh", BuiltInMesh(shape).ToText()}})}})}})))
			.Find("Entity")
			->AsString();
	};
	// What only stands on it is no floor.
	add("Cube", {20, 0.5f, 0}, vec3(1));
	Rest();
	Stay({0, 0, 0}, 5);
	REQUIRE_EQ(All().size(), 1);
	CHECK_EQ(PositionOf(All()[0]).y, 0);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	REQUIRE_EQ(All().size(), 0);

	add("Cube", {40, -1, 40}, {30, 2, 30}); // Its top is at 0, and the stroke is somewhere else.
	Rest();
	Stay({0, 0, 0}, 5);
	REQUIRE_EQ(All().size(), 1);
	CHECK_EQ(PositionOf(All()[0]).y, doctest::Approx(-0.1f));
}

TEST_CASE_FIXTURE(TerrainFixture, "Esc takes back a stroke with the terrain that it has made")
{
	const size_t before = StepsDone();
	MoveTo(OnScreen({0, 0, 0}));
	Button(true);
	Step();
	CHECK_EQ(Tree(), "Terrain");
	Press(ImGuiKey_Escape);
	CHECK_EQ(Tree(), "");
	CHECK_EQ(StepsDone(), before);
	MoveTo(OnScreen({10, 0, 0})); // The button is still down, but it is over.
	Button(false);
	CHECK_EQ(Tree(), "");
	CHECK(Shared().ModeNow() == EditMode::Terrain);
	Press(ImGuiKey_Escape); // Without a stroke it leaves the mode.
	CHECK(Shared().ModeNow() == EditMode::Selection);
}

// --- strokes ---

TEST_CASE_FIXTURE(LandFixture, "A stroke has no gaps and is one step, and Esc takes it back while it is made")
{
	const size_t before = StepsDone();
	Drag(OnScreen({-20, 0, 0}), OnScreen({20, 0, 0})); // In four jumps.
	for (int x = -20; x <= 20; x += 2)
		CHECK_GT(HeightAt(float(x), 0), 0.02f);
	CHECK_EQ(StepsDone(), before + 1);
	Drag(OnScreen({-20, 0, 20}), OnScreen({20, 0, 20}));
	CHECK_EQ(StepsDone(), before + 2); // Another one is another step.

	const PlacedGround was = Placed();
	MoveTo(OnScreen({0, 0, -10}));
	Button(true);
	Step();
	CHECK_FALSE(*Placed().Cells == *was.Cells);
	Press(ImGuiKey_Escape);
	CHECK(*Placed().Cells == *was.Cells);
	CHECK_EQ(StepsDone(), before + 2);
	Step();
	CHECK(*Placed().Cells == *was.Cells);
	Button(false);
}

TEST_CASE_FIXTURE(LandFixture, "A stroke that something else ends has nothing to do with what is dragged next")
{
	const size_t before = StepsDone();
	MoveTo(OnScreen({0, 0, 0}));
	Button(true);
	Step();
	Shared().Settings().Mode = EditMode::Selection; // As an agent may do.
	Step();
	Button(false);
	// Dragging something else, a number in the Details for one.
	Shared().Run("Entity.Rename", *ReadJson(With(R"({"Entity": $1, "Name": "Land"})", {All()[0].ToText()})),
		{.MergeKey = Shared().DragKey()});
	CHECK_EQ(StepsDone(), before + 2);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_EQ(Tree(), "Terrain");
	CHECK_GT(HeightAt(0, 0), 0);
}

TEST_CASE_FIXTURE(LandFixture, "A stroke goes as far as the pointer had come when the button was let go")
{
	MoveTo(OnScreen({-20, 0, 0}));
	Button(true);
	// A quick hand: both come in one picture.
	const ImVec2 end = OnScreen({20, 0, 0});
	Interface.MakeCurrent();
	ImGui::GetIO().AddMousePosEvent(end.x, end.y);
	ImGui::GetIO().AddMouseButtonEvent(0, false);
	Step();
	Step();
	for (int x = -20; x <= 20; x += 4)
		CHECK_GT(HeightAt(float(x), 0), 0.01f);

	// However many pictures there were on the way, it is there all the way.
	const auto swipe = [&](float z, int pictures)
	{
		const ImVec2 from = OnScreen({-20, 0, z}), to = OnScreen({20, 0, z});
		MoveTo(from);
		Seconds = 0.2f / float(pictures);
		Button(true);
		for (int i = 1; i < pictures; i++)
			MoveTo({from.x + (to.x - from.x) * float(i) / float(pictures), from.y});
		Interface.MakeCurrent();
		ImGui::GetIO().AddMousePosEvent(to.x, to.y);
		ImGui::GetIO().AddMouseButtonEvent(0, false);
		Step();
		Step();
	};
	swipe(20, 12);
	swipe(-20, 4);
	CHECK_EQ(HeightAt(18, 20), doctest::Approx(HeightAt(18, -20)).epsilon(0.1));
	CHECK_GT(HeightAt(18, -20), 0.02f);
}

TEST_CASE_FIXTURE(LandFixture, "The gizmo does not stand in the way of the brush")
{
	Editor->UserPreferences().Tool = GizmoTool::Move;
	Shared().Select(All());
	Rest();
	const size_t before = StepsDone();
	Drag(OnScreen({0, 0, 0}), OnScreen({10, 0, 0}));
	CHECK(PositionOf(All()[0]) == vec3(0));
	CHECK_GT(HeightAt(10, 0), 0.02f);
	CHECK_EQ(StepsDone(), before + 1);
	CHECK_EQ(LastStep(), "Raise terrain");
}

TEST_CASE_FIXTURE(
	TerrainFixture, "A terrain without a ground is not hidden below another one, but it is said what is wrong")
{
	Run("Entity.Create", R"({"Name": "Lost", "Components": {"Transform": {}, "Terrain": {}}})");
	Rest();
	Stay({0, 0, 0}, 3);
	CHECK_EQ(All().size(), 1);
	CHECK_EQ(CountGrounds(), 0);
	CHECK(Shared().LastRemark.Text.find("\"Lost\" cannot be edited: ") != std::string::npos);
	// While there is another one, that is worked on.
	Run("Terrain.Create");
	Shared().Select({});
	Rest();
	Stay({0, 0, 0}, 5);
	CHECK_GT(HeightAt(Placed(All()[1]), 0, 0), 0.05f);
}

TEST_CASE_FIXTURE(LandFixture, "How much a stroke does depends on the time, not on the pictures a second")
{
	Stay({-20, 0, 0}, 29); // Half a second until the picture in which it is let go,
	Seconds = 1.0f / 20;
	Stay({20, 0, 0}, 9); // and once more.
	CHECK_EQ(HeightAt(-20, 0), doctest::Approx(HeightAt(20, 0)).epsilon(0.02));
	CHECK_GT(HeightAt(20, 0), 1);

	Press(ImGuiKey_3);
	Stay({20, 0, 20}, 9);
	Seconds = 1.0f / 60;
	Stay({-20, 0, 20}, 29);
	const int left = (*Placed().SharesAt({-20, 0, 20}))[2], right = (*Placed().SharesAt({20, 0, 20}))[2];
	CHECK_GT(left, 180);
	CHECK_LT(left, 250);                  // Not all of it, or the two could not differ.
	CHECK_LE(std::abs(left - right), 12); // Whole numbers come out a little differently each time.
}

TEST_CASE_FIXTURE(LandFixture, "The brush does not climb what it piles up")
{
	Settings().Strength = 1;
	Stay({0, 0, 0}, 90);
	const float top = HeightAt(0, 0);
	REQUIRE_GT(top, 6);
	// Seen from the front, what lies nearer to the eye would have got higher than what lies behind.
	const vec3 at = Under(OnScreen({0, 0, 0}));
	CHECK_EQ(HeightAt(at.x, at.z + 7), doctest::Approx(HeightAt(at.x, at.z - 7)).epsilon(0.05));
}

TEST_CASE_FIXTURE(LandFixture, "Each tool has its key and does what it is called")
{
	Press(ImGuiKey_L);
	Stay({-20, 0, -15}, 20);
	CHECK_LT(HeightAt(-20, -15), -0.2f);
	CHECK_EQ(LastStep(), "Lower terrain");
	Press(ImGuiKey_R);
	CHECK(Tools().Tool() == Ui::TerrainToolId::Raise);
	Stay({20, 0, -15}, 20);
	CHECK_GT(HeightAt(20, -15), 0.2f);
	CHECK_EQ(LastStep(), "Raise terrain");

	Pile({0, 6, 0}, 5);
	Settings().SmoothScale = 10;
	Press(ImGuiKey_S);
	Stay({0, 6, 0}, 40);
	CHECK_LT(HeightAt(0, 0), 5);
	CHECK_EQ(LastStep(), "Smooth terrain");

	Press(ImGuiKey_N);
	Stay({-20, 0, 15}, 60);
	HeightSpan span;
	for (int x = -24; x <= -16; x++)
		for (int z = 11; z <= 19; z++)
			span.Add(HeightAt(float(x), float(z)));
	CHECK_GT(span.Highest - span.Lowest, 0.2f);
	CHECK_EQ(LastStep(), "Add noise to terrain");
	Press(ImGuiKey_T);
	CHECK(Tools().Tool() == Ui::TerrainToolId::Flatten);
	Press(ImGuiKey_P);
	CHECK(Tools().Tool() == Ui::TerrainToolId::Ramp);
	Press(ImGuiKey_B);
	CHECK(Tools().Tool() == Ui::TerrainToolId::Paint);
	Click("Terrain/##Noise");
	CHECK(Tools().Tool() == Ui::TerrainToolId::Noise);
}

TEST_CASE_FIXTURE(LandFixture, "With Shift a tool does the opposite, or smooths")
{
	HoldChord(ImGuiMod_Shift, true);
	Stay({-20, 0, 0}, 20);
	HoldChord(ImGuiMod_Shift, false);
	CHECK_LT(HeightAt(-20, 0), -0.2f);
	CHECK_EQ(LastStep(), "Lower terrain");
	CHECK(Tools().Tool() == Ui::TerrainToolId::Raise);

	Pile({15, 6, 0}, 5);
	Settings().SmoothScale = 10;
	Press(ImGuiKey_N);
	HoldChord(ImGuiMod_Shift, true);
	Stay({15, 6, 0}, 40);
	HoldChord(ImGuiMod_Shift, false);
	CHECK_LT(HeightAt(15, 0), 5);
	CHECK_EQ(LastStep(), "Smooth terrain");
}

TEST_CASE_FIXTURE(LandFixture, "Ground is flattened to where the stroke begins, or to a height that Ctrl takes")
{
	Pile({10, 6, 0}, 6);
	Press(ImGuiKey_T);
	MoveTo(OnScreen({-15, 0, 0}));
	Button(true);
	MoveTo(OnScreen({10, 6, 0}));
	for (int i = 0; i < 120; i++)
		Step();
	Button(false);
	CHECK_EQ(HeightAt(10, 0), doctest::Approx(0).epsilon(0.05).scale(1));
	CHECK_EQ(LastStep(), "Flatten terrain");

	Pile({10, 6, 0}, 6);
	const size_t before = StepsDone();
	CHECK_FALSE(Has("Terrain/Height"));
	HoldChord(ImGuiMod_Ctrl, true);
	ClickAt(OnScreen({10, 6, 0}));
	HoldChord(ImGuiMod_Ctrl, false);
	CHECK_EQ(StepsDone(), before); // It has only looked.
	CHECK_EQ(Tools().Chosen.Height, doctest::Approx(6).epsilon(0.02));
	CHECK(Has("Terrain/Height"));
	Stay({-15, 0, 10}, 120);
	CHECK_EQ(HeightAt(-15, 10), doctest::Approx(Tools().Chosen.Height).epsilon(0.02));
}

TEST_CASE_FIXTURE(LandFixture, "A ramp is dragged from one end to the other and made when the button is let go")
{
	Pile({20, 8, 0}, 8);
	Press(ImGuiKey_P);
	const size_t before = StepsDone();
	const PlacedGround was = Placed();
	MoveTo(OnScreen({-20, 0, 0}));
	const size_t ring = Tools().Lines(Seen()).size();
	Button(true);
	MoveTo(OnScreen({20, 8, 0}));
	Step();
	CHECK(*Placed().Cells == *was.Cells);
	CHECK_GT(Tools().Lines(Seen()).size(), ring); // From where to where is seen before.
	Button(false);
	CHECK_EQ(StepsDone(), before + 1);
	CHECK_EQ(LastStep(), "Add ramp to terrain");
	CHECK_EQ(HeightAt(0, 0), doctest::Approx(4).epsilon(0.1));
	CHECK_EQ(HeightAt(-10, 0), doctest::Approx(2).epsilon(0.1));

	Stay({-20, 0, 20}, 5); // Without a way there is no slope.
	CHECK_EQ(StepsDone(), before + 1);
}

TEST_CASE_FIXTURE(LandFixture, "A line is one even ridge from end to end")
{
	const size_t before = StepsDone();
	Click("Terrain/Line");
	REQUIRE(Tools().Chosen.IsLine);
	MoveTo(OnScreen({-20, 0, 0}));
	Button(true);
	MoveTo(OnScreen({20, 0, 0}));
	Step();
	CHECK_EQ(HeightAt(0, 0), 0);
	Button(false);
	const float middle = HeightAt(0, 0);
	CHECK_EQ(middle, doctest::Approx(3).epsilon(0.01)); // What half the strength does in a second.
	CHECK_EQ(HeightAt(-18, 0), doctest::Approx(middle).epsilon(0.02));
	CHECK_EQ(HeightAt(18, 0), doctest::Approx(middle).epsilon(0.02));
	CHECK_EQ(StepsDone(), before + 1);
	CHECK_EQ(LastStep(), "Raise terrain");
}

TEST_CASE_FIXTURE(LandFixture, "Layers are chosen by their numbers, painted, taken from the ground and erased")
{
	Press(ImGuiKey_3);
	CHECK(Tools().Tool() == Ui::TerrainToolId::Paint);
	CHECK_EQ(Tools().Layer(), 2);
	Stay({0, 0, 0}, 60);
	CHECK_EQ(LayerAt(0, 0), 2);
	CHECK_EQ(LayerAt(-30, 0), 0);
	CHECK_EQ(HeightAt(0, 0), 0);
	CHECK_EQ(LastStep(), "Paint terrain");

	Press(ImGuiKey_2);
	const size_t before = StepsDone();
	HoldChord(ImGuiMod_Ctrl, true);
	ClickAt(OnScreen({0, 0, 0}));
	HoldChord(ImGuiMod_Ctrl, false);
	CHECK_EQ(Tools().Layer(), 2);
	CHECK_EQ(StepsDone(), before);

	HoldChord(ImGuiMod_Shift, true);
	Stay({0, 0, 0}, 90);
	HoldChord(ImGuiMod_Shift, false);
	CHECK_EQ(LayerAt(0, 0), 0);
	CHECK_EQ(StepsDone(), before + 1);
	Click("Terrain/Layer 4");
	CHECK_EQ(Tools().Layer(), 3);
}

TEST_CASE_FIXTURE(LandFixture, "Paint keeps to the slopes that it is told")
{
	Pile({10, 15, 0}, 14);
	Press(ImGuiKey_2);
	Settings().Size = 15;
	Tools().Chosen.SlopeFrom = 30;
	Stay({10, 15, 0}, 60);
	CHECK_EQ(LayerAt(10, 0), 0); // On the top it is flat,
	bool isPainted = false;      // and steep below it.
	for (int x = 11; x < 24; x++)
		isPainted |= LayerAt(float(x), 0) == 1;
	CHECK(isPainted);
}

// --- the brush ---

TEST_CASE_FIXTURE(LandFixture, "The size is changed by [ and ], and by Ctrl and the wheel, which moves nothing then")
{
	MoveTo(OnScreen({0, 0, 0}));
	REQUIRE_EQ(Settings().Size, 10);
	Press(ImGuiKey_RightBracket);
	CHECK_EQ(Settings().Size, 13);
	Press(ImGuiKey_LeftBracket);
	CHECK_EQ(Settings().Size, 10);

	const vec3 eye = Editor->View().Position;
	Press(ImGuiKey_4);
	HoldChord(ImGuiMod_Ctrl, true);
	Wheel(OnScreen({0, 0, 0}), 1);
	CHECK_EQ(Settings().Size, doctest::Approx(11.5f));
	CHECK(Editor->View().Position == eye);
	// Whoever turns the wheel wants to paint, not to take the layer that is there.
	Stay({0, 0, 0}, 60);
	CHECK_EQ(Tools().Layer(), 3);
	CHECK_EQ(LayerAt(0, 0), 3);
	HoldChord(ImGuiMod_Ctrl, false);
	Wheel(OnScreen({0, 0, 0}), 1);
	CHECK_EQ(Settings().Size, doctest::Approx(11.5f));
	CHECK_FALSE(Editor->View().Position == eye);

	for (int i = 0; i < 40; i++)
		Press(ImGuiKey_LeftBracket);
	CHECK_EQ(Settings().Size, TerrainSettings::SmallestSize);
}

TEST_CASE_FIXTURE(
	LandFixture, "The brush lies on the ground as two rings, which look different when they take something")
{
	Pile({0, 5, 0}, 12);
	MoveTo(OnScreen({0, 5, 0}));
	Step(); // What may lie below something else knows a picture later that the pointer is on it.
	const PlacedGround ground = Placed();
	const std::vector<RenderLine> lines = Tools().Lines(Seen());
	REQUIRE_GT(lines.size(), 100);
	const vec3 middle = *ground.PlaceAt({0, 0, 0});
	int outer = 0, inner = 0;
	for (const RenderLine& line : lines)
	{
		const float away = glm::distance(vec2(line.From.x, line.From.z), vec2(middle.x, middle.z)),
					over = line.From.y - HeightAt(ground, line.From.x, line.From.z);
		outer += std::abs(away - 10) < 0.5f; // The pointer is only as exact as a pixel.
		inner += std::abs(away - 5) < 0.5f;
		CHECK_GT(over, 0);
		CHECK_LT(over, 1);
	}
	CHECK_EQ(size_t(outer + inner), lines.size());
	CHECK_GT(outer, 50);
	CHECK_GT(inner, 50);

	Press(ImGuiKey_2);
	Step();
	const vec4 paints = Tools().Lines(Seen()).back().Color;
	HoldChord(ImGuiMod_Ctrl, true);
	const vec4 takes = Tools().Lines(Seen()).back().Color;
	HoldChord(ImGuiMod_Ctrl, false);
	HoldChord(ImGuiMod_Shift, true);
	const vec4 erases = Tools().Lines(Seen()).back().Color;
	HoldChord(ImGuiMod_Shift, false);
	CHECK(paints != takes);
	CHECK(paints != erases);
	CHECK(takes != erases);
	MoveTo(PlaceOf("Terrain/##Raise"));
	CHECK(Tools().Lines(Seen()).empty());
}

TEST_CASE_FIXTURE(LandFixture, "The nearest terrain is worked on, but the selected one goes first")
{
	const EntityId lower = All()[0];
	Run("Terrain.Create", R"({"Name": "Upper", "Width": 128, "Depth": 128, "Position": [0, 10, 0]})");
	Shared().Select({});
	const EntityId upper = All()[1];
	Rest();
	const vec3 place(0, 10, 0);
	Stay(place, 20);
	CHECK_GT(HeightAt(Placed(upper), 0, 0), 10.2f);
	CHECK_EQ(Placed(lower).Cells->Whole().Highest, 0);

	Shared().Select({lower});
	Stay(place, 20);
	CHECK_GT(Placed(lower).Cells->Whole().Highest, 0.2f);
	CHECK(Shared().Selected() == std::vector{lower});

	const std::shared_ptr<const Ground> was = Placed(upper).Cells;
	Shared().Select({});
	Editor->Hide(upper, true);
	const float before = Placed(lower).Cells->Whole().Highest;
	Stay(place, 20);
	CHECK(Placed(upper).Cells == was);
	CHECK_GT(Placed(lower).Cells->Whole().Highest, before);
}

// --- the keys ---

TEST_CASE_FIXTURE(LandFixture, "While the mode is on Del keeps the terrain, and the keys of the gizmo do nothing")
{
	Editor->UserPreferences().Tool = GizmoTool::Select;
	Stay({0, 0, 0}, 5);
	Shared().Select(All());
	Press(ImGuiKey_Delete);
	CHECK_EQ(Tree(), "Terrain");
	// Nor when the sun was just turned lower, or a layer was looked at.
	for (const Ui::PanelId panel : {Ui::PanelId::Lighting, Ui::PanelId::Details})
	{
		Shared().InUse = panel;
		Press(ImGuiKey_Delete);
		CHECK_EQ(Tree(), "Terrain");
	}
	Shared().InUse = Ui::PanelId::Viewport;
	for (const ImGuiKey key : {ImGuiKey_Q, ImGuiKey_W, ImGuiKey_E, ImGuiKey_R})
		Press(key);
	CHECK(Editor->UserPreferences().Tool == GizmoTool::Select);
	CHECK(Tools().Tool() == Ui::TerrainToolId::Raise);

	Press(ImGuiMod_Shift | ImGuiKey_1);
	Press(ImGuiKey_W);
	CHECK(Editor->UserPreferences().Tool == GizmoTool::Move);
	Press(ImGuiKey_Delete);
	CHECK_EQ(Tree(), "");
}

TEST_CASE_FIXTURE(TerrainFixture, "A flat game has no such mode, and is told why")
{
	Run("Entity.Create", R"({"Name": "Rules", "Components": {"PhysicsRules": {"IsFlat": true}}})");
	Rest();
	CHECK(Shared().ModeNow() == EditMode::Selection);
	CHECK_FALSE(Has("Terrain/##Raise"));
	Press(TerrainMode);
	CHECK(Shared().ModeNow() == EditMode::Selection);
	Click("##shell/mode");
	Rest();
	CHECK_FALSE(Item("Terrain Mode").IsEnabled);
	CHECK(Item("Tile Mode").IsEnabled);
	Press(ImGuiKey_Escape);
	Run("Edit.Undo");
	Click("##shell/mode");
	Rest();
	Click("Terrain Mode");
	Rest();
	CHECK(Shared().ModeNow() == EditMode::Terrain);
	CHECK(Has("Terrain/##Raise"));
}

TEST_CASE_FIXTURE(LandFixture, "While a game is played nothing is done to the ground")
{
	Run("Play.Start");
	Rest();
	CHECK_FALSE(Tools().IsInUse());
	CHECK_FALSE(Item("Terrain/Generate...").IsEnabled);
	Stay({0, 0, 0}, 10);
	Run("Play.Stop");
	Rest();
	CHECK_EQ(HeightAt(0, 0), 0);
	Stay({0, 0, 0}, 10);
	CHECK_GT(HeightAt(0, 0), 0.1f);
}

// --- the panel ---

TEST_CASE_FIXTURE(TerrainFixture, "The panel shows what counts for a tool, and it is remembered")
{
	CHECK_FALSE(Has("Terrain/Scale"));
	CHECK_FALSE(Has("Terrain/Slope From"));
	Press(ImGuiKey_N);
	Rest();
	CHECK(Has("Terrain/Scale"));
	Press(ImGuiKey_P);
	Rest();
	CHECK_FALSE(Has("Terrain/Strength"));
	CHECK(Has("Terrain/Falloff"));
	Press(ImGuiKey_B);
	Rest();
	CHECK(Has("Terrain/Slope From"));

	// Painting has a strength of its own.
	TypeInto("Terrain/Strength", "80");
	Press(ImGuiKey_Enter);
	CHECK_EQ(Settings().PaintStrength, doctest::Approx(0.8f));
	CHECK_EQ(Settings().Strength, 0.5f);
	TypeInto("Terrain/Size", "250"); // More than a drag reaches.
	Press(ImGuiKey_Enter);
	CHECK_EQ(Settings().Size, 250);

	const std::filesystem::path file = Folder / "Preferences.json";
	REQUIRE(SavePreferences(file, Editor->UserPreferences()).IsOk());
	const Preferences read = LoadPreferences(file);
	CHECK(read.Mode == EditMode::Terrain);
	CHECK_EQ(read.Terrain.Size, 250);
	CHECK_EQ(read.Terrain.PaintStrength, doctest::Approx(0.8f));
}

TEST_CASE_FIXTURE(TerrainFixture, "A double click on a layer gives it a material, and makes the terrain if need be")
{
	const std::string grass = MakeMaterial("Grass");
	const size_t before = StepsDone();
	DoubleClick("Terrain/Layer 2");
	Rest();
	Click(grass); // In the list, by its id: it is in the Content Browser too.
	Rest();
	CHECK_EQ(Only().Layer2.Material.ToText(), grass);
	CHECK_FALSE(Only().Layer1.Material);
	CHECK_EQ(StepsDone(), before + 1);
	CHECK_EQ(Tools().Layer(), 1);
	CHECK(Tools().Tool() == Ui::TerrainToolId::Paint);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_EQ(Tree(), "");
}

TEST_CASE_FIXTURE(LandFixture, "A material that is dropped onto the ground becomes that of the layer there")
{
	const AssetId sand = *AssetId::Parse(MakeMaterial("Sand"));
	Press(ImGuiKey_3);
	Stay({10, 0, 0}, 60);
	const EntityId id = All()[0];
	Ui::PlaceAsset(Shared(), sand, {.Position = {10, 0, 0}}, Editor->Scene().Find(id));
	CHECK(Only().Layer3.Material == sand);
	CHECK_FALSE(Only().Layer1.Material);
	Ui::PlaceAsset(Shared(), sand, {.Position = {-30, 0, 0}}, Editor->Scene().Find(id));
	CHECK(Only().Layer1.Material == sand);
	CHECK_FALSE(Only().Layer2.Material);
}

TEST_CASE_FIXTURE(LandFixture, "A ground from the Content Browser makes another terrain, which can get its own")
{
	const AssetId ground = Only().TerrainData;
	CHECK(Ui::CanPlaceAsset(Shared(), ground));
	Click("Outliner/Terrain", 1);
	Rest();
	CHECK_FALSE(Has("Make Terrain Data Unique")); // It has.
	Press(ImGuiKey_Escape);
	Rest();

	Ui::PlaceAsset(Shared(), ground, {.Position = {300, 0, 0}});
	Rest();
	REQUIRE_EQ(All().size(), 2);
	CHECK(Of(All()[1]).TerrainData == ground);
	CHECK(PositionOf(All()[1]) == vec3(512, 0, 0)); // Beside the first one, and not halfway in it.
	CHECK_EQ(CountGrounds(), 1);
	const std::string name = Editor->Scene().NameOf(Editor->Scene().Find(All()[1]));
	Click("Outliner/" + name, 1);
	Rest();
	Click("Make Terrain Data Unique");
	Rest();
	CHECK_FALSE(Of(All()[1]).TerrainData == ground);
	CHECK(Of(All()[0]).TerrainData == ground);
	CHECK_EQ(CountGrounds(), 2);
}

TEST_CASE_FIXTURE(TerrainFixture, "A ground lands where it is dropped, and beside the land that is there")
{
	Run("Terrain.Create", R"({"Name": "Small", "Width": 128, "Depth": 256})");
	const AssetId ground = Only().TerrainData;
	Run("Entity.Delete", With(R"({"Entities": [$1]})", {All()[0].ToText()}));
	Ui::PlaceAsset(Shared(), ground, {.Position = {121, 3, -80}});
	Rest();
	CHECK(PositionOf(Of(All()[0]).TerrainData == ground ? All()[0] : EntityId()) ==
		  vec3(120, 3, -80));                                       // On a grid of 8 m.
	Ui::PlaceAsset(Shared(), ground, {.Position = {190, 40, -80}}); // On top of the first one, near its edge.
	Rest();
	REQUIRE_EQ(All().size(), 2);
	CHECK(PositionOf(All()[1]) == vec3(120 + 128, 3, -80));
	Ui::PlaceAsset(Shared(), ground, {.Position = {184, 0, -80}}); // Both sides are taken.
	Rest();
	REQUIRE_EQ(All().size(), 3);
	const vec3 third = PositionOf(All()[2]);
	CHECK_EQ(third.y, 3);
	for (int i = 0; i < 2; i++)
	{
		const vec3 other = PositionOf(All()[size_t(i)]);
		CHECK((std::abs(third.x - other.x) >= 128 || std::abs(third.z - other.z) >= 256));
	}
}

TEST_CASE_FIXTURE(TerrainFixture, "In a prefab a terrain comes to lie where one points as well")
{
	const EntityId top = Editor->Scene().IdOf(Editor->Scene().Find(*EntityId::Parse(Run("Entity.Create",
		R"({"Name": "Island", "Components": {"Transform": {"Position": [30, 5, 10], "Scale": [2, 2, 2]}}})")
			.Find("Entity")
			->AsString())));
	Run("Prefab.Create", With(R"({"Entity": $1, "Path": "Prefabs/Island.prefab"})", {top.ToText()}));
	Run("Scene.Open", R"({"Path": "Prefabs/Island.prefab", "DiscardChanges": true})");
	Rest();
	REQUIRE(Editor->OpenPrefab());
	const EntityId made = Tools().Make("Make", vec3(300, 0, -400));
	Shared().EndDrag();
	REQUIRE(made);
	const World& world = Editor->Scene();
	CHECK(world.ParentOf(world.Find(made)) == world.ChildrenOf(Entity::None)[0]);
	CHECK(glm::distance(vec3(WorldMatrix(world, world.Find(made))[3]), vec3(304, 0, -400)) < 1e-3f);
}

TEST_CASE_FIXTURE(TerrainFixture, "The Create menu makes a terrain and goes on in its mode")
{
	Press(ImGuiMod_Shift | ImGuiKey_1);
	const size_t before = StepsDone();
	Shared().Actions.Run(Ui::ActionId::Create);
	Rest();
	Type("terr");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(Tree(), "Terrain");
	CHECK(Shared().ModeNow() == EditMode::Terrain);
	CHECK(Shared().Selected() == All());
	CHECK_EQ(StepsDone(), before + 1);
	CHECK_EQ(LastStep(), "Create terrain");
	// Another one goes beside it, where it can be seen.
	Shared().Actions.Run(Ui::ActionId::Create);
	Rest();
	Type("terr");
	Press(ImGuiKey_Enter);
	Rest();
	REQUIRE_EQ(All().size(), 2);
	const vec3 between = PositionOf(All()[1]) - PositionOf(All()[0]);
	CHECK_EQ(std::max(std::abs(between.x), std::abs(between.z)), 512);
}

TEST_CASE_FIXTURE(TerrainFixture, "The panel stands where those of the other modes do, also in a layout without it")
{
	const float left = Item("Viewport/picture").Place.Min.x;
	CHECK_LT(Item("Terrain/##Raise").Place.Max.x, left);
	Press(ImGuiMod_Shift | ImGuiKey_4);
	Rest();
	CHECK_FALSE(Has("Terrain/##Raise"));
	CHECK_EQ(Item("Viewport/picture").Place.Min.x, left);

	// As the file of a layout is from before there was such a panel.
	Window->KeepLayout();
	std::string layout = Editor->UserPreferences().Layout;
	const size_t at = layout.find("[Window][Terrain]");
	REQUIRE(at != std::string::npos);
	layout.erase(at, layout.find("\n\n", at) + 2 - at);
	Editor->UserPreferences().Layout = layout;
	Editor->UserPreferences().Mode = EditMode::Terrain;
	Ui::Interface interface;
	const Ui::ItemBook& book = interface.NameItems();
	Ui::Shell shell(*Editor);
	shell.Shared().Frame.HasCard = false;
	for (int i = 0; i < 10; i++)
	{
		ImGui::GetIO().DisplaySize = Size;
		ImGui::GetIO().DeltaTime = 1.0f / 60;
		interface.Begin(1);
		shell.Draw();
		interface.End();
		interface.SkipDrawing();
	}
	REQUIRE(book.Find("Terrain/##Raise"));
	CHECK_EQ(book.Find("Viewport/picture")->Place.Min.x, left);
}

// --- the whole terrain ---

TEST_CASE_FIXTURE(TerrainFixture, "Hills are generated everywhere, and all of it is one step")
{
	const size_t before = StepsDone();
	Ask("Generate...");
	CHECK(Has("terrain question/Ridges"));
	Answer("Cancel");
	CHECK_EQ(Tree(), "");
	Ask("Generate...");
	Answer("Generate");
	CHECK_FALSE(Has("terrain question/Ridges"));
	const HeightSpan span = Placed().Cells->Whole();
	CHECK_GT(span.Highest - span.Lowest, 10);
	CHECK_EQ(StepsDone(), before + 1);
	CHECK_EQ(LastStep(), "Generate terrain");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_EQ(Tree(), "");
}

TEST_CASE_FIXTURE(LandFixture, "A terrain is smoothed, flattened, filled and gets another size")
{
	Pile({0, 6, 0}, 2); // Narrower than what is smoothed.
	Ask("Smooth All...");
	Answer("Smooth");
	CHECK_LT(HeightAt(0, 0), 5.9f);
	CHECK_GT(HeightAt(0, 0), 0.1f);
	Ask("Flatten All...");
	TypeInto("terrain question/Height", "2.5");
	Press(ImGuiKey_Enter); // Is the number and the answer.
	Rest();
	CHECK_FALSE(Has("terrain question/Height"));
	CHECK_EQ(Placed().Cells->Whole().Lowest, 2.5f);
	CHECK_EQ(Placed().Cells->Whole().Highest, 2.5f);

	Press(ImGuiKey_4);
	Ask("Fill with Layer...");
	Answer("Fill"); // With the one that is chosen.
	CHECK_EQ(LayerAt(0, 0), 3);
	CHECK_EQ(LayerAt(200, -200), 3);

	const vec3 before = PositionOf(All()[0]);
	const Bounds wasThere = Placed().Box();
	Ask("Resize...");
	CHECK_FALSE(Item("terrain question/Resize").IsEnabled); // By nothing.
	TypeInto("terrain question/East", "1");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_FALSE(Has("terrain question/East"));
	CHECK(Placed().Cells->Cells() == ivec2(640, 512));
	CHECK(PositionOf(All()[0]) == before); // Neither the entity nor the land has moved.
	CHECK(Placed().Box().Min == wasThere.Min);
	CHECK(Placed().Box().Max == wasThere.Max + vec3(128, 0, 0));
	Ask("Resize...");
	TypeInto("terrain question/West", "-5"); // Nothing would be left of it.
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_FALSE(Item("terrain question/Resize").IsEnabled);
	Answer("Cancel");
	CHECK(Placed().Cells->Cells() == ivec2(640, 512));
}

TEST_CASE_FIXTURE(TerrainFixture, "Heights are imported from a picture, and what is wrong is said where it was asked")
{
	Image image(256, 128);
	for (uint32_t y = 0; y < image.Height; y++)
		for (uint32_t x = 0; x < image.Width; x++)
		{
			const uint8_t color[4] = {uint8_t(x), uint8_t(x), uint8_t(x), 255};
			std::copy_n(color, 4, image.At(x, y));
		}
	REQUIRE(SavePng(Folder / "Hills.png", image).IsOk());
	const size_t before = StepsDone();
	std::vector<std::filesystem::path> files = {Folder / "Missing.png"};
	Shared().Dialogs.AskForFiles = [&](const std::string&) { return files; };
	Ask("Import Heights...");
	CHECK_FALSE(Item("terrain question/Import").IsEnabled);
	CHECK_FALSE(Has("terrain question/Big-Endian"));
	Click("terrain question/##choose file");
	Rest();
	Answer("Import");
	CHECK(Has("terrain question/Import")); // Still, to be put right.
	CHECK_EQ(Tree(), "");
	CHECK_EQ(StepsDone(), before);

	files = {Folder / "Hills.raw"};
	Click("terrain question/##choose file");
	Rest();
	CHECK(Has("terrain question/Big-Endian")); // Only such a file does not say it itself.
	files = {Folder / "Hills.png"};
	Click("terrain question/##choose file");
	Rest();
	Answer("Import");
	CHECK_FALSE(Has("terrain question/Import"));
	CHECK(Placed().Cells->Cells() == ivec2(256, 128));
	const HeightSpan span = Placed().Cells->Whole();
	CHECK_EQ(span.Lowest, doctest::Approx(0).epsilon(0.5).scale(1));
	CHECK_EQ(span.Highest, doctest::Approx(100).epsilon(0.01));
	CHECK_LT(HeightAt(-100, 0), HeightAt(100, 0));
	CHECK_EQ(StepsDone(), before + 1);
	CHECK_EQ(LastStep(), "Import heights");
}

TEST_SUITE_END();
