// Depth of field: what is nearer or farther away than the camera is focused on is blurred.
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <string>

using namespace Engine;
using namespace Tests;

TEST_SUITE_BEGIN("DepthOfField");

namespace
{

constexpr vec3 s_Upright(90, 0, 0); // A plane then looks along +Z.

// Colours come out as they are in materials without light, with nothing around them.
struct Dark : Stage
{
	explicit Dark(float sky = 0)
	{
		Scene->Add<PostProcessing>(
			Scene->Create("Effects"), {.Tone = Tonemapper::None, .Bloom = 0, .Occlusion = 0, .AntiAliasing = false});
		SetSky({.Color = vec3(sky)});
		Eye.Lens.FieldOfView = 60;
		Eye.Lens.FocusDistance = 4;
	}
	// A square that looks at the camera, `away` metres before it. It is as large as so many pixels of a picture 256
	// high.
	Entity Square(const char* name, float away, float pixels, vec3 color, vec2 at = vec2(0))
	{
		const float metre = 128 / (std::tan(glm::radians(30.0f)) * away); // In pixels.
		return Put(name, "Plane", {.IsUnlit = true, .Color = vec4(color, 1)}, vec3(at / metre, -away), s_Upright,
			vec3(pixels / metre));
	}
	Image Seen(float blur, uint32_t size = 256)
	{
		Eye.Lens.DepthOfField = blur;
		return Picture({size, size});
	}
};

float LinearOf(uint8_t value)
{
	const float share = static_cast<float>(value) / 255;
	return share <= 0.04045f ? share / 12.92f : std::pow((share + 0.055f) / 1.055f, 2.4f);
}

int At(const Image& image, int x, int y, int channel = 0)
{
	return image.At(static_cast<uint32_t>(x), static_cast<uint32_t>(y))[channel];
}

// How wide what can be seen is in the middle row, and how much light there is in all of the picture.
struct Spot
{
	int Width = 0;
	float Light = 0;
};

Spot Measure(const Image& image)
{
	Spot spot;
	const auto lightAt = [&](uint32_t x) { return LinearOf(image.At(x, image.Height / 2)[1]); };
	for (uint32_t x = 0; x < image.Width;
		x++) // Its edge is soft, and how far that is seen depends on how bright it is.
		spot.Width += lightAt(x) > lightAt(image.Width / 2) / 4 ? 1 : 0;
	for (int y = 0; y < static_cast<int>(image.Height); y++)
		for (int x = 0; x < static_cast<int>(image.Width); x++)
			spot.Light += LinearOf(image.At(static_cast<uint32_t>(x), static_cast<uint32_t>(y))[1]);
	return spot;
}

} // namespace

TEST_CASE("A row of balls with the camera focused on the third")
{
	Stage stage({"Showcase"});
	stage.SetSky({.Color = {0.03f, 0.05f, 0.1f}});
	stage.Put("Floor", "Plane", {.ColorTexture = stage.Id("Showcase/TileColor.png"), .Tiling = vec2(20)}, vec3(0),
		vec3(0), vec3(40));
	const vec3 colors[] = {{0.8f, 0.2f, 0.15f}, {0.85f, 0.6f, 0.1f}, {0.15f, 0.55f, 0.25f}, {0.1f, 0.35f, 0.8f},
		{0.5f, 0.2f, 0.6f}, {0.8f, 0.8f, 0.8f}};
	const float sides[] = {-1, -0.75f, 0, 1.1f, 2.5f, 4.3f};
	for (int i = 0; i < 6; i++)
		stage.Put(("Ball " + std::to_string(i)).c_str(), "Sphere", {.Color = vec4(colors[i], 1), .Roughness = 0.3f},
			vec3(sides[i], 0.4f, 1 - 1.2f * static_cast<float>(i)), vec3(0), vec3(0.8f));
	for (int i = 0; i < 14; i++) // Small and bright: each becomes a disk.
		stage.Put(("Lamp " + std::to_string(i)).c_str(), "Sphere",
			{.IsUnlit = true,
				.Color = vec4(0, 0, 0, 1),
				.Emission = i % 3 == 0 ? vec3(0.5f, 0.7f, 1) : vec3(1, 0.6f, 0.25f),
				.EmissionStrength = 60},
			vec3(-13.6f + static_cast<float>(i) * 2.1f, i % 2 == 0 ? 3.4f : 5.0f, -18), vec3(0), vec3(0.2f));
	const Entity sun = stage.Put("Sun", vec3(0, 5, 0), vec3(-45, 30, 0));
	stage.Scene->Add<DirectionalLight>(sun, {.Intensity = 2});
	stage.Look({0, 1.1f, 3}, {0, 0.7f, -3}, 50);
	CHECK_EQ(CheckAgainstReference("DepthOfFieldOff", stage.Picture(), stage.WithTextures()), "");
	stage.Eye.Lens.DepthOfField = 1;
	stage.Eye.Lens.FocusDistance = 4.4f;
	stage.Eye.Lens.FocusRange = 0.6f;
	CHECK_EQ(CheckAgainstReference("DepthOfField", stage.Picture(), stage.WithTextures()), "");
	CHECK(stage.Errors() == 0);
}

