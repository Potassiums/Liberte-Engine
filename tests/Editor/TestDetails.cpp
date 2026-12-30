// The values of what is selected, in the panel Details: what is one step of the history there.
#include "Editor/CountedAssets.h"
#include "Editor/WindowFixture.h"
#include "Engine/Assets/Gltf.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Render/Components.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

// The row "Replaced By": the names of such rows are not items, and a material has no other one.
constexpr const char* s_ReplacedBy = "Details/name";

struct DetailsFixture : WindowFixture
{
	DetailsFixture() { MakeProject(); }
	ImVec2 ValueOf(const std::string& field) // Beside its name.
	{
		const ImVec2 name = PlaceOf("Details/" + field);
		const auto value = std::ranges::find_if(Book.Items(),
			[&](const Ui::ItemBook::Item& item)
			{
				return item.Window == "Details" && item.Label == "##value" &&
					   std::abs(item.Place.GetCenter().y - name.y) < 6;
			});
		REQUIRE_MESSAGE(value != Book.Items().end(), "There is no ", field, " but ", Book.ListOf("Details"));
		return value->Place.GetCenter();
	}
	void DragValue(const std::string& field)
	{
		const ImVec2 at = ValueOf(field);
		Drag(at, {at.x - 40, at.y});
		Rest();
	}
	size_t Steps() const { return Editor->GetHistory().Position(); }
	void Undo()
	{
		Press(ImGuiMod_Ctrl | ImGuiKey_Z);
		Rest();
	}
};

} // namespace

TEST_SUITE_BEGIN("Details");

TEST_CASE_FIXTURE(DetailsFixture, "An editable material has a folding preview independent of its fields and history")
{
	const AssetId paint =
		*AssetId::Parse(Run("Asset.Create", R"({"Path":"Paint.material"})").Find("Asset")->AsString());
	Shared().SelectedAssets = {paint};
	Shared().IsAssetInDetails = true;
	Rest();
	const size_t before = Steps();
	const auto version = Editor->Assets().Find(paint)->Version;
	const ImVec2 center = PlaceOf("Details/material preview");
	const float open = PlaceOf("Details/Mode").y;
	Drag(center, {center.x + 90, center.y - 20});
	Click("Details/Preview");
	Rest();
	CHECK_FALSE(Has("Details/material preview"));
	CHECK(PlaceOf("Details/Mode").y < open - 60);
	CHECK(Has("Details/Roughness"));
	Click("Details/Preview");
	Rest();
	CHECK(Has("Details/material preview"));
	CHECK_EQ(PlaceOf("Details/Mode").y, open);
	CHECK_EQ(Steps(), before);
	CHECK_EQ(Editor->Assets().Find(paint)->Version, version);
}

TEST_CASE_FIXTURE(DetailsFixture, "Details keeps a model texture between frames and previews its read-only material")
{
	auto& assets = Editor->Assets();
	REQUIRE(SavePng(assets.Folder() / "Map.png", Image(64, 32)).IsOk());
	REQUIRE(WriteTextFile(assets.Folder() / "Model.gltf", R"({"asset":{"version":"2.0"},
		"images":[{"uri":"Map.png"}],"textures":[{"name":"Map","source":0}],
		"materials":[{"name":"Paint","pbrMetallicRoughness":{"baseColorTexture":{"index":0}}}]})")
			.IsOk());
	Run("Asset.Refresh");
	const AssetId model = assets.FindFile("Model.gltf")->Id;
	const AssetId map = PartId(model, "Texture", "Map");
	Shared().SelectedAssets = {map};
	Shared().IsAssetInDetails = true;
	Rest();
	const std::weak_ptr<const void> first = assets.Held(map);
	Rest();
	CHECK_FALSE(first.expired());
	CHECK(Has("Details/sheet"));
	CHECK_FALSE(Has("Details/Grid"));
	CHECK(Has("Details/Make Editable"));
	REQUIRE(SavePng(assets.Folder() / "Map.png", Image(128, 64)).IsOk());
	Run("Asset.Refresh");
	Rest();
	const auto changed = std::static_pointer_cast<const Texture>(assets.Held(map));
	REQUIRE(changed);
	CHECK(changed->Size() == uvec2(128, 64));
	CHECK(first.lock() != changed);

	Shared().SelectedAssets = {PartId(model, "Material", "Paint")};
	Rest();
	CHECK(Has("Details/material preview"));
	CHECK_FALSE(Has("Details/Roughness"));
	CHECK(Has("Details/Make Editable"));

	Shared().SelectedAssets = {model}; // Just a material and a texture, no mesh to show.
	Rest();
	CHECK_FALSE(Has("Details/Preview"));
	CHECK(Has("Details/From File###asset"));
}

