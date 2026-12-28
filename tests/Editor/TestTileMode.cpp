#include "AutoTilePicture.h"
#include "Editor/Window/Tiles/TileTools.h"
#include "Editor/WindowFixture.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/Image.h"
#include "Engine/Render/SpriteComponents.h"

#include <format>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

constexpr int N = Tile::Nothing;
constexpr ImGuiKeyChord TilesMode = ImGuiMod_Shift | ImGuiKey_4;

// A project with a sheet of 4 x 2 tiles, seen straight from the front with a metre of 40 points, and the mode begun.
struct TileFixture : WindowFixture
{
	explicit TileFixture(bool isCut = true)
	{
		MakeProject();
		Image image(64, 32);
		for (uint32_t y = 0; y < image.Height; y++)
			for (uint32_t x = 0; x < image.Width; x++)
			{
				const uint8_t color[4] = {uint8_t(x * 4), uint8_t(y * 8), 90, 255};
				std::copy_n(color, 4, image.At(x, y));
			}
		REQUIRE(SavePng(Folder / "Courtyard/Ground.png", image).IsOk());
		Run("Asset.Refresh");
		if (isCut)
			Run("Asset.Set",
				With(
					R"({"Asset": $1, "Values": {"Sheet.CellSize": [16, 16], "Sheet.PixelsPerMeter": 16}})", {Sheet()}));
		LookFromTheFront();
		Press(TilesMode);
		Rest();
	}
	std::string Sheet() const { return Editor->Assets().FindFile("Ground.png")->Id.ToText(); }
	void LookFromTheFront()
	{
		ViewCamera& view = Editor->View();
		view.IsOrthographic = true;
		view.FieldOfView = 60;
		view.LookAt({0, 0, 10}, {0, 0, 0});
		Rest();
		view.Distance = Item("Viewport/picture").Place.GetHeight() / 40 / 2 / std::tan(glm::radians(30.0f));
		view.Position = {0, 0, view.Distance};
		Rest();
	}
	ViewPicture Seen() const
	{
		const ImRect place = Item("Viewport/picture").Place;
		return {Editor->View().Eye(Bounds()), {place.GetWidth(), place.GetHeight()}};
	}
	ImVec2 OnScreen(vec3 place) const
	{
		const std::optional<vec2> at = Seen().PointOf(place);
		REQUIRE(at);
		const ImRect picture = Item("Viewport/picture").Place;
		return {picture.Min.x + at->x, picture.Min.y + at->y};
	}
	ImVec2 CellAt(int x, int y) const { return OnScreen({float(x) + 0.5f, float(y) + 0.5f, 0}); }
	void ClickCell(int x, int y) { ClickAt(CellAt(x, y)); }

	Ui::TileTools& Tools() { return Shared().TilePainter(); }
	std::string AddMap(const char* name, const char* transform = "{}")
	{
		const std::string id =
			Run("Entity.Create", With(std::string(R"({"Name": ")") + name + R"(", "Components": {"Transform": )" +
										  transform + R"(, "TileMap": {"Texture": $1}}})",
									 {Sheet()}))
				.Find("Entity")
				->AsString();
		Shared().Select({});
		Rest();
		return id;
	}
	const TileMap& Map() { return *Editor->Scene().TryGet<TileMap>(Editor->Scene().Find(Tools().Map())); }
	int At(int x, int y) { return Map().At({x, y}); }
	int CountTiles()
	{
		int count = 0;
		if (Map().IsEmpty())
			return 0;
		const auto [first, last] = Map().Extent();
		for (int y = first.y; y <= last.y; y++)
			for (int x = first.x; x <= last.x; x++)
				count += At(x, y) != N;
		return count;
	}
	size_t StepsDone() const { return Editor->GetHistory().Position(); }
	void HoldChord(ImGuiKey mod, bool isDown)
	{
		Interface.MakeCurrent();
		ImGui::GetIO().AddKeyEvent(mod, isDown);
		Step();
	}
	// Chooses tiles in the panel, as cells of the sheet from its upper left corner.
	void Choose(ivec2 from, ivec2 to)
	{
		const ImRect sheet = Item("Tiles/sheet").Place;
		// It is as large as it fits in whole steps, in the middle and at the top.
		const float unit = SheetZoom, left = sheet.GetCenter().x - 32 * unit;
		const auto at = [&](ivec2 cell)
		{ return ImVec2(left + (float(cell.x) + 0.5f) * 16 * unit, sheet.Min.y + (float(cell.y) + 0.5f) * 16 * unit); };
		Drag(at(from), at(to));
	}
	float SheetZoom = 4;
};
// Another sheet: 3 x 3 tiles of grass with corners and edges, and as many of sand beside them. Then an empty column.
struct AutoTileFixture : TileFixture
{
	AutoTileFixture()
	{
		Image image(7 * 16, 3 * 16);
		const std::vector<uint8_t> looks = Tests::BlockLooks();
		for (uint32_t i = 0; i < 9; i++)
		{
			Tests::DrawAutoTile(image, uvec2(i % 3, i / 3) * 16u, 16, looks[i]);
			Tests::DrawAutoTile(
				image, uvec2(3 + i % 3, i / 3) * 16u, 16, looks[i], {.Fill = {200, 180, 120, 255}, .Uneven = 6});
		}
		REQUIRE(SavePng(Folder / "Courtyard/Beach.png", image).IsOk());
		Run("Asset.Refresh");
		Beach = Editor->Assets().FindFile("Beach.png")->Id;
		Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Sheet.CellSize": [16, 16], "Sheet.PixelsPerMeter": 16}})",
							 {Beach.ToText()}));
		Tools().SetSheet(Beach);
		Rest();
		const ImRect sheet = Item("Tiles/sheet").Place;
		Zoom = 1;
		for (const float step : {2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 8.0f})
			if (step <= std::min(sheet.GetWidth() / 112, sheet.GetHeight() / 48))
				Zoom = step;
	}
	ImVec2 OnSheet(vec2 cell) // 0.5, 0.5 is the center of the first tile. The picture is in the middle, at the top.
	{
		const ImRect sheet = Item("Tiles/sheet").Place;
		const float left = std::floor(sheet.GetCenter().x) - 56 * Zoom;
		return {left + cell.x * 16 * Zoom, sheet.Min.y + cell.y * 16 * Zoom};
	}
	void ChooseOnSheet(ivec2 from, ivec2 to) { Drag(OnSheet(vec2(from) + 0.5f), OnSheet(vec2(to) + 0.5f)); }
	void Make(ivec2 from, ivec2 to)
	{
		ChooseOnSheet(from, to);
		Click("Tiles/Auto Tile###make auto tile");
		Rest();
	}
	std::vector<AutoTile> AutoTiles() { return (*Editor->Assets().Load<Texture>(Beach))->Settings.Sheet.AutoTiles; }
	std::string AroundOf(int frame, size_t autoTile = 0)
	{
		const AutoTile shown = AutoTiles().at(autoTile);
		for (const AutoTileFrame& one : shown.Frames)
			if (one.Frame == frame)
				return one.Around;
		return "none";
	}
	std::string Rows(ivec2 low, ivec2 high) // The frames, from above.
	{
		std::string out;
		for (int y = high.y; y >= low.y; y--)
		{
			for (int x = low.x; x <= high.x; x++)
				out += (x > low.x ? " " : "") + (At(x, y) == N ? "." : std::to_string(At(x, y)));
			out += y > low.y ? "/" : "";
		}
		return out;
	}

	AssetId Beach;
	float Zoom = 1;
};
struct UncutFixture : TileFixture
{
	UncutFixture()
		: TileFixture(false)
	{
	}
};

} // namespace

