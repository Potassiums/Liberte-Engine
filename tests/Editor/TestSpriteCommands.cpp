#include "AutoTilePicture.h"
#include "Editor/SessionFixture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Image.h"
#include "Engine/Render/Components.h"
#include "Engine/Render/SpriteComponents.h"
#include "TemporaryFolder.h"

using namespace Engine;
using namespace Engine::Editor;

namespace
{

// A project with one picture in it.
struct SpriteFixture : SessionFixture
{
	SpriteFixture()
	{
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder / "Game")}})));
		// Two figures and, below them, a flat one. In the first is a hole.
		AddPicture("Sheet.png", {
									"####  ##        ",
									"#  #  ##        ",
									"#  #  ##        ",
									"####  ##        ",
									"                ",
									"                ",
									"  ##########    ",
									"  ##########    ",
								});
	}
	// Returns its id.
	std::string AddPicture(const char* name, const std::vector<std::string>& rows)
	{
		Image image(static_cast<uint32_t>(rows[0].size()), static_cast<uint32_t>(rows.size()));
		for (uint32_t y = 0; y < image.Height; y++)
			for (uint32_t x = 0; x < image.Width; x++)
				if (rows[y][x] == '#')
					std::fill_n(image.At(x, y), 4, uint8_t(255));
		REQUIRE(SavePng(Folder / "Game" / name, image).IsOk());
		Run("Asset.Refresh");
		return Editor->Assets().FindFile(name)->Id.ToText();
	}
	std::string Sheet() const { return Editor->Assets().FindFile("Sheet.png")->Id.ToText(); }
	std::string Place(const char* component, const std::string& fields, const std::string& position = "[0, 0, 0]")
	{
		return Run("Entity.Create", R"({"Name": "Flat", "Components": {"Transform": {"Position": )" + position +
										R"(}, ")" + component + "\": " + With(fields, {Sheet()}) + "}}")
			.Find("Entity")
			->AsString();
	}
	std::string Rows(const std::string& map, std::string_view more = "")
	{
		std::string out;
		const Json read = Run("TileMap.Read", With("{\"Entity\": $1" + std::string(more) + "}", {map}));
		for (const Json& row : read.Find("Rows")->AsArray())
			out += (out.empty() ? "" : "/") + row.AsString();
		return out;
	}
	int64_t Changed(const char* command, const std::string& map, const char* arguments)
	{
		return Run(command, With("{\"Entity\": $1, " + std::string(arguments) + "}", {map}))
			.Find("Changed")
			->AsInteger();
	}
	std::string Pick(const char* at) // "Flat" or "nothing", in a picture with 100 pixels to the metre.
	{
		const Json hit = Run("View.Pick", R"({"Width": 400, "Height": 400, "At": )" + std::string(at) + "}");
		return hit.Find("Entity")->IsNull() ? "nothing" : hit.Find("Name")->AsString();
	}

	Tests::TemporaryFolder Folder;
};

} // namespace

TEST_SUITE_BEGIN("SpriteCommands");

