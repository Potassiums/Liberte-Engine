#include "Editor/Tiles/ClipFrames.h"
#include "Editor/Window/CreateMenu.h"
#include "Editor/WindowFixture.h"
#include "Engine/Animation/SpriteAnimator.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/Image.h"

#include <format>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

// A sheet of 8 x 2 frames of 16 pixels in Details, with the clips shown.
struct ClipFixture : WindowFixture
{
	ClipFixture()
	{
		MakeProject();
		Image image(128, 32);
		for (uint32_t y = 0; y < image.Height; y++)
			for (uint32_t x = 0; x < image.Width; x++)
			{
				const uint8_t color[4] = {uint8_t(x * 2), uint8_t(y * 8), 90, 255};
				std::copy_n(color, 4, image.At(x, y));
			}
		REQUIRE(SavePng(Folder / "Courtyard/Hero.png", image).IsOk());
		Run("Asset.Refresh");
		Id = Editor->Assets().FindFile("Hero.png")->Id;
		Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Sheet.CellSize": [16, 16]}})", {Id.ToText()}));
		Shared().SelectedAssets = {Id};
		Shared().IsAssetInDetails = true;
		Rest();
		Click("Details/Clips");
		Rest();
	}
	std::vector<SpriteClip> Clips() { return (*Editor->Assets().Load<Texture>(Id))->Settings.Sheet.Clips; }
	std::string Frames(size_t clip = 0)
	{
		std::string out;
		const SpriteClip shown = Clips().at(clip);
		for (const int frame : shown.Frames)
			out += (out.empty() ? "" : " ") + std::to_string(frame);
		return out;
	}
	ImVec2 OnSheet(int frame) // Its center. The picture is in the middle, as large as it fits.
	{
		const ImRect view = Item("Details/sheet").Place;
		float zoom = 1;
		for (const float step : {2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f})
			if (step <= std::min(view.GetWidth() / 128, view.GetHeight() / 32))
				zoom = step;
		const float left = std::floor(view.GetCenter().x) - 64 * zoom;
		return {left + (float(frame % 8) + 0.5f) * 16 * zoom, view.Min.y + (float(frame / 8) + 0.5f) * 16 * zoom};
	}
	void DragOver(int from, int to)
	{
		Drag(OnSheet(from), OnSheet(to));
		Rest();
	}
	ImVec2 InRow(int place) { return Item(std::format("Details/frame {}", place)).Place.GetCenter(); }
	void HoldChord(ImGuiKey mod, bool isDown)
	{
		Interface.MakeCurrent();
		ImGui::GetIO().AddKeyEvent(mod, isDown);
		Step();
	}
	void TypeInto(std::string_view field, const char* text)
	{
		Click(field);
		Rest();
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(text);
		Press(ImGuiKey_Enter);
	}
	size_t StepsDone() const { return Editor->GetHistory().Position(); }

	AssetId Id;
};

} // namespace

TEST_SUITE_BEGIN("ClipMaker");

TEST_CASE("The frames under a drag, evenly cut or by hand")
{
	SpriteSheet sheet{.CellSize = {16, 16}};
	const uvec2 picture(64, 48);
	CHECK(FramesTouched(sheet, picture, {8, 8}, {40, 20}) == std::vector<int>{0, 1, 2, 4, 5, 6});
	CHECK(FramesTouched(sheet, picture, {40, 20}, {8, 8}) == std::vector<int>{0, 1, 2, 4, 5, 6});
	CHECK(FramesTouched(sheet, picture, {20, 20}, {21, 21}) == std::vector<int>{5});
	CHECK(FramesTouched(sheet, picture, {50, 40}, {500, 400}) == std::vector<int>{11});
	CHECK(FramesTouched(sheet, picture, {100, 100}, {200, 200}).empty());
	// A corner of the drag that is just between two frames, in a grid and with the same frames cut by hand.
	SpriteSheet byHand;
	for (int i = 0; i < 12; i++)
		byHand.Frames.push_back(*sheet.FrameAt(i, picture));
	for (const SpriteSheet& one : {sheet, byHand})
	{
		CHECK(FramesTouched(one, picture, {16, 20}, {40, 24}) == std::vector<int>{5, 6});
		CHECK(FramesTouched(one, picture, {8, 16}, {40, 24}) == std::vector<int>{4, 5, 6});
		CHECK(FramesTouched(one, picture, {16, 16}, {16, 16}) == std::vector<int>{5});
	}
	sheet.Frames = {
		{.At = {0, 0}, .Size = {10, 10}}, {.At = {30, 0}, .Size = {10, 20}}, {.At = {0, 30}, .Size = {5, 5}}};
	CHECK(FramesTouched(sheet, picture, {5, 5}, {35, 6}) == std::vector<int>{0, 1});
	CHECK(FramesTouched(sheet, picture, {12, 12}, {20, 20}).empty());
}