TEST_SUITE_BEGIN("TileMode");

TEST_CASE_FIXTURE(TileFixture, "The mode is ready to paint at once: the first stroke makes the map")
{
	CHECK(Shared().ModeNow() == EditMode::Tiles);
	CHECK(Has("Tiles/sheet"));
	CHECK(Has("Viewport/Brush"));
	CHECK(Has("Viewport/Eraser"));
	CHECK_FALSE(Has("Viewport/Move"));
	CHECK_EQ(Tree(), "");
	CHECK_EQ(Tools().Sheet().ToText(), Sheet()); // The project has one, and nobody has to look for it.
	const size_t before = StepsDone();

	ClickCell(2, 1);
	CHECK_EQ(Tree(), "Tile Map");
	CHECK_EQ(Map().Texture.ToText(), Sheet());
	CHECK_EQ(At(2, 1), 0);
	CHECK_EQ(CountTiles(), 1);
	CHECK_EQ(StepsDone(), before + 1); // The map with its first tile.
	CHECK_EQ(Shared().Selected().size(), 1);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_EQ(Tree(), "");

	// The other modes are as they were.
	Press(ImGuiMod_Shift | ImGuiKey_1);
	Rest();
	CHECK_FALSE(Has("Tiles/sheet"));
	CHECK(Has("Viewport/Move"));
}

TEST_CASE_FIXTURE(TileFixture, "A stroke has no gaps and is one step, and Esc takes it back while it is painted")
{
	AddMap("Ground");
	const size_t before = StepsDone();
	Drag(CellAt(-4, 0), CellAt(5, 3));
	CHECK_EQ(CountTiles(), 10);
	for (int x = -4; x <= 5; x++)
	{
		bool isThere = false;
		for (int y = 0; y <= 3; y++)
			isThere |= At(x, y) == 0;
		CHECK(isThere);
	}
	CHECK_EQ(StepsDone(), before + 1);
	Drag(CellAt(-4, -2), CellAt(-1, -2));
	CHECK_EQ(CountTiles(), 14);
	CHECK_EQ(StepsDone(), before + 2); // Another stroke is another step.

	MoveTo(CellAt(0, -4));
	Button(true);
	MoveTo(CellAt(3, -4));
	CHECK_EQ(CountTiles(), 18);
	Press(ImGuiKey_Escape);
	CHECK_EQ(CountTiles(), 14);
	MoveTo(CellAt(5, -4));
	CHECK_EQ(CountTiles(), 14); // It is over, also while the button is still held.
	Button(false);
	CHECK_EQ(StepsDone(), before + 2);
	CHECK_EQ(Shared().Selected().size(), 0);

	// Something else ends it, as an agent may do: what is dragged next is a step of its own.
	MoveTo(CellAt(0, -4));
	Button(true);
	Step();
	Shared().Settings().Mode = EditMode::Selection;
	Step();
	Button(false);
	CHECK_EQ(StepsDone(), before + 3);
	Shared().Run("Entity.Create", *ReadJson(R"({"Name": "Other"})"), {.MergeKey = Shared().DragKey()});
	CHECK_EQ(StepsDone(), before + 4);
}