TEST_CASE("A small light becomes a disk that is as wide as the lens says, and as bright in all")
{
	struct Try
	{
		float Away, Radius; // Of 4 % of 256 pixels, which something endlessly far away has.
	};
	for (const Try& one : {Try{8, 0.5f}, Try{16, 0.75f}, Try{40, 0.9f}, Try{2, -1}, Try{2.6f, -0.538f}})
	{
		CAPTURE(one.Away);
		Dark stage;
		stage.Square("Light", one.Away, 4, vec3(1));
		const Spot sharp = Measure(stage.Seen(0)), blurred = Measure(stage.Seen(1));
		CHECK(sharp.Width == doctest::Approx(4).epsilon(0.3));
		// Where it is a quarter as bright as in the middle, a quarter of the light's 4 pixels is still in the circle.
		const float wanted = 2 * (std::abs(one.Radius) * 0.04f * 256 + 1);
		INFO(blurred.Width, " pixels instead of ", wanted);
		CHECK(std::abs(static_cast<float>(blurred.Width) - wanted) <= 3);
		INFO(blurred.Light, " instead of ", sharp.Light);
		CHECK(blurred.Light == doctest::Approx(sharp.Light).epsilon(0.25));
		CHECK(stage.Errors() == 0);
	}
}

TEST_CASE("A light that is smaller than what is looked at together is not lost, wherever between the pixels it is")
{
	Dark stage;
	for (const float away : {2.0f, 2.6f, 8.0f, 40.0f})
		for (int shift = 0; shift < 8; shift++)
		{
			CAPTURE(away);
			CAPTURE(shift);
			const float part = static_cast<float>(shift) / 4; // Of a pixel if the picture were 256 high.
			const Entity light = stage.Square("Light", away, 1, vec3(1), vec2(part, part * 0.5f));
			const float sharp = Measure(stage.Seen(0, 1024)).Light, blurred = Measure(stage.Seen(1, 1024)).Light;
			INFO(blurred, " instead of ", sharp);
			CHECK(sharp > 8);
			CHECK(blurred == doctest::Approx(16).epsilon(0.3));
			stage.Scene->Destroy(light);
		}
	CHECK(stage.Errors() == 0);
}

TEST_CASE("The disk of a small light has no holes in a large picture")
{
	Dark stage;
	const float metre = 1080 / (std::tan(glm::radians(30.0f)) * 40); // In pixels.
	// Not in the middle: there it would lie on a corner of the smaller pictures of what is seen, and the coarse ones
	// would hold the same as the fine ones.
	stage.Put("Light", "Plane",
		{.IsUnlit = true, .Color = vec4(0, 0, 0, 1), .Emission = vec3(1), .EmissionStrength = 300},
		vec3(2 / metre, 2 / metre, -40), s_Upright, vec3(4 / metre));
	const Image image = stage.Seen(1, 2160);
	const float radius = 0.8f * 0.9f * 0.04f * 2160;
	float sum = 0, least = 1;
	int count = 0;
	for (int y = 1080 - int(radius); y <= 1080 + int(radius); y++)
		for (int x = 1080 - int(radius); x <= 1080 + int(radius); x++)
			if (glm::length(vec2(x - 1080, y - 1080)) < radius)
			{
				const float light = LinearOf(static_cast<uint8_t>(At(image, x, y)));
				sum += light;
				least = std::min(least, light);
				count++;
			}
	const float usual = sum / static_cast<float>(count);
	INFO("least ", least, ", usually ", usual);
	CHECK(usual > 0.1f);
	CHECK(least > usual / 4);
	CHECK(stage.Errors() == 0);
}

