// The panel Lighting, and the sun that is grabbed in the viewport.
#include "Editor/View/SceneLook.h"
#include "Editor/View/SunHandle.h"
#include "Editor/Window/CreateMenu.h"
#include "Editor/WindowFixture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Render/Components.h"
#include "Engine/Render/Fog.h"
#include "Engine/Render/GlobalIllumination.h"
#include "Engine/Render/Volume.h"
#include "Engine/Sky/Heavens.h"

TEST_SUITE_BEGIN("Lighting");

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct LightFixture : WindowFixture
{
	LightFixture() { MakeProject(); }
	std::string Put(const char* components, const char* name = "Heaven")
	{
		const std::string id = Run("Entity.Create",
			std::string(R"({"Name": ")") + name + R"(", "Parent": null, "Components": )" + components + "}")
								   .Find("Entity")
								   ->AsString();
		Run("Selection.Set", R"({"Entities": [")" + id + R"("]})");
		Rest();
		return id;
	}
	const World& Scene() { return Editor->Scene(); }
	template <class T>
	const T& The()
	{
		for (const World::OutlineEntry& entry : Scene().Outline())
			if (const T* found = Scene().TryGet<T>(entry.At))
				return *found;
		throw std::runtime_error("there is none");
	}
	void ShowPanel()
	{
		ClickTab("Lighting");
		Rest();
	}
	void TypeInto(std::string_view field, const char* text)
	{
		DoubleClick(field);
		Press(ImGuiMod_Ctrl | ImGuiKey_A);
		Type(text);
		Press(ImGuiKey_Enter);
		Rest();
	}
	size_t Steps() { return Editor->GetHistory().Steps().size(); }
	void LookFromTheSouth()
	{
		Run("View.Set", R"({"From": [0, 3, 10], "At": [0, 3, 0]})");
		Rest();
	}
};

} // namespace

TEST_CASE_FIXTURE(LightFixture, "The lighting begins with the few settings that matter most")
{
	Put(R"({"Atmosphere": {}, "PostProcessing": {}})");
	ShowPanel();
	CHECK_FALSE(Shared().Settings().AllLighting);
	CHECK(Has("Lighting/###Time of Day"));
	CHECK(Has("Lighting/###Light Shafts"));
	CHECK(Has("Lighting/###Haze"));
	Wheel(PlaceOf("Lighting/###Haze"), -2);
	CHECK(Has("Lighting/###Type"));
	Wheel(PlaceOf("Lighting/###Type"), -20);
	CHECK(Has("Lighting/###High Clouds"));
	CHECK(Has("Lighting/###Exposure"));
	CHECK(Has("Lighting/###Bloom"));
	Wheel(PlaceOf("Lighting/###Exposure"), 20);
	CHECK_FALSE(Has("Lighting/##search lighting"));

	const size_t before = Steps();
	TypeInto("Lighting/###Time of Day", "18.5");
	CHECK(The<Atmosphere>().Time == 18.5);
	CHECK(Steps() == before + 1);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(The<Atmosphere>().Time == 10);

	Click("Lighting/Advanced");
	Rest();
	CHECK(Shared().Settings().AllLighting);
	CHECK(Has("Lighting/##search lighting"));
	CHECK_FALSE(Has("Lighting/###Time of Day"));
	Click("Lighting/Simple");
	Rest();
	CHECK(Has("Lighting/###Time of Day"));
}

TEST_CASE_FIXTURE(LightFixture, "A click on a moon makes it that one, and it stays where it is")
{
	Put(R"({"Atmosphere": {}})");
	ShowPanel();
	const vec3 there = HeavensOf(The<Atmosphere>()).ToMoon;
	const size_t before = Steps();
	Click("Lighting/moon 4");
	Rest();
	CHECK_FALSE(The<Atmosphere>().MoonFollowsDate);
	CHECK(The<Atmosphere>().MoonPhase == 0.5f);
	CHECK(HeavensOf(The<Atmosphere>()).MoonLit == doctest::Approx(1));
	CHECK(glm::distance(HeavensOf(The<Atmosphere>()).ToMoon, there) < 0.12f);
	Click("Lighting/moon 1");
	Rest();
	CHECK(The<Atmosphere>().MoonPhase == 0.125f);
	CHECK(glm::distance(HeavensOf(The<Atmosphere>()).ToMoon, there) < 0.12f);
	CHECK(Steps() == before + 2);

	TypeInto("Lighting/###Shadow", "50"); // Of its other side.
	CHECK(The<Atmosphere>().MoonPhase == 0.75f);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(The<Atmosphere>().MoonPhase == 0.125f);

	// All between them as well, in one step.
	const ImVec2 from = PlaceOf("Lighting/moon 1"), to = PlaceOf("Lighting/moon 2");
	Drag(from, {(from.x + to.x) / 2, from.y});
	Rest();
	CHECK(The<Atmosphere>().MoonPhase == doctest::Approx(0.1875).epsilon(0.05));
	CHECK(Steps() == before + 3);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(The<Atmosphere>().MoonFollowsDate);
}