TEST_CASE_FIXTURE(TileFixture, "What is painted is taken away by the eraser, with Shift, or by Del")
{
	AddMap("Ground");
	Press(ImGuiKey_R);
	CHECK(Tools().Tool() == Ui::TileToolId::Rectangle);
	Drag(CellAt(-3, -3), CellAt(3, 2));
	CHECK_EQ(CountTiles(), 7 * 6);
	Press(ImGuiKey_E);
	CHECK(Tools().Tool() == Ui::TileToolId::Eraser);
	Drag(CellAt(-3, 0), CellAt(3, 0));
	CHECK_EQ(CountTiles(), 7 * 5);

	Press(ImGuiKey_B);
	HoldChord(ImGuiMod_Shift, true);
	ClickCell(0, 1);
	HoldChord(ImGuiMod_Shift, false);
	CHECK_EQ(At(0, 1), N);
	CHECK_EQ(CountTiles(), 7 * 5 - 1);

	// The map is what is selected, but Del is about the tile under the pointer.
	Shared().Select({Tools().Map()});
	MoveTo(CellAt(1, 1));
	Press(ImGuiKey_Delete);
	CHECK_EQ(Tree(), "Ground");
	CHECK_EQ(At(1, 1), N);
	CHECK_EQ(CountTiles(), 7 * 5 - 2);

	Press(ImGuiKey_R);
	HoldChord(ImGuiMod_Shift, true);
	Drag(CellAt(-5, -5), CellAt(5, 5));
	HoldChord(ImGuiMod_Shift, false);
	CHECK(Map().IsEmpty());
	// Where nothing is there is nothing to erase, and no map is made for it.
	Run("Entity.Delete", With(R"({"Entities": [$1]})", {Tools().Map().ToText()}));
	const size_t steps = StepsDone();
	Press(ImGuiKey_E);
	ClickCell(0, 0);
	CHECK_EQ(Tree(), "");
	CHECK_EQ(StepsDone(), steps);
}

TEST_CASE_FIXTURE(TileFixture, "Several tiles are chosen in the sheet and painted as they lie there")
{
	AddMap("Ground");
	Choose({1, 0}, {2, 1});
	CHECK(Tools().Brush().Size == ivec2(2, 2));
	CHECK(Tools().Brush().Tiles == std::vector<int>{5, 6, 1, 2}); // The lower row first.
	ClickCell(0, 0);
	CHECK_EQ(At(0, 0), 5);
	CHECK_EQ(At(1, 0), 6);
	CHECK_EQ(At(0, 1), 1);
	CHECK_EQ(At(1, 1), 2);
	CHECK_EQ(CountTiles(), 4);

	// A rectangle is filled with the pattern, from its corner on.
	Press(ImGuiKey_R);
	Drag(CellAt(6, 3), CellAt(4, 1));
	CHECK_EQ(At(4, 1), 5);
	CHECK_EQ(At(5, 1), 6);
	CHECK_EQ(At(6, 1), 5);
	CHECK_EQ(At(6, 2), 1);
	CHECK_EQ(At(6, 3), 5);
	CHECK_EQ(CountTiles(), 4 + 9);

	// One tile again, which leaves the eraser as well.
	Press(ImGuiKey_E);
	Choose({3, 1}, {3, 1});
	CHECK(Tools().Tool() == Ui::TileToolId::Brush);
	CHECK(Tools().Brush() == TileBrush{.Size = ivec2(1), .Tiles = {7}});
}

TEST_CASE_FIXTURE(TileFixture, "Tiles are flipped and turned by keys and by the buttons of the panel")
{
	AddMap("Ground");
	MoveTo(CellAt(0, 0));
	Press(ImGuiKey_X);
	CHECK(Tools().Brush().Tiles == std::vector<int>{Tile{0, true, false, false}.Pack()});
	ClickCell(0, 0);
	CHECK_EQ(At(0, 0), (Tile{0, true, false, false}.Pack()));
	Press(ImGuiKey_X);
	Click("Tiles/##flip y");
	ClickCell(1, 0);
	CHECK_EQ(At(1, 0), (Tile{0, false, true, false}.Pack()));
	Click("Tiles/##flip y");
	Press(ImGuiKey_Z);
	ClickCell(2, 0);
	CHECK_EQ(At(2, 0), (Tile{0, false, false, true}.Pack()));
	Press(ImGuiMod_Shift | ImGuiKey_Z);
	CHECK(Tools().Brush() == TileBrush());
	CHECK_EQ(CountTiles(), 3);
}

TEST_CASE_FIXTURE(TileFixture, "Tiles are taken from the map with Ctrl, and painted elsewhere")
{
	const std::string map = AddMap("Ground");
	Run("TileMap.Write",
		With(R"({"Entity": $1, "At": [0, 1], "Rows": ["ab.", ".c."], "Legend": {"a": 1, "b": 2, "c": 3}})", {map}));
	Press(ImGuiKey_R);
	HoldChord(ImGuiMod_Ctrl, true);
	Drag(CellAt(-2, -2), CellAt(4, 3));
	HoldChord(ImGuiMod_Ctrl, false);
	CHECK(Tools().Brush() == TileBrush{.Size = {2, 2}, .Tiles = {N, 3, 1, 2}});
	CHECK(Tools().Tool() == Ui::TileToolId::Rectangle); // It was only taken in between.
	Press(ImGuiKey_B);
	ClickCell(1, 1); // What is empty in the brush leaves what is there.
	CHECK_EQ(At(1, 1), 2);
	CHECK_EQ(At(2, 1), 3);
	CHECK_EQ(At(1, 2), 1);
	CHECK_EQ(At(2, 2), 2);

	Press(ImGuiKey_I);
	ClickCell(1, 0);
	CHECK(Tools().Brush() == TileBrush{.Size = {1, 1}, .Tiles = {3}});
	CHECK(Tools().Tool() == Ui::TileToolId::Brush);
	Press(ImGuiKey_I);
	ClickCell(-4, -4);
	CHECK(Tools().Tool() == Ui::TileToolId::Eraser); // To paint with nothing.
	CHECK(Tools().Brush() == TileBrush{.Size = {1, 1}, .Tiles = {3}});
}