TEST_CASE_FIXTURE(SpriteFixture, "A level is written as a text, read again and taken back")
{
	Run("Asset.Set",
		With(R"({"Asset": $1, "Values": {"Sheet.CellSize": [4, 4], "Sheet.PixelsPerMeter": 8}})", {Sheet()}));
	const std::string map = Place("TileMap", R"({"Texture": $1})");
	const std::string before = Text();
	CHECK_EQ(Rows(map), "");
	const auto write = [&](const char* arguments) { return Changed("TileMap.Write", map, arguments); };
	CHECK_EQ(write(R"("At": [-2, 5], "Rows": ["..##", "é/ #"], "Legend": {"#": 3, "é": 0,
		"/": {"Frame": 7, "IsFlippedX": true, "IsTurned": true}})"),
		5);
	const TileMap& tiles = Get<TileMap>(map);
	CHECK_EQ(tiles.At({0, 5}), 3);
	CHECK_EQ(tiles.At({-2, 5}), Tile::Nothing);
	CHECK_EQ(tiles.At({-2, 4}), 0);
	CHECK_EQ(tiles.At({-1, 4}), Tile{7, true, false, true}.Pack());
	CHECK_EQ(tiles.At({1, 4}), 3);

	const Json read = Run("TileMap.Read", With(R"({"Entity": $1})", {map}));
	CHECK_EQ(WriteJson(read, JsonStyle::Compact),
		R"({"CellSize":[0.5,0.5],"At":[-2,5],"Rows":["..##","AB.#"],"Legend":{"#":3,"A":0,"B":{"Frame":7,"IsFlippedX":true,)"
		R"("IsFlippedY":false,"IsTurned":true}}})");
	CHECK_EQ(Rows(map, R"(, "At": [-3, 4], "Width": 3, "Height": 2)"), ".#A/...");

	// What was read can be written as it is.
	const std::string written = Text();
	const std::string copy = Place("TileMap", R"({"Texture": $1})");
	Json arguments = Json::MakeObject({{"Entity", copy}});
	for (const char* field : {"At", "Rows", "Legend"})
		arguments.Set(field, *read.Find(field));
	Run("TileMap.Write", WriteJson(arguments));
	CHECK_EQ(Rows(copy), Rows(map));
	Run("Edit.Undo");
	Run("Edit.Undo");

	// A space leaves what is there and a point takes it away.
	CHECK_EQ(write(R"("At": [-2, 5], "Rows": ["1 . "], "Legend": {"1": 1})"), 2);
	CHECK_EQ(Rows(map), "#..A/BC.A");
	Run("Edit.Undo");
	CHECK_EQ(Text(), written);
	Run("Edit.Undo");
	CHECK_EQ(Text(), before);
	Run("Edit.Redo");
	CHECK_EQ(Text(), written);

	const auto failure = [&](const char* wrong)
	{ return FailureOf("TileMap.Write", With("{\"Entity\": $1, " + std::string(wrong) + "}", {map})); };
	CHECK_EQ(failure(R"("Rows": ["#", "#x"], "Legend": {"#": 1})"), "Legend does not contain \"x\" from row 1");
	CHECK_EQ(failure(R"("Rows": ["#"], "Legend": {"#": 8})"),
		"Legend.#: the texture 'Sheet' has no frame 8. Its Sheet has 8, numbered from 0");
	CHECK_EQ(failure(R"("Rows": ["#"], "Legend": {"##": 1})"),
		"Legend contains \"##\", but each name has to be a single letter and not a space");
	CHECK_EQ(failure(R"("Rows": ["#"], "Legend": {"#": {"Frame": "one"}})"),
		"Legend.#.Frame has to be a whole number from -1 to 16777215, not the text \"one\"");
	CHECK_EQ(failure(R"("Rows": ["#"], "Legend": {"#": "one"})"),
		"Legend.#: the Sheet of the map's texture has no auto tile named \"one\". Sheet.AddAutoTile creates one");
	CHECK_EQ(FailureOf("TileMap.Read", With(R"({"Entity": $1, "Width": 3})", {map})),
		"Width and Height have to be used together. Leave out both for the whole map");
	CHECK_EQ(FailureOf("TileMap.Read", With(R"({"Entity": $1})", {Create("Tree")})),
		"\"Tree\" has no TileMap. Component.Add gives it one");
}

TEST_CASE_FIXTURE(
	SpriteFixture, "An auto tile is made from a sheet once, and its edges are right wherever it is painted")
{
	const std::vector<uint8_t> looks = Tests::BlockLooks();
	const auto add = [&](const char* name, const Tests::AutoTileLook& look, std::vector<uint8_t> tiles)
	{
		REQUIRE(SavePng(Folder / "Game" / name, Tests::DrawAutoTiles(tiles, 3, 16, look)).IsOk());
		Run("Asset.Refresh");
		const std::string id = Editor->Assets().FindFile(name)->Id.ToText();
		Run("Asset.Set",
			With(R"({"Asset": $1, "Values": {"Sheet.CellSize": [16, 16], "Sheet.PixelsPerMeter": 16}})", {id}));
		return id;
	};
	const std::string ground = add("Ground.png", {}, looks);
	const std::string map = Run("Entity.Create",
		With(R"({"Name": "Map", "Components": {"Transform": {}, "TileMap": {"Texture": $1}}})", {ground}))
								.Find("Entity")
								->AsString();
	CHECK_EQ(FailureOf("TileMap.Paint", With(R"({"Entity": $1, "Cells": [[0, 0]], "AutoTile": "Grass"})", {map})),
		"the Sheet of the map's texture has no auto tile named \"Grass\". Sheet.AddAutoTile creates one");

	const Json made = Run("Sheet.AddAutoTile",
		With(R"({"Texture": $1, "Name": "Grass", "Frames": [0, 1, 2, 3, 4, 5, 6, 7, 8]})", {ground}));
	CHECK_EQ(WriteJson(made, JsonStyle::Compact),
		R"({"Name":"Grass","Frames":[[0,"... .## .##"],[1,"... ### ###"],[2,"... ##. ##."],[3,".## .## .##"],[4],)"
		R"([5,"##. ##. ##."],[6,".## .## ..."],[7,"### ### ..."],[8,"##. ##. ..."]],"IsSure":true})");
	CHECK_EQ(Run("Sheet.Read", With(R"({"Texture": $1})", {ground})).Find("AutoTiles")->AsArray().size(), 1);

	const auto names = [&] { return Rows(map, R"(, "AutoTiles": true)"); };
	const auto frames = [&](ivec2 low, ivec2 high)
	{
		std::string out;
		for (int y = high.y; y >= low.y; y--)
		{
			for (int x = low.x; x <= high.x; x++)
				out +=
					Get<TileMap>(map).At({x, y}) == Tile::Nothing ? "." : std::to_string(Get<TileMap>(map).At({x, y}));
			out += y > low.y ? "/" : "";
		}
		return out;
	};
	CHECK_EQ(Changed("TileMap.Fill", map, R"("From": [0, 0], "To": [2, 2], "AutoTile": "Grass")"), 9);
	CHECK_EQ(frames({0, 0}, {2, 2}), "012/345/678");
	const std::string before = Text();
	const size_t steps = Editor->GetHistory().Steps().size();
	CHECK_EQ(Changed("TileMap.Paint", map, R"("Cells": [[3, 0], [3, 1], [3, 2]], "AutoTile": "Grass")"), 6);
	CHECK_EQ(frames({0, 0}, {3, 2}), "0112/3445/6778");
	CHECK_EQ(Editor->GetHistory().Steps().size(), steps + 1); // With those beside it.
	Run("Edit.Undo");
	CHECK_EQ(Text(), before);
	CHECK_EQ(Changed("TileMap.Fill", map, R"("From": [2, 0], "To": [2, 2], "Frame": -1)"), 6);
	CHECK_EQ(frames({0, 0}, {2, 2}), "02./35./68.");
	// As a level is written, and read again.
	Run("TileMap.Write",
		With(R"({"Entity": $1, "At": [0, 2], "Rows": ["ggg.", "gggg", "ggg."], "Legend": {"g": "Grass"}})", {map}));
	CHECK_EQ(frames({0, 0}, {3, 2}), "012./3442/678.");
	CHECK_EQ(names(), "###./####/###.");
	const Json read = Run("TileMap.Read", With(R"({"Entity": $1, "AutoTiles": true})", {map}));
	CHECK_EQ(WriteJson(*read.Find("Legend"), JsonStyle::Compact), R"({"#":"Grass"})");
	// All of an auto tile is the same for Flood.
	CHECK_EQ(Changed("TileMap.FloodFill", map, R"("At": [1, 1], "Frame": -1)"), 10);
	CHECK(Get<TileMap>(map).IsEmpty());

	const auto refuse = [&](const char* arguments)
	{
		return FailureOf(
			"TileMap.Paint", With("{\"Entity\": $1, \"Cells\": [[0, 0]]" + std::string(arguments) + "}", {map}));
	};
	CHECK_EQ(refuse(R"(, "AutoTile": "Gras")"),
		"the Sheet of the map's texture has no auto tile named \"Gras\". It has: Grass");
	CHECK_EQ(refuse(""), "one of Frame and AutoTile is needed, and not both");
	CHECK_EQ(refuse(R"(, "AutoTile": "Grass", "Frame": 1)"), "one of Frame and AutoTile is needed, and not both");
	CHECK_EQ(refuse(R"(, "AutoTile": "Grass", "IsTurned": true)"),
		"an AutoTile chooses its frames itself and cannot be flipped or rotated");
	CHECK_EQ(FailureOf("Sheet.AddAutoTile", With(R"({"Texture": $1, "Name": "Stone", "Frames": [8, 9]})", {ground})),
		"the texture 'Ground' has no frame 9. Its Sheet has 9, numbered from 0");
	// It could be written without a name, but never be read again.
	CHECK_EQ(FailureOf("Sheet.AddAutoTile", With(R"({"Texture": $1, "Name": "", "Frames": [0]})", {ground})),
		"an auto tile needs a Name");
	Run("Asset.Refresh");
	REQUIRE(Editor->Assets().FindFile("Ground.png"));
	// Cut into other cells, the frames that the auto tile names are gone.
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Sheet.CellSize": [48, 48]}})", {ground}));
	CHECK_NE(refuse(R"(, "AutoTile": "Grass")").find("the auto tile \"Grass\" cannot be used"), std::string::npos);
	Run("Edit.Undo");

	// A frame moves to the auto tile it is given to last, and more can be added to one that is there.
	Run("Sheet.AddAutoTile", With(R"({"Texture": $1, "Name": "Stone", "Frames": [3, 4]})", {ground}));
	Run("Sheet.AddAutoTile", With(R"({"Texture": $1, "Name": "Stone", "Frames": [5]})", {ground}));
	const Json sheet = Run("Sheet.Read", With(R"({"Texture": $1})", {ground}));
	const Json::Array& tiles = sheet.Find("AutoTiles")->AsArray();
	REQUIRE_EQ(tiles.size(), 2);
	CHECK_EQ(tiles[0].Find("Frames")->AsArray().size(), 6);
	CHECK_EQ(tiles[1].Find("Frames")->AsArray().size(), 3);

	// Of twelve that look alike nothing can be told, and that is said of the last one as well when it is added alone.
	const std::string plain = add("Plain.png", {}, std::vector<uint8_t>(12, TileSide::All));
	const auto isSure = [&](const char* list)
	{
		return Run("Sheet.AddAutoTile",
			With(R"({"Texture": $1, "Name": "Stone", "Frames": )" + std::string(list) + "}", {plain}))
			.Find("IsSure")
			->AsBool();
	};
	CHECK_FALSE(isSure("[0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10]"));
	CHECK_FALSE(isSure("[11]"));

	// Sixteen whose edges are plain to see are sure, whatever strange ones are there already: two with a path across.
	constexpr std::array<uint8_t, 4> Sand = {200, 180, 120, 255};
	Image picture(64, 80);
	for (uint32_t i = 0; i < 16; i++)
	{
		uint8_t sides = TileSide::All;
		for (int k = 0; k < 4; k++)
			if (i >> k & 1)
				sides &= static_cast<uint8_t>(
					~(1 << std::array{TileSide::Up, TileSide::Left, TileSide::Right, TileSide::Down}[size_t(k)]));
		Tests::DrawAutoTile(picture, uvec2(i % 4, i / 4) * 16u, 16, DropLooseCorners(sides), {.Beyond = Sand});
	}
	for (uint32_t i = 0; i < 2; i++)
	{
		Tests::DrawAutoTile(picture, uvec2(i, 4) * 16u, 16, TileSide::All);
		for (uint32_t y = 0; y < 16; y++)
			for (uint32_t x = 4; x < 12; x++)
				std::ranges::copy(Sand, picture.At(i * 16 + x, 64 + y));
	}
	REQUIRE(SavePng(Folder / "Game/Paths.png", picture).IsOk());
	Run("Asset.Refresh");
	const std::string paths = Editor->Assets().FindFile("Paths.png")->Id.ToText();
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Sheet.CellSize": [16, 16]}})", {paths}));
	Run("Sheet.AddAutoTile", With(R"({"Texture": $1, "Name": "Grass", "Frames": [16, 17]})", {paths}));
	const Json sure = Run("Sheet.AddAutoTile",
		With(R"({"Texture": $1, "Name": "Grass", "Frames": [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15]})",
			{paths}));
	CHECK(sure.Find("IsSure")->AsBool());
	CHECK_EQ(sure.Find("Frames")->AsArray()[1].AsArray()[1].AsString(), "... ### ###");
}

TEST_CASE_FIXTURE(
	SpriteFixture, "Auto tiles that show each other beyond their edges meet by themselves, whichever came first")
{
	constexpr std::array<uint8_t, 4> Sand = {200, 180, 120, 255};
	std::vector<uint8_t> looks = Tests::BlockLooks();
	Image picture(48, 128);
	for (uint32_t i = 0; i < 9; i++)
	{
		Tests::DrawAutoTile(picture, uvec2(i % 3, i / 3) * 16u, 16, looks[i], {.Beyond = Sand});
		Tests::DrawAutoTile(picture, uvec2(i % 3, 3 + i / 3) * 16u, 16, looks[i], {.Fill = Sand, .Uneven = 6});
	}
	Tests::DrawAutoTile(picture, uvec2(0, 6) * 16u, 16, looks[1], {.Beyond = Sand});
	Tests::DrawAutoTile(picture, uvec2(1, 6) * 16u, 16, looks[1]);
	Tests::DrawAutoTile(picture, uvec2(2, 6) * 16u, 16, looks[0], {.Beyond = {120, 90, 40, 255}});
	Tests::DrawAutoTile(picture, uvec2(0, 7) * 16u, 16, looks[0]);
	REQUIRE(SavePng(Folder / "Game/Beach.png", picture).IsOk());
	Run("Asset.Refresh");
	const std::string id = Editor->Assets().FindFile("Beach.png")->Id.ToText();
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Sheet.CellSize": [16, 16]}})", {id}));
	Run("Sheet.AddAutoTile", With(R"({"Texture": $1, "Name": "Grass", "Frames": [0, 1, 2, 3, 4, 5, 6, 7, 8]})", {id}));
	Run("Sheet.AddAutoTile",
		With(R"({"Texture": $1, "Name": "Sand", "Frames": [9, 10, 11, 12, 13, 14, 15, 16, 17]})", {id}));
	const SpriteSheet sheet =
		(*Editor->Assets().Load<Texture>(Editor->Assets().FindFile("Beach.png")->Id))->Settings.Sheet;
	CHECK_EQ(sheet.AutoTiles[0].Frames[0].Against, "Sand");
	CHECK_EQ(sheet.AutoTiles[0].Frames[4].Against, "");
	CHECK_EQ(sheet.AutoTiles[1].Frames[0].Against, "");

	const std::string map = Run(
		"Entity.Create", With(R"({"Name": "Map", "Components": {"Transform": {}, "TileMap": {"Texture": $1}}})", {id}))
								.Find("Entity")
								->AsString();
	Run("TileMap.Write", With(R"({"Entity": $1, "At": [0, 4], "Legend": {"g": "Grass", "s": "Sand"},
		"Rows": ["sssss", "sgggs", "sgggs", "sgggs", "sssss"]})",
							 {map}));
	const TileMap& tiles = Get<TileMap>(map);
	CHECK_EQ(tiles.At({1, 3}), 0);
	CHECK_EQ(tiles.At({3, 1}), 8);
	CHECK_EQ(tiles.At({0, 4}), 9);
	CHECK_EQ(tiles.At({0, 2}), 12); // The sand has edges where nothing is, and none to the grass that lies in it.
	CHECK_EQ(tiles.At({1, 0}), 16);

	// Another upper edge shows the sand as well, though a single edge does not tell: it is a variant of the first one.
	const Json added = Run("Sheet.AddAutoTile", With(R"({"Texture": $1, "Name": "Grass", "Frames": [18]})", {id}));
	CHECK_EQ(WriteJson(*added.Find("Frames"), JsonStyle::Compact), R"([[18,"... ### ###",1,"Sand"]])");
	// One with nothing there does not, and neither does such a corner. One with something that is like none of the
	// others is taken for what its neighbors show.
	const auto against = [&](const std::string& texture, const char* autoTile, int frame)
	{
		const auto loaded = *Editor->Assets().Load<Texture>(*AssetId::Parse(texture));
		const std::vector<AutoTile>& all = loaded->Settings.Sheet.AutoTiles;
		const AutoTile& tile = *std::ranges::find(all, autoTile, &AutoTile::Name);
		return std::ranges::find(tile.Frames, frame, &AutoTileFrame::Frame)->Against;
	};
	for (const int frame : {19, 20, 21})
		Run("Sheet.AddAutoTile",
			With(std::format(R"({{"Texture": $1, "Name": "Grass", "Frames": [{}]}})", frame), {id}));
	CHECK_EQ(against(id, "Grass", 19), "");
	CHECK_EQ(against(id, "Grass", 20), "Sand");
	CHECK_EQ(against(id, "Grass", 21), "");

	// Both kinds at once, and a center that comes last.
	std::filesystem::copy_file(Folder / "Game/Beach.png", Folder / "Game/Coast.png");
	Run("Asset.Refresh");
	const std::string coast = Editor->Assets().FindFile("Coast.png")->Id.ToText();
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Sheet.CellSize": [16, 16]}})", {coast}));
	Run("Sheet.AddAutoTile",
		With(R"({"Texture": $1, "Name": "Sand", "Frames": [9, 10, 11, 12, 13, 14, 15, 16, 17]})", {coast}));
	Run("Sheet.AddAutoTile", With(R"({"Texture": $1, "Name": "Grass", "Frames": [0, 1, 2, 3, 5, 6, 7, 8]})", {coast}));
	Run("Sheet.AddAutoTile", With(R"({"Texture": $1, "Name": "Grass", "Frames": [4]})", {coast}));
	CHECK_EQ(against(coast, "Grass", 0), "Sand");
	CHECK_EQ(against(coast, "Grass", 1), "Sand");
	CHECK_EQ(against(coast, "Grass", 4), "");
	Run("Sheet.AddAutoTile",
		With(R"({"Texture": $1, "Name": "Grass", "Frames": [0, 1, 2, 3, 4, 5, 6, 7, 8, 19, 21]})", {coast}));
	CHECK_EQ(against(coast, "Grass", 0), "Sand");
	CHECK_EQ(against(coast, "Grass", 5), "Sand");
	CHECK_EQ(against(coast, "Grass", 19), "");
	CHECK_EQ(against(coast, "Grass", 21), "");
}