TEST_CASE("Frames are moved together and doubled behind themselves, and events stay with them")
{
	using Numbers = std::vector<int>;
	SpriteClip clip{.Name = "Walk", .Frames = {10, 11, 12, 13, 14}, .Events = {{1, "Left"}, {1, "Dust"}, {3, "Right"}}};
	const auto events = [&]
	{
		std::string out;
		for (const SpriteClipEvent& event : clip.Events)
			out += std::format("{}:{} ", event.At, event.Name);
		return out;
	};
	CHECK(MoveFrames(clip, Numbers{3, 1}, 0) == Numbers{0, 1});
	CHECK(clip.Frames == Numbers{11, 13, 10, 12, 14});
	CHECK_EQ(events(), "0:Left 0:Dust 1:Right ");
	CHECK(MoveFrames(clip, Numbers{0}, 99) == Numbers{4});
	CHECK(clip.Frames == Numbers{13, 10, 12, 14, 11});
	CHECK_EQ(events(), "0:Right 4:Left 4:Dust ");
	CHECK(DoubleFrames(clip, Numbers{0, 2}) == Numbers{3, 4});
	CHECK(clip.Frames == Numbers{13, 10, 12, 13, 12, 14, 11});
	CHECK_EQ(events(), "0:Right 6:Left 6:Dust "); // Told once, however long the frame is held.
	CHECK(DoubleFrames(clip, Numbers{}).empty());
	CHECK(MoveFrames(clip, Numbers{-1, 70}, 2).empty());
	CHECK(clip.Frames == Numbers{13, 10, 12, 13, 12, 14, 11});
	RemoveFrames(clip, Numbers{0, 3, 3, 9});
	CHECK(clip.Frames == Numbers{10, 12, 12, 14, 11});
	CHECK_EQ(events(), "4:Left 4:Dust ");
	RemoveFrames(clip, Numbers{0, 1, 2, 3, 4});
	CHECK(clip.Frames.empty());
	CHECK(clip.Events.empty());
}

TEST_CASE_FIXTURE(ClipFixture, "A drag over frames is a clip that runs at once")
{
	CHECK_FALSE(Has("Details/preview"));
	const size_t steps = StepsDone();
	DragOver(1, 4);
	REQUIRE_EQ(Clips().size(), 1);
	CHECK_EQ(StepsDone(), steps + 1);
	CHECK_EQ(Clips()[0].Name, "Clip");
	CHECK_EQ(Frames(), "1 2 3 4");
	CHECK(Clips()[0].Loops);
	CHECK(Has("Details/preview"));
	// Another one is another clip, and one undo takes it away again.
	DragOver(8, 10);
	REQUIRE_EQ(Clips().size(), 2);
	CHECK_EQ(Clips()[1].Name, "Clip 2");
	CHECK_EQ(Frames(1), "8 9 10");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(Clips().size(), 1);
	// A hand that trembles makes none.
	const ImVec2 at = OnSheet(12);
	Drag(at, {at.x + 6, at.y + 3});
	CHECK_EQ(Clips().size(), 1);
	// Nor does one that was taken back.
	MoveTo(OnSheet(8));
	Button(true);
	MoveTo(OnSheet(11));
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_EQ(Clips().size(), 1);
}