TEST_CASE_FIXTURE(TileFixture, "What was typed before a stroke is a step of its own")
{
	const std::string map = AddMap("Ground");
	Run("Selection.Set", With(R"({"Entities": [$1]})", {map}));
	Rest();
	Choose({1, 0}, {1, 0});
	std::optional<ImVec2> field;
	for (const Ui::ItemBook::Item& item : Book.Items())
		if (!field && item.Window == "Details" && item.Label == "##z")
			field = item.Place.GetCenter();
	REQUIRE(field);
	const size_t before = StepsDone();
	ClickAt(*field);
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("-1"); // Farther away, which nobody sees who looks from the front without a perspective.
	Drag(CellAt(-2, 0), CellAt(2, 0));
	CHECK_EQ(StepsDone(), before + 2);
	CHECK_EQ(CountTiles(), 5);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_EQ(CountTiles(), 0);
	const World& world = Editor->Scene();
	CHECK_EQ(world.TryGet<Transform>(world.Find(*EntityId::Parse(map)))->Position.z, -1);
}

TEST_CASE_FIXTURE(TileFixture, "An area is filled up to the tiles around it, and an open one is not")
{
	const std::string map = AddMap("Ground");
	Run("TileMap.Fill", With(R"({"Entity": $1, "From": [-3, -2], "To": [3, 2], "Frame": 1})", {map}));
	Run("TileMap.Fill", With(R"({"Entity": $1, "From": [-2, -1], "To": [2, 1], "Frame": -1})", {map}));
	Press(ImGuiKey_G);
	CHECK(Tools().Tool() == Ui::TileToolId::Fill);
	CHECK(Shared().Settings().Overlays.Handles); // The key is not what it is in another mode.
	const size_t before = StepsDone();
	ClickCell(0, 0);
	CHECK_EQ(CountTiles(), 7 * 5);
	CHECK_EQ(At(2, 1), 0);
	CHECK_EQ(At(3, 1), 1);
	CHECK_EQ(StepsDone(), before + 1);
	// What is dragged next, a number in the Details for one, is a step of its own.
	Shared().Run("Entity.Rename", *ReadJson(With(R"({"Entity": $1, "Name": "Floor"})", {map})),
		{.MergeKey = Shared().DragKey()});
	CHECK_EQ(StepsDone(), before + 2);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_EQ(CountTiles(), 7 * 5);
	ClickCell(6, 0);
	CHECK_EQ(StepsDone(), before + 1);
	CHECK_EQ(Shared().LastRemark.Text,
		"The empty cells around 6, 0 are not enclosed by tiles: they continue past the map's edge");

	Choose({2, 0}, {3, 0});
	Press(ImGuiKey_G);
	ClickCell(-1, 0);
	CHECK_EQ(At(-1, 0), 2);
	CHECK_EQ(At(0, 0), 3);
	CHECK_EQ(At(1, 1), 2);
	CHECK_EQ(CountTiles(), 7 * 5);
}

TEST_CASE_FIXTURE(TileFixture, "Which map is painted is the selected one or the last one")
{
	const std::string ground = AddMap("Ground"), front = AddMap("Front");
	CHECK_EQ(Tools().Map().ToText(), ground); // The first, before any was used.
	Shared().Select({*EntityId::Parse(front)});
	Step();
	ClickCell(0, 0);
	CHECK_EQ(Get<TileMap>(front).At({0, 0}), 0);
	CHECK(Get<TileMap>(ground).IsEmpty());
	Shared().Select({});
	Step();
	ClickCell(1, 0);
	CHECK_EQ(Get<TileMap>(front).At({1, 0}), 0);

	Shared().Select({*EntityId::Parse(ground)});
	Step();
	CHECK_EQ(Tools().Map().ToText(), ground);
}