TEST_CASE_FIXTURE(SpriteFixture, "A map in which every tile is another one can be read and written")
{
	const std::string map =
		Run("Entity.Create", R"({"Name": "Map", "Components": {"TileMap": {}}})").Find("Entity")->AsString();
	TileMap& tiles = *const_cast<World&>(Editor->Shown()).TryGet<TileMap>(Editor->Shown().Find(*EntityId::Parse(map)));
	for (int i = 0; i < 256 * 256; i++)
		tiles.Put({i % 256, i / 256}, i);
	const Json read = Run("TileMap.Read", With(R"({"Entity": $1})", {map}));
	CHECK_EQ(read.Find("Legend")->AsObject().size(), 256 * 256);

	// As it goes over the wire.
	const std::string copy =
		Run("Entity.Create", R"({"Name": "Copy", "Components": {"TileMap": {}}})").Find("Entity")->AsString();
	Json arguments = Json::MakeObject({{"Entity", copy}});
	for (const char* field : {"At", "Rows", "Legend"})
		arguments.Set(field, *read.Find(field));
	const Result<Json> sent = ReadJson(WriteJson(arguments));
	REQUIRE_MESSAGE(sent.IsOk(), sent.GetError().Describe());
	CHECK_EQ(Run("TileMap.Write", WriteJson(*sent)).Find("Changed")->AsInteger(), 256 * 256);
	CHECK_EQ(Get<TileMap>(copy).At({255, 255}), 256 * 256 - 1);
	CHECK_EQ(Get<TileMap>(copy).At({0, 200}), 200 * 256);
}

