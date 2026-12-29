#include "Engine/Assets/BuiltIn.h"
#include "Engine/Render/Shaders/SharedTypes.hlsli"
#include "Engine/Sky/Daylight.h"
#include "Render/ReferenceImage.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace Engine;
using Tests::CheckAgainstReference;
using Tests::Stage;

TEST_SUITE_BEGIN("LightShafts");

namespace
{

// As much light as a pixel shows, when no tone curve changes it.
double LightAt(const Image& image, uint32_t x, uint32_t y, size_t channel = 1)
{
	const double shown = image.At(x, y)[channel] / 255.0;
	return shown <= 0.04045 ? shown / 12.92 : std::pow((shown + 0.055) / 1.055, 2.4);
}

double Average(const Image& image, uvec2 from, uvec2 to)
{
	double sum = 0;
	for (uint32_t y = from.y; y < to.y; y++)
		for (uint32_t x = from.x; x < to.x; x++)
			sum += LightAt(image, x, y);
	return sum / ((to.x - from.x) * (to.y - from.y));
}

double Average(const Image& image)
{
	return Average(image, {0, 0}, {image.Width, image.Height});
}

// In darkness, so that nothing is seen but what is lit.
class Dark
{
public:
	Dark()
	{
		On.SetSky({.Color = vec3(0), .Intensity = 0});
		On.Scene->Add<PostProcessing>(
			On.Scene->Create("Effects"), {.Tone = Tonemapper::None, .Bloom = 0, .Occlusion = 0, .AntiAliasing = false});
	}

	Entity Lamp(vec3 position, vec3 degrees, const auto& light)
	{
		const Entity lamp = On.Put("Lamp", position, degrees);
		On.Scene->Add(lamp, light);
		return lamp;
	}

	Stage On;
};

// How much light goes on at such an angle: HazePhase of Air.hlsli with 0.3.
double Phase(double cosine)
{
	return 0.0198944 + 0.0895247 * 0.91 / 2.09 * (1 + cosine * cosine) / std::pow(1.09 - 0.6 * cosine, 1.5);
}

} // namespace

TEST_CASE("Air in the light of the sun shines as brightly as the formula says, and not at all without the setting")
{
	Dark dark;
	const Entity sun = dark.Lamp(vec3(0), {-90, 0, 0}, DirectionalLight{.Intensity = 10, .ShadowDistance = 50});
	dark.On.Look(vec3(0, 1, 0), vec3(0, 1, -10), 30);
	CHECK_EQ(Average(dark.On.Picture({160, 90})), 0);

	for (const float strength : {1.0f, 3.0f})
	{
		dark.On.Scene->TryGet<DirectionalLight>(sun)->LightShafts = strength;
		const double dust = 0.008 * strength;
		double sum = 0;
		const int steps = 10000;
		for (int i = 0; i < steps; i++)
		{
			const double way = 50 * (i + 0.5) / steps;
			sum += 50.0 / steps * dust * std::exp(-dust * way) * std::clamp((50 - way) / 20, 0.0, 1.0);
		}
		CHECK_EQ(LightAt(dark.On.Picture({160, 90}), 80, 45), doctest::Approx(10 * Phase(0) * sum).epsilon(0.04));
	}
	CHECK_EQ(dark.On.Errors(), 0);
}

TEST_CASE("Fog hides the air that is lit behind it, as much as the formula says")
{
	Dark dark;
	dark.On.Scene->Add<Fog>(dark.On.Scene->Create("Fog"), {.Color = vec3(0), .Density = 0.05f, .StartDistance = 5});
	const auto left = [](double way) { return std::exp(-0.05 * std::max(way - 5, 0.0)); };
	const Entity sun =
		dark.Lamp(vec3(0), {-90, 0, 0}, DirectionalLight{.Intensity = 30, .ShadowDistance = 50, .LightShafts = 1});
	dark.On.Look(vec3(0, 1, 0), vec3(0, 1, -10), 30);
	const int steps = 10000;
	double sum = 0;
	for (int i = 0; i < steps; i++)
	{
		const double way = 50 * (i + 0.5) / steps;
		sum += 50.0 / steps * 0.008 * std::exp(-0.008 * way) * std::clamp((50 - way) / 20, 0.0, 1.0) * left(way);
	}
	CHECK_EQ(LightAt(dark.On.Picture({160, 90}), 80, 45), doctest::Approx(30 * Phase(0) * sum).epsilon(0.04));

	// A lamp far ahead, seen 3 m beside it.
	dark.On.Scene->Destroy(sun);
	dark.Lamp(vec3(3, 1, -30), vec3(0), PointLight{.Intensity = 2000, .Range = 10, .LightShafts = 1});
	sum = 0;
	for (int i = 0; i < steps; i++)
	{
		const double way = 20 + 20.0 * (i + 0.5) / steps, before = 30 - way, squared = 9 + before * before;
		if (squared < 100)
			sum += 20.0 / steps * 0.008 * (1 - std::pow(squared / 100, 2)) / squared *
				   Phase(before / std::sqrt(squared)) * left(way);
	}
	CHECK_EQ(LightAt(dark.On.Picture({160, 90}), 80, 45), doctest::Approx(2000 * sum).epsilon(0.06));
	CHECK_EQ(dark.On.Errors(), 0);
}

