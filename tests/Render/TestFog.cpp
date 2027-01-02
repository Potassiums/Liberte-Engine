#include "Engine/Assets/BuiltIn.h"
#include "Engine/Render/Fog.h"
#include "Engine/Render/Volume.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace Engine;
using Tests::Stage;

TEST_SUITE_BEGIN("Fog");

namespace
{

float LightAt(const Image& image, uint32_t x, uint32_t y, int channel = 1)
{
	const float value = static_cast<float>(image.At(x, y)[channel]) / 255;
	return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
}
float LightInMiddle(const Image& image, int channel = 1)
{
	return LightAt(image, image.Width / 2, image.Height / 2, channel);
}

// A camera that looks along -Z at black things, before a black sky.
struct DarkStage : Stage
{
	DarkStage()
	{
		PostProcessing effects;
		effects.Tone = Tonemapper::None;
		effects.Bloom = 0;
		effects.Occlusion = 0;
		effects.AntiAliasing = false;
		Scene->Add<PostProcessing>(Scene->Create("Effects"), effects);
		SetSky({.Color = vec3(0)});
	}
	Entity PutWall(float distance, float size = 1000)
	{
		return Put("Wall", "Cube", {.IsUnlit = true, .Color = vec4(0, 0, 0, 1)}, vec3(0, 0, -distance - 0.5f), vec3(0),
			vec3(size, size, 1));
	}
	float Middle() { return LightInMiddle(Picture({64, 64})); }
};

} // namespace