TEST_CASE_FIXTURE(SpriteFixture, "Tiles are painted, filled in and flooded")
{
	const std::string map = Place("TileMap", "{}"); // Without a texture any number is good.
	CHECK_EQ(Changed("TileMap.Fill", map, R"("From": [4, 3], "To": [0, 0], "Frame": 1)"), 20);
	CHECK_EQ(Changed("TileMap.Fill", map, R"("From": [1, 1], "To": [3, 2], "Frame": -1)"), 6);
	CHECK_EQ(Rows(map), "#####/#...#/#...#/#####");
	CHECK_EQ(Changed("TileMap.FloodFill", map, R"("At": [2, 2], "Frame": 5)"), 6);
	CHECK_EQ(Rows(map), "#####/#AAA#/#AAA#/#####");
	CHECK_EQ(Changed("TileMap.Paint", map, R"("Cells": [[2, 0], [1, 1], [2, 0], [0, 0]], "Frame": 1)"), 1);
	CHECK_EQ(Rows(map), "#####/#AAA#/##AA#/#####");
	// Only what touches by a side is connected.
	CHECK_EQ(Changed("TileMap.FloodFill", map, R"("At": [0, 3], "Frame": 2)"), 15);
	CHECK_EQ(Rows(map), "#####/#AAA#/##AA#/#####");
	CHECK_EQ(Changed("TileMap.FloodFill", map, R"("At": [0, 3], "Frame": 2)"), 0);
	CHECK_EQ(Editor->GetHistory().Steps().size(), 6); // The last one changed nothing.

	Run("TileMap.Paint", With(R"({"Entity": $1, "Cells": [[2, 0]], "Frame": -1})", {map}));
	Run("TileMap.Fill", With(R"({"Entity": $1, "From": [1, 1], "To": [3, 2], "Frame": -1})", {map}));
	CHECK_EQ(FailureOf("TileMap.FloodFill", With(R"({"Entity": $1, "At": [2, 1], "Frame": 1})", {map})),
		"the empty cells around 2, 1 are not enclosed by tiles: they continue past the map's edge. TileMap.Fill fills "
		"a rectangle");
	CHECK_EQ(FailureOf("TileMap.FloodFill", With(R"({"Entity": $1, "At": [99, 1], "Frame": 1})", {map})),
		"the empty cells around 99, 1 are not enclosed by tiles: they continue past the map's edge. TileMap.Fill fills "
		"a rectangle");
	CHECK_EQ(FailureOf("TileMap.Fill", With(R"({"Entity": $1, "From": [0, 0], "To": [9999, 99], "Frame": 1})", {map})),
		"10000 x 100 cells are too many. At most 262144 can be filled at once");
	// Taking the last one away leaves nothing behind.
	Run("TileMap.Fill", With(R"({"Entity": $1, "From": [0, 0], "To": [4, 3], "Frame": -1})", {map}));
	CHECK(Get<TileMap>(map).Chunks.empty());
}