TEST_CASE("In a closed room the sun lights no air, not even between the camera and what it sees first")
{
	Dark dark;
	const Material black{.Color = vec4(0, 0, 0, 1), .Roughness = 1};
	for (int axis = 0; axis < 3; axis++)
		for (const float side : {-5.5f, 5.5f})
		{
			vec3 place(0), size(12);
			place[axis] = side;
			size[axis] = 1;
			dark.On.Put("Wall", "Cube", black, place, vec3(0), size);
		}
	dark.Lamp(vec3(0), {-90, 0, 0}, DirectionalLight{.Intensity = 100, .ShadowDistance = 50, .LightShafts = 10});
	dark.On.Look(vec3(0), vec3(0, 0, -5), 30);
	dark.On.Eye.Lens.Near = 1;
	CHECK_EQ(Average(dark.On.Picture({160, 90})), 0);
	CHECK_EQ(dark.On.Errors(), 0);
}

TEST_CASE("Air close to a lamp shines as brightly as the formula says")
{
	Dark dark;
	dark.Lamp(vec3(0, 0, -5), vec3(0), PointLight{.Intensity = 50, .Range = 8, .LightShafts = 1});
	dark.On.Look(vec3(0), vec3(0, 0, -5), 60);
	const Image image = dark.On.Picture({321, 181});
	for (const uint32_t x : {200u, 240u, 300u})
	{
		// Where such a pixel looks: past the lamp, this far beside it.
		const double across = (x + 0.5 - 160.5) / 90.5 * std::tan(std::numbers::pi / 6);
		const double length = std::sqrt(1 + across * across), up = across / length, ahead = 1 / length;
		double sum = 0;
		const int steps = 20000;
		for (int i = 0; i < steps; i++)
		{
			const double way = 14.0 * (i + 0.5) / steps, side = way * up, before = 5 - way * ahead;
			const double squared = side * side + before * before;
			if (squared >= 64)
				continue;
			const double end = 1 - std::pow(squared / 64, 2);
			const double cosine =
				(before * ahead - side * up) / std::sqrt(squared); // Between its way there and to the eye.
			sum += 14.0 / steps * end / squared * Phase(cosine);
		}
		INFO(x);
		CHECK_EQ(LightAt(image, x, 90), doctest::Approx(50 * 0.008 * sum).epsilon(0.06));
	}
	CHECK_EQ(dark.On.Errors(), 0);
}