TEST_CASE_FIXTURE(LightFixture, "Without an atmosphere the simple lighting turns the scene's light")
{
	Put(R"({"Transform": {}, "DirectionalLight": {}})", "Lamp");
	Put(R"({"Sky": {}})", "Backdrop");
	ShowPanel();
	CHECK_FALSE(Has("Lighting/###Time of Day"));
	TypeInto("Lighting/###Height", "40");
	TypeInto("Lighting/###Direction", "-70");
	const vec3 toSun = The<Transform>().Rotation * vec3(0, 0, 1);
	CHECK(glm::degrees(std::asin(toSun.y)) == doctest::Approx(40).epsilon(0.001));
	CHECK(glm::degrees(std::atan2(toSun.x, toSun.z)) == doctest::Approx(-70).epsilon(0.001));
	const ImVec2 size = PlaceOf("Lighting/###Size");
	Drag(size, {size.x + 20, size.y}); // In small steps, as small as its values are.
	Rest();
	CHECK(The<DirectionalLight>().ShadowSoftness == doctest::Approx(0.08).epsilon(0.002));

	// For rays the same row says how wide it is in the sky.
	const float softness = The<DirectionalLight>().ShadowSoftness;
	Run("Project.Set", R"({"Values": {"Graphics.RayTracedShadows": true}})");
	Rest();
	TypeInto("Lighting/###Size", "2.5");
	CHECK(The<DirectionalLight>().Size == 2.5f);
	CHECK(The<DirectionalLight>().ShadowSoftness == softness);
}

TEST_CASE_FIXTURE(LightFixture, "A light below something that is turned shows where the sun stands in the world")
{
	const std::string parent = Put(R"({"Transform": {"Rotation": [90, 0, 0]}})", "Turned");
	const std::string light = Put(R"({"Transform": {}, "DirectionalLight": {}})", "Lamp");
	Run("Entity.Reparent", R"({"Entities": [")" + light + R"("], "Parent": ")" + parent + R"("})");
	ShowPanel();
	TypeInto("Lighting/###Height", "40");
	TypeInto("Lighting/###Direction", "-70");
	const Entity entity = Scene().Find(*EntityId::Parse(light));
	const vec3 toSun = glm::normalize(vec3(WorldMatrix(Scene(), entity) * vec4(0, 0, 1, 0)));
	CHECK(glm::degrees(std::asin(toSun.y)) == doctest::Approx(40).epsilon(0.001));
	CHECK(glm::degrees(std::atan2(toSun.x, toSun.z)) == doctest::Approx(-70).epsilon(0.001));
}

TEST_CASE_FIXTURE(LightFixture, "Light that bounces is added around the scene, and set where the other light is")
{
	Put((R"({"Transform": {"Position": [0, -0.1, 0], "Scale": [8, 0.2, 6]}, "MeshRenderer": {"Mesh": ")" +
			BuiltInMesh("Cube").ToText() + "\"}}")
			.c_str(),
		"Floor");
	ShowPanel();
	const size_t before = Steps();
	Click("Lighting/Add Global Illumination");
	Rest();
	CHECK(Steps() == before + 1);
	CHECK(glm::distance(The<GlobalIllumination>().Size, vec3(8, 2, 6)) < 0.02f);
	CHECK(Scene().NameOf(Scene().Find(Shared().Selected().back())) == "Global Illumination");
	CHECK_FALSE(Has("Lighting/Add Global Illumination"));

	Click("Lighting/Baked");
	Rest();
	CHECK(The<GlobalIllumination>().Mode == LightBounce::Baked);
	TypeInto("Lighting/###Spacing", "0.5");
	CHECK(The<GlobalIllumination>().Spacing == 0.5f);
	Run("Component.Set", R"({"Entities": [")" + Scene().IdOf(Scene().InOrder().front()).ToText() +
							 R"("], "Component": "Transform", "Values": {"Scale": [20, 0.2, 6]}})");
	Click("Lighting/Fit to Scene");
	Rest();
	CHECK(glm::distance(The<GlobalIllumination>().Size, vec3(20, 1, 6)) < 0.02f);
	CHECK(Has("Lighting/Bake###bake"));
	Click("Lighting/Advanced");
	Rest();
	CHECK(Has("Lighting/Fit to Scene"));
}

