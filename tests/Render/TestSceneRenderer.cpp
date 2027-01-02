#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Material.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Render/Passes.h"
#include "Engine/Render/RenderAssets.h"
#include "Engine/Render/SpriteComponents.h"
#include "Render/ReferenceImage.h"
#include "Render/Stage.h"
#include "Unit/GltfMaker.h"

#include <doctest/doctest.h>

#include <algorithm>

using namespace Engine;
using Tests::CheckAgainstReference;
using Tests::Stage;

TEST_SUITE_BEGIN("Scenes");

namespace
{

// Only what a surface sends back, so that it can be compared with what was worked out by hand.
PostProcessing Plain()
{
	PostProcessing effects;
	effects.Tone = Tonemapper::None;
	effects.Bloom = 0;
	effects.Occlusion = 0;
	effects.AntiAliasing = false;
	return effects;
}

Sky Night()
{
	Sky sky;
	sky.Color = vec3(0);
	return sky;
}

float LightAt(const Image& image, uint32_t x, uint32_t y)
{
	const float value = static_cast<float>(image.At(x, y)[1]) / 255;
	return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
}
float LightInMiddle(const Image& image)
{
	return LightAt(image, image.Width / 2, image.Height / 2);
}

// A white, matt floor seen from straight above.
void SetFloor(Stage& stage)
{
	stage.Put("Floor", "Plane", {.Color = vec4(1), .Roughness = 1}, vec3(0), vec3(0), vec3(50));
	stage.Eye.Position = vec3(0, 5, 0);
	stage.Eye.Rotation = FromEulerDegrees({-90, 0, 0});
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky(Night());
}

} // namespace

// --- pictures that were looked at ---