TEST_CASE_FIXTURE(TileFixture, "Layers are chosen, added, hidden and put into another order in their list")
{
	CHECK_FALSE(Has("Tiles/layer Ground"));
	const std::string ground = AddMap("Ground"), front = AddMap("Front");
	Rest();
	const auto layerOf = [&](const std::string& map) { return Get<TileMap>(map).Layer; };
	const auto placeOf = [&](const char* name) { return Item(std::format("Tiles/layer {}", name)).Place.GetCenter(); };
	CHECK_LT(placeOf("Front").y, placeOf("Ground").y); // What covers the other is above it.
	Click("Tiles/layer Ground");
	Rest();
	CHECK_EQ(Tools().Map().ToText(), ground);
	ClickCell(0, 0);
	CHECK_EQ(Get<TileMap>(ground).At({0, 0}), 0);

	// A new one lies above all others and is the next to be painted.
	const size_t before = StepsDone();
	Click("Tiles/##add layer");
	Rest();
	CHECK_EQ(Tree(), "Ground Front Tile Map");
	CHECK_EQ(StepsDone(), before + 1);
	const std::string added = Tools().Map().ToText();
	CHECK_EQ(layerOf(added), 1);
	CHECK_EQ(Get<TileMap>(added).Texture.ToText(), Sheet());
	ClickCell(3, 0);
	CHECK_EQ(Get<TileMap>(added).At({3, 0}), 0);
	CHECK(Get<TileMap>(front).IsEmpty());

	// The lowest one goes to the top with one drag, which is one step.
	Drag(placeOf("Ground"), {placeOf("Tile Map").x, placeOf("Tile Map").y - 4});
	Rest();
	CHECK_EQ(layerOf(ground), 2);
	CHECK_EQ(layerOf(front), 0);
	CHECK_EQ(StepsDone(), before + 3);
	CHECK_LT(placeOf("Ground").y, placeOf("Tile Map").y);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(layerOf(ground), 0);
	// Esc leaves everything as it is.
	MoveTo(placeOf("Ground"));
	Button(true);
	MoveTo(placeOf("Tile Map"));
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_EQ(layerOf(ground), 0);

	// Nobody paints on what cannot be seen.
	Click("Tiles/seen Ground");
	Rest();
	CHECK_FALSE(Get<TileMap>(ground).IsVisible);
	Click("Tiles/layer Ground");
	const size_t hidden = StepsDone();
	ClickCell(5, 0);
	CHECK_EQ(StepsDone(), hidden);
	CHECK_EQ(Shared().LastRemark.Text, "\"Ground\" is hidden");
	Click("Tiles/seen Ground");
	Rest();
	CHECK(Get<TileMap>(ground).IsVisible);
	ClickCell(5, 0);
	CHECK_EQ(Get<TileMap>(ground).At({5, 0}), 0);

	Click("Tiles/layer Front", 1);
	Rest();
	Click("Remove");
	Rest();
	CHECK_EQ(Tree(), "Ground Tile Map");
}

TEST_CASE_FIXTURE(TileFixture, "In a prefab that is a tile map another layer goes below it, so that it can be saved")
{
	const std::string room = AddMap("Room", R"({"Position": [2, 1, 0]})");
	Run("Prefab.Create", With(R"({"Entity": $1, "Path": "Room.prefab"})", {room}));
	Run("Scene.Open", R"({"Path": "Room.prefab", "DiscardChanges": true})");
	Rest();
	CHECK_EQ(Tree(), "Room");
	Click("Tiles/layer Room");
	Click("Tiles/##add layer");
	Rest();
	CHECK_EQ(Tree(), "Room(Tile Map)");
	const std::string added = Tools().Map().ToText();
	CHECK_EQ(Get<TileMap>(added).Layer, 1);
	CHECK_EQ(Get<Transform>(added).Position, vec3(0)); // Exactly over the first one.
	Run("Scene.Save");
	// Its menu neither puts another one beside the top, nor takes all the others away with it.
	for (const char* entry : {"Duplicate", "Remove"})
	{
		Click("Tiles/layer Room", 1);
		Rest();
		Click(entry);
		Press(ImGuiKey_Escape);
		Rest();
		CHECK_EQ(Tree(), "Room(Tile Map)");
	}
	Click("Tiles/layer Tile Map");
	Rest();
	// Above the highest one there is there is none.
	Run("Component.Set",
		With(R"({"Entities": [$1], "Component": "TileMap", "Values": {"Layer": 2147483647}})", {added}));
	Rest();
	Click("Tiles/##add layer");
	Rest();
	CHECK_EQ(Get<TileMap>(Tools().Map().ToText()).Layer, 32767);
}

TEST_CASE_FIXTURE(TileFixture, "A layer is added over all others, also where they have to give way to it")
{
	const std::string house =
		Run("Entity.Create", R"({"Name": "House", "Components": {"Transform": {}}})").Find("Entity")->AsString();
	const std::string floor = AddMap("Floor"), roof = AddMap("Roof");
	Run("Entity.Reparent", With(R"({"Entities": [$1], "Parent": $2})", {floor, house}));
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "TileMap", "Values": {"Layer": 32767}})", {roof}));
	Rest();
	CHECK_EQ(Tree(), "House(Floor) Roof");
	Click("Tiles/layer Floor");
	const size_t steps = StepsDone();
	Click("Tiles/##add layer");
	Rest();
	CHECK_EQ(Tree(), "House(Floor Tile Map) Roof"); // Before the roof, which would cover it in the same Layer.
	CHECK_EQ(Get<TileMap>(Tools().Map().ToText()).Layer, 32767);
	CHECK_EQ(Get<TileMap>(roof).Layer, 32766);
	CHECK_EQ(Get<TileMap>(floor).Layer, 0);
	CHECK_EQ(StepsDone(), steps + 1);
	Run("Edit.Undo");
	CHECK_EQ(Tree(), "House(Floor) Roof");
	CHECK_EQ(Get<TileMap>(roof).Layer, 32767);
}