TEST_CASE_FIXTURE(LightFixture, "The simple lighting leaves out what is not seen")
{
	Put(R"({"Sky": {}, "DirectionalLight": {}, "Transform": {}})", "Plain");
	ShowPanel();
	CHECK(Has("Lighting/###Height"));
	CHECK(Has("Lighting/Plain Sky"));
	Put(R"({"Atmosphere": {}})");
	CHECK_FALSE(Has("Lighting/###Height"));
	CHECK_FALSE(Has("Lighting/Plain Sky"));
}

TEST_CASE_FIXTURE(LightFixture, "One choice covers the sky with clouds, in one step")
{
	Put(R"({"Atmosphere": {}})");
	ShowPanel();
	Wheel(PlaceOf("Lighting/###Haze"), -20);
	CHECK_FALSE(Has("Lighting/###Thickness")); // Of what there is none.
	const size_t before = Steps();
	const auto choose = [&](const char* type, const char* row = "Type")
	{
		Click(std::string("Lighting/###") + row);
		Rest();
		Click(std::string("##Combo_00/") + type);
		Rest();
	};
	choose("Storm");
	CHECK(Steps() == before + 1);
	CHECK(The<Atmosphere>().CloudCover == 0.4f);
	CHECK(The<Atmosphere>().CloudThickness == 9000);
	CHECK(The<Atmosphere>().CloudAnvil == 0.7f);
	CHECK(Has("Lighting/###Thickness"));
	TypeInto("Lighting/###Cover", "0.2"); // A type of one's own, of which the rest is kept.
	CHECK(The<Atmosphere>().CloudCover == 0.2f);
	CHECK(The<Atmosphere>().CloudThickness == 9000);
	choose("Fair");
	CHECK(The<Atmosphere>().CloudCover == 0.35f);
	CHECK(The<Atmosphere>().CloudThickness == 1400);
	choose("None");
	CHECK(The<Atmosphere>().CloudCover == 0);
	CHECK_FALSE(Has("Lighting/###Thickness"));
	CHECK(Steps() == before + 4);
	for (int i = 0; i < 4; i++)
		Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(The<Atmosphere>().CloudThickness == Atmosphere().CloudThickness);
}

TEST_CASE_FIXTURE(
	LightFixture, "Clouds of the middle layer have types of their own, and wind is there as soon as any are")
{
	Put(R"({"Atmosphere": {}})");
	ShowPanel();
	Wheel(PlaceOf("Lighting/###Haze"), -20);
	CHECK_FALSE(Has("Lighting/###Wind Speed"));
	CHECK_FALSE(Has("Lighting/###Middle Size"));
	Click("Lighting/###Middle Type");
	Rest();
	Click("##Combo_00/Ripples");
	Rest();
	const auto now = [&]() -> const Atmosphere& { return The<Atmosphere>(); };
	CHECK(now().MidCloudCover == 0.7f);
	CHECK(now().MidCloudPattern == CloudPattern::Waves);
	CHECK(now().CloudCover == 0);
	Wheel(PlaceOf("Lighting/###Middle Type"), -20);
	CHECK(Has("Lighting/###Middle Size"));
	CHECK(Has("Lighting/###Wind Speed"));
	CHECK_FALSE(Has("Lighting/###Middle Anvil"));
	Click("Lighting/###Middle Pattern");
	Rest();
	Click("##Combo_00/Lenses");
	Rest();
	CHECK(now().MidCloudPattern == CloudPattern::Lenses);
	CHECK(now().CloudPattern == CloudPattern::Scattered);
	TypeInto("Lighting/###Middle Height", "5000");
	CHECK(now().MidCloudHeight == 5000);
	CHECK(now().CloudHeight == Atmosphere().CloudHeight);
}