TEST_CASE("Shapes in the light of a sun and a sky")
{
	Stage stage;
	stage.Put("Floor", "Plane", {.Color = vec4(0.5f, 0.5f, 0.5f, 1), .Roughness = 0.9f}, vec3(0), vec3(0), vec3(20));
	stage.Put("Red", "Sphere", {.Color = vec4(0.8f, 0.1f, 0.05f, 1), .Roughness = 0.3f}, vec3(-1.3f, 0.5f, 0));
	stage.Put(
		"Gold", "Cone", {.Color = vec4(1, 0.72f, 0.3f, 1), .Metallic = 1, .Roughness = 0.3f}, vec3(-0.1f, 0.5f, 0));
	stage.Put("Box", "Cube", {.Color = vec4(0.1f, 0.3f, 0.7f, 1), .Roughness = 0.6f}, vec3(1.1f, 0.5f, -0.3f),
		vec3(0, 30, 0));
	stage.Put(
		"Pillar", "Cylinder", {.Color = vec4(0.2f, 0.6f, 0.3f, 1)}, vec3(2.3f, 1, -1.5f), vec3(0), vec3(0.6f, 2, 0.6f));
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-40, 60, 0)));
	stage.Look(vec3(0.5f, 2.2f, 5), vec3(0.2f, 0.5f, 0));
	CHECK_EQ(CheckAgainstReference("Shapes", stage.Picture()), "");
	CHECK_EQ(CheckAgainstReference("ShapesNormals", stage.Picture({640, 360}, RenderShow::Normals)), "");
	CHECK_EQ(CheckAgainstReference("ShapesOcclusion", stage.Picture({640, 360}, RenderShow::Occlusion)), "");

	stage.Eye.Lens.Kind = Projection::Orthographic;
	stage.Eye.Lens.Height = 4;
	CHECK_EQ(CheckAgainstReference("ShapesOrthographic", stage.Picture()), "");
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A glTF scene with everything in it")
{
	Stage stage({"Showcase", "Skies"});
	stage.PutModel("Showcase/Showcase.gltf");
	stage.SetSky({.Texture = stage.Id("Skies/kloofendal_48d_partly_cloudy_puresky.hdr"), .Intensity = 0.5f});
	CHECK_EQ(CheckAgainstReference("Showcase", stage.Picture(), stage.WithTextures()), "");
	stage.Scene->Remove<DirectionalLight>(stage.Find("Sun"));
	stage.SetSky({.Texture = stage.Id("Skies/studio_small_09.hdr")});
	CHECK_EQ(CheckAgainstReference("ShowcaseStudio", stage.Picture(), stage.WithTextures()), "");
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Shadows of a sun, a spot light and a point light")
{
	Stage stage({"Showcase"});
	const Material grey{.Color = vec4(0.7f, 0.7f, 0.7f, 1), .Roughness = 0.9f};
	stage.Put("Floor", "Plane", grey, vec3(0), vec3(0), vec3(30));
	stage.Put("Wall", "Cube", grey, vec3(0, 1.5f, -3), vec3(0), vec3(12, 3, 0.2f));
	stage.Put("Pillar", "Cylinder", grey, vec3(-0.6f, 0.75f, 0), vec3(0), vec3(0.3f, 1.5f, 0.3f));
	stage.Put("Ball", "Sphere", grey, vec3(0.8f, 0.9f, -0.5f), vec3(0), vec3(0.6f));
	// Its shadow has to have the holes as well.
	const Entity leaf = stage.Put("Leaf", vec3(-2.4f, 0.95f, -0.5f), vec3(0, 60, 0));
	stage.Scene->Add<MeshRenderer>(leaf, {stage.Id("Showcase/Showcase.gltf", "Mesh", "Leaf"), {}, true});
	stage.SetSky({.Color = vec3(0.03f)});
	stage.Look(vec3(0, 3.2f, 6.5f), vec3(0, 0.7f, -0.5f));

	const Entity lamp = stage.Put("Sun", vec3(0), vec3(-35, -60, 0));
	stage.Scene->Add<DirectionalLight>(lamp);
	CHECK_EQ(CheckAgainstReference("ShadowsOfSun", stage.Picture()), "");
	stage.Scene->Remove<DirectionalLight>(lamp);

	*stage.Scene->TryGet<Transform>(lamp) = {vec3(-3.5f, 3, 2.5f), FromEulerDegrees({-32, -48, 0}), vec3(1)};
	stage.Scene->Add<SpotLight>(lamp, {.Intensity = 120, .Range = 20, .InnerAngle = 25, .OuterAngle = 35});
	CHECK_EQ(CheckAgainstReference("ShadowsOfSpot", stage.Picture()), "");
	stage.Scene->Remove<SpotLight>(lamp);

	*stage.Scene->TryGet<Transform>(lamp) = {vec3(0.1f, 1.1f, 0.5f), quat(1, 0, 0, 0), vec3(1)};
	stage.Scene->Add<PointLight>(lamp, {.Intensity = 15, .Range = 20, .CastsShadows = true});
	CHECK_EQ(CheckAgainstReference("ShadowsOfPoint", stage.Picture()), "");
	CHECK_EQ(stage.Renderer->Statistics().LampShadowMaps, 6);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("What stands between the sun and what the camera sees throws its whole shadow")
{
	// Close to the floor the first shadow map is small, so that all or a part of the box lies outside, towards the sun.
	for (const float height : {1.5f, 5.0f, 20.0f, 80.0f})
	{
		Stage stage;
		SetFloor(stage);
		stage.Put("Box", "Cube", {.Color = vec4(1)}, vec3(0, height * 0.5f, 0), vec3(0), vec3(1, height, 1));
		stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-45, 90, 0)), {.Intensity = 3.14f});
		stage.Eye.Position = vec3(-1.2f, 0.6f, 0); // The light comes from +X, the shadow falls towards -X.
		CHECK_MESSAGE(LightInMiddle(stage.Picture({64, 64})) < 0.01f, height);
		stage.Eye.Position = vec3(-1.2f, 0.6f, 3); // Beside it.
		CHECK_MESSAGE(LightInMiddle(stage.Picture({64, 64})) > 0.5f, height);
		CHECK_EQ(stage.Errors(), 0);
	}
}

TEST_CASE("Every roughness, of metal and of plastic")
{
	Stage stage({"Skies"});
	for (int metal = 0; metal < 2; metal++)
		for (int i = 0; i < 7; i++)
			stage.Put(std::format("Ball{}{}", metal, i).c_str(), "Sphere",
				{.Color = metal ? vec4(0.95f, 0.85f, 0.7f, 1) : vec4(0.1f, 0.25f, 0.6f, 1),
					.Metallic = static_cast<float>(metal),
					.Roughness = static_cast<float>(i) / 6},
				vec3((static_cast<float>(i) - 3) * 1.1f, metal ? 0.6f : -0.6f, 0));
	stage.SetSky({.Texture = stage.Id("Skies/studio_small_09.hdr")});
	stage.Look(vec3(0, 0, 9), vec3(0), 26);
	CHECK_EQ(CheckAgainstReference("Roughness", stage.Picture()), "");
	CHECK_EQ(stage.Errors(), 0);
}

// --- pictures that were worked out ---