TEST_CASE_FIXTURE(TileFixture, "The mouse goes over a frame that is larger than what is left of the picture")
{
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Sheet.Frames": [{"At": [0, 0], "Size": [16, 16]},
		{"At": [48, 0], "Size": [32, 32]}]}})",
						 {Sheet()}));
	Rest();
	const ImRect sheet = Item("Tiles/sheet").Place;
	for (float y = 0.5f; y < 32; y += 8)
		for (float x = 0.5f; x < 64; x += 8)
			MoveTo({sheet.GetCenter().x + (x - 32) * SheetZoom, sheet.Min.y + y * SheetZoom});
	CHECK(Has("Tiles/sheet"));
}

TEST_CASE_FIXTURE(TileFixture, "A map is painted where it stands, whichever way it lies and however it is looked at")
{
	AddMap("Slope", R"({"Position": [1, 2, -3], "Rotation": [0.13, 0.26, 0.04, 0.95], "Scale": [2, 0.5, 1]})");
	const mat4 place = WorldMatrix(Editor->Scene(), Editor->Scene().Find(Tools().Map()));
	const auto middleOf = [&](int x, int y) { return vec3(place * vec4(float(x) + 0.5f, float(y) + 0.5f, 0, 1)); };
	ViewCamera& view = Editor->View();
	view.IsOrthographic = false;
	view.LookAt({2, 5, 9}, {2, 2, -3});
	Rest();
	ClickAt(OnScreen(middleOf(1, -2)));
	ClickAt(OnScreen(middleOf(-2, 3)));
	CHECK_EQ(At(1, -2), 0);
	CHECK_EQ(At(-2, 3), 0);
	CHECK_EQ(CountTiles(), 2);
	// Away from it there is nothing to be painted.
	view.LookAt({2, 2, 20}, {2, 4, 60});
	Rest();
	const size_t before = StepsDone();
	const ImRect picture = Item("Viewport/picture").Place;
	ClickAt(picture.GetCenter());
	CHECK_EQ(StepsDone(), before);
}

TEST_CASE_FIXTURE(UncutFixture, "A picture is cut into tiles in the panel, each a metre wide")
{
	const auto settings = [&]() -> const SpriteSheet&
	{ return (*Editor->Assets().Load<Texture>(*AssetId::Parse(Sheet())))->Settings.Sheet; };
	CHECK_FALSE(Tools().Sheet()); // It may be anything.
	Tools().SetSheet(*AssetId::Parse(Sheet()));
	Rest();
	const auto type = [&](const char* row, const char* value)
	{
		DoubleClick(row);
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(value);
		Press(ImGuiKey_Enter);
		Rest();
	};
	type("Tiles/Tile Width", "16");
	CHECK(settings().CellSize == vec2(16, 16)); // Most are square.
	CHECK_EQ(settings().PixelsPerMeter, 16);
	type("Tiles/Tile Height", "8");
	CHECK(settings().CellSize == vec2(16, 8));
	CHECK_EQ(settings().PixelsPerMeter, 16);
	type("Tiles/Tile Width", "32");
	CHECK_EQ(settings().PixelsPerMeter, 16); // Who has cut it knows how large it is to be.
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(settings().CellSize == vec2(16, 8));
	ClickAt(OnScreen({0.5f, 0.25f, 0}));
	CHECK_EQ(At(0, 0), 0);
}

TEST_CASE_FIXTURE(TileFixture, "The panel stands where that of the Modelling Mode does, also in a layout without it")
{
	const ImRect tiles = Item("Tiles/sheet").Place, picture = Item("Viewport/picture").Place;
	CHECK_LT(tiles.Max.x, picture.Min.x);
	Press(ImGuiMod_Shift | ImGuiKey_5);
	Rest();
	CHECK_FALSE(Has("Tiles/sheet"));
	CHECK_EQ(Item("Viewport/picture").Place.Min.x, picture.Min.x);

	// As the file of a layout is from before there was such a panel.
	Window->KeepLayout();
	std::string layout = Editor->UserPreferences().Layout;
	const size_t at = layout.find("[Window][Tiles]");
	REQUIRE(at != std::string::npos);
	layout.erase(at, layout.find("\n\n", at) + 2 - at);
	Editor->UserPreferences().Layout = layout;
	Editor->UserPreferences().Mode = EditMode::Tiles;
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
	REQUIRE(book.Find("Tiles/sheet"));
	CHECK_EQ(book.Find("Viewport/picture")->Place.Min.x, picture.Min.x);
	CHECK_EQ(book.Find("Tiles/sheet")->Place.Min.x, tiles.Min.x);
}

