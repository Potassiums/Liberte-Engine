// The values of what is selected, in the panel Details: what is one step of the history there.
#include "Editor/CountedAssets.h"
#include "Editor/WindowFixture.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Render/Components.h"

#include <doctest/doctest.h>

#include <algorithm>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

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
	CHECK_FALSE(Has("Details/Replaced By"));

	show(paint);
	CHECK_FALSE(Has("Details/Make Editable"));
	Click("Details/##reset");
	Rest();
	CHECK_FALSE(replacing(paint));
	CHECK(Has("Details/Make Editable"));
	Undo();
	CHECK_EQ(replacing(paint), copy);

	show(cube);
	Click("Details/Make Editable");
	Rest();
	const AssetId model = replacing(cube);
	CHECK_EQ(Editor->Assets().Find(model)->Kind, "Model");
	CHECK(Has("Details/Paint")); // The material of the file.
	Click("Details/##reset");
	Rest();
	CHECK_NE((*Editor->Assets().Load<Mesh>(cube))->Parts[0].Material, paint);
	Undo();
	CHECK_EQ((*Editor->Assets().Load<Mesh>(cube))->Parts[0].Material, paint);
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

TEST_SUITE_END();