TEST_CASE_FIXTURE(ClipFixture, "Shift goes on to a frame, Ctrl adds what is clicked or dragged over")
{
	ClickAt(OnSheet(2)); // From here,
	CHECK(Clips().empty());
	HoldChord(ImGuiMod_Shift, true);
	ClickAt(OnSheet(5)); // to there.
	Rest();
	REQUIRE_EQ(Clips().size(), 1);
	CHECK_EQ(Frames(), "2 3 4 5");
	ClickAt(OnSheet(7));
	Rest();
	CHECK_EQ(Frames(), "2 3 4 5 6 7");
	ClickAt(OnSheet(5)); // And back again, as something that swings.
	Rest();
	CHECK_EQ(Frames(), "2 3 4 5 6 7 6 5");
	HoldChord(ImGuiMod_Shift, false);
	HoldChord(ImGuiMod_Ctrl, true);
	ClickAt(OnSheet(0));
	DragOver(8, 9);
	HoldChord(ImGuiMod_Ctrl, false);
	CHECK_EQ(Frames(), "2 3 4 5 6 7 6 5 0 8 9");
	CHECK_EQ(Clips().size(), 1);
}

TEST_CASE_FIXTURE(ClipFixture, "Shift goes on from the end of the clip that is open, whatever was undone or opened")
{
	const auto extend = [&](int frame)
	{
		HoldChord(ImGuiMod_Shift, true);
		ClickAt(OnSheet(frame));
		HoldChord(ImGuiMod_Shift, false);
		Rest();
	};
	DragOver(0, 3);
	extend(6); // One too far.
	CHECK_EQ(Frames(), "0 1 2 3 4 5 6");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	extend(5);
	REQUIRE_EQ(Clips().size(), 1);
	CHECK_EQ(Frames(), "0 1 2 3 4 5");
	DragOver(8, 10);
	Click("Details/Clip");
	Rest();
	extend(7);
	REQUIRE_EQ(Clips().size(), 2);
	CHECK_EQ(Frames(), "0 1 2 3 4 5 6 7");
	CHECK_EQ(Frames(1), "8 9 10");
	// Also one that began where a frame was clicked by itself, although taking it back opens another clip.
	ClickAt(OnSheet(12));
	extend(15);
	CHECK_EQ(Frames(2), "12 13 14 15");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	extend(14);
	REQUIRE_EQ(Clips().size(), 3);
	CHECK_EQ(Frames(0), "0 1 2 3 4 5 6 7");
	CHECK_EQ(Frames(1), "8 9 10");
	CHECK_EQ(Frames(2), "12 13 14");
	// What was clicked by itself is where it begins, but only if it is still there.
	ClickAt(OnSheet(15));
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Sheet.CellSize": [32, 32]}})", {Id.ToText()}));
	Rest();
	extend(0);
	for (size_t i = 3; i < Clips().size(); i++)
		for (const int frame : Clips()[i].Frames)
			CHECK_LT(frame, 4);
}

TEST_CASE_FIXTURE(ClipFixture, "Shift does not count from a frame that the sheet does not have")
{
	Run("Asset.Set",
		With(R"({"Asset": $1, "Values": {"Sheet.Clips": [{"Name": "Old", "Frames": [2000000000]}]}})", {Id.ToText()}));
	Rest();
	HoldChord(ImGuiMod_Shift, true);
	ClickAt(OnSheet(2)); // As if it were clicked by itself.
	CHECK_EQ(Clips().size(), 1);
	ClickAt(OnSheet(5));
	HoldChord(ImGuiMod_Shift, false);
	Rest();
	REQUIRE_EQ(Clips().size(), 2);
	CHECK_EQ(Frames(0), "2000000000");
	CHECK_EQ(Frames(1), "2 3 4 5");
}

