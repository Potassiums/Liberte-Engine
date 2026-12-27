// What a plugin adds to the window, as it is seen: its page, its lines, icons and handles in the viewport, its rows in
// Details and the pictures of its assets.
#include "Engine/Assets/BuiltIn.h"
#include "Render/ReferenceImage.h"
#include "Render/WindowStage.h"

#include <doctest/doctest.h>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct SeaStage : WindowStage
{
	explicit SeaStage(const std::filesystem::path& user)
		: WindowStage(
			  {1600, 900}, 1, MakeEngineSystems(), {.Places = {PathFromUtf8(TEST_PLUGINS)}, .User = user / "User"})
	{
		MakeProject();
		Run("Plugin.Use", R"({"Plugin": "example.buoys"})");
		for (const auto& [name, seconds] : {std::pair("Slow", 8.0), std::pair("Quick", 1.5), std::pair("Usual", 3.0)})
			Waves.push_back(Run("Asset.Create", WriteJson(Json::MakeObject({{"Path", std::format("{}.wave", name)},
													{"Values", Json::MakeObject({{"Seconds", seconds}})}})))
					.Find("Asset")
					->AsString());
	}
	std::string PlaceBuoy(const char* name, float x, double height)
	{
		return Run("Entity.Create",
			WriteJson(Json::MakeObject({{"Name", name},
				{"Components",
					Json::MakeObject({{"Transform", Json::MakeObject({{"Position", ToJson(vec3(x, 0, 0))}})},
						{"MeshRenderer", Json::MakeObject({{"Mesh", BuiltInMesh("Sphere").ToText()}})},
						{"example.buoys/Buoy", Json::MakeObject({{"Height", height}, {"Wave", Waves[1]}})}})}})))
			.Find("Entity")
			->AsString();
	}

	std::vector<std::string> Waves; // Their ids.
};

} // namespace

TEST_SUITE_BEGIN("PluginWindow");

TEST_CASE("What a plugin has in the viewport, in Details and in the Content Browser")
{
	const Tests::TemporaryFolder user;
	SeaStage stage(user.Path());
	stage.Run("Entity.Create",
		R"({"Name": "Sun", "Components": {"Transform": {"Rotation": [-42, 35, 0]}, "DirectionalLight": {}}})");
	stage.Run("Entity.Create", R"({"Name": "Sky", "Components": {"Atmosphere": {}}})");
	stage.PlaceBuoy("Left buoy", -3, 1);
	const std::string middle = stage.PlaceBuoy("Middle buoy", 0, 2);
	stage.PlaceBuoy("Right buoy", 3, 0.5);
	stage.Run("View.Set", R"({"From": [3, 3, 9], "At": [0, 0.5, 0]})");
	stage.Run("Selection.Set", R"({"Entities": [")" + middle + "\"]}");
	stage.Rest();
	stage.MoveTo({5, 895});
	CHECK(Tests::CheckAgainstReference("PluginWindow", stage.Picture()) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("Without a perspective the lines of plugins are seen wherever they lie")
{
	const Tests::TemporaryFolder user;
	SeaStage stage(user.Path());
	stage.Shared().Settings().Tool = GizmoTool::Select;
	// Behind the place from which one looks, and without anything that the scene itself has to be drawn from there for.
	const std::string buoy =
		stage
			.Run("Entity.Create", R"({"Name": "Buoy", "Components": {)"
								  R"("Transform": {"Position": [0, 0, 30]}, "example.buoys/Buoy": {"Height": 2}}})")
			.Find("Entity")
			->AsString();
	stage.Run("View.Set", R"({"From": [0, 0, 8], "At": [0, 0, 0], "IsOrthographic": true})");
	stage.Run("Selection.Set", R"({"Entities": [")" + buoy + "\"]}");
	stage.Rest();
	const ImVec2 middle = stage.PlaceOf("Viewport/marker " + buoy), top = stage.PlaceOf("Viewport/handle " + buoy);
	REQUIRE(middle.y - top.y > 60);
	stage.MoveTo({5, 895});
	const Image picture = stage.Picture();
	int blue = 0;
	for (int x = -4; x <= 4; x++)
	{
		const uint8_t* pixel = picture.At(uint32_t(middle.x + float(x)), uint32_t((middle.y + top.y) / 2));
		blue += pixel[2] > pixel[0] + 80 ? 1 : 0;
	}
	CHECK(blue > 0);
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The page of a plugin, with an asset that is worked on")
{
	const Tests::TemporaryFolder user;
	SeaStage stage(user.Path());
	stage.HalveBelowViewport();
	stage.DoubleClick("Content Browser/Slow");
	stage.Rest();
	stage.MoveTo({5, 895});
	CHECK(Tests::CheckAgainstReference("PluginPage", stage.Picture()) == "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_SUITE_END();