TEST_CASE_FIXTURE(SpriteFixture, "A stroke of the brush is one step, whatever else changes the map in between")
{
	const std::string map = Place("TileMap", "{}");
	const auto paint = [&](int x, int frame, const RunOptions& options = {})
	{
		Run("TileMap.Paint",
			With("{\"Entity\": $1, \"Cells\": [[" + std::to_string(x) +
					 ", 0], [-20, 9]], \"Frame\": " + std::to_string(frame) + "}",
				{map}),
			options);
	};
	const auto steps = [&] { return Editor->GetHistory().Steps().size(); };
	const std::string empty = Text();
	const size_t before = steps();
	for (const int x : {30, 5, 31, 5, 4})
		paint(x, x, {.MergeKey = "stroke"});
	const std::string painted = Text();
	CHECK_EQ(steps(), before + 1);
	Run("Edit.Undo");
	CHECK_EQ(Text(), empty);
	Run("Edit.Redo");
	CHECK_EQ(Text(), painted);

	// The whole component is changed before, between and after: each has to be taken back in its turn.
	const auto set = [&](const std::string& values)
	{ Run("Component.Set", With(R"({"Entities": [$1], "Component": "TileMap", "Values": )" + values + "}", {map})); };
	Run("Edit.BeginGroup", R"({"Label": "Several"})");
	set(R"({"Layer": 3})");
	paint(1, 1);
	set(R"({"Chunks": []})");
	paint(2, 2);
	paint(3, 3);
	set(R"({"Layer": 4})");
	Run("Component.Remove", With(R"({"Entities": [$1], "Component": "TileMap"})", {map}));
	Run("Component.Add", With(R"({"Entities": [$1], "Component": "TileMap"})", {map}));
	paint(4, 4);
	Run("Edit.EndGroup");
	const std::string after = Text();
	Run("Edit.Undo");
	CHECK_EQ(Text(), painted);
	Run("Edit.Redo");
	CHECK_EQ(Text(), after);
	Run("Edit.BeginGroup", R"({"Label": "Nothing"})");
	paint(4, 9);
	paint(4, 4);
	Run("Edit.EndGroup");
	CHECK_EQ(Text(), after);
	CHECK_EQ(steps(), before + 2);
}