TEST_CASE_FIXTURE(ClipFixture, "The frames of a clip are moved, doubled and removed in their row")
{
	DragOver(0, 4);
	const size_t steps = StepsDone();
	Drag(InRow(0), InRow(2));
	Rest();
	CHECK_EQ(Frames(), "1 2 0 3 4");
	CHECK_EQ(StepsDone(), steps + 1);
	// It stays chosen where it is now.
	Press(ImGuiMod_Ctrl | ImGuiKey_D);
	Rest();
	CHECK_EQ(Frames(), "1 2 0 0 3 4");
	ClickAt(InRow(0));
	HoldChord(ImGuiMod_Shift, true);
	ClickAt(InRow(1));
	HoldChord(ImGuiMod_Shift, false);
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_EQ(Frames(), "0 0 3 4");
	CHECK_EQ(StepsDone(), steps + 3);
	// Esc leaves a drag as it was.
	MoveTo(InRow(0));
	Button(true);
	MoveTo(InRow(3));
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_EQ(Frames(), "0 0 3 4");
	// Of several that are chosen a click takes that one alone.
	ClickAt(InRow(1));
	HoldChord(ImGuiMod_Shift, true);
	ClickAt(InRow(3));
	HoldChord(ImGuiMod_Shift, false);
	ClickAt(InRow(2));
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_EQ(Frames(), "0 0 4");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(Frames(), "0 0 3 4");
	// The last frame takes the clip with it.
	ClickAt(InRow(0));
	HoldChord(ImGuiMod_Shift, true);
	ClickAt(InRow(3));
	HoldChord(ImGuiMod_Shift, false);
	Click("Details/##remove frames");
	Rest();
	CHECK(Clips().empty());
}

TEST_CASE_FIXTURE(ClipFixture, "Several frames are moved by any of them, and only when the mouse has left it")
{
	DragOver(0, 4);
	const auto choose = [&](int from, int to)
	{
		ClickAt(InRow(from));
		HoldChord(ImGuiMod_Shift, true);
		ClickAt(InRow(to));
		HoldChord(ImGuiMod_Shift, false);
	};
	const size_t steps = StepsDone();
	choose(0, 2);
	const ImVec2 at = InRow(2);
	Drag(at, {at.x + 6, at.y}); // The hand was not quite still.
	Rest();
	CHECK_EQ(Frames(), "0 1 2 3 4");
	CHECK_EQ(StepsDone(), steps);
	choose(0, 2);
	Drag(InRow(2), InRow(3));
	Rest();
	CHECK_EQ(Frames(), "3 0 1 2 4");
	Drag(InRow(1), InRow(0)); // They are still chosen.
	Rest();
	CHECK_EQ(Frames(), "0 1 2 3 4");
	// Shift goes on from where the held one lies now, and from what was duplicated.
	const auto extend = [&](int to)
	{
		HoldChord(ImGuiMod_Shift, true);
		ClickAt(InRow(to));
		HoldChord(ImGuiMod_Shift, false);
	};
	ClickAt(InRow(4));
	Drag(InRow(0), InRow(3));
	Rest();
	CHECK_EQ(Frames(), "1 2 3 0 4");
	extend(4);
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_EQ(Frames(), "1 2 3");
	ClickAt(InRow(0));
	Press(ImGuiMod_Ctrl | ImGuiKey_D);
	Rest();
	CHECK_EQ(Frames(), "1 1 2 3");
	extend(2);
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_EQ(Frames(), "1 3");
	extend(1); // Nothing is there to go on from: it is a click.
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_EQ(Frames(), "1");
}