TEST_CASE_FIXTURE(LightFixture, "A bar goes as far as is usual, and a typed number as far as is valid")
{
	Put(R"({"Atmosphere": {}, "PostProcessing": {"Exposure": 9}})");
	ShowPanel();
	Wheel(PlaceOf("Lighting/###Haze"), -20);
	const auto now = [&] { return The<PostProcessing>().Exposure; };
	// There and back again in one drag, which begins beyond the usual end.
	const ImVec2 at = PlaceOf("Lighting/###Exposure");
	MoveTo(at);
	Button(true);
	MoveTo({at.x - 60, at.y});
	MoveTo({at.x - 120, at.y});
	const float lowest = now();
	CHECK(lowest < 5);
	MoveTo({at.x - 60, at.y});
	MoveTo({at.x - 10, at.y});
	CHECK(now() > 5);
	Button(false);
	Rest();
	TypeInto("Lighting/###Exposure", "20");
	CHECK(now() == 20);
	TypeInto("Lighting/###Exposure", "80");
	CHECK(now() == 30); // The most there is.

	// Small ones go in small steps.
	const ImVec2 glow = PlaceOf("Lighting/###Bloom");
	Drag(glow, {glow.x + 20, glow.y});
	Rest();
	CHECK(The<PostProcessing>().Bloom == doctest::Approx(0.065).epsilon(0.002));
}

TEST_CASE_FIXTURE(LightFixture, "The curve of bright light is set in the lighting")
{
	Put(R"({"PostProcessing": {}})");
	ShowPanel();
	const size_t before = Steps();
	Click("Lighting/###Auto Exposure");
	Rest();
	CHECK(The<PostProcessing>().AutoExposure);
	TypeInto("Lighting/###Contrast", "1.2");
	TypeInto("Lighting/###Shadows", "0.3");
	TypeInto("Lighting/###Highlights", "-0.4");
	TypeInto("Lighting/###Saturation", "3"); // More than the bar reaches.
	CHECK(Steps() == before + 5);
	const PostProcessing& now = The<PostProcessing>();
	CHECK(now.Contrast == 1.2f);
	CHECK(now.Shadows == 0.3f);
	CHECK(now.Highlights == -0.4f);
	CHECK(now.Saturation == 3);
	CHECK(now.Exposure == 0);
	CHECK(now.Tone == Tonemapper::Filmic);
	Click("Lighting/Neutral");
	Rest();
	CHECK(The<PostProcessing>().Tone == Tonemapper::Neutral);
	CHECK(Steps() == before + 6);
}

TEST_CASE_FIXTURE(LightFixture, "A new volume for effects begins as what is seen, and its settings are in the lighting")
{
	Put(R"({"PostProcessing": {"Exposure": 1, "Bloom": 0.2}})", "Effects");
	Put(R"({"Volume": {"Priority": 4}, "PostProcessing": {"Exposure": 7}, "Transform": {"Position": [500, 0, 0]}})",
		"Far Room");
	const ComponentType& type = *Scene().Registry().Find("PostProcessing");
	const auto named = [&](std::string_view name)
	{
		for (const World::OutlineEntry& entry : Scene().Outline())
			if (Scene().NameOf(entry.At) == name)
				return entry.At;
		return Entity::None;
	};
	const vec3 eye = Editor->View().Position;
	CHECK(SeenFrom(Scene(), type, eye) == named("Effects"));
	CHECK(SeenFrom(Scene(), type, vec3(500, 0, 0)) == named("Far Room"));

	const size_t before = Steps();
	Shared().Actions.Run(Ui::ActionId::Create);
	Rest();
	Type("post process vol");
	Press(ImGuiKey_Enter);
	Rest();
	CHECK(Steps() == before + 1);
	const Entity made = named("Post Process Volume");
	REQUIRE(made != Entity::None);
	CHECK(Shared().Selected() == std::vector{Scene().IdOf(made)});
	CHECK(Scene().TryGet<Volume>(made)->IsEverywhere);
	CHECK(Scene().TryGet<Volume>(made)->Priority == 5);
	CHECK(*Scene().Read(made, "PostProcessing") == *Scene().Read(named("Effects"), "PostProcessing"));
	for (const vec3 place : {eye, vec3(500, 0, 0), vec3(-3000)})
		CHECK(SeenFrom(Scene(), type, place) == made);

	// What is set in the few settings is what one sees.
	ShowPanel();
	TypeInto("Lighting/###Exposure", "-2");
	CHECK(Scene().TryGet<PostProcessing>(made)->Exposure == -2);
	CHECK(Scene().TryGet<PostProcessing>(named("Effects"))->Exposure == 1);
}