TEST_CASE("A beam comes through a hole in a roof, and the air beside it stays dark")
{
	Dark dark;
	const Material stone{.Color = vec4(0, 0, 0, 1), .Roughness = 1};
	dark.On.Put("Left", "Cube", stone, {-40.5f, 5, -10}, vec3(0), {80, 0.2f, 100}); // Between the four a metre is open.
	dark.On.Put("Right", "Cube", stone, {40.5f, 5, -10}, vec3(0), {80, 0.2f, 100});
	dark.On.Put("Near", "Cube", stone, {0, 5, 0.5f}, vec3(0), {1, 0.2f, 20});
	dark.On.Put("Far", "Cube", stone, {0, 5, -25.5f}, vec3(0), {1, 0.2f, 30});
	const Entity sun = dark.Lamp(vec3(0), {-90, 0, 0}, DirectionalLight{.Intensity = 100, .ShadowDistance = 40});
	dark.On.Look(vec3(0, 2, 0), vec3(0, 2, -10), 40);
	const Image without = dark.On.Picture({320, 180});
	dark.On.Scene->TryGet<DirectionalLight>(sun)->LightShafts = 3;
	const Image with = dark.On.Picture({320, 180});
	const auto brighter = [&](uint32_t from, uint32_t to)
	{ return Average(with, {from, 60}, {to, 120}) - Average(without, {from, 60}, {to, 120}); };
	const double inside = brighter(150, 170);
	CHECK_GT(inside, 0.01);
	CHECK_LT(brighter(0, 60), 0.05 * inside);
	CHECK_LT(brighter(260, 320), 0.05 * inside);

	// What stands in front of the beam hides it.
	dark.On.Put("Screen", "Cube", stone, {0, 2, -1.5f}, vec3(0), {10, 10, 0.1f});
	CHECK_LT(Average(dark.On.Picture({320, 180}), {150, 60}, {170, 120}), 0.05 * inside);
	CHECK_EQ(dark.On.Errors(), 0);
}

TEST_CASE("The light of a spot light is a cone in the air, with the shadow of what stands in it")
{
	Dark dark;
	const auto spot = SpotLight{.Intensity = 200, .Range = 12, .InnerAngle = 18, .OuterAngle = 20, .LightShafts = 1.5f};
	const Entity lamp = dark.Lamp({0, 5, -10}, {-90, 0, 0}, spot); // Downward.
	dark.On.Look(vec3(0, 1, 0), vec3(0, 1, -10), 60);
	const Image cone = dark.On.Picture({320, 180});
	// Four metres below the lamp the cone is almost three metres wide, and so 45 pixels.
	const auto lit = [&](const Image& image, uint32_t x) { return Average(image, {x - 2, 88}, {x + 2, 92}); };
	CHECK_GT(lit(cone, 160), 0.01);
	CHECK_GT(lit(cone, 145), 0.004);
	CHECK_GT(lit(cone, 175), 0.004);
	CHECK_EQ(Average(cone, {0, 0}, {120, 100}), 0);
	CHECK_EQ(Average(cone, {200, 0}, {320, 100}), 0);
	CHECK_EQ(Average(cone, {0, 0}, {320, 15}), 0); // Nothing shines behind it.

	dark.On.Put("Ball", "Sphere", {.Color = vec4(0, 0, 0, 1), .Roughness = 1}, {0, 3.5f, -10}, vec3(0), vec3(0.8f));
	CHECK_LT(lit(dark.On.Picture({320, 180}), 160), 0.4 * lit(cone, 160));
	dark.On.Scene->TryGet<SpotLight>(lamp)->CastsShadows = false;
	CHECK_GT(lit(dark.On.Picture({320, 180}), 160), 0.9 * lit(cone, 160));

	// Looked at from within, and along it.
	for (const vec3 from : {vec3(0.3f, 1, -10), vec3(0, 4.9f, -10), vec3(0, 6, -10)})
	{
		dark.On.Look(from, from + vec3(0.01f, -1, 0), 60);
		CHECK_GT(Average(dark.On.Picture({320, 180}), {150, 80}, {170, 100}), 0.002);
	}
	CHECK_EQ(dark.On.Errors(), 0);
}