TEST_CASE("Fog hides as much as was worked out by hand")
{
	DarkStage stage;
	const Entity wall = stage.PutWall(20);
	Fog& fog = stage.Scene->Add<Fog>(
		stage.Scene->Create("Fog"), {.Color = {1, 0.5f, 0.25f}, .Intensity = 0.8f, .Density = 0.05f, .Height = 1000});
	const Image image = stage.Picture({64, 64});
	const float hidden = 1 - std::exp(-1.0f);
	CHECK(LightInMiddle(image, 0) == doctest::Approx(0.8f * hidden).epsilon(0.02));
	CHECK(LightInMiddle(image, 1) == doctest::Approx(0.4f * hidden).epsilon(0.02));
	CHECK(LightInMiddle(image, 2) == doctest::Approx(0.2f * hidden).epsilon(0.02));

	fog = {.Color = vec3(1), .Density = 0.05f, .StartDistance = 10};
	CHECK(stage.Middle() == doctest::Approx(1 - std::exp(-0.5f)).epsilon(0.02));
	fog.StartDistance = 30;
	CHECK(stage.Middle() == 0);
	fog.StartDistance = 0;
	fog.MaxOpacity = 0.3f;
	CHECK(stage.Middle() == doctest::Approx(0.3).epsilon(0.02));
	fog.MaxOpacity = 1;

	// Above its height it gets thinner: on a level way it is the same all along, and on a steep one it changes.
	fog.HeightFalloff = 0.1f;
	stage.Eye.Position.y = 10;
	CHECK(stage.Middle() == doctest::Approx(1 - std::exp(-std::exp(-1.0f))).epsilon(0.02));
	stage.Eye.Position.y = -10;
	CHECK(stage.Middle() == doctest::Approx(1 - std::exp(-1.0f)).epsilon(0.02));
	stage.Scene->Destroy(wall);
	stage.Put("Ceiling", "Cube", {.IsUnlit = true, .Color = vec4(0, 0, 0, 1)}, vec3(0, 20.5f, 0), vec3(0),
		vec3(1000, 1, 1000));
	stage.Eye.Rotation = FromEulerDegrees({90, 0, 0});
	const float thick =
		10 + (1 - std::exp(-2.0f)) / 0.1f; // Ten meters of the dense one and what is in the other twenty.
	CHECK(stage.Middle() == doctest::Approx(1 - std::exp(-0.05f * thick)).epsilon(0.02));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Fog is before the sky as far as it is said to be")
{
	DarkStage stage;
	Fog& fog = stage.Scene->Add<Fog>(stage.Scene->Create("Fog"), {.Color = vec3(0.5f), .Density = 0.01f});
	CHECK(stage.Middle() == doctest::Approx(0.5).epsilon(0.02));
	fog.SkyAffect = 0.5f;
	CHECK(stage.Middle() == doctest::Approx(0.25).epsilon(0.02));
	fog.SkyAffect = 0;
	CHECK(stage.Middle() == 0);
	// Low fog leaves the sky above it as it is.
	fog = {.Color = vec3(0.5f), .Density = 0.01f, .HeightFalloff = 1};
	stage.Eye.Position.y = 1;
	stage.Eye.Rotation = FromEulerDegrees({60, 0, 0});
	CHECK(stage.Middle() < 0.01f);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Fog is before what is transparent, and in mirrors")
{
	DarkStage stage;
	stage.Scene->Add<Fog>(stage.Scene->Create("Fog"), {.Color = vec3(1), .Density = 0.05f});
	stage.PutWall(20);
	const float bare = stage.Middle();
	// A pane that lets all through adds nothing: the fog behind it is seen through it, and not twice.
	const auto pane = [&](const std::string& name, float opacity)
	{
		return stage.Put(name.c_str(), "Cube",
			{.Mode = MaterialMode::Transparent, .IsUnlit = true, .Color = vec4(0, 0, 0, opacity)}, vec3(0, 0, -5),
			vec3(0), vec3(50, 50, 0.01f));
	};
	const Entity clear = pane("Clear", 0);
	CHECK(stage.Middle() == doctest::Approx(bare).epsilon(0.02));
	stage.Scene->Destroy(clear);
	const Entity dark = pane("Dark", 1);
	CHECK(stage.Middle() == doctest::Approx(1 - std::exp(-0.25f)).epsilon(0.03));
	stage.Scene->Destroy(dark);

	if (!stage.Card->Adapter().RayTracing)
		return;
	stage.Graphics = {.RayTracedReflections = true};
	stage.Put("Mirror", "Cube", {.Color = vec4(1), .Metallic = 1, .Roughness = 0}, vec3(0, 0, -5), vec3(0),
		vec3(60, 60, 0.01f));
	stage.Put("Behind", "Cube", {.IsUnlit = true, .Color = vec4(0, 0, 0, 1)}, vec3(0, 0, 10.5f), vec3(0),
		vec3(1000, 1000, 1));
	CHECK(stage.Middle() == doctest::Approx(1 - std::exp(-0.05f * 20)).epsilon(0.04)); // 5 m there and 15 m back.
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Fog is before thick clouds as it is before the sky, and before the shadows that they cast through haze")
{
	DarkStage stage;
	Atmosphere air{.Time = 16, .Haze = 4, .CloudCover = 0.6f, .ShadowDistance = 1, .LightShafts = 1};
	stage.Scene->Add<Atmosphere>(stage.Scene->Create("Atmosphere"), air);
	stage.Look(vec3(0, 2, 0), vec3(-10, 5, 0), 65);
	const Image clear = stage.Picture({160, 90});
	Fog& fog = stage.Scene->Add<Fog>(stage.Scene->Create("Fog"), {.Color = {0.1f, 0.4f, 0.2f}, .Density = 1});
	const auto check = [&](float share)
	{
		fog.SkyAffect = share;
		const Image image = stage.Picture({160, 90});
		float most = 0;
		for (uint32_t y = 0; y < image.Height; y++)
			for (uint32_t x = 0; x < image.Width; x++)
				for (int channel = 0; channel < 3; channel++)
				{
					const float seen = LightAt(clear, x, y, channel);
					if (seen < 0.99f) // More than white is not told apart.
						most = std::max(
							most, std::abs(LightAt(image, x, y, channel) - glm::mix(seen, fog.Color[channel], share)));
				}
		INFO(share, ": ", most);
		CHECK(most < 0.012f);
	};
	check(1); // Nothing but fog.
	check(0.5f);
	check(0);
	// What is solid behind such fog cannot be seen, and neither is what is missing from the haze before it.
	stage.Put("Ground", "Plane", {.Color = vec4(0.2f, 0.19f, 0.15f, 1), .Roughness = 1}, vec3(0), vec3(0), vec3(60000));
	const Image ground = stage.Picture({160, 90});
	for (int channel = 0; channel < 3; channel++)
		CHECK(LightAt(ground, 80, 85, channel) == doctest::Approx(fog.Color[channel]).epsilon(0.02));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("How bright fog is changes nothing else in a scene whose exposure is automatic")
{
	Stage stage;
	stage.SetSky({.Color = vec3(0)});
	PostProcessing& effects = stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"));
	effects = {.AutoExposure = true, .DarkestExposure = -20, .BrightestExposure = 20, .Tone = Tonemapper::None};
	effects.Bloom = effects.Occlusion = 0;
	effects.AntiAliasing = false;
	// Two walls that shine equally: one close by before the left half, and one behind much fog.
	const Material wall{.IsUnlit = true, .Color = vec4(vec3(0.5f), 1)};
	stage.Put("Near", "Cube", wall, vec3(-50, 0, -5.5f), vec3(0), vec3(100, 100, 1));
	stage.Put("Far", "Cube", wall, vec3(0, 0, -100.5f), vec3(0), vec3(1000, 1000, 1));
	Fog& fog = stage.Scene->Add<Fog>(stage.Scene->Create("Fog"),
		{.Color = vec3(1), .Intensity = 0, .Density = 0.01f, .StartDistance = 20, .Height = 1000});
	const auto check = [&]
	{
		for (const float intensity : {0.0f, 1.0f, 50.0f})
		{
			fog.Intensity = intensity;
			const Image image = stage.Picture({128, 128});
			INFO("intensity ", intensity);
			CHECK(LightAt(image, 20, 64) == doctest::Approx(0.18).epsilon(0.06)); // A step is an eighth of a doubling.
			if (intensity > 1)
				CHECK(LightAt(image, 100, 64) > 0.9f);
		}
	};
	check();
	stage.Eye.Lens.Kind = Projection::Orthographic;
	stage.Eye.Lens.Height = 10;
	check();
	stage.Eye.Lens.Kind = Projection::Perspective;

	// Where there is nothing but fog, it is what an eye gets used to.
	fog.Density = 1;
	fog.StartDistance = 0;
	fog.Intensity = 50;
	CHECK(LightInMiddle(stage.Picture({64, 64})) == doctest::Approx(0.18).epsilon(0.06));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("In a volume the scene has other fog, another exposure and another sun")
{
	DarkStage stage;
	stage.Put("Floor", "Plane", {.Color = vec4(1), .Roughness = 1}, vec3(0), vec3(0), vec3(500));
	const float pi = glm::pi<float>();
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-90, 0, 0)), {.Intensity = 0.2f * pi});
	stage.Scene->Add<Fog>(stage.Scene->Create("Fog"), {.Density = 0});
	const auto seen = [&](vec3 from)
	{
		stage.Eye.Position = from;
		stage.Eye.Rotation = FromEulerDegrees({-90, 0, 0});
		return stage.Middle();
	};
	CHECK(seen(vec3(0, 5, 0)) == doctest::Approx(0.2).epsilon(0.03));
	const Entity box = stage.Put("Volume", vec3(100, 0, 0));
	stage.Scene->Add<Volume>(box, {.Size = {20, 20, 20}, .BlendDistance = 10});
	const Entity lamp = stage.Put("Other Sun", vec3(0), vec3(-90, 0, 0), vec3(1), box);
	stage.Scene->Add<DirectionalLight>(lamp, {.Intensity = 0.6f * pi});
	CHECK(seen(vec3(0, 5, 0)) == doctest::Approx(0.2).epsilon(0.03));
	CHECK(seen(vec3(100, 5, 0)) == doctest::Approx(0.6).epsilon(0.03));
	CHECK(seen(vec3(115, 5, 0)) == doctest::Approx(0.4).epsilon(0.03));
	stage.Scene->Add<Fog>(box, {.Color = vec3(0), .Density = 0.1f});
	CHECK(seen(vec3(100, 5, 0)) == doctest::Approx(0.6f * std::exp(-0.5f)).epsilon(0.03));
	PostProcessing effects = *stage.Scene->TryGet<PostProcessing>(stage.Find("Effects"));
	effects.Exposure = -1;
	stage.Scene->Add<PostProcessing>(box, effects);
	CHECK(seen(vec3(100, 5, 0)) == doctest::Approx(0.3f * std::exp(-0.5f)).epsilon(0.03));
	CHECK(seen(vec3(0, 5, 0)) == doctest::Approx(0.2).epsilon(0.03));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_SUITE_END();
