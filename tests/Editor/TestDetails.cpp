// The values of what is selected, in the panel Details: what is one step of the history there.
#include "Editor/WindowFixture.h"
#include "Engine/Assets/Material.h"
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

TEST_SUITE_END();