TEST_CASE_FIXTURE(DetailsFixture, "Max Size offers powers of two and Original and can be undone")
{
	const AssetId id = Editor->Assets().Create("Map.png", EncodePng(Image(64, 32))).Take();
	Shared().SelectedAssets = {id};
	Shared().IsAssetInDetails = true;
	Rest();
	const auto limit = [&] { return Editor->Assets().Load<Texture>(id).Take()->Settings.MaxSize; };
	CHECK_EQ(limit(), 2048);
	const size_t before = Steps();
	ClickAt(ValueOf("MaxSize"));
	Rest();
	for (const char* size : {"Original", "4 px", "8 px", "16 px", "32 px", "64 px", "128 px", "256 px", "512 px", "1K",
			 "2K", "4K", "8K", "16K"})
		CHECK_MESSAGE(Has(size), "Missing size: ", std::string(size), " in ", Book.ListOf());
	Click("4 px");
	Rest();
	CHECK_EQ(limit(), 4);
	CHECK_EQ(Steps(), before + 1);
	ClickAt(ValueOf("MaxSize"));
	Rest();
	Click("Original");
	Rest();
	CHECK_EQ(limit(), 0);
	Undo();
	CHECK_EQ(limit(), 4);
	Undo();
	CHECK_EQ(limit(), 2048);
	Run("Asset.Set", With(R"({"Asset":$1,"Values":{"MaxSize":750}})", {id.ToText()}));
	Rest();
	ClickAt(ValueOf("MaxSize"));
	Rest();
	CHECK(Has("750 px"));
	Click("16K");
	Rest();
	CHECK_EQ(limit(), 16384);
	Undo();
	CHECK_EQ(limit(), 750);
}

TEST_CASE_FIXTURE(DetailsFixture, "A material's colour that Esc leaves in the middle of a drag is a step of its own")
{
	const AssetId paint =
		*AssetId::Parse(Run("Asset.Create", R"({"Path": "Paint.material"})").Find("Asset")->AsString());
	Shared().SelectedAssets = {paint};
	Shared().IsAssetInDetails = true;
	Rest();
	const auto now = [&] { return **Editor->Assets().Load<Material>(paint); };
	const Material before = now();
	const size_t steps = Steps();
	for (const std::string dragged : {"hsv", "##r"}) // In the wheel, and a number below it.
	{
		CAPTURE(dragged);
		ClickAt(ValueOf("Color"));
		Rest();
		DragUntilEsc(dragged);
		CHECK_FALSE(Has(dragged)); // The colours are closed.
		const vec4 color = now().Color;
		CHECK(color != before.Color);
		CHECK(Steps() == steps + 1);
		DragValue("Roughness");
		CHECK(now().Roughness < before.Roughness);
		CHECK(Steps() == steps + 2);
		Undo();
		CHECK(now().Roughness == before.Roughness);
		CHECK(now().Color == color);
		Undo();
		CHECK(now().Color == before.Color);
		CHECK(Steps() == steps);
	}
}

TEST_CASE_FIXTURE(DetailsFixture, "A light's colour that Esc leaves in the middle of a drag is a step of its own")
{
	const std::string lamp =
		Run("Entity.Create", R"({"Name": "Lamp", "Components": {"PointLight": {}}})").Find("Entity")->AsString();
	Run("Selection.Set", With(R"({"Entities": [$1]})", {lamp}));
	Rest();
	const size_t steps = Steps();
	ClickAt(ValueOf("Color"));
	Rest();
	DragUntilEsc("hsv");
	const vec3 color = Get<PointLight>(lamp).Color;
	CHECK(color != PointLight().Color);
	DragValue("Intensity");
	CHECK(Get<PointLight>(lamp).Intensity < PointLight().Intensity);
	CHECK(Steps() == steps + 2);
	Undo();
	CHECK(Get<PointLight>(lamp).Intensity == PointLight().Intensity);
	CHECK(Get<PointLight>(lamp).Color == color);
}