TEST_CASE_FIXTURE(SpriteFixture, "A picture is cut by what is empty between its figures")
{
	const auto sheet = [&](std::string_view more = "")
	{ return Run("Sheet.Read", With("{\"Texture\": $1" + std::string(more) + "}", {Sheet()})); };
	CHECK_EQ(WriteJson(sheet(), JsonStyle::Compact),
		R"({"Picture":[16,8],"PixelsPerMeter":100,"Count":1,"Columns":1,"Rows":1,)"
		R"("Frames":[{"Frame":0,"At":[0,0],"Size":[16,8],"SizeInMeters":[0.16,0.08]}],"Clips":[],"AutoTiles":[]})");
	CHECK_EQ(
		Run("Sheet.Slice", With(R"({"Texture": $1, "Pivot": [0.5, 0]})", {Sheet()})).Find("Count")->AsInteger(), 3);
	Json cut = sheet(R"(, "First": 1, "Max": 1)");
	CHECK_EQ(cut.Find("Count")->AsInteger(), 3);
	CHECK_EQ(cut.Find("Columns"), nullptr);
	CHECK_EQ(WriteJson(*cut.Find("Frames"), JsonStyle::Compact),
		R"([{"Frame":1,"At":[6,0],"Size":[2,4],"SizeInMeters":[0.02,0.04]}])");
	Run("Edit.Undo"); // In the file as well.
	CHECK_EQ(sheet().Find("Count")->AsInteger(), 1);
	Run("Edit.Redo");
	CHECK_EQ(sheet().Find("Count")->AsInteger(), 3);
	CHECK_EQ(Run("Sheet.Slice", With(R"({"Texture": $1, "Distance": 2})", {Sheet()})).Find("Count")->AsInteger(), 1);

	const std::string full = AddPicture("Full.png", {"###", "###"});
	CHECK_EQ(FailureOf("Sheet.Slice", With(R"({"Texture": $1})", {full})),
		"the texture 'Full' has no transparent pixels, so its frames cannot be detected. Sheet.CellSize slices it into "
		"cells of the same size");
	CHECK(FailureOf("Sheet.Read", With(R"({"Texture": $1})", {BuiltInMesh("Cube").ToText()})).find("Texture") !=
		  std::string::npos);
}

TEST_CASE_FIXTURE(SpriteFixture, "A clip is put together from frames by its numbers, and replaced by its name")
{
	const std::string sheet = Sheet();
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Sheet.CellSize": [4, 4]}})", {sheet}));
	const auto set = [&](const char* clip)
	{ return Run("Sheet.SetClip", With(R"({"Texture": $1, "Clip": )" + std::string(clip) + "}", {sheet})); };
	const auto clips = [&]
	{
		const Json read = Run("Sheet.Read", With(R"({"Texture": $1})", {sheet}));
		std::string out;
		for (const Json& clip : read.Find("Clips")->AsArray())
			out += WriteJson(clip, JsonStyle::Compact) + "\n";
		return out;
	};
	const std::string none = clips();
	CHECK_EQ(none, "");
	CHECK_EQ(set(R"({"Name": "Walk", "Frames": [0, 1, 4, 1], "Rate": 8, "Events": [[1, "Step"]]})")
				 .Find("Seconds")
				 ->AsReal(),
		0.5);
	set(R"({"Name": "Fall", "Frames": [5], "Loops": false})");
	const std::string two = clips();
	CHECK_NE(two.find("Walk"), std::string::npos);
	CHECK_NE(two.find("Step"), std::string::npos);
	CHECK_LT(two.find("Walk"), two.find("Fall"));
	// The same name again replaces it where it is, and one undo brings back what was there.
	set(R"({"Name": "Walk", "Frames": [2, 3]})");
	const std::string after = clips();
	CHECK_LT(after.find("Walk"), after.find("Fall"));
	CHECK_EQ(after.find("Step"), std::string::npos);
	Run("Edit.Undo");
	CHECK_EQ(clips(), two);

	CHECK_NE(FailureOf("Sheet.SetClip", With(R"({"Texture": $1, "Clip": {"Name": "Walk", "Frames": [0, 8]}})", {sheet}))
				 .find("has no frame 8. Its Sheet has 8, numbered from 0"),
		std::string::npos);
	CHECK_NE(FailureOf("Sheet.SetClip", With(R"({"Texture": $1, "Clip": {"Name": "Walk", "Frames": []}})", {sheet}))
				 .find("has no Frames"),
		std::string::npos);
	CHECK_EQ(FailureOf("Sheet.SetClip", With(R"({"Texture": $1, "Clip": {"Name": "", "Frames": [0]}})", {sheet})),
		"a clip needs a Name, by which a SpriteAnimator plays it");
	CHECK_EQ(clips(), two);
}