TEST_CASE_FIXTURE(AutoTileFixture, "An auto tile is made by a drag and a click, and every tool paints with it")
{
	CHECK_FALSE(Has("Tiles/##edit auto tile"));
	const size_t before = StepsDone();
	Make({0, 0}, {2, 2});
	REQUIRE_EQ(AutoTiles().size(), 1);
	CHECK_EQ(StepsDone(), before + 1);
	CHECK_EQ(AutoTiles()[0].Name, "Auto Tile");
	CHECK_EQ(AroundOf(0), "... .## .##");
	CHECK_EQ(AroundOf(8), "### ### ###");      // Its number in a sheet of seven columns.
	CHECK(Has("Tiles/auto tile Auto Tile"));   // In the strip.
	CHECK_EQ(Tools().AutoTile(), "Auto Tile"); // It is in the hand.
	CHECK_FALSE(Tools().EditsAutoTile());

	AddMap("Ground");
	Run("Component.Set", With(R"({"Entities": [$1], "Component": "TileMap", "Values": {"Texture": $2}})",
							 {Tools().Map().ToText(), Beach.ToText()}));
	Rest();
	const size_t steps = StepsDone();
	Drag(CellAt(0, 0), CellAt(2, 0));
	Drag(CellAt(0, 1), CellAt(2, 1));
	CHECK_EQ(StepsDone(), steps + 2);
	Press(ImGuiKey_R);
	Drag(CellAt(0, 2), CellAt(2, 2));
	CHECK_EQ(Rows({0, 0}, {2, 2}), "0 1 2/7 8 9/14 15 16");
	Drag(CellAt(3, 0), CellAt(3, 2));
	CHECK_EQ(Rows({0, 0}, {3, 2}), "0 1 1 2/7 8 8 9/14 15 15 16");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_EQ(Rows({0, 0}, {3, 2}), "0 1 2 ./7 8 9 ./14 15 16 .");
	// The eraser, Shift and Del leave edges behind as well.
	HoldChord(ImGuiMod_Shift, true);
	Drag(CellAt(2, 0), CellAt(2, 2));
	HoldChord(ImGuiMod_Shift, false);
	CHECK_EQ(Rows({0, 0}, {2, 2}), "0 2 ./7 9 ./14 16 .");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	// All of it is one area, whichever tiles are in it.
	Press(ImGuiKey_G);
	HoldChord(ImGuiMod_Shift, true);
	ClickCell(1, 1);
	HoldChord(ImGuiMod_Shift, false);
	CHECK(Map().IsEmpty());
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);

	// The picker takes the auto tile from one cell, and tiles as they are from several.
	ChooseOnSheet({3, 1}, {3, 1});
	CHECK_EQ(Tools().AutoTile(), "");
	CHECK_EQ(Tools().Brush().At({0, 0}), 10);
	HoldChord(ImGuiMod_Ctrl, true);
	ClickCell(1, 2);
	CHECK_EQ(Tools().AutoTile(), "Auto Tile");
	Drag(CellAt(0, 2), CellAt(1, 2));
	HoldChord(ImGuiMod_Ctrl, false);
	CHECK_EQ(Tools().AutoTile(), "");
	CHECK(Tools().Brush().Tiles == std::vector<int>{0, 1});
	Click("Tiles/auto tile Auto Tile");
	CHECK_EQ(Tools().AutoTile(), "Auto Tile");
}

TEST_CASE_FIXTURE(AutoTileFixture, "Where the tiles of an auto tile go on is marked over the sheet")
{
	Make({0, 0}, {2, 2});
	Click("Tiles/##edit auto tile");
	Rest();
	CHECK(Tools().EditsAutoTile());
	const size_t before = StepsDone();
	// One drag over the upper marks of three tiles is one step.
	Drag(OnSheet({0.5f, 0.15f}), OnSheet({2.5f, 0.15f}));
	CHECK_EQ(StepsDone(), before + 1);
	CHECK_EQ(AroundOf(0), ".## .## .##"); // Its upper right corner was on the way.
	CHECK_EQ(AroundOf(1), "### ### ###");
	CHECK_EQ(AroundOf(2), "##. ##. ##.");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Rest();
	CHECK_EQ(AroundOf(1), "... ### ###");
	ClickAt(OnSheet({1.15f, 1.15f})); // The upper left corner of the center.
	Rest();
	CHECK_EQ(AroundOf(8), ".## ### ###");
	ClickAt(OnSheet({1.15f, 1.15f}));
	Rest();
	CHECK_EQ(AroundOf(8), "### ### ###");

	// Esc leaves everything as it was.
	const size_t steps = StepsDone();
	MoveTo(OnSheet({1.5f, 1.15f}));
	Button(true);
	MoveTo(OnSheet({2.5f, 1.15f}));
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_EQ(StepsDone(), steps);
	CHECK_EQ(AroundOf(8), "### ### ###");

	// Tiles that are not in it are added by a click or a drag, and Shift takes them out.
	ClickAt(OnSheet({4.5f, 1.5f}));
	Rest();
	CHECK_EQ(AutoTiles()[0].Frames.size(), 10);
	CHECK_NE(AroundOf(11), "none");
	HoldChord(ImGuiMod_Shift, true);
	Drag(OnSheet({4.5f, 1.5f}), OnSheet({2.5f, 1.5f}));
	HoldChord(ImGuiMod_Shift, false);
	Rest();
	CHECK_EQ(AroundOf(11), "none");
	CHECK_EQ(AroundOf(9), "none");
	CHECK_EQ(AutoTiles()[0].Frames.size(), 8);
	// Or Del, those that were clicked in their centers.
	ClickAt(OnSheet({0.5f, 0.5f}));
	HoldChord(ImGuiMod_Ctrl, true);
	ClickAt(OnSheet({1.5f, 0.5f}));
	HoldChord(ImGuiMod_Ctrl, false);
	MoveTo(OnSheet({6.5f, 1.5f}));
	Press(ImGuiKey_Delete);
	Rest();
	CHECK_EQ(AutoTiles()[0].Frames.size(), 6);
	CHECK_EQ(AroundOf(0), "none");
	CHECK_EQ(Tree(), "");

	Click("Tiles/##edit auto tile");
	Rest();
	CHECK_FALSE(Tools().EditsAutoTile());
	ChooseOnSheet({1, 1}, {1, 1}); // Tiles are chosen again.
	CHECK_EQ(Tools().Brush().At({0, 0}), 8);
}