TEST_CASE("A white thing in white surroundings cannot be seen")
{
	// Everything that falls on it has to come back, whatever it is made of.
	Stage stage;
	stage.SetSky({.Color = vec3(0.5f)});
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	const Entity ball = stage.Put("Ball", vec3(0));
	stage.Scene->Add<MeshRenderer>(ball, {BuiltInMesh("Sphere"), {AssetId{}}, true});
	stage.Look(vec3(0, 0, 2), vec3(0));
	for (const float metalness : {0.0f, 1.0f})
		for (const float roughness : {0.0f, 0.2f, 0.5f, 0.8f, 1.0f})
		{
			CAPTURE(metalness);
			CAPTURE(roughness);
			stage.Scene->TryGet<MeshRenderer>(ball)->Materials[0] =
				stage.Add("White", {.Color = vec4(1), .Metallic = metalness, .Roughness = roughness});
			const Image image = stage.Picture({100, 100});
			CHECK_EQ(LightAt(image, 1, 1), doctest::Approx(0.5).epsilon(0.02));
			CHECK_EQ(LightInMiddle(image), doctest::Approx(0.5).epsilon(0.03));
			CHECK_EQ(LightAt(image, 78, 50), doctest::Approx(0.5).epsilon(0.05)); // Close to its edge.
		}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Lights are as bright as their units say")
{
	Stage stage;
	SetFloor(stage);
	const Entity light = stage.Put("Light", vec3(0, 2, 0), vec3(-90, 0, 0));
	const float pi = glm::pi<float>();
	// A matt surface sends back 1/pi of what falls on it to each side.
	stage.Scene->Add<DirectionalLight>(light, {.Intensity = 0.5f * pi});
	CHECK_EQ(LightInMiddle(stage.Picture({64, 64})), doctest::Approx(0.5).epsilon(0.05));
	stage.Scene->TryGet<Transform>(light)->Rotation = FromEulerDegrees({-30, 0, 0});
	CHECK_EQ(LightInMiddle(stage.Picture({64, 64})), doctest::Approx(0.25).epsilon(0.05));
	stage.Scene->Remove<DirectionalLight>(light);

	// A candela two metres away gives a quarter of a lux.
	stage.Scene->Add<PointLight>(light, {.Intensity = 2 * pi, .Range = 1000});
	CHECK_EQ(LightInMiddle(stage.Picture({64, 64})), doctest::Approx(0.5).epsilon(0.05));
	stage.Scene->Remove<PointLight>(light);
	stage.Scene->TryGet<Transform>(light)->Rotation = FromEulerDegrees({-90, 0, 0});
	stage.Scene->Add<SpotLight>(light, {.Intensity = 2 * pi, .Range = 1000});
	CHECK_EQ(LightInMiddle(stage.Picture({64, 64})), doctest::Approx(0.5).epsilon(0.05));
	stage.Scene->Remove<SpotLight>(light);

	stage.SetSky({.Color = vec3(0.25f), .Intensity = 2});
	CHECK_EQ(LightInMiddle(stage.Picture({64, 64})), doctest::Approx(0.5).epsilon(0.05));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Exposure makes a bright scene and a dark one look alike")
{
	Stage stage;
	stage.Put("Floor", "Plane", {}, vec3(0), vec3(0), vec3(20));
	stage.Put("Ball", "Sphere", {.Color = vec4(0.7f, 0.2f, 0.1f, 1), .Roughness = 0.4f}, vec3(0, 0.5f, 0));
	DirectionalLight& sun = stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-50, 30, 0)));
	Sky sky;
	stage.SetSky(sky);
	PostProcessing& effects = stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"));
	stage.Look(vec3(0, 1.5f, 4), vec3(0, 0.4f, 0));
	const auto brighten = [&](float factor)
	{
		sun.Intensity = 3 * factor;
		sky.Intensity = factor;
		stage.SetSky(sky);
	};
	const Image usual = stage.Picture({160, 90});
	brighten(1024);
	effects.Exposure = -10;
	CHECK_LE(Compare(usual, stage.Picture({160, 90}), 0).Greatest, 1);

	effects.Exposure = 0;
	effects.AutoExposure = true;
	effects.DarkestExposure = -20;
	effects.BrightestExposure = 20;
	const Image bright = stage.Picture({160, 90});
	brighten(1.0f / 64);
	CHECK_LE(Compare(bright, stage.Picture({160, 90}), 3).Share, 0.001); // A pixel at an edge may turn.
	effects.Exposure = -2;
	CHECK_LT(LightInMiddle(stage.Picture({160, 90})), 0.5f * LightInMiddle(bright));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("The settings of the tone curve go by middle grey and leave it as it is")
{
	Stage stage;
	stage.SetSky(Night());
	PostProcessing& effects = stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.Look(vec3(0, 0, 3), vec3(0));
	// What is seen of a colour, for each channel.
	const auto seen = [&](vec3 color)
	{
		const Entity wall =
			stage.Put("Wall", "Plane", {.IsUnlit = true, .Color = vec4(color, 1)}, vec3(0), vec3(90, 0, 0), vec3(10));
		const Image image = stage.Picture({32, 32});
		stage.Scene->Destroy(wall);
		vec3 light;
		for (int i = 0; i < 3; i++)
		{
			const float value = static_cast<float>(image.At(16, 16)[i]) / 255;
			light[i] = value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
		}
		return light;
	};
	const auto greyOf = [&](float grey) { return seen(vec3(grey)).y; };
	const PostProcessing standard = effects;
	const auto set = [&](float contrast, float shadows, float highlights)
	{
		effects = standard;
		effects.Contrast = contrast;
		effects.Shadows = shadows;
		effects.Highlights = highlights;
		CHECK(greyOf(0.18f) == doctest::Approx(0.18).epsilon(0.03));
	};
	set(2, 0, 0); // Twice as many doublings from the grey.
	CHECK(greyOf(0.36f) == doctest::Approx(0.72).epsilon(0.03));
	CHECK(greyOf(0.09f) == doctest::Approx(0.045).epsilon(0.05));
	set(0.5f, 0, 0);
	CHECK(greyOf(0.72f) == doctest::Approx(0.36).epsilon(0.03));
	set(1, 1, 0); // Two doublings away it is 0.6 of one.
	CHECK(greyOf(0.045f) == doctest::Approx(0.18 * std::exp2(-1.4)).epsilon(0.05));
	CHECK(greyOf(0.72f) == doctest::Approx(0.72).epsilon(0.03));
	set(1, 0, -1);
	CHECK(greyOf(0.72f) == doctest::Approx(0.18 * std::exp2(1.4)).epsilon(0.03));
	CHECK(greyOf(0.045f) == doctest::Approx(0.045).epsilon(0.05));
	// Black stays black, and nothing overtakes anything else.
	for (const auto& [shadows, highlights] : {std::pair(1.0f, 1.0f), std::pair(-1.0f, -1.0f)})
	{
		set(1, shadows, highlights);
		CHECK(greyOf(0) < 0.001f);
		float last = -1;
		for (const float grey : {0.01f, 0.03f, 0.08f, 0.15f, 0.2f, 0.3f, 0.45f, 0.6f})
		{
			const float now = greyOf(grey);
			CHECK(now > last);
			last = now;
		}
	}
	effects = standard;
	const vec3 color(0.6f, 0.2f, 0.1f);
	const float bright = glm::dot(color, vec3(0.2126f, 0.7152f, 0.0722f));
	for (const float saturation : {0.0f, 0.5f, 1.0f, 1.2f})
	{
		effects.Saturation = saturation;
		const vec3 now = seen(color), wanted = glm::mix(vec3(bright), color, saturation);
		for (int i = 0; i < 3; i++)
			CHECK(now[i] == doctest::Approx(wanted[i]).epsilon(0.04));
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("What is transparent is mixed from the back to the front")
{
	Stage stage;
	stage.SetSky(Night());
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	const auto pane = [&](const char* name, vec3 color, float z)
	{
		Material material{.Mode = MaterialMode::Transparent, .IsUnlit = true, .Color = vec4(color, 0.5f)};
		stage.Put(name, "Plane", material, vec3(0, 0, z), vec3(90, 0, 0), vec3(3));
	};
	pane("Near", vec3(0, 1, 0), 1);
	pane("Far", vec3(1, 0, 0), -1);
	pane("Farthest", vec3(0, 0, 1), -2);
	stage.Look(vec3(0, 0, 4), vec3(0));
	const Image image = stage.Picture({64, 64});
	const uint8_t* pixel = image.At(32, 32);
	CHECK_EQ(int(pixel[1]), 188); // Half of it green,
	CHECK_EQ(int(pixel[0]), 137); // a quarter red,
	CHECK_EQ(int(pixel[2]), 99);  // and an eighth blue.
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("The same scene gives the same picture every time")
{
	Stage stage({"Showcase"});
	stage.PutModel("Showcase/Showcase.gltf");
	const Image first = stage.Picture({320, 180});
	CHECK_EQ(Compare(first, stage.Picture({320, 180}), 0).Greatest, 0);
}

// --- what is wrong or unusual ---

TEST_CASE("What is missing is drawn so that nobody overlooks it")
{
	Stage stage;
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.Look(vec3(0, 0, 3), vec3(0));
	const Entity thing = stage.Put("Thing", vec3(0));
	const auto isMagenta = [&]
	{
		const Image image = stage.Picture({64, 64});
		for (uint32_t x = 24; x < 40; x++) // It is checkered.
			if (image.At(x, 32)[0] == 255 && image.At(x, 32)[1] == 0 && image.At(x, 32)[2] == 255)
				return true;
		return false;
	};
	Log::SetEcho(false);
	stage.Scene->Add<MeshRenderer>(thing, {AssetId{0x1234}, {}, true}); // No such mesh.
	CHECK(isMagenta());
	*stage.Scene->TryGet<MeshRenderer>(thing) = {BuiltInMesh("Cube"), {AssetId{0x1234}}, true}; // No such material.
	CHECK(isMagenta());
	Material material;
	material.ColorTexture = AssetId{0x1234}; // No such texture.
	stage.Scene->TryGet<MeshRenderer>(thing)->Materials = {stage.Add("Broken", material)};
	CHECK(isMagenta());
	material = {.Detail = MaterialDetail::Multiply, .DetailTexture = AssetId{0x1234}}; // Nor for its second layer.
	stage.Scene->TryGet<MeshRenderer>(thing)->Materials = {stage.Add("BrokenDetail", material)};
	CHECK(isMagenta());
	stage.Scene->TryGet<MeshRenderer>(thing)->Materials = {};
	CHECK_FALSE(isMagenta());

	stage.SetSky({.Texture = AssetId{0x1234}});
	CHECK_GT(int(stage.Picture({64, 64}).At(1, 1)[0]), 200);
	Log::SetEcho(true);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A second layer whose texture is missing is none, so that no shader looks for that")
{
	Stage stage;
	Material material{.Detail = MaterialDetail::Multiply, .DetailTexture = AssetId{0x1234}};
	const AssetId broken = stage.Add("Broken", material);
	nvrhi::IDevice* const device = stage.Card->Nvrhi();
	RenderAssets assets(device, stage.Assets);
	assets.IsQuiet = true;
	const nvrhi::CommandListHandle commands = device->createCommandList();
	commands->open();
	assets.Begin(commands);
	const uint32_t index = assets.GetMaterial(broken).Index;
	assets.End();
	const nvrhi::BufferHandle read = device->createBuffer(nvrhi::BufferDesc()
			.setDebugName("MaterialRead")
			.setByteSize(sizeof(Shaders::MaterialData))
			.setCpuAccess(nvrhi::CpuAccessMode::Read)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::CopyDest));
	commands->copyBuffer(read, 0, assets.Materials(), index * sizeof(Shaders::MaterialData), read->getDesc().byteSize);
	commands->close();
	device->executeCommandList(commands);
	device->waitForIdle();
	const void* const bytes = device->mapBuffer(read, nvrhi::CpuAccessMode::Read);
	REQUIRE(bytes);
	const Shaders::MaterialData data = *static_cast<const Shaders::MaterialData*>(bytes);
	device->unmapBuffer(read);
	CHECK_EQ(data.DetailTexture, Shaders::NoTexture);
	CHECK_EQ(data.Detail, Shaders::DetailIsNone);
	CHECK_NE(data.Flags & Shaders::MaterialIsMissing, 0);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("What is shown for a mesh that is missing is seen to be that in all of its parts")
{
	Stage stage;
	Tests::GltfMaker maker;
	maker.Add(std::vector<vec3>{{0, 0, 0}, {1, 0, 0}, {0, 1, 0}}, "VEC3", 5126);
	maker.Set("materials", R"([{"name": "Wood"}, {"name": "Iron"}])");
	maker.Set("meshes", R"([{"primitives": [{"attributes": {"POSITION": 0}, "material": 0},
		{"attributes": {"POSITION": 0}, "material": 1}]}])");
	maker.Set("nodes", R"([{"mesh": 0}])");
	maker.Set("scenes", R"([{"nodes": [0]}])");
	const Result<AssetId> model = stage.Assets.Create("Crate.glb", maker.AsBinary());
	REQUIRE(model.IsOk());
	stage.Assets.SetReplacements({{BuiltInMesh("Cube"), *model}});
	nvrhi::IDevice* const device = stage.Card->Nvrhi();
	RenderAssets assets(device, stage.Assets);
	assets.IsQuiet = true;
	const nvrhi::CommandListHandle commands = device->createCommandList();
	commands->open();
	assets.Begin(commands);
	const AssetId missing{0x1234};
	const MeshOnCard& mesh = assets.GetMesh(missing);
	CHECK_EQ(mesh.Parts.size(), 2);
	for (const MeshPart& part : mesh.Parts)
		CHECK_EQ(part.Material, missing);
	assets.End();
	commands->close();
	device->executeCommandList(commands);
	device->waitForIdle();
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Materials and textures that change are drawn anew")
{
	Stage stage;
	stage.SetSky(Night());
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.Look(vec3(0, 0, 3), vec3(0));
	const auto paint = [&](uint8_t red, uint8_t green)
	{
		Image image(4, 4);
		for (size_t i = 0; i < image.Pixels.size(); i += 4)
		{
			const uint8_t pixel[4] = {red, green, 0, 255};
			std::copy_n(pixel, 4, image.Pixels.data() + i);
		}
		REQUIRE(SavePng(stage.Folder / "Paint.png", image).IsOk());
		stage.Assets.Refresh();
	};
	paint(255, 0);
	Material material{.IsUnlit = true};
	material.ColorTexture = stage.Id("Paint.png");
	stage.Put("Cube", "Cube", material, vec3(0));
	const auto middle = [&]
	{
		const Image image = stage.Picture({32, 32});
		return std::pair(int(image.At(16, 16)[0]), int(image.At(16, 16)[1]));
	};
	CHECK_EQ(middle(), std::pair(255, 0));
	paint(0, 255);
	CHECK_EQ(middle(), std::pair(0, 255));
	material.Color = vec4(0, 0, 0, 1);
	stage.Add("Cube", material);
	CHECK_EQ(middle(), std::pair(0, 0));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Pictures of any size, and scenes with nothing in them")
{
	Stage stage;
	for (const uvec2 size : {uvec2(1, 1), uvec2(3, 2), uvec2(31, 17), uvec2(33, 200), uvec2(500, 7)})
	{
		const Image image = stage.Picture(size);
		CHECK_EQ(image.Width, size.x);
		CHECK_EQ(image.Height, size.y);
	}
	stage.Put("Flat", "Cube", {}, vec3(0), vec3(0), vec3(1, 0, 1));
	stage.Put("Nowhere", "Cube", {}, vec3(std::numeric_limits<float>::quiet_NaN()));
	stage.Scene->Add<PointLight>(stage.Put("Light", vec3(0)), {.CastsShadows = true});
	stage.Look(vec3(0, 1, 3), vec3(0));
	stage.Picture({31, 17});
	stage.Look(vec3(0, 1e6f, 0), vec3(1, 0, 0)); // Far away from everything.
	stage.Picture({64, 64});
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("More lamps with shadows than there is room for")
{
	Stage stage;
	stage.Put("Floor", "Plane", {}, vec3(0), vec3(0), vec3(40));
	for (int i = 0; i < 200; i++)
		stage.Scene->Add<PointLight>(
			stage.Put("Lamp", vec3((i % 20) * 2 - 20, 0.5f, (i / 20) * 2 - 10)), {.Range = 3, .CastsShadows = i < 10});
	stage.Look(vec3(0, 20, 20), vec3(0));
	const Image image = stage.Picture({320, 180});
	const RenderStatistics& statistics = stage.Renderer->Statistics();
	CHECK_EQ(statistics.Lamps, 200);
	CHECK_EQ(statistics.LampShadowMaps, 24);
	CHECK_EQ(statistics.LampsWithoutTheirShadow, 6);
	CHECK_GT(LightInMiddle(image), 0.1f);
	CHECK_EQ(stage.Errors(), 0);
}

// --- as lines ---

namespace
{

// How far the brightest of three pixels beside each other is above the ground of a view of lines. One that lies
// between two pixels is in both, half as strong.
int WireAt(const Image& image, uint32_t x, uint32_t y)
{
	int most = 0;
	for (uint32_t i = x - 1; i <= x + 1; i++)
		most = std::max(most, int(image.At(i, y)[0]) - 33);
	return most;
}

} // namespace

TEST_CASE("A scene as lines, in which nothing hides anything")
{
	Stage stage({"Mannequin"});
	stage.SetSky({.Color = vec3(0.35f, 0.4f, 0.5f)});
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-40, 60, 0)));
	stage.Put("Box", "Cube", {.Color = vec4(0.1f, 0.3f, 0.7f, 1)}, vec3(-1.3f, 0.5f, 0), vec3(0, 30, 0));
	stage.Put("Behind", "Sphere", {}, vec3(-1.6f, 0.9f, -2.2f), vec3(0), vec3(1.4f));
	stage.Scene->Add<SpriteRenderer>(
		stage.Put("Sprite", vec3(1.1f, 0.7f, 0.3f), vec3(0, -20, 0)), {.Size = vec2(0.6f, 1.2f)});
	TileMap map{.CellSize = vec2(0.5f)};
	for (const ivec2 cell : {ivec2(0, 0), ivec2(1, 0), ivec2(2, 0), ivec2(0, 1), ivec2(2, 1)})
		map.Put(cell, 0);
	stage.Scene->Add<TileMap>(stage.Put("Tiles", vec3(1.6f, 0.1f, -0.8f)), map);
	const Entity figure = stage.PutModel("Mannequin/Mannequin.glb");
	stage.Scene->TryGet<Transform>(figure)->Position = vec3(0.1f, 0, -0.4f);
	stage.Look(vec3(0.6f, 1.7f, 5), vec3(0.3f, 0.8f, 0));
	const Image finished = stage.Picture();
	CHECK_EQ(CheckAgainstReference("Wireframe", stage.Picture({640, 360}, RenderShow::Wireframe)), "");
	CHECK_EQ(stage.Renderer->Statistics().Skinned, 1);
	CHECK_EQ(stage.Picture().Pixels, finished.Pixels);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("All edges of a cube are drawn, whatever it is made of")
{
	Stage stage; // With all that would be seen beside the lines, or in their place.
	stage.SetSky({.Color = vec3(0.5f)});
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-40, 60, 0)));
	stage.Scene->Add<PointLight>(stage.Put("Lamp", vec3(2, 2, 2)), {.CastsShadows = true});
	const Entity cube = stage.Put("Cube", "Cube", {}, vec3(0), vec3(0), vec3(2));
	// 300 pixels for a metre that is a metre away: the front goes from 125 to 275, and the back from 150 to 250.
	stage.Look(vec3(0, 0, 5), vec3(0), glm::degrees(2 * std::atan(0.5f)));
	const auto draw = [&] { return stage.Picture({400, 300}, RenderShow::Wireframe); };
	const Image image = draw();
	CHECK_EQ(stage.Renderer->Statistics().DrawCalls, 1);
	CHECK_EQ(stage.Renderer->Statistics().LampShadowMaps, 0);
	const auto checkEdges = [&](const Image& seen)
	{
		for (const uint32_t x : {125, 150, 250, 275})
		{
			INFO(x);
			CHECK_GT(WireAt(seen, x, 130), 40);
		}
	};
	checkEdges(image);
	// Beside them the ground is plain. Between them the lines across the faces cross this row, but not here.
	for (const uint32_t x : {10, 100, 165, 200, 235, 300, 390})
	{
		INFO(x);
		const uint8_t* pixel = image.At(x, 130);
		CHECK(std::array{pixel[0], pixel[1], pixel[2], pixel[3]} == std::array<uint8_t, 4>{33, 35, 39, 255});
	}

	int number = 0;
	for (const Material& other : {Material{.Mode = MaterialMode::Transparent, .Color = vec4(1, 1, 1, 0)},
			 Material{.Mode = MaterialMode::Transparent, .IsTwoSided = true},
			 Material{.Mode = MaterialMode::Cutout, .Color = vec4(1, 1, 1, 0)},
			 Material{.IsTwoSided = true, .IsUnlit = true}})
	{
		INFO(number);
		stage.Scene->TryGet<MeshRenderer>(cube)->Materials = {stage.Add("Other" + std::to_string(number++), other)};
		CHECK_EQ(draw().Pixels, image.Pixels);
		CHECK_EQ(stage.Renderer->Statistics().DrawCalls, 1);
	}
	stage.Scene->TryGet<Transform>(cube)->Scale = vec3(-2, 2, 2); // What was its front is behind.
	checkEdges(draw());
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Fine and distant meshes are no bright patch among the lines")
{
	Stage stage;
	const Entity ball = stage.Put("Ball", "Sphere", {}, vec3(0));
	stage.Look(vec3(0, 0, 5), vec3(0), glm::degrees(2 * std::atan(0.5f)));
	// How far the middle of the ball is above the ground, on average and at most.
	const auto middle = [&](float scale)
	{
		stage.Scene->TryGet<Transform>(ball)->Scale = vec3(scale);
		const Image image = stage.Picture({400, 300}, RenderShow::Wireframe);
		int sum = 0, most = 0;
		for (uint32_t y = 140; y < 160; y++)
			for (uint32_t x = 190; x < 210; x++)
			{
				const uint8_t* pixel = image.At(x, y);
				CHECK_LE(std::abs((pixel[0] - 33) - (pixel[1] - 35)), 4); // It has no colour of its own.
				sum += pixel[0] - 33;
				most = std::max(most, pixel[0] - 33);
			}
		return std::pair(sum / 400, most);
	};
	const auto [farAway, farMost] = middle(0.6f); // 36 pixels wide.
	CHECK_GT(farAway, 15);
	CHECK_LT(farAway, 110);
	const auto [nearBy, nearMost] = middle(6); // The camera is almost at it.
	CHECK_GT(nearMost, 125);                   // Each line as strong as those of a cube.
	CHECK_LT(nearBy, 70);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("What is selected is brighter among the lines, and has its own around it")
{
	Stage stage;
	const Entity cube = stage.Put("Cube", "Cube", {}, vec3(0), vec3(0), vec3(2));
	stage.Put("Other", "Cube", {}, vec3(0), vec3(0), vec3(1, 1, 2)); // Between the edges of the first.
	stage.Look(vec3(0, 0, 5), vec3(0), glm::degrees(2 * std::atan(0.5f)));
	const auto draw = [&](const RenderOverlay& overlay)
	{
		const RenderView view{.Eye = stage.Eye, .Show = RenderShow::Wireframe, .Overlay = overlay, .Dither = false};
		Result<Image> image =
			stage.Renderer->Picture(GatherScene(*stage.Scene, stage.Renderer->Animations()), view, {400, 300});
		REQUIRE(image);
		return image.Take();
	};
	const Image without = draw({}), with = draw({.MainOutlined = {cube}, .OutlineWidth = 4});
	// The line around it, outside of its edge at 125.
	CHECK_EQ(WireAt(without, 122, 130), 0);
	CHECK_GT(with.At(122, 130)[2], 150);
	// Its back, which nothing hides, and beside that the plain ground.
	CHECK_GT(WireAt(with, 150, 130), WireAt(without, 150, 130) + 20);
	CHECK_EQ(with.At(157, 130)[0], 33);
	// The back of the other one, at 200 - 300 * 0.5 / 6, stays as it was.
	CHECK_GT(WireAt(without, 175, 130), 40);
	CHECK_LE(std::abs(WireAt(with, 175, 130) - WireAt(without, 175, 130)), 1);
	CHECK_EQ(stage.Errors(), 0);
}

// --- on the card ---

TEST_CASE("Pictures that a view no longer needs are kept until the card has finished with them")
{
	Stage stage; // Empty, so nothing but clearing and copying names most of them.
	nvrhi::IDevice* const device = stage.Card->Nvrhi();
	const std::shared_ptr<ViewBuffers> buffers = stage.Renderer->MakeBuffers();
	std::vector<nvrhi::FramebufferHandle> targets;
	uint32_t number = 0;
	for (const RenderShow show : {RenderShow::Wireframe, RenderShow::Picture, RenderShow::Wireframe,
			 RenderShow::Wireframe, RenderShow::Wireframe, RenderShow::Normals, RenderShow::Wireframe})
	{
		const uvec2 size = uvec2(1600, 900) + (number++ / 2) * 64;
		const nvrhi::TextureHandle picture = device->createTexture(nvrhi::TextureDesc()
				.setWidth(size.x)
				.setHeight(size.y)
				.setFormat(nvrhi::Format::RGBA8_UNORM)
				.setIsRenderTarget(true)
				.enableAutomaticStateTracking(nvrhi::ResourceStates::RenderTarget));
		targets.push_back(device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(picture)));
		const nvrhi::CommandListHandle commands = device->createCommandList();
		commands->open();
		stage.Renderer->Render(commands, targets.back(), GatherScene(*stage.Scene, stage.Renderer->Animations()),
			{.Eye = stage.Eye, .Show = show}, *buffers);
		commands->close();
		device->executeCommandList(commands); // Nobody waits for it, as in a window.
	}
	device->waitForIdle();
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("However many views there are, none of them runs out of what it measures its steps with")
{
	Stage stage;
	nvrhi::IDevice* const device = stage.Card->Nvrhi();
	std::vector<PassTimer> timers(30); // Each as busy as that of a view, for four pictures in a row.
	for (int picture = 0; picture < 5; picture++)
	{
		const nvrhi::CommandListHandle commands = device->createCommandList();
		commands->open();
		for (PassTimer& timer : timers)
		{
			timer.BeginPicture(device);
			for (int pass = 0; pass < 14; pass++)
			{
				timer.Begin(commands, "Pass");
				timer.End(commands);
			}
		}
		commands->close();
		device->executeCommandList(commands);
		device->waitForIdle();
	}
	for (const PassTimer& timer : timers)
		CHECK_EQ(timer.Passes().size(), 14);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_SUITE_END();