TEST_CASE_FIXTURE(ClipFixture, "What was chosen or begun in one clip does not go on in another")
{
	// A drag during which Details shows something else, and nobody sees the button being released.
	MoveTo(OnSheet(0));
	Button(true);
	MoveTo(OnSheet(2));
	MoveTo(OnSheet(3));
	Shared().IsAssetInDetails = false;
	Rest();
	Button(false);
	Rest();
	Shared().IsAssetInDetails = true;
	Rest();
	CHECK(Clips().empty());

	// The speed does the same: what was not finished does not count, and is not shown as if it did.
	DragOver(0, 3);
	const float usual = Clips()[0].Rate;
	const auto pull = [&]
	{
		const ImVec2 at = Item("Details/##clip rate").Place.GetCenter();
		MoveTo(at);
		Button(true);
		MoveTo({at.x + 20, at.y});
		MoveTo({at.x + 40, at.y});
	};
	pull();
	Button(false);
	Rest();
	const float pulled = Clips()[0].Rate;
	REQUIRE_NE(pulled, usual);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	REQUIRE_EQ(Clips()[0].Rate, usual);
	pull();
	Shared().IsAssetInDetails = false;
	Rest();
	Button(false);
	Rest();
	Shared().IsAssetInDetails = true;
	Rest();
	CHECK_EQ(Clips()[0].Rate, usual);
	TypeInto("Details/##clip rate", std::to_string(pulled).c_str());
	Rest();
	CHECK_EQ(Clips()[0].Rate, doctest::Approx(pulled));

	// A clip that somebody else removes while a frame of it is held.
	const Json first = ToJson(Clips());
	DragOver(8, 11);
	MoveTo(InRow(1));
	Button(true);
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Sheet.Clips": )" + WriteJson(first) + "}}", {Id.ToText()}));
	Rest();
	Button(false);
	Rest();
	REQUIRE_EQ(Clips().size(), 1);
	CHECK_EQ(Frames(), "0 1 2 3");

	// Another picture with a clip of the same name.
	std::filesystem::copy_file(Folder / "Courtyard/Hero.png", Folder / "Courtyard/Other.png");
	Run("Asset.Refresh");
	const AssetId other = Editor->Assets().FindFile("Other.png")->Id;
	Run("Asset.Set",
		With(R"({"Asset": $1, "Values": {"Sheet.CellSize": [16, 16], "Sheet.Clips": )" + WriteJson(first) + "}}",
			{other.ToText()}));
	ClickAt(InRow(1));
	Id = other;
	Shared().SelectedAssets = {other};
	Rest();
	Click("Details/##remove frames");
	Rest();
	CHECK_EQ(Frames(), "0 1 2 3");
}

TEST_CASE_FIXTURE(ClipFixture, "A frame gets an event, which goes along with it")
{
	DragOver(0, 3);
	ClickAt(InRow(2));
	Click("Details/##frame event");
	Rest();
	Type("Step"); // The field has been waiting for it.
	Press(ImGuiKey_Enter);
	Rest();
	REQUIRE_EQ(Clips()[0].Events.size(), 1);
	CHECK(Clips()[0].Events[0] == SpriteClipEvent{2, "Step"});
	CHECK_FALSE(Has("##event name"));
	Drag(InRow(2), InRow(0));
	Rest();
	CHECK(Clips()[0].Events == std::vector<SpriteClipEvent>{{0, "Step"}});
	// Without a name there is none.
	Click("Details/##frame event");
	Rest();
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Press(ImGuiKey_Delete);
	Press(ImGuiKey_Enter);
	Rest();
	CHECK(Clips()[0].Events.empty());
	CHECK_EQ(Frames(), "2 0 1 3"); // Del was the field's.
}

TEST_CASE_FIXTURE(
	ClipFixture, "Of two events of a frame only the one that is shown changes, and several frames get the same")
{
	Run("Sheet.SetClip", With(R"({"Texture": $1, "Clip": {"Name": "Walk", "Frames": [0, 1, 2],
		"Events": [[1, "Left"], [1, "Dust"]]}})",
							 {Id.ToText()}));
	Rest();
	const auto confirm = [&]
	{
		Press(ImGuiKey_Enter);
		Rest();
	};
	const auto type = [&](const char* text)
	{
		Click("Details/##frame event");
		Rest();
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Press(ImGuiKey_Delete);
		Type(text);
		confirm();
	};
	using Events = std::vector<SpriteClipEvent>;
	ClickAt(InRow(1));
	type("Step");
	CHECK(Clips()[0].Events == Events{{1, "Step"}, {1, "Dust"}});
	// Of these only one has it.
	HoldChord(ImGuiMod_Ctrl, true);
	ClickAt(InRow(2));
	HoldChord(ImGuiMod_Ctrl, false);
	type("Step");
	CHECK(Clips()[0].Events == Events{{1, "Step"}, {1, "Dust"}, {2, "Step"}});
	type("Foot");
	CHECK(Clips()[0].Events == Events{{1, "Foot"}, {1, "Dust"}, {2, "Foot"}});
	// A frame does not get the same one twice, which scripts would be told twice.
	type("Dust");
	CHECK(Clips()[0].Events == Events{{1, "Dust"}, {2, "Dust"}});
	// What is shown is what they all get, also if it is not changed.
	HoldChord(ImGuiMod_Ctrl, true);
	ClickAt(InRow(0));
	HoldChord(ImGuiMod_Ctrl, false);
	Click("Details/##frame event");
	Rest();
	confirm();
	CHECK(Clips()[0].Events == Events{{0, "Dust"}, {1, "Dust"}, {2, "Dust"}});
	const size_t steps = StepsDone();
	Click("Details/##frame event");
	Rest();
	confirm();
	CHECK_EQ(StepsDone(), steps);
	// And it is taken from all of them, also from some of which only one has it.
	ClickAt(InRow(0));
	type("");
	CHECK(Clips()[0].Events == Events{{1, "Dust"}, {2, "Dust"}});
	HoldChord(ImGuiMod_Shift, true);
	ClickAt(InRow(2));
	HoldChord(ImGuiMod_Shift, false);
	type("");
	CHECK(Clips()[0].Events.empty());
}