TEST_CASE_FIXTURE(AutoTileFixture, "Auto tiles are named, joined and removed in the panel")
{
	Make({0, 0}, {2, 2});
	Make({3, 0}, {5, 2});
	REQUIRE_EQ(AutoTiles().size(), 2);
	CHECK_EQ(Tools().AutoTile(), "Auto Tile 2");
	Click("Tiles/##edit auto tile");
	Rest();
	const auto type = [&](const char* row, const char* text)
	{
		DoubleClick(row);
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(text);
		Press(ImGuiKey_Enter);
		Rest();
	};
	type("Tiles/###Name", "Auto Tile"); // There is one.
	CHECK_EQ(AutoTiles()[1].Name, "Auto Tile 2");
	type("Tiles/###Name", "Sand");
	CHECK_EQ(AutoTiles()[1].Name, "Sand");
	CHECK_EQ(Tools().AutoTile(), "Sand");
	Click("Tiles/###Joins Auto Tile");
	Rest();
	CHECK(AutoTiles()[1].JoinsWith == std::vector<std::string>{"Auto Tile"});
	ClickAt(OnSheet({4.5f, 1.5f}));
	type("Tiles/###Weight", "3");
	CHECK_EQ(AutoTiles()[1].Frames[4].Weight, 3);
	CHECK_EQ(AutoTiles()[1].Frames[0].Weight, 1);

	// The other one is renamed and removed, and what this one says about it goes along.
	Click("Tiles/auto tile Auto Tile");
	Rest();
	CHECK(Tools().EditsAutoTile());
	type("Tiles/###Name", "Grass");
	CHECK(AutoTiles()[1].JoinsWith == std::vector<std::string>{"Grass"});
	Click("Tiles/auto tile Grass", 1);
	Rest();
	Click("Remove");
	Rest();
	REQUIRE_EQ(AutoTiles().size(), 1);
	CHECK_EQ(AutoTiles()[0].Name, "Sand");
	CHECK(AutoTiles()[0].JoinsWith.empty());
	CHECK_EQ(Tools().AutoTile(), "");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_EQ(AutoTiles().size(), 2);
	// A sheet that has some is ready to be painted with the first of them.
	Tools().SetSheet({});
	Rest();
	CHECK_EQ(Tools().AutoTile(), "");
	Tools().SetSheet(Beach);
	Rest();
	CHECK_EQ(Tools().AutoTile(), "Grass");
}

TEST_CASE_FIXTURE(AutoTileFixture, "What is typed for an auto tile stays with it when something else is clicked")
{
	std::filesystem::copy_file(Folder / "Courtyard/Beach.png", Folder / "Courtyard/Coast.png");
	Run("Asset.Refresh");
	const AssetId coast = Editor->Assets().FindFile("Coast.png")->Id;
	const auto namesOf = [&](AssetId texture)
	{
		std::string out;
		const auto loaded = *Editor->Assets().Load<Texture>(texture);
		for (const AutoTile& tile : loaded->Settings.Sheet.AutoTiles)
			out += tile.Name + " ";
		return out;
	};
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Sheet.CellSize": [16, 16]}})", {coast.ToText()}));
	Run("Sheet.AddAutoTile", With(R"({"Texture": $1, "Name": "Auto Tile", "Frames": [0, 1, 2]})", {coast.ToText()}));
	Run("Sheet.AddAutoTile", With(R"({"Texture": $1, "Name": "Auto Tile", "Frames": [0, 1, 2]})", {Beach.ToText()}));
	Run("Sheet.AddAutoTile", With(R"({"Texture": $1, "Name": "Path", "Frames": [3, 4, 5]})", {Beach.ToText()}));
	for (const auto& [name, texture] : {std::pair("Island", Beach), std::pair("Shore", coast)})
		Run("Component.Set", With(R"({"Entities": [$1], "Component": "TileMap", "Values": {"Texture": $2}})",
								 {AddMap(name), texture.ToText()}));
	Rest();
	Click("Tiles/layer Island");
	Rest();
	Click("Tiles/auto tile Auto Tile");
	Click("Tiles/##edit auto tile");
	Rest();
	const auto type = [&](const char* text) // Without Enter.
	{
		DoubleClick("Tiles/###Name");
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(text);
	};
	type("Grass");
	Click("Tiles/layer Shore");
	Rest();
	CHECK_EQ(namesOf(Beach), "Grass Path ");
	CHECK_EQ(namesOf(coast), "Auto Tile ");
	CHECK_EQ(Tools().AutoTile(), "Auto Tile");

	Click("Tiles/layer Island");
	Rest();
	CHECK_EQ(Tools().AutoTile(), "Grass");
	type("Meadow");
	Click("Tiles/auto tile Path", 1); // Its menu.
	Rest();
	CHECK_EQ(namesOf(Beach), "Meadow Path ");
	CHECK_EQ(Tools().AutoTile(), "Path");
}

TEST_CASE_FIXTURE(TileFixture, "While a game is played nothing is painted")
{
	AddMap("Ground");
	Run("Play.Start");
	Rest();
	CHECK_FALSE(Tools().IsInUse());
	CHECK_FALSE(Has("Viewport/Brush"));
	ClickCell(0, 0);
	Run("Play.Stop");
	Rest();
	CHECK(Map().IsEmpty());
	ClickCell(0, 0);
	CHECK_EQ(CountTiles(), 1);
}

TEST_SUITE_END();