TEST_CASE_FIXTURE(LightFixture, "What has no effect where the view is says why")
{
	const vec3 eye = Editor->View().Position;
	const auto why = [&](const std::string& id, const char* component)
	{ return WhyUnseen(Scene(), Scene().Find(*EntityId::Parse(id)), *Scene().Registry().Find(component), eye); };
	const std::string first = Put(R"({"PostProcessing": {}, "Fog": {}})", "First"),
					  second = Put(R"({"PostProcessing": {}, "PointLight": {}})", "Second");
	CHECK_EQ(why(first, "PostProcessing"), "");
	CHECK_EQ(why(second, "PointLight"), "");
	CHECK_EQ(why(second, "PostProcessing"),
		"Not used: \"First\" already has one, and only the first one in the Outliner applies. To use both, put this "
		"one in a Volume");

	const std::string volume = Put(R"({"Volume": {}, "Transform": {"Position": [500, 0, 0]}})", "Room");
	CHECK(why(volume, "Volume").starts_with("This volume changes nothing yet"));
	Run("Component.Add", R"({"Entities": [")" + volume + R"("], "Component": "Fog"})");
	CHECK(why(volume, "Volume").starts_with("The view is outside this volume"));
	CHECK_EQ(why(volume, "Fog"), "Only applies inside the volume \"Room\", and the view is outside it");
	CHECK_EQ(why(first, "Fog"), "");
	Run("Component.Set",
		R"({"Entities": [")" + volume + R"("], "Component": "Volume", "Values": {"IsEverywhere": true}})");
	CHECK_EQ(why(volume, "Volume"), "");
	CHECK_EQ(why(volume, "Fog"), "");
	CHECK_EQ(why(first, "Fog"), "The volume \"Room\" replaces this where the view is now");
	Put(R"({"Volume": {"IsEverywhere": true, "Priority": 1}, "Fog": {}})", "Hall");
	CHECK_EQ(why(volume, "Volume"),
		"The volume \"Hall\" replaces this where the view is now. Give this volume a higher Priority to see it");

	const std::string sun = Put(R"({"DirectionalLight": {}})", "Sun");
	CHECK_EQ(why(sun, "DirectionalLight"), "");
	const std::string air = Put(R"({"Atmosphere": {}})", "Air");
	CHECK_EQ(why(air, "Atmosphere"), "");
	CHECK_EQ(why(Put(R"({"Atmosphere": {}})", "More Air"), "Atmosphere"),
		"Not used: \"Air\" already has one, and only the first one in the Outliner applies");
	CHECK_EQ(why(sun, "DirectionalLight"), "Not visible: \"Air\" has an Atmosphere, which has its own sun");
}

TEST_CASE_FIXTURE(LightFixture, "Esc brings back what was dragged, and not the colour before it")
{
	Put(R"({"Atmosphere": {}})");
	ShowPanel();
	const Atmosphere standard;
	const size_t before = Steps();
	Click("Lighting/###Color");
	Rest();
	DragUntilEsc("hsv"); // It closes the colours, and leaves the one that was reached.
	CHECK_FALSE(Has("hsv"));
	const vec3 color = The<Atmosphere>().Color;
	CHECK(color != standard.Color);
	CHECK(Steps() == before + 1);
	DragUntilEsc("Lighting/###Brightness");
	CHECK(The<Atmosphere>().SunIntensity == standard.SunIntensity);
	CHECK(The<Atmosphere>().Color == color);
	CHECK(Steps() == before + 1);
}

TEST_CASE_FIXTURE(LightFixture, "The sun's icon is moved, and the sun stays")
{
	Put(R"({"Atmosphere": {}})");
	LookFromTheSouth();
	Press(ImGuiKey_W);
	Rest();
	const Atmosphere before = The<Atmosphere>();
	const size_t steps = Steps();
	const ImVec2 arrow = PlaceOf("Viewport/Move X");
	Drag(arrow, {arrow.x + 80, arrow.y});
	Rest();
	CHECK(The<Atmosphere>() == before);
	const vec3 place = The<Transform>().Position;
	CHECK(place.x > 0.2f);
	CHECK(place.y == doctest::Approx(3));
	CHECK(Steps() == steps + 1);
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK_THROWS(The<Transform>());

	// Esc puts it back as well, without a trace.
	MoveTo(PlaceOf("Viewport/Move X"));
	Button(true);
	MoveTo({arrow.x + 40, arrow.y});
	MoveTo({arrow.x + 80, arrow.y});
	CHECK(The<Transform>().Position.x > 0.2f);
	Press(ImGuiKey_Escape);
	Button(false);
	Rest();
	CHECK_THROWS(The<Transform>());
	CHECK(Steps() == steps);
}