TEST_CASE_FIXTURE(DetailsFixture, "What comes from outside is copied, replaced and restored with a click each")
{
	const auto counted = Tests::CountedAssets::AddTo(Editor->Assets());
	const AssetId paint = Tests::CountedAssets::Paint(), cube = Tests::CountedAssets::Mesh();
	const auto show = [&](AssetId asset)
	{
		Shared().SelectedAssets = {asset};
		Shared().IsAssetInDetails = true;
		Rest();
	};
	const auto replacing = [&](AssetId asset) { return Editor->Assets().Find(asset)->ReplacedBy; };
	show(paint);
	Click("Details/Make Editable");
	Rest();
	const AssetId copy = replacing(paint);
	REQUIRE(copy);
	CHECK_EQ(Editor->Assets().Find(copy)->Path, "Materials/Paint.material");
	CHECK_EQ(Shared().SelectedAssets, std::vector{copy}); // And what can be set of it is there.
	CHECK(Has("Details/Roughness"));
	CHECK_FALSE(Has(s_ReplacedBy));

	show(paint);
	CHECK(Has(s_ReplacedBy));
	CHECK_FALSE(Has("Details/Make Editable"));
	Click("Details/##reset");
	Rest();
	CHECK_FALSE(replacing(paint));
	CHECK(Has("Details/Make Editable"));
	Undo();
	CHECK_EQ(replacing(paint), copy);

	show(cube);
	CHECK(Has("Details/mesh preview"));
	const auto before = Steps();
	Click("Details/Preview");
	Rest();
	CHECK_FALSE(Has("Details/mesh preview"));
	CHECK(Has("Details/Make Editable"));
	show(paint);
	CHECK(Has("Details/material preview"));
	show(cube);
	CHECK_FALSE(Has("Details/mesh preview"));
	Click("Details/Preview");
	Rest();
	const ImVec2 center = PlaceOf("Details/mesh preview");
	Drag(center, {center.x + 60, center.y + 45});
	CHECK_EQ(Steps(), before);
	Click("Details/Make Editable");
	Rest();
	const AssetId model = replacing(cube);
	CHECK_EQ(Editor->Assets().Find(model)->Kind, "Model");
	CHECK(Has("Details/mesh preview"));
	CHECK(Has("Details/Paint")); // The material of the file.
	Click("Details/##reset");
	Rest();
	CHECK_NE((*Editor->Assets().Load<Mesh>(cube))->Parts[0].Material, paint);
	Undo();
	CHECK_EQ((*Editor->Assets().Load<Mesh>(cube))->Parts[0].Material, paint);
}

TEST_CASE_FIXTURE(DetailsFixture, "Of a file that is replaced there is nothing to set but what replaces it")
{
	const auto make = [&](const char* path)
	{
		return *AssetId::Parse(
			Run("Asset.Create", WriteJson(Json::MakeObject({{"Path", path}}))).Find("Asset")->AsString());
	};
	const AssetId old = make("Old.material"), other = make("Other.material");
	Shared().SelectedAssets = {old};
	Shared().IsAssetInDetails = true;
	Rest();
	CHECK(Has("Details/Roughness"));
	CHECK_FALSE(Has(s_ReplacedBy));
	Run("Asset.Replace", With(R"({"Assets": [$1], "By": $2})", {old.ToText(), other.ToText()}));
	Rest();
	CHECK_FALSE(Has("Details/Roughness"));
	CHECK(Has(s_ReplacedBy));
	Click("Details/##reset");
	Rest();
	CHECK(Has("Details/Roughness"));
}