TEST_CASE("Nothing comes into the picture from its other side")
{
	Dark stage;
	// Hardly blurred at the left, and very bright and very blurred at the right.
	stage.Put("Near", "Plane", {.IsUnlit = true, .Color = vec4(0.05f, 0.05f, 0.05f, 1)}, vec3(-3.25f, 0, -4.385f),
		s_Upright, vec3(5.5f, 1, 20));
	stage.Put("Far", "Plane",
		{.IsUnlit = true, .Color = vec4(0, 0, 0, 1), .Emission = vec3(1), .EmissionStrength = 1000}, vec3(300, 0, -400),
		s_Upright, vec3(400, 1, 2000));
	const Image image = stage.Seen(1);
	CHECK(At(image, 250, 128) == 255);
	for (int x = 0; x < 10; x++)
		CHECK(std::abs(At(image, x, 128) - At(image, 20, 128)) <= 1);
	CHECK(stage.Errors() == 0);
}

TEST_CASE("What the camera is focused on stays as it is, and so does all of it without blur")
{
	Dark stage;
	stage.Square("Sharp", 4, 60, vec3(1, 0, 0));
	const Image without = stage.Seen(0);
	CHECK(stage.Seen(1).Pixels == without.Pixels);
	stage.Eye.Lens.FocusDistance = 5;
	const Image off = stage.Seen(1);
	CHECK(off.Pixels != without.Pixels);
	stage.Eye.Lens.FocusRange = 2.2f; // From 3.9 m to 6.1 m.
	CHECK(stage.Seen(1).Pixels == without.Pixels);
	stage.Eye.Lens.FocusRange = 0;
	stage.Eye.Lens.Kind = Projection::Orthographic; // Has no lens that could be focused.
	CHECK(stage.Seen(1).Pixels == stage.Seen(0).Pixels);
	CHECK(stage.Errors() == 0);
}

TEST_CASE("Something sharp keeps its edge and gives nothing to what is blurred behind it")
{
	Dark stage;
	stage.Square("Sharp", 4, 80, vec3(1, 0, 0));
	stage.Square("Wall", 40, 600, vec3(0, 0.5f, 0));
	const Image sharp = stage.Seen(0), blurred = stage.Seen(1);
	for (int x = 0; x < 256; x++)
	{
		CAPTURE(x);
		// The wall is of one colour, so nothing at all may change.
		CHECK(std::abs(At(blurred, x, 128, 0) - At(sharp, x, 128, 0)) <= 2);
		CHECK(std::abs(At(blurred, x, 128, 1) - At(sharp, x, 128, 1)) <= 2);
	}
	CHECK(stage.Errors() == 0);
}

TEST_CASE("Something near hides what is sharp behind it only partly at its edge")
{
	Dark stage;
	stage.Square("Near", 2, 80, vec3(1, 0, 0));
	stage.Square("Sharp", 4, 600, vec3(0, 0.5f, 0));
	const Image image = stage.Seen(1);
	CHECK(At(image, 128, 128, 0) > 250); // In its middle nothing else is seen.
	CHECK(At(image, 128, 128, 1) < 5);
	// Its edge is at 88 pixels, and its circles have a radius of ten.
	CHECK(At(image, 70, 128, 0) < 5);
	CHECK(At(image, 70, 128, 1) > 180);
	const float red = LinearOf(static_cast<uint8_t>(At(image, 88, 128, 0)));
	INFO(red);
	CHECK(red > 0.3f);
	CHECK(red < 0.7f);
	int last = 0;
	for (int x = 70; x < 110; x++) // It gets more and more, without a step.
	{
		CAPTURE(x);
		const int now = At(image, x, 128, 0);
		CHECK(now >= last - 6);
		CHECK(now <= last + 90);
		last = now;
	}
	CHECK(stage.Errors() == 0);
}

TEST_CASE("One colour everywhere stays that colour, however it is blurred and whatever the size")
{
	for (const uvec2 size : {uvec2(256, 256), uvec2(333, 201), uvec2(9, 7), uvec2(1, 1)})
	{
		CAPTURE(size.x);
		Dark stage(0.5f);
		stage.Put("Wall", "Plane", {.IsUnlit = true, .Color = vec4(0.5f, 0.5f, 0.5f, 1)}, vec3(0, 0, -20), s_Upright,
			vec3(12));
		stage.Put("Near", "Plane", {.IsUnlit = true, .Color = vec4(0.5f, 0.5f, 0.5f, 1)}, vec3(0.3f, 0, -1), s_Upright,
			vec3(0.4f));
		stage.Eye.Lens.DepthOfField = 1;
		const Image image = stage.Picture(size);
		for (size_t i = 0; i < image.Pixels.size(); i += 4)
			if (std::abs(int(image.Pixels[i]) - 188) > 2)
			{
				CHECK(int(image.Pixels[i]) == 188);
				break;
			}
		CHECK(stage.Errors() == 0);
	}
}

TEST_SUITE_END();