TEST_CASE_FIXTURE(LightFixture, "The sun's icon is found although it has no place of its own")
{
	const std::string id = Put(R"({"Atmosphere": {}})");
	Run("View.Set", R"({"From": [40, 3, 0], "At": [80, 3, 0]})");
	Run("View.Frame", R"({"Entities": [")" + id + R"("]})");
	Rest();
	const ImRect picture = Item("Viewport/picture").Place;
	const ImVec2 icon = PlaceOf("Viewport/icon " + id), middle = picture.GetCenter();
	CHECK(std::abs(icon.x - middle.x) < 3);
	CHECK(std::abs(icon.y - middle.y) < 3);
	Run("Selection.Set", R"({"Entities": []})");
	Rest();
	ClickAt(icon);
	REQUIRE(Shared().Selected().size() == 1);
	CHECK(Shared().Selected().front().ToText() == id);
}

TEST_CASE_FIXTURE(LightFixture, "Whoever turns the sun's icon turns the sun")
{
	const std::string id = Put(R"({"Atmosphere": {}, "Transform": {"Position": [0, 3, 0]}})");
	LookFromTheSouth();
	Press(ImGuiKey_E);
	Rest();
	const Transform place = The<Transform>();
	const vec3 before = HeavensOf(The<Atmosphere>()).ToSun;
	const size_t steps = Steps();
	const ImVec2 ring = PlaceOf("Viewport/Rotate Y");
	Drag(ring, {ring.x + 60, ring.y});
	Rest();
	const vec3 after = HeavensOf(The<Atmosphere>()).ToSun;
	CHECK(glm::distance(before, after) > 0.05f);
	CHECK(after.y == doctest::Approx(before.y).epsilon(0.01)); // Around the vertical it stays as high.
	CHECK(The<Transform>().Position == place.Position);
	CHECK(The<Transform>().Rotation == place.Rotation);
	CHECK(Steps() == steps + 1);
	CHECK(Editor->GetHistory().Steps().back().Label == "Rotate the sun");
	Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(HeavensOf(The<Atmosphere>()).ToSun == before);
}

TEST_CASE_FIXTURE(LightFixture, "Whoever makes the sun's icon larger makes the sun larger")
{
	Put(R"({"Atmosphere": {}, "Transform": {"Position": [0, 3, 0]}})");
	LookFromTheSouth();
	Press(ImGuiKey_R);
	Rest();
	const ImVec2 middle = PlaceOf("Viewport/picture"), handle = PlaceOf("Viewport/Scale X");
	Drag(handle, {handle.x + (handle.x - middle.x), handle.y});
	Rest();
	CHECK(The<Atmosphere>().SunSize > 1.5f);
	CHECK(The<Transform>().Scale == vec3(1));
}

TEST_CASE_FIXTURE(LightFixture, "The scale of a directional light softens its shadows")
{
	Put(R"({"DirectionalLight": {}, "Transform": {"Position": [0, 3, 0]}})", "Lamp");
	LookFromTheSouth();
	Press(ImGuiKey_R);
	Rest();
	const ImVec2 middle = PlaceOf("Viewport/picture"), handle = PlaceOf("Viewport/Scale X");
	Drag(handle, {handle.x + (handle.x - middle.x), handle.y});
	Rest();
	CHECK(The<DirectionalLight>().ShadowSoftness > 0.045f);
	CHECK(The<Transform>().Scale == vec3(1));

	// Rays ask how large it is.
	const float softness = The<DirectionalLight>().ShadowSoftness;
	Run("Project.Set", R"({"Values": {"Graphics.RayTracedShadows": true}})");
	Rest();
	Drag(handle, {handle.x + (handle.x - middle.x), handle.y});
	Rest();
	CHECK(The<DirectionalLight>().Size > 0.8f);
	CHECK(The<DirectionalLight>().ShadowSoftness == softness);
	CHECK(The<Transform>().Scale == vec3(1));
}

TEST_SUITE_END();