TEST_CASE("Thick clouds cast shadows through the haze, and never more of them than there is haze")
{
	Stage stage;
	stage.Scene->Add<PostProcessing>(
		stage.Scene->Create("Effects"), {.Tone = Tonemapper::None, .Bloom = 0, .Occlusion = 0, .AntiAliasing = false});
	stage.Put("Ground", "Plane", {.Color = vec4(0.2f, 0.19f, 0.15f, 1), .Roughness = 1}, vec3(0), vec3(0), vec3(60000));
	Atmosphere& air = stage.Scene->Add<Atmosphere>(
		stage.Scene->Create("Atmosphere"), {.Time = 16, .Haze = 4, .CloudCover = 0.6f, .ShadowDistance = 1});
	stage.Look(vec3(0, 2, 0), vec3(-10, 2.6f, 0), 65); // Below the sun.
	const auto draw = [&](float strength)
	{
		air.LightShafts = strength;
		return stage.Picture({320, 180});
	};
	const Image without = draw(0), with = draw(1), strong = draw(10);
	const double plain = Average(without), shadowed = Average(with), most = Average(strong);
	CHECK_LT(shadowed, 0.97 * plain);
	CHECK_LT(most, shadowed);
	CHECK_GT(most, 0.1 * plain);
	int brighter = 0;
	for (uint32_t y = 0; y < with.Height; y++)
		for (uint32_t x = 0; x < with.Width; x++)
			brighter += with.At(x, y)[1] > without.At(x, y)[1] + 2;
	CHECK_LT(brighter, 0.01 * with.Width * with.Height);

	stage.Graphics.CloudQuality = CloudQuality::Low; // Its clouds are as far away, so they hide the same shadows.
	const Image lowWithout = draw(0), lowWith = draw(1);
	stage.Graphics.CloudQuality = CloudQuality::High;
	double taken = 0, apart = 0;
	for (uint32_t y = 0; y < with.Height; y++)
		for (uint32_t x = 0; x < with.Width; x++)
		{
			const double high = LightAt(without, x, y) - LightAt(with, x, y);
			taken += high;
			apart += std::abs(LightAt(lowWithout, x, y) - LightAt(lowWith, x, y) - high);
		}
	CHECK_LT(apart, 0.1 * taken);

	air.CloudCover = 0; // Without clouds there is nothing in shadow.
	const double clear = Average(draw(0)), dusty = Average(draw(1));
	CHECK_GE(dusty, clear);
	CHECK_LT(dusty, 1.05 * clear);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Light shafts of windows, of lamps and of clouds look as they were accepted")
{
	const Material stone{.Color = vec4(0.45f, 0.43f, 0.40f, 1), .Roughness = 0.9f};
	const Material dark{.Color = vec4(0.12f, 0.11f, 0.1f, 1), .Roughness = 0.8f};
	const Material floor{.Color = vec4(0.3f, 0.28f, 0.25f, 1), .Roughness = 0.8f};
	const uvec2 size(640, 360);
	{
		Stage hall;
		hall.Put("Floor", "Cube", floor, {0, -0.1f, -8}, vec3(0), {9, 0.2f, 20});
		hall.Put("Ceiling", "Cube", stone, {0, 6.1f, -8}, vec3(0), {9, 0.2f, 20});
		hall.Put("Left", "Cube", stone, {-4.6f, 3, -8}, vec3(0), {0.4f, 6.2f, 20});
		hall.Put("Front", "Cube", stone, {0, 3, -18}, vec3(0), {9, 6.2f, 0.4f});
		hall.Put("Back", "Cube", stone, {0, 3, 2}, vec3(0), {9, 6.2f, 0.4f});
		hall.Put("Below", "Cube", stone, {4.6f, 0.75f, -8}, vec3(0), {0.4f, 1.5f, 20}); // The side with the windows.
		hall.Put("Above", "Cube", stone, {4.6f, 5.5f, -8}, vec3(0), {0.4f, 1.2f, 20});
		for (int i = 0; i < 8; i++)
			hall.Put(
				"Between", "Cube", stone, {4.6f, 3, 1.5f - 2.8f * static_cast<float>(i)}, vec3(0), {0.4f, 6, 1.5f});
		for (int i = 0; i < 4; i++)
			hall.Put("Pillar", "Cylinder", dark, {-2.2f, 3, -2 - 4 * static_cast<float>(i)}, vec3(0), {0.6f, 6, 0.6f});
		hall.Scene->Add<Atmosphere>(
			hall.Scene->Create("Atmosphere"), {.Time = 16.8f, .North = 200, .ShadowDistance = 60, .LightShafts = 6});
		hall.Look({-3.5f, 1.7f, 1.3f}, {2.7f, 2.2f, -7.24f}, 60);
		CHECK_EQ(CheckAgainstReference("LightShaftsWindows", hall.Picture(size)), "");
		CHECK_EQ(hall.Errors(), 0);
	}
	{
		Stage street;
		street.SetSky({.Color = vec3(0.01f, 0.013f, 0.02f), .Intensity = 1});
		street.Put("Ground", "Plane", floor, vec3(0), vec3(0), vec3(200));
		for (int i = 0; i < 4; i++)
		{
			const float side = i % 2 == 0 ? -1.0f : 1.0f, along = -5 - 5 * static_cast<float>(i);
			street.Put("Post", "Cylinder", dark, {side * 3.8f, 2.2f, along}, vec3(0), {0.1f, 4.4f, 0.1f});
			street.Put("Arm", "Cube", dark, {side * 3.35f, 4.4f, along}, vec3(0), {1, 0.08f, 0.1f});
			street.Scene->Add<SpotLight>(
				street.Put("Lamp", {side * 3, 4.3f, along}, {-90, 0, 0}), {.Color = vec3(1, 0.75f, 0.45f),
																			  .Intensity = 60,
																			  .Range = 9,
																			  .InnerAngle = 25,
																			  .OuterAngle = 40,
																			  .LightShafts = 2});
		}
		street.Scene->Add<PointLight>(street.Put("Glow", {0.6f, 1.6f, -12}),
			{.Color = vec3(0.4f, 0.7f, 1), .Intensity = 25, .Range = 9, .CastsShadows = true, .LightShafts = 2});
		for (int i = 0; i < 5; i++)
		{
			const float turned = 1.25f * static_cast<float>(i);
			street.Put("Stone", "Cube", dark, {0.6f + 1.2f * std::cos(turned), 1.2f, -12 + 1.2f * std::sin(turned)},
				vec3(0), {0.4f, 2.4f, 0.4f});
		}
		street.Look({0, 1.7f, 0}, {0, 1.7f, -10}, 60);
		CHECK_EQ(CheckAgainstReference("LightShaftsLamps", street.Picture(size)), "");
		CHECK_EQ(street.Errors(), 0);
	}
	{
		Stage field;
		field.Put("Ground", "Plane", {.Color = vec4(0.16f, 0.18f, 0.10f, 1), .Roughness = 0.95f}, vec3(0), vec3(0),
			vec3(60000));
		for (int i = 0; i < 6; i++)
		{
			const float height = 30 + 12 * static_cast<float>(i * 7 % 4);
			field.Put("Tower", "Cube", stone,
				{60 * static_cast<float>(i) - 170, height / 2, -260 - 40 * static_cast<float>(i % 3)}, vec3(0),
				{14, height, 14});
		}
		field.Scene->Add<Atmosphere>(field.Scene->Create("Atmosphere"), {.Time = 17,
																			.North = -90,
																			.Haze = 4,
																			.CloudCover = 0.7f,
																			.CloudHeight = 3000,
																			.CloudThickness = 600,
																			.CloudSize = 0.5f,
																			.ShadowDistance = 60,
																			.LightShafts = 3});
		field.Look({0, 1.7f, 0}, {0, 3.6f, -10}, 75);
		CHECK_EQ(CheckAgainstReference("LightShaftsClouds", field.Picture(size)), "");
		CHECK_EQ(field.Errors(), 0);
	}
}

TEST_CASE("Light shafts are drawn whatever the scene and the camera are like, and only when they are asked for")
{
	Dark dark;
	const auto hasPass = [&]
	{
		for (int i = 0; i < 8; i++) // What the card says of its times comes a few pictures late.
			dark.On.Picture({64, 36});
		return std::ranges::any_of(dark.On.Renderer->Statistics().Passes,
			[](const PassTimer::Pass& pass) { return std::string_view(pass.Name) == "LightShafts"; });
	};
	const Entity lamp = dark.Lamp({0, 1, -5}, vec3(0), PointLight{.CastsShadows = true});
	dark.On.Look(vec3(0), vec3(0, 0, -5));
	CHECK_FALSE(hasPass());
	dark.On.Scene->TryGet<PointLight>(lamp)->LightShafts = 10;
	dark.On.Eye.Lens.Kind = Projection::Orthographic;
	CHECK_FALSE(hasPass());
	dark.On.Eye.Lens.Kind = Projection::Perspective;
	for (int i = 0; i < 40; i++) // More than are followed.
		dark.Lamp({i - 20, 2, -8}, {-90, 0, 0}, SpotLight{.CastsShadows = i < 4, .LightShafts = 1});
	dark.Lamp(vec3(0), {-45, 0, 0}, DirectionalLight{.LightShafts = 1});
	for (const uvec2 size : {uvec2(1), uvec2(3, 2), uvec2(65, 37)})
		dark.On.Picture(size);
	for (const float up : {-90.0f, 0.0f, 90.0f})
	{
		dark.On.Eye.Rotation = FromEulerDegrees({up, 0, 0});
		dark.On.Picture({64, 36});
	}
	CHECK_EQ(dark.On.Errors(), 0);
}