TEST_CASE_FIXTURE(ClipFixture, "Name, speed and what comes after a clip")
{
	Create("Crate");
	DragOver(0, 3);
	DragOver(8, 11);
	Click("Details/Clip"); // The first one again.
	Rest();
	TypeInto("Details/##clip name", "Walk");
	Rest();
	CHECK_EQ(Clips()[0].Name, "Walk");
	TypeInto("Details/##clip rate", "24");
	Rest();
	CHECK_EQ(Clips()[0].Rate, 24);
	Click("Details/##clip loops");
	Rest();
	CHECK_FALSE(Clips()[0].Loops);
	Click("Details/##clip next");
	Rest();
	Click("Then Clip 2");
	Rest();
	CHECK_EQ(Clips()[0].Next, "Clip 2");
	// Who names another one follows it when it gets another name, and forgets it when it goes.
	ClickAt(OnSheet(9)); // Opens the clip that has it.
	Rest();
	TypeInto("Details/##clip name", "Run");
	Rest();
	CHECK_EQ(Clips()[1].Name, "Run");
	CHECK_EQ(Clips()[0].Next, "Run");
	Click("Details/##remove clip");
	Rest();
	REQUIRE_EQ(Clips().size(), 1);
	CHECK_EQ(Clips()[0].Next, "");
	CHECK_EQ(Tree(), "Crate");
}

TEST_CASE_FIXTURE(
	ClipFixture, "A picture with clips moves as soon as it is in the scene, and its clip is chosen from a list")
{
	const auto playing = [&]
	{
		std::string out;
		Editor->Scene().Each<SpriteAnimator>(
			[&](Entity, const SpriteAnimator& animator) { out += animator.Playing + " "; });
		return out;
	};
	Ui::PlaceAsset(Shared(), Id, {});
	CHECK_EQ(playing(), ""); // It has none yet.
	Rest();                  // Details goes to what was placed.
	Shared().SelectedAssets = {Id};
	Shared().IsAssetInDetails = true;
	Rest();
	DragOver(0, 3);
	DragOver(8, 11);
	Ui::PlaceAsset(Shared(), Id, {.Position = {3, 0, 0}});
	Shared().IsAssetInDetails = false;
	Rest();
	CHECK_EQ(playing(), "Clip ");

	const ImRect panel = ImGui::FindWindowByName(Ui::PanelName("Details").c_str())->Rect();
	Wheel(panel.GetCenter(), -100);
	const float y = PlaceOf("Details/Playing").y;
	std::optional<ImVec2> list;
	for (const Ui::ItemBook::Item& item : Book.Items())
		if (item.Window == "Details" && item.Label.ends_with("##value") && item.Place.Min.y < y && item.Place.Max.y > y)
			list = item.Place.GetCenter();
	REQUIRE(list);
	ClickAt(*list);
	Rest();
	CHECK(Has("Clip###choice Clip"));
	Click("Clip 2###choice Clip 2");
	Rest();
	CHECK_EQ(playing(), "Clip 2 ");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(playing(), "Clip ");
}

TEST_SUITE_END();