TEST_CASE_FIXTURE(DetailsFixture, "What was set of a file is given up when that is replaced before the mouse lets go")
{
	const auto make = [&](const char* path)
	{
		const Image image(200, 200);
		const Result<AssetId> made = Editor->Assets().Create(path, EncodePng(image));
		REQUIRE(made.IsOk());
		return *made;
	};
	const AssetId old = make("Old.png"), other = make("Other.png");
	const auto settings = [&]
	{ return *static_cast<const TextureSettings*>(Editor->Assets().ReadValues(old)->Data()); };
	const TextureSettings before = settings();
	Shared().SelectedAssets = {old};
	Shared().IsAssetInDetails = true;
	Rest();
	Click("Details/Sheet");
	Rest();
	const ImVec2 at = ValueOf("Sheet.PixelsPerMeter");
	MoveTo(at);
	Button(true);
	MoveTo({at.x - 20, at.y});
	MoveTo({at.x - 40, at.y});
	Run("Asset.Replace", With(R"({"Assets": [$1], "By": $2})", {old.ToText(), other.ToText()}));
	Rest();
	Button(false);
	Rest();
	Run("Asset.Replace", With(R"({"Assets": [$1]})", {old.ToText()}));
	Rest();
	CHECK_EQ(settings().Sheet.PixelsPerMeter, before.Sheet.PixelsPerMeter);
	// And it does not come along with the next one.
	const size_t steps = Steps();
	const float row = PlaceOf("Details/Sheet.Margin").y;
	const auto x = std::ranges::find_if(Book.Items(), [&](const Ui::ItemBook::Item& item)
		{ return item.Window == "Details" && item.Label == "##x" && std::abs(item.Place.GetCenter().y - row) < 6; });
	REQUIRE(x != Book.Items().end());
	const ImVec2 margin = x->Place.GetCenter();
	ClickAt(margin);
	ClickAt(margin);
	Press(ImGuiMod_Ctrl | ImGuiKey_A);
	Type("20");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK_EQ(Steps(), steps + 1);
	CHECK_EQ(settings().Sheet.Margin.x, 20);
	CHECK_EQ(settings().Sheet.PixelsPerMeter, before.Sheet.PixelsPerMeter);
}

TEST_CASE_FIXTURE(DetailsFixture, "The menu of the Content Browser copies and restores several assets at once")
{
	const auto counted = Tests::CountedAssets::AddTo(Editor->Assets());
	const AssetId paint = Tests::CountedAssets::Paint(), cube = Tests::CountedAssets::Mesh();
	const auto replacing = [&](AssetId asset) { return Editor->Assets().Find(asset)->ReplacedBy; };
	const auto open = [&]
	{
		Shared().ShowAsset(paint);
		Rest();
		Hold(ImGuiMod_Ctrl, true);
		Click("Content Browser/Cube");
		Hold(ImGuiMod_Ctrl, false);
		Rest();
		Click("Content Browser/Paint", 1);
		Rest();
	};
	const auto item = [&](const char* name)
	{
		for (const Ui::ItemBook::Item& each : Book.Items())
			if (each.Label == name && each.Window != "Details")
				return std::optional(each.Place.GetCenter());
		return std::optional<ImVec2>();
	};
	open();
	CHECK_FALSE(item("Restore Original"));
	CHECK(item("Copy to Project"));
	REQUIRE(item("Make Editable"));
	ClickAt(*item("Make Editable"));
	Rest();
	CHECK(replacing(paint));
	CHECK(replacing(cube));
	open();
	CHECK_FALSE(item("Make Editable"));
	REQUIRE(item("Restore Original"));
	ClickAt(*item("Restore Original"));
	Rest();
	CHECK_FALSE(replacing(paint));
	CHECK_FALSE(replacing(cube));
}

TEST_CASE_FIXTURE(DetailsFixture, "A material of a model is exchanged and taken from the file again")
{
	std::filesystem::copy(PathFromUtf8(TESTS_FOLDER) / "Assets/Showcase", Editor->ProjectFolder() / "Showcase");
	Run("Asset.Refresh");
	const std::string paint = Run("Asset.Create", R"({"Path": "Paint.material"})").Find("Asset")->AsString();
	const AssetId model = Editor->Assets().FindFile("Showcase/Showcase.gltf")->Id;
	Shared().SelectedAssets = {model};
	Shared().IsAssetInDetails = true;
	Rest();
	const auto slots = [&]
	{
		const Result<AnyValue> settings = Editor->Assets().ReadValues(model);
		return static_cast<const ModelSettings*>(settings->Data())->Materials.size();
	};
	const auto choose = [&](const char* now, const std::string& next)
	{
		Click(std::format("Details/{}###asset", now));
		Click(next);
		Rest();
	};
	choose("From File", "From File"); // Which it is already.
	CHECK_EQ(slots(), 0);
	choose("From File", paint);
	CHECK_EQ(slots(), 1);
	choose("Paint", "From File");
	CHECK_EQ(slots(), 0);
}

TEST_SUITE_END();