TEST_CASE_FIXTURE(SpriteFixture, "A picture is drawn out of letters")
{
	const Json made = Run("Sheet.Draw", R"({"Path": "Pictures/Slime.png", "Frames": [{"Rows": [".g.", "ggg"]},
		{"Rows": ["...", "gäg"]}], "Colors": {"g": "#30c040", "ä": "#ffffff80"}, "Pivot": [0.5, 0]})");
	CHECK_EQ(made.Find("Count")->AsInteger(), 2);
	const std::string id = made.Find("Asset")->AsString();
	const Result<std::shared_ptr<const Texture>> texture =
		Editor->Assets().Load<Texture>(Editor->Assets().FindFile("Pictures/Slime.png")->Id);
	REQUIRE(texture);
	const Image& picture = (*texture)->Picture;
	REQUIRE_EQ(picture.Width, 6);
	REQUIRE_EQ(picture.Height, 2);
	CHECK_EQ(int(picture.At(0, 0)[3]), 0);
	CHECK_EQ(int(picture.At(1, 0)[1]), 0xc0);
	CHECK_EQ(int(picture.At(4, 1)[3]), 0x80);
	CHECK((*texture)->Settings.Filter == TextureFilter::Pixelated);
	const Json sheet = Run("Sheet.Read", With(R"({"Texture": $1})", {id}));
	CHECK_EQ(sheet.Find("Count")->AsInteger(), 2);
	CHECK_EQ(sheet.Find("PixelsPerMeter")->AsReal(), 3); // A frame is a metre wide.

	// Drawn again it is the same asset and keeps its clips.
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Sheet.Clips": [{"Name": "Hop", "Frames": [0, 1]}]}})", {id}));
	const auto again = [&](const char* more)
	{
		return std::string(
				   R"({"Path": "Pictures/Slime.png", "Frames": [{"Rows": ["r"]}], "Colors": {"r": "#ff0000"})") +
			   more;
	};
	CHECK_NE(FailureOf("Sheet.Draw", again("}")).find("Overwrite: true"), std::string::npos);
	CHECK_EQ(Run("Sheet.Draw", again(R"(, "PixelsPerMeter": 16, "Overwrite": true})")).Find("Asset")->AsString(), id);
	CHECK_EQ(Run("Sheet.Read", With(R"({"Texture": $1})", {id})).Find("Clips")->AsArray().size(), 1);

	// What belonged to the picture before does not get in the way, and what is refused changes nothing.
	Run("Asset.Set", With(R"({"Asset": $1, "Values": {"Sheet.Border": [1, 0, 0, 0], "Sheet.Margin": [1, 1],
		"Sheet.Spacing": [2, 2], "Sheet.Frames": []}})",
						 {id}));
	Run("Sheet.Draw", again(R"(, "Overwrite": true})"));
	CHECK(Editor->Assets().Refresh().empty());
	CHECK_EQ(Run("Sheet.Read", With(R"({"Texture": $1})", {id})).Find("Frames")->AsArray()[0].Find("Problem"), nullptr);
	CHECK_EQ(
		(*Editor->Assets().Load<Texture>(Editor->Assets().FindFile("Pictures/Slime.png")->Id))->Settings.Sheet.Border,
		vec4(0));
	CHECK_NE(FailureOf("Sheet.Draw", again(R"(, "PixelsPerMeter": 200000, "Overwrite": true})")).find("PixelsPerMeter"),
		std::string::npos);
	CHECK(Editor->Assets().Refresh().empty());

	// More than a row of sixteen goes on below.
	std::string frames;
	for (int i = 0; i < 18; i++)
		frames += std::string(i ? ", " : "") + R"({"Rows": [")" + (i == 17 ? "x" : ".") + "\"]}";
	Run("Sheet.Draw", R"({"Path": "Many.png", "Frames": [)" + frames + R"(], "Colors": {"x": "#ffffff"}})");
	const Result<Image> many = LoadPng(Folder / "Game/Many.png");
	REQUIRE(many);
	CHECK_EQ(many->Width, 16);
	CHECK_EQ(int(many->At(1, 1)[3]), 255);

	// Fewer are in a row where sixteen would not fit.
	std::string wide;
	for (int i = 0; i < 14; i++)
		wide += std::string(i ? ", " : "") + R"({"Rows": [")" + std::string(300, i == 13 ? 'x' : '.') + "\"]}";
	Run("Sheet.Draw", R"({"Path": "Wide.png", "Frames": [)" + wide + R"(], "Colors": {"x": "#ffffff"}})");
	const Result<Image> two = LoadPng(Folder / "Game/Wide.png");
	REQUIRE(two);
	CHECK_EQ(two->Width, 13 * 300);
	CHECK_EQ(two->Height, 2);
	CHECK_EQ(int(two->At(299, 1)[3]), 255);
	CHECK_EQ(int(two->At(300, 1)[3]), 0);

	const auto failure = [&](const std::string& frame, const std::string& colors)
	{
		return FailureOf("Sheet.Draw",
			R"({"Path": "New.png", "Frames": [{"Rows": ["a"]}, )" + frame + R"(], "Colors": )" + colors + "}");
	};
	CHECK_EQ(
		failure(R"({"Rows": ["b"]})", R"({"a": "#000000"})"), "Frames[1].Rows[0] contains 'b', which is not in Colors");
	CHECK_EQ(failure(R"({"Rows": ["aa"]})", R"({"a": "#000000"})"),
		"Frames[1].Rows[0] has 2 letters, not 1 like the first row");
	CHECK_EQ(failure(R"({"Rows": ["a", "a"]})", R"({"a": "#000000"})"),
		"Frames[1] has 2 rows, but the first one has 1. All frames need the same size");
	CHECK_EQ(failure(R"({"Rows": ["a"]})", R"({"a": "red"})"),
		"Colors.a has to be in the form \"#3b2f2f\", or \"#3b2f2f80\" with the opacity at the end");
	CHECK_EQ(
		failure(R"({"Rows": ["a"]})", R"({"aa": "#000000"})"), "Colors contains 'aa', which is not a single letter");
	CHECK_FALSE(std::filesystem::exists(Folder / "Game/New.png"));
}

TEST_CASE_FIXTURE(SpriteFixture, "A click finds what is drawn on top, and nothing where a picture is empty")
{
	// The first figure, two metres large: its hole is a metre wide, in the middle of the picture.
	Run("Asset.Set",
		With(R"({"Asset": $1, "Values": {"Sheet.CellSize": [4, 4], "Sheet.PixelsPerMeter": 2}})", {Sheet()}));
	Run("View.Set", R"({"From": [0, 0, 10], "At": [0, 0, 0], "FieldOfView": 22.6198649, "IsOrthographic": true})");
	const auto name = [&](const std::string& entity, const char* to)
	{ Run("Entity.Rename", With("{\"Entity\": $1, \"Name\": \"" + std::string(to) + "\"}", {entity})); };
	const auto set = [&](const std::string& entity, const char* component, const std::string& values)
	{
		Run("Component.Set",
			With("{\"Entities\": [$1], \"Component\": \"" + std::string(component) + "\", \"Values\": " + values + "}",
				{entity}));
	};
	const std::string ring = Place("SpriteRenderer", R"({"Texture": $1})");
	name(ring, "Ring");
	CHECK_EQ(Pick("[110, 200]"), "Ring");
	CHECK_EQ(Pick("[200, 200]"), "nothing");
	CHECK_EQ(Pick("[90, 200]"), "nothing");

	// Of the same distance, the later one in the outliner; else the nearer one; but the layer first of all.
	const std::string plain = Place("SpriteRenderer", R"({"Size": [4, 4]})");
	name(plain, "Plain");
	CHECK_EQ(Pick("[110, 200]"), "Plain");
	set(plain, "Transform", R"({"Position.z": -1})");
	CHECK_EQ(Pick("[110, 200]"), "Ring");
	CHECK_EQ(Pick("[200, 200]"), "Plain");
	set(plain, "SpriteRenderer", R"({"Layer": 1})");
	CHECK_EQ(Pick("[110, 200]"), "Plain");
	set(plain, "SpriteRenderer", R"({"Color": [1, 1, 1, 0]})"); // Nobody sees it.
	CHECK_EQ(Pick("[110, 200]"), "Ring");

	// Something solid in front of it hides it, whatever its layer.
	Run("Entity.Create", With(R"({"Name": "Cube", "Components": {"Transform": {"Position": [-0.75, 0, 3]},
		"MeshRenderer": {"Mesh": $1}}})",
							 {BuiltInMesh("Cube").ToText()}));
	CHECK_EQ(Pick("[110, 200]"), "Cube");
	CHECK_EQ(Pick("[290, 200]"), "Ring");

	// Of the frame 6 only the lower half is there.
	const std::string map = Place("TileMap", R"({"Texture": $1, "CellSize": [1, 1], "Layer": 2})", "[-2, 1, 0]");
	name(map, "Map");
	Run("TileMap.Write", With(R"({"Entity": $1, "Rows": ["#."], "Legend": {"#": 6}})", {map}));
	CHECK_EQ(Pick("[25, 20]"), "nothing"); // The upper half of the frame is empty.
	CHECK_EQ(Pick("[25, 80]"), "Map");
	CHECK_EQ(Pick("[150, 80]"), "nothing");
	const Json hit = Run("View.Pick", R"({"Width": 400, "Height": 400, "At": [25, 80]})");
	CHECK_EQ(WriteJson(*hit.Find("Normal"), JsonStyle::Compact), "[0,0,1]");
	CHECK_EQ(hit.Find("Position")->AsArray()[1].AsReal(), doctest::Approx(1.2));

	// And both are what the view is brought before.
	const auto frame = [&](const std::string& entity)
	{ return *FromJson<vec3>(*Run("View.Frame", With(R"({"Entities": [$1]})", {entity})).Find("At"), "At"); };
	CHECK_LT(glm::distance(frame(map), vec3(-1.5f, 1.5f, 0)), 1e-4f);
	CHECK_EQ(Editor->View().Eye({}).Lens.Height, doctest::Approx(1.1));
	CHECK_LT(glm::distance(frame(ring), vec3(0)), 1e-4f);
}

TEST_CASE_FIXTURE(SpriteFixture, "A project can begin flat")
{
	const auto check = [&]
	{
		CHECK_EQ(Tree(), "Camera Background Physics");
		CHECK(FindRules(Editor->Scene()).Rules.IsFlat);
		const Entity camera = FindCamera(Editor->Scene());
		REQUIRE_NE(camera, Entity::None);
		CHECK_EQ(Editor->Scene().TryGet<Camera>(camera)->Kind, Projection::Orthographic);
		// The view shows the same as the camera does.
		CHECK(Editor->View().IsOrthographic);
		CHECK_EQ(Editor->View().Eye({}).Lens.Height, doctest::Approx(10));
		CHECK_LT(glm::distance(Editor->View().Center(), vec3(0)), 1e-4f);
		CHECK_LT(glm::distance(Editor->View().Ahead(), vec3(0, 0, -1)), 1e-4f);
	};
	Run("Scene.New", R"({"Start": "Flat"})");
	check();
	CHECK_FALSE(Editor->IsModified());
	Run("Scene.New");
	CHECK_EQ(Tree(), "");
	CHECK_FALSE(Editor->View().IsOrthographic);

	const auto create = [&](const char* folder)
	{ return WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder / folder)}, {"Scene", "Flat"}})); };
	Run("Project.Create", create("Flat"));
	check();
	CHECK_EQ(Editor->Project()->StartScene, "Scenes/Main.scene");
	CHECK_EQ(Editor->ScenePath().filename(), "Main.scene");
	CHECK_FALSE(Editor->IsProjectModified());
	std::filesystem::remove(Folder / "Flat" / s_ProjectFileName);
	CHECK(FailureOf("Project.Create", create("Flat")).find("already exists") != std::string::npos);
	CHECK_FALSE(std::filesystem::exists(Folder / "Flat" / s_ProjectFileName));
}

TEST_SUITE_END();
