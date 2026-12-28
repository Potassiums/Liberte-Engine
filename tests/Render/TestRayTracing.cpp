#include "Engine/Assets/BuiltIn.h"
#include "Engine/Particles/ParticleModules.h"
#include "Engine/Render/Shaders/RayTypes.hlsli"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/Terrain/Terrain.h"
#include "Render/PathTracer.h"
#include "Render/ReferenceImage.h"
#include "Render/Rooms.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>

using namespace Engine;
using namespace Tests;

TEST_SUITE_BEGIN("RayTracing");

namespace
{

constexpr GraphicsSettings s_Shadows{.RayTracedShadows = true};
constexpr GraphicsSettings s_Mirrors{.RayTracedReflections = true};
constexpr GraphicsSettings s_Both{.RayTracedShadows = true, .RayTracedReflections = true};

bool CanTrace(const Stage& stage)
{
	if (!stage.Card->Adapter().RayTracing)
		MESSAGE("not tried: this card traces no rays");
	return stage.Card->Adapter().RayTracing;
}

struct Agreement
{
	double Average = 0, Worst = 0; // How far off the light of a pixel is, as a share of the average one's.
	double Lean = 0;               // How much brighter all of it is.
	double Off = 0;                // The share of pixels that are off by more than a tenth.
	std::string Describe() const
	{
		return std::format(
			"off by {:.2f} % on average, {:.1f} % at worst, {:+.2f} % altogether; {:.2f} % by more than a "
			"tenth",
			Average * 100, Worst * 100, Lean * 100, Off * 100);
	}
};

// Pixels at the edges of things, where the middle says little about the rest, are left out.
Agreement Compare(Stage& stage, const TracedRoom& room, uint32_t rays, const std::string& name, uvec2 size = {640, 400},
	uint32_t step = 4)
{
	const Image drawn = stage.Picture(size);
	std::vector<uvec2> pixels;
	for (uint32_t y = 2; y + 2 < size.y; y += step)
		for (uint32_t x = 2; x + 2 < size.x; x += step)
			pixels.push_back({x, y});
	const auto lightThrough = [&](ivec2 beside, uint32_t count, bool isLit)
	{
		std::vector<uvec2> there;
		for (const uvec2 pixel : pixels)
			there.push_back(uvec2(ivec2(pixel) + beside));
		TracedRoom shown = room;
		if (!isLit) // Every side of every box in a colour of its own.
		{
			shown.Lamps = {{.Position = stage.Eye.Position + vec3(0.01f, 0.02f, 0.03f), .Color = vec3(1)}};
			shown.Sun = shown.Sky = vec3(0);
			float number = 1;
			for (TracedBox& box : shown.Boxes)
				box = {box.Min, box.Max, vec3(0), vec3(number++)};
		}
		return TraceStraight(shown, stage.Eye.Position, DirectionsOf(stage, size, there), count);
	};
	const std::vector<vec3> traced = lightThrough({0, 0}, rays, true), middle = lightThrough({0, 0}, 1, false);
	std::vector<bool> isEdge(pixels.size(), false);
	for (const ivec2 beside : {ivec2(-1, 0), ivec2(1, 0), ivec2(0, -1), ivec2(0, 1)})
	{
		const std::vector<vec3> there = lightThrough(beside, 1, false);
		for (size_t i = 0; i < pixels.size(); i++)
			isEdge[i] = isEdge[i] || std::abs(there[i].x - middle[i].x) > 0.01f;
	}
	Image wanted = drawn;
	double sum = 0, off = 0, more = 0, worst = 0;
	size_t count = 0, far = 0;
	std::vector<double> differences;
	for (size_t i = 0; i < pixels.size(); i++)
	{
		const vec3 is = LightAt(drawn, pixels[i].x, pixels[i].y), shouldBe = glm::min(traced[i], vec3(1));
		for (uint32_t y = 0; y < step && pixels[i].y + y < size.y; y++)
			for (uint32_t x = 0; x < step && pixels[i].x + x < size.x; x++)
				for (int channel = 0; channel < 3; channel++)
					wanted.Pixels[((pixels[i].y + y) * size.x + pixels[i].x + x) * 4 + static_cast<size_t>(channel)] =
						static_cast<uint8_t>(255 * std::pow(shouldBe[channel], 1 / 2.2f) + 0.5f);
		if (isEdge[i])
			continue;
		for (int channel = 0; channel < 3; channel++)
		{
			const double difference = double(is[channel]) - double(shouldBe[channel]);
			sum += shouldBe[channel];
			more += difference;
			off += std::abs(difference);
			differences.push_back(std::abs(difference));
			count++;
		}
	}
	const double average = sum / double(count);
	for (const double difference : differences)
	{
		worst = std::max(worst, difference / average);
		far += difference > 0.1 * average ? 1u : 0u;
	}
	SaveOutput(name + ".drawn", drawn);
	SaveOutput(name + ".traced", wanted);
	const Agreement agreement{off / sum, worst, more / sum, double(far) / double(count)};
	MESSAGE(name << ": " << agreement.Describe());
	return agreement;
}

TracedRoom Yard()
{
	const vec3 white(0.75f), red(0.75f, 0.1f, 0.06f), green(0.1f, 0.55f, 0.1f);
	TracedRoom room;
	room.Boxes = {
		{vec3(-20, -0.5f, -20), vec3(20, 0, 20), white},
		{vec3(-2.5f, 1.8f, -1.5f), vec3(-0.5f, 1.9f, 1.5f), white}, // Hangs in the air.
		{vec3(0.6f, 0, -0.8f), vec3(0.8f, 2.2f, -0.6f), red},       // A post.
		{vec3(1.4f, 0, -0.4f), vec3(2.2f, 0.7f, 0.5f), green},
	};
	return room;
}

// A flat mirror that sends back all light shows what an eye behind it would see if it were not there, only turned
// around.
struct Mirror
{
	Stage& On;
	float At = -2; // Along Z. It is seen from the front.
	vec3 Eye{0.6f, 1.6f, 3.5f}, Target{-0.1f, 1.1f, -2};
	uvec2 Size{480, 300};

	// How far off a pixel in it is at most, but for `share` of them, which may be at the edges of things.
	int Compare(const std::string& name, float share = 0.02f) const
	{
		const Entity glass = On.Put("Glass", "Cube", {.Color = vec4(1), .Metallic = 1, .Roughness = 0},
			vec3(0, 1.5f, At - 0.05f), vec3(0), vec3(4, 3, 0.1f));
		On.Scene->TryGet<MeshRenderer>(glass)->CastsShadows = false;
		On.Look(Eye, Target);
		const Image normals = On.Picture(Size, RenderShow::Normals), in = On.Picture(Size);
		On.Scene->Destroy(glass);
		const Image without = On.Picture(Size, RenderShow::Normals); // It is seen where that is another.
		const auto turn = [&](vec3 at) { return vec3(at.x, at.y, 2 * At - at.z); };
		On.Look(turn(Eye), turn(Target));
		const Image direct = On.Picture(Size);
		On.Look(Eye, Target);
		Image turned = direct;
		std::vector<int> differences;
		for (uint32_t y = 0; y < Size.y; y++)
			for (uint32_t x = 0; x < Size.x; x++)
				for (size_t channel = 0; channel < 4; channel++)
					turned.Pixels[(size_t(y) * Size.x + x) * 4 + channel] =
						direct.Pixels[(size_t(y) * Size.x + Size.x - 1 - x) * 4 + channel];
		const bool isFlat = On.Eye.Lens.Kind == Projection::Orthographic;
		const std::vector<vec3> directions = DirectionsOf(On, Size, AllPixels());
		for (uint32_t y = 0; y < Size.y; y++)
			for (uint32_t x = 0; x < Size.x; x++)
			{
				const vec2 beside = ((vec2(x, y) + 0.5f) / vec2(Size) - 0.5f) * vec2(1, -1) *
									vec2(float(Size.x) / float(Size.y), 1) * On.Eye.Lens.Height;
				const vec3 way = isFlat ? On.Eye.Rotation * vec3(0, 0, -1) : directions[size_t(y) * Size.x + x];
				const vec3 from = isFlat ? Eye + On.Eye.Rotation * vec3(beside, 0) : Eye;
				const vec3 there = from + way * ((At - from.z) / way.z);
				if (way.z >= 0 || std::abs(there.x) > 1.97f || there.y < 0.03f || there.y > 2.97f ||
					normals.At(x, y)[2] == without.At(x, y)[2])
					continue;
				int difference = 0;
				for (int channel = 0; channel < 3; channel++)
					difference =
						std::max(difference, std::abs(int(in.At(x, y)[channel]) - int(turned.At(x, y)[channel])));
				differences.push_back(difference);
			}
		SaveOutput(name + ".in", in);
		SaveOutput(name + ".direct", turned);
		REQUIRE_GT(differences.size(), 1000);
		std::ranges::sort(differences);
		const int most = differences[size_t(float(differences.size() - 1) * (1 - share))];
		MESSAGE(name << ": off by " << differences[differences.size() / 2] << " in the middle, " << most
					 << " at most but for " << share * 100 << " %, " << differences.back() << " at worst");
		return most;
	}
	std::vector<uvec2> AllPixels() const
	{
		std::vector<uvec2> pixels;
		for (uint32_t y = 0; y < Size.y; y++)
			for (uint32_t x = 0; x < Size.x; x++)
				pixels.push_back({x, y});
		return pixels;
	}
};

// Between -1 and 1, and wholly different from one corner to the next: nowhere are two levels of detail farther apart.
float Rough(ivec2 corner)
{
	const uint32_t mixed = (static_cast<uint32_t>(corner.x) * 73856093u ^ static_cast<uint32_t>(corner.y) * 19349663u);
	const uint32_t random = (mixed ^ mixed >> 13) * 1274126177u;
	return static_cast<float>((random ^ random >> 16) & 0xffff) / 32767.5f - 1;
}

float Hills(ivec2 corner)
{
	const vec2 at = vec2(corner) * 0.05f;
	return 5 * std::sin(at.x) * std::cos(at.y * 1.3f) + 2 * std::sin(at.x * 2.7f + at.y * 1.9f);
}

std::shared_ptr<const Ground> Make(ivec2 blocks, float (*height)(ivec2), float strength)
{
	const Ground flat(blocks);
	return std::make_shared<const Ground>(
		flat.WithHeights({0, 0}, flat.Cells(), [=](ivec2 corner, float) { return height(corner) * strength; }));
}

// One picture after the other for the same view, as in a game.
Image Draw(Stage& stage, ViewBuffers& buffers, uvec2 size = {320, 200})
{
	nvrhi::IDevice* const device = stage.Card->Nvrhi();
	const nvrhi::TextureHandle texture = device->createTexture(nvrhi::TextureDesc()
			.setWidth(size.x)
			.setHeight(size.y)
			.setFormat(nvrhi::Format::RGBA8_UNORM)
			.setIsRenderTarget(true)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::RenderTarget));
	const nvrhi::FramebufferHandle target =
		device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(texture));
	const nvrhi::CommandListHandle commands = device->createCommandList();
	commands->open();
	stage.Renderer->Render(commands, target, GatherScene(*stage.Scene, stage.Renderer->Animations()),
		{.Eye = stage.Eye, .Graphics = stage.Graphics, .Dither = false}, buffers);
	commands->close();
	device->executeCommandList(commands);
	Result<Image> image = stage.Card->ReadBack(texture);
	REQUIRE(image.IsOk());
	return image.Take();
}

// How many places in the middle of the picture, apart from each other, are as bright as that.
int SpotsIn(const Image& image, float radius, int least)
{
	const ivec2 size(image.Width, image.Height);
	std::vector<bool> isBright(size_t(size.x) * size_t(size.y));
	const auto at = [&](ivec2 pixel) { return size_t(pixel.y) * size_t(size.x) + size_t(pixel.x); };
	for (int y = 0; y < size.y; y++)
		for (int x = 0; x < size.x; x++)
			isBright[at({x, y})] = image.At(uint32_t(x), uint32_t(y))[1] >= least &&
								   glm::distance(vec2(x, y) + 0.5f, vec2(size) * 0.5f) < radius;
	int spots = 0;
	for (size_t first = 0; first < isBright.size(); first++)
	{
		if (!isBright[first])
			continue;
		spots++;
		std::vector<ivec2> left = {{int(first) % size.x, int(first) / size.x}};
		while (!left.empty())
		{
			const ivec2 pixel = left.back();
			left.pop_back();
			if (glm::any(glm::lessThan(pixel, ivec2(0))) || glm::any(glm::greaterThanEqual(pixel, size)) ||
				!isBright[at(pixel)])
				continue;
			isBright[at(pixel)] = false;
			for (int i = 0; i < 9; i++)
				left.push_back(pixel + ivec2(i % 3 - 1, i / 3 - 1));
		}
	}
	return spots;
}

} // namespace

TEST_CASE("Shadows are as soft as their lights are wide")
{
	Stage stage;
	if (!CanTrace(stage))
		return;
	TracedRoom room = Yard();
	vec3 eye(0.3f, 1.6f, 5.2f), target(0, 0.5f, 0);
	SUBCASE("a wide sun")
	{
		room.ToSun = glm::normalize(vec3(-0.5f, 1, 0.35f));
		room.Sun = vec3(1.8f);
		room.SunWidth = glm::radians(6.0f);
	}
	SUBCASE("the sun as it is, seen close by")
	{
		eye = vec3(1.6f, 0.45f, -0.9f);
		target = vec3(1.55f, 0, -1.45f);
		room.ToSun = glm::normalize(vec3(-0.5f, 1, 0.35f));
		room.Sun = vec3(1.8f);
		room.SunWidth = glm::radians(0.53f);
	}
	SUBCASE("a lamp")
	{
		room.Lamps = {{vec3(-0.8f, 4, 1.2f), vec3(20), 0.5f}};
	}
	SUBCASE("three lamps")
	{
		room.Lamps = {{vec3(-2, 4, 2), vec3(9, 2, 2), 0.4f}, {vec3(0, 3.5f, 2.5f), vec3(2, 9, 2), 0.2f},
			{vec3(2, 4, 1), vec3(2, 2, 9), 0.8f}};
	}
	SUBCASE("as many as a place can have")
	{
		for (int i = 0; i < int(Shaders::RayShadowsAtOnce); i++)
			room.Lamps.push_back({vec3(float(i % 4) * 1.4f - 2, 4 - float(i % 3) * 0.4f, float(i / 4) * 3 - 1.2f),
				vec3(i % 3 == 0 ? 4 : 1, i % 3 == 1 ? 4 : 1, i % 3 == 2 ? 4 : 1), 0.2f + 0.05f * float(i)});
	}
	Build(stage, room);
	stage.Look(eye, target);
	stage.Graphics = s_Shadows;
	const Agreement agreement = Compare(
		stage, room, 256, std::format("RaySoftShadows{}", room.Lamps.size() * 100 + size_t(room.SunWidth * 100)));
	CHECK_LT(agreement.Average, 0.01);
	CHECK_LT(agreement.Off, 0.01);
	CHECK_LT(std::abs(agreement.Lean), 0.01);
	CHECK_EQ(stage.Renderer->Statistics().RayShadows, std::max<size_t>(room.Lamps.size(), 1));
	CHECK_EQ(stage.Renderer->Statistics().LampShadowMaps, 0);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("No light comes through the corners of a closed room")
{
	Stage stage;
	if (!CanTrace(stage))
		return;
	TracedRoom room;
	const vec3 white(0.9f);
	room.Boxes = {
		{vec3(-2.2f, -0.2f, -2.2f), vec3(2.2f, 0, 2.2f), white},
		{vec3(-2.2f, 3, -2.2f), vec3(2.2f, 3.2f, 2.2f), white},
		{vec3(-2.2f, 0, -2.2f), vec3(-2, 3, 2.2f), white},
		{vec3(2, 0, -2.2f), vec3(2.2f, 3, 2.2f), white},
		{vec3(-2, 0, -2.2f), vec3(2, 3, -2), white},
		{vec3(-2, 0, 2), vec3(2, 3, 2.2f), white},
	};
	room.ToSun = glm::normalize(vec3(0.4f, 0.7f, -0.6f));
	room.Sun = vec3(50);
	room.SunWidth = glm::radians(0.53f);
	Build(stage, room);
	stage.Graphics = s_Shadows;
	for (const vec3 at : {vec3(-2, 0, -2), vec3(2, 3, -2), vec3(2, 0, 2), vec3(-2, 3, 2)})
	{
		stage.Look(vec3(0, 1.5f, 0), at, 70);
		const Image image = stage.Picture({320, 200});
		int brightest = 0;
		for (size_t i = 0; i < image.Pixels.size(); i++)
			if (i % 4 != 3)
				brightest = std::max<int>(brightest, image.Pixels[i]);
		CHECK_EQ(brightest, 0);
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A mirror shows what is behind the viewer, and a rough one a blurred image of it")
{
	Stage stage;
	if (!CanTrace(stage))
		return;
	TracedRoom room;
	const vec3 white(0.75f);
	float roughness = 0;
	SUBCASE("a mirror")
	{
		roughness = 0;
	}
	SUBCASE("a little rough")
	{
		roughness = 0.15f;
	}
	SUBCASE("rough")
	{
		roughness = 0.35f;
	}
	room.Boxes = {
		{vec3(-20, -0.5f, -20), vec3(20, 0, 20), white},
		{vec3(-2, 0, -2.2f), vec3(2, 3, -2), vec3(0.95f, 0.9f, 0.85f), vec3(0), roughness}, // It hangs there,
		{vec3(-1.6f, 0, 5), vec3(-0.6f, 2, 6), vec3(0.1f), vec3(0.8f, 0.1f, 0.05f)}, // and these are behind the eye.
		{vec3(0.4f, 0, 4.2f), vec3(1.4f, 1.2f, 5.2f), vec3(0.1f, 0.2f, 0.75f)},
	};
	room.Lamps = {{vec3(-1, 5, 2.5f), vec3(18), 0.3f}};
	room.Sky = vec3(0);
	Build(stage, room);
	stage.Look(vec3(0.4f, 1.6f, 3), vec3(0, 1.4f, -2));
	stage.Graphics = s_Both;
	const Agreement agreement =
		Compare(stage, room, 2048, std::format("RayMirror{}", int(roughness * 100)), {640, 400}, 8);
	CHECK_LT(agreement.Average, 0.03);
	CHECK_LT(agreement.Off, 0.05);
	CHECK_LT(std::abs(agreement.Lean), 0.02);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Something small and very bright does not leave squares in a blurred mirror image")
{
	Stage stage;
	if (!CanTrace(stage))
		return;
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = vec3(0.05f)});
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-80, 0, 0)), {.Intensity = 10});
	stage.Put("Wall", "Cube", {.Color = vec4(0.9f, 0.9f, 0.9f, 1), .Metallic = 1, .Roughness = 0.3f}, vec3(0, 2, -2),
		vec3(0), vec3(12, 8, 0.2f));
	// Above the picture. The sun's highlight on it is as bright as the sun and less than a pixel wide.
	stage.Put("Ball", "Sphere", {.Color = vec4(0.9f, 0.9f, 0.9f, 1), .Metallic = 1, .Roughness = 0}, vec3(0, 4.5f, 3));
	stage.Look(vec3(0, 2, 5), vec3(0, 2, -2), 40);
	stage.Graphics = s_Mirrors;
	const Image image = stage.Picture({640, 400});
	SaveOutput("RayMirrorBright", image);
	int step = 0;
	for (uint32_t y = 0; y + 8 < 400; y++)
		for (uint32_t x = 0; x + 8 < 640; x++)
			for (const uvec2 beside : {uvec2(8, 0), uvec2(0, 8)})
				step = std::max(step, std::abs(int(image.At(x, y)[1]) - int(image.At(x + beside.x, y + beside.y)[1])));
	MESSAGE("eight pixels further it is " << step << " brighter at most");
	CHECK_GT(image.At(320, 200)[1], 20);
	CHECK_LE(step, 24);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A ball of metal shows what is bright around it once, and no dots beside it")
{
	Stage stage;
	if (!CanTrace(stage))
		return;
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = vec3(0.1f)});
	stage.Scene->Add<DirectionalLight>(
		stage.Put("Sun", vec3(0), vec3(-25, 20, 0)), {.Intensity = 3, .CastsShadows = true});
	stage.Put(
		"Floor", "Plane", {.Color = vec4(0.05f, 0.05f, 0.05f, 1), .Roughness = 0.08f}, vec3(0), vec3(0), vec3(40));
	stage.Put("Wall", "Cube", {.Color = vec4(0.6f, 0.2f, 0.1f, 1), .Roughness = 1}, vec3(-3, 1, 1), vec3(0, 20, 0),
		vec3(0.4f, 2, 3));
	stage.Put("Lit", "Cube", {.Color = vec4(0, 0, 0, 1), .Emission = vec3(6, 3, 1)}, vec3(1.6f, 0.2f, 1.2f), vec3(0),
		vec3(0.4f));
	stage.Put("Ball", "Sphere", {.Color = vec4(1, 0.8f, 0.4f, 1), .Metallic = 1, .Roughness = 0.18f}, vec3(0, 0.5f, 0));
	stage.Look(vec3(0, 1.1f, 4), vec3(0, 0.5f, 0), 17);
	stage.Graphics = s_Mirrors;
	// The sun, its image in the floor, and the cube. Near its rim a ball shows all of them once more, very small.
	for (const uint32_t larger : {1u, 2u, 4u})
	{
		const uvec2 size = uvec2(320, 280) * larger;
		const Image image = stage.Picture(size);
		SaveOutput(std::format("RayMirrorBall{}", larger), image);
		for (int least = 100; least <= 250; least += 25)
		{
			CAPTURE(larger);
			CAPTURE(least);
			CHECK_LE(SpotsIn(image, 0.35f * float(size.y), least), 3);
		}
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Edges in a floor that is nearly smooth are not ragged")
{
	Stage stage;
	if (!CanTrace(stage))
		return;
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = vec3(0)});
	stage.Put("Floor", "Plane", {.Color = vec4(0.9f, 0.9f, 0.9f, 1), .Metallic = 1, .Roughness = 0.08f}, vec3(0),
		vec3(0), vec3(60));
	// From one side of the picture to the other, so that its edges lie at the same height everywhere.
	stage.Put(
		"Beam", "Cube", {.IsUnlit = true, .Color = vec4(0.5f, 0.5f, 0.5f, 1)}, vec3(0, 2, -4), vec3(0), vec3(50, 1, 1));
	stage.Look(vec3(0, 1.5f, 4), vec3(0, 0, -1));
	stage.Graphics = s_Mirrors;
	const Image image = stage.Picture({640, 400});
	SaveOutput("RayMirrorEdges", image);
	const int inside = image.At(320, 260)[1];
	REQUIRE_GT(inside, 150);
	for (const auto [first, last] :
		{std::pair(200u, 260u), std::pair(260u, 390u)}) // Its upper edge, and its lower one.
	{
		float least = 200, most = 0;
		for (uint32_t x = 20; x < 620; x++)
		{
			float filled = 0; // How many pixels of the column it fills, one that it fills by half as a half.
			for (uint32_t y = first; y < last; y++)
				filled += float(image.At(x, y)[1]) / float(inside);
			least = std::min(least, filled);
			most = std::max(most, filled);
		}
		MESSAGE("the edge lies between " << least << " and " << most << " pixels from the middle");
		CHECK_GT(least, 5);
		CHECK_LT(most - least, 1.4f);
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Under an empty sky a mirror image by rays is what the sky's pictures say")
{
	Stage stage({"Skies"});
	if (!CanTrace(stage))
		return;
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = vec3(0.4f, 0.5f, 0.6f)});
	stage.Look(vec3(0, 0, 3), vec3(0));
	for (int i = 0; i < 6; i++)
	{
		const Entity ball = stage.Put(std::format("Ball{}", i).c_str(), "Sphere",
			{.Color = vec4(0.9f, 0.8f, 0.7f, 1), .Metallic = i < 3 ? 1.0f : 0.0f, .Roughness = 0.25f * float(i % 3)},
			vec3(0));
		stage.Graphics = {};
		const Image without = stage.Picture({200, 200});
		stage.Graphics = s_Mirrors;
		CHECK_LE(LargestDifference(without, stage.Picture({200, 200})), 3);
		stage.Scene->Destroy(ball);
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A flat mirror shows what an eye behind it would see")
{
	Stage stage({"Mannequin", "Skies", "Showcase"});
	if (!CanTrace(stage))
		return;
	PostProcessing plain = Plain();
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), plain);
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-50, 150, 0)), {.Intensity = 1.5f});
	stage.Put("Floor", "Plane", {.Color = vec4(0.5f, 0.5f, 0.5f, 1), .Roughness = 1}, vec3(0), vec3(0), vec3(30));
	stage.Graphics = s_Both;
	Mirror mirror{stage};
	SUBCASE("things of all kinds before a sky with clouds")
	{
		stage.SetSky({.Texture = stage.Id("Skies/kloofendal_48d_partly_cloudy_puresky.hdr"), .Intensity = 0.3f});
		stage.Put("Red", "Cube", {.Color = vec4(0.8f, 0.1f, 0.05f, 1), .Roughness = 0.9f}, vec3(-1.6f, 0.5f, 5),
			vec3(0, 30, 0));
		stage.Put("Smooth", "Sphere", {.Color = vec4(0.1f, 0.3f, 0.8f, 1), .Roughness = 0.7f}, vec3(1.4f, 0.8f, 1));
		stage.Put("Lit", "Cube", {.Color = vec4(0, 0, 0, 1), .Emission = vec3(0.2f, 0.7f, 0.3f)}, vec3(0, 2, 6),
			vec3(10, 20, 30), vec3(0.6f));
		stage.Put("Unlit", "Cube", {.IsUnlit = true, .Color = vec4(0.5f, 0.3f, 0.1f, 1)}, vec3(1.8f, 2.2f, 4), vec3(0),
			vec3(0.5f));
		// One that has no other side. It would fill a large part of the mirror.
		stage.Put(
			"From behind", "Plane", {.Color = vec4(0.9f, 0.9f, 0.1f, 1)}, vec3(0, 2, 7.5f), vec3(90, 0, 0), vec3(4));
		const Entity lamp = stage.Put("Lamp", vec3(-0.5f, 5.5f, 3)); // Its highlight lies above the glass.
		stage.Scene->Add<PointLight>(lamp, {.Color = vec3(1, 0.7f, 0.4f), .Intensity = 25, .CastsShadows = true});
		CHECK_LE(mirror.Compare("RayMirrorThings"), 6);
		CHECK_EQ(stage.Renderer->Statistics().RayCharacters, 0);
	}
	SUBCASE("things in the light of many lamps")
	{
		for (int i = 0; i < 7; i++)
		{
			const vec3 color(i % 3 == 0 ? 1.0f : 0.1f, i % 3 == 1 ? 1.0f : 0.1f, i % 3 == 2 ? 1.0f : 0.1f);
			stage.Scene->Add<PointLight>(stage.Put("Lamp", vec3(float(i) * 1.4f - 4, 9, 2.5f + float(i % 2) * 3)),
				{.Color = color, .Intensity = 40, .Range = 30, .CastsShadows = true, .Size = 0});
		}
		stage.Put("Shade", "Cube", {.Color = vec4(0.8f, 0.8f, 0.8f, 1), .Roughness = 1}, vec3(0, 1, 4), vec3(0, 30, 0));
		CHECK_LE(mirror.Compare("RayMirrorLamps"), 6);
	}
	SUBCASE("tiles, for an eye without a perspective")
	{
		stage.SetSky({.Color = vec3(0.3f)});
		stage.Eye.Lens = {.Kind = Projection::Orthographic, .Height = 4};
		stage.Put("Tiled", "Cube", {.ColorTexture = stage.Id("Showcase/TileColor.png"), .Roughness = 1},
			vec3(0, 1.5f, 6), vec3(0, 20, 0), vec3(3));
		CHECK_LE(mirror.Compare("RayMirrorFlatEye", 0.04f), 6);
	}
	SUBCASE("towers far away, in the haze of an atmosphere")
	{
		stage.Scene->Destroy(stage.Find("Sun"));
		stage.Scene->Add<Atmosphere>(stage.Scene->Create("Air"), {.Time = 9, .Distance = 20});
		for (int i = 0; i < 5; i++)
			stage.Put("Tower", "Cube", {.Color = vec4(0.1f, 0.05f, 0.02f, 1), .Roughness = 0.9f},
				vec3(float(i - 2) * 200 * float(i + 1), 100, 400 * float(i + 1)), vec3(0), vec3(100, 400, 100));
		CHECK_LE(mirror.Compare("RayMirrorHaze"), 2);
	}
	SUBCASE("characters")
	{
		for (int i = 0; i < 2; i++)
		{
			const Entity figure = stage.PutModel("Mannequin/Mannequin.glb");
			stage.Scene->TryGet<Transform>(figure)->Position = vec3(float(i) * 1.6f - 0.9f, 0, float(i) * 3);
			Animator& animator = *stage.Scene->TryGet<Animator>(figure);
			animator.Playing = "Run";
			animator.Start = 0.2f + 0.3f * float(i);
		}
		CHECK_LE(mirror.Compare("RayMirrorCharacters"), 6);
		CHECK_EQ(stage.Renderer->Statistics().RayCharacters, 2);
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Rays meet the vertices that somebody sets where they are now")
{
	Stage stage;
	if (!CanTrace(stage))
		return;
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = vec3(0.1f)});
	stage.Put("Floor", "Plane", {.Color = vec4(0.5f, 0.5f, 0.5f, 1), .Metallic = 0.5f, .Roughness = 0.1f}, vec3(0),
		vec3(0), vec3(30));
	// From the side, so that the shadow falls where it is seen.
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-35, 150, 0)), {.Intensity = 3});
	const Entity thing = stage.Put("Thing", "Cube", {.Color = vec4(0.8f, 0.3f, 0.1f, 1), .Roughness = 0.8f}, vec3(0));
	stage.Look(vec3(3, 2.2f, 3), vec3(0, 0.6f, 0));
	stage.Graphics = s_Both;
	const std::shared_ptr<const Mesh> mesh = *stage.Assets.Load<Mesh>(BuiltInMesh("Cube"));
	MeshShape& shape = stage.Scene->TryGet<MeshRenderer>(thing)->Shape;
	const auto placeAt = [](float at)
	{
		return Transform{.Position = {at - 0.5f, 0.9f, 0.5f * at},
			.Rotation = FromEulerDegrees({40 * at, 60 * at, 0}),
			.Scale = vec3(1 + 0.4f * at)};
	};
	const std::shared_ptr<ViewBuffers> buffers = stage.Renderer->MakeBuffers();
	for (int i = 0; i <= 10; i++)
	{
		const mat4 moves = ToMatrix(
			{placeAt(0.1f * float(i)).Position, placeAt(0.1f * float(i)).Rotation, placeAt(0.1f * float(i)).Scale});
		shape = {};
		for (size_t vertex = 0; vertex < mesh->Positions.size(); vertex++)
		{
			shape.Positions.emplace_back(moves * vec4(mesh->Positions[vertex], 1));
			shape.Normals.push_back(mat3(moves) * mesh->Normals[vertex]);
		}
		Draw(stage, *buffers);
		CHECK_EQ(stage.Renderer->Statistics().RayCharacters, 1);
		CHECK_EQ(stage.Renderer->Statistics().RayShapesMoved, 1);
	}
	const Image moved = Draw(stage, *buffers);
	CHECK_EQ(stage.Renderer->Statistics().RayShapesMoved, 0); // It is at rest.
	SaveOutput("RaySetVertices", moved);
	stage.Scene->TryGet<MeshRenderer>(thing)->CastsShadows = false;
	CHECK_GT(Compare(Draw(stage, *buffers), moved, 30).Share, 0.01);
	stage.Scene->TryGet<MeshRenderer>(thing)->CastsShadows = true;
	shape = {};
	*stage.Scene->TryGet<Transform>(thing) = placeAt(1);
	const Image expected = Draw(stage, *buffers);
	CHECK_EQ(stage.Renderer->Statistics().RayCharacters, 0);
	CHECK_LT(Compare(moved, expected, 16).Share, 0.0002);

	// What is nowhere is not among them.
	shape.Positions = mesh->Positions;
	shape.Positions[0].x = std::numeric_limits<float>::quiet_NaN();
	CHECK_EQ(Compare(Draw(stage, *buffers), expected, 3).Share, 0);
	CHECK_EQ(stage.Renderer->Statistics().RayCharacters, 0);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Characters cast the shadows of how they stand now")
{
	Stage stage({"Mannequin"});
	if (!CanTrace(stage))
		return;
	const auto begin = [](Stage& on, float start)
	{
		on.Scene->Add<PostProcessing>(on.Scene->Create("Effects"), Plain());
		on.SetSky({.Color = vec3(0.1f)});
		on.Put("Floor", "Plane", {.Color = vec4(0.5f, 0.5f, 0.5f, 1), .Roughness = 1}, vec3(0), vec3(0), vec3(30));
		on.Scene->Add<DirectionalLight>(on.Put("Sun", vec3(0), vec3(-35, 60, 0)), {.Intensity = 3});
		const Entity figure = on.PutModel("Mannequin/Mannequin.glb");
		Animator& animator = *on.Scene->TryGet<Animator>(figure);
		animator.Playing = "Run";
		animator.Start = start;
		on.Look(vec3(3, 2.2f, 3), vec3(0, 0.6f, 0));
		on.Graphics = s_Shadows;
		return figure;
	};
	const Entity figure = begin(stage, 0.1f);
	const Image first = stage.Picture();
	SaveOutput("RayCharacterShadow", first);
	// What maps say is about the same, but for how soft the edges are.
	stage.Graphics = {};
	const ImageDifference maps = Compare(stage.Picture(), first, 60);
	CHECK_LT(maps.Share, 0.01);
	stage.Graphics = s_Shadows;
	stage.Scene->Each<MeshRenderer>([](Entity, MeshRenderer& mesh) { mesh.CastsShadows = false; });
	CHECK_GT(Compare(stage.Picture(), first, 60).Share, 0.005);
	stage.Scene->Each<MeshRenderer>([](Entity, MeshRenderer& mesh) { mesh.CastsShadows = true; });

	// While it runs its shape is only adapted. That is as good as a new one.
	const std::shared_ptr<ViewBuffers> buffers = stage.Renderer->MakeBuffers();
	for (int i = 1; i <= 20; i++)
	{
		stage.Scene->TryGet<Animator>(figure)->Start = 0.1f + 0.02f * float(i);
		Draw(stage, *buffers);
		CHECK_EQ(stage.Renderer->Statistics().RayShapesMoved, 1);
	}
	const Image moved = Draw(stage, *buffers);
	CHECK_EQ(stage.Renderer->Statistics().RayShapesMoved, 0); // It stands still.
	Stage other({"Mannequin"});
	begin(other, 0.5f);
	CHECK_LT(Compare(moved, other.Picture({320, 200}), 16).Share, 0.0002);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Particles that are bodies cast shadows and are seen in a mirror")
{
	Stage stage;
	if (!CanTrace(stage))
		return;
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = vec3(0)});
	stage.Put("Floor", "Plane", {.Color = vec4(0.8f, 0.8f, 0.8f, 1), .Roughness = 1}, vec3(0), vec3(0), vec3(30));
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-90, 0, 0)), {.Intensity = 2});
	// One cube that hangs in the air.
	ParticleEmitter one;
	one.Rate = ParticleNumber::Always(0);
	one.Loops = false;
	one.Bursts = {{.Count = 1}};
	one.Start = {MakeParticleModule(ParticleModuleKind::Life, LifeModule{ParticleNumber::Always(100)}),
		MakeParticleModule(ParticleModuleKind::Size, SizeModule{ParticleNumber::Always(1)}),
		MakeParticleModule(ParticleModuleKind::Color, ColorModule{ParticleColor::Always(vec4(0.3f, 6, 1, 1))})};
	one.Look = {.Kind = ParticleDrawKind::Mesh,
		.Mesh = BuiltInMesh("Cube"),
		.Material = stage.Add("Red", {.Color = {0.8f, 0.1f, 0.1f, 1}, .Roughness = 1}),
		.CastsShadows = true};
	const ParticleEffect effect{.Emitters = {one}, .ShownAt = 0.5f};
	REQUIRE(MakeParticleEffectImporter().WriteContent(stage.Folder.Path() / "One.particles", &effect).IsOk());
	stage.Assets.Refresh();
	stage.Scene->Add<ParticleSource>(stage.Put("Source", {0, 1.5f, 1}), {.Effect = stage.Id("One.particles")});
	const auto brightness = [&](const Image& image, vec3 at)
	{
		const mat4 clip =
			ProjectionMatrix(stage.Eye.Lens, 1, 1000) *
			glm::inverse(glm::translate(mat4(1), stage.Eye.Position) * glm::mat4_cast(stage.Eye.Rotation));
		const vec4 there = clip * vec4(at, 1);
		const vec2 place = (vec2(there) / there.w * vec2(0.5f, -0.5f) + 0.5f) * vec2(image.Width, image.Height);
		return int(image.At(uint32_t(place.x), uint32_t(place.y))[1]);
	};
	stage.Look({0, 3, 6}, {0, 0, 1});
	stage.Graphics = s_Shadows;
	const Image image = stage.Picture({200, 200});
	SaveOutput("RayBodyShadow", image);
	CHECK_EQ(brightness(image, {0, 0, 1.2f}), 0);
	CHECK_GT(brightness(image, {0, 0, 2}), 100);
	CHECK_GT(brightness(image, {-0.9f, 0, 1}), 100);
	stage.Graphics = s_Both;
	stage.SetSky({.Color = vec3(0.4f)}); // Now one sees its front, which has a colour of its own.
	CHECK_LE(Mirror{stage}.Compare("RayMirrorBodies", 0.01f), 6);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Light passes through the holes of what is cut out, and through what one looks through")
{
	Stage stage;
	if (!CanTrace(stage))
		return;
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = vec3(0)});
	Image holes(2, 1); // Its left half is there.
	holes.Pixels = {255, 255, 255, 255, 255, 255, 255, 0};
	REQUIRE(SavePng(stage.Folder.Path() / "Holes.png", holes).IsOk());
	stage.Assets.Refresh();
	stage.Put("Floor", "Plane", {.Color = vec4(0.8f, 0.8f, 0.8f, 1), .Roughness = 1}, vec3(0), vec3(0), vec3(30));
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-90, 0, 0)), {.Intensity = 2});
	stage.Put("Net", "Plane", {.Mode = MaterialMode::Cutout, .IsTwoSided = true, .ColorTexture = stage.Id("Holes.png")},
		vec3(-1, 1, 0), vec3(0), vec3(1));
	stage.Put("Glass", "Plane", {.Mode = MaterialMode::Transparent, .Color = vec4(1, 1, 1, 0.01f)}, vec3(1, 1, 0));
	stage.Graphics = s_Shadows;
	stage.Look({0, 0.5f, 2.5f}, {0, 0, 0});
	const Image image = stage.Picture({400, 200});
	SaveOutput("RayHoles", image);
	const auto lit = [&](float x) // On the floor, in the row in which the middle of all three lies.
	{ return int(image.At(uint32_t(200 + x * 100 / (2.55f * std::tan(glm::radians(22.5f)))), 100)[1]) > 60; };
	CHECK(lit(-1.8f));
	CHECK_FALSE(lit(-1.25f));
	CHECK(lit(-0.75f));
	CHECK(lit(1));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Ground throws its own shadows and no false ones")
{
	Stage stage;
	if (!CanTrace(stage))
		return;
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = vec3(0)});
	const std::shared_ptr<const Ground> ground = Make({2, 2}, Hills, 1);
	Terrain& terrain = stage.Scene->Add<Terrain>(stage.Put("Terrain", vec3(128, 0, 128)));
	const Entity sun = stage.Put("Sun", vec3(0), vec3(-90, 0, 0));
	DirectionalLight& light = stage.Scene->Add<DirectionalLight>(sun, {.Intensity = 2, .ShadowDistance = 1000});
	stage.Look(vec3(10, 30, 128), vec3(110, 0, 128));
	stage.Graphics = s_Shadows;

	// From straight above nothing is in shade, although the ground that is drawn is never quite that of the rays.
	for (const std::shared_ptr<const Ground>& each : {Make({2, 2}, Rough, 0.5f), ground})
	{
		terrain.Dug = each;
		light.CastsShadows = true;
		const Image above = stage.Picture({480, 300});
		light.CastsShadows = false;
		CHECK_LE(LargestDifference(above, stage.Picture({480, 300})), 2);
	}
	light.CastsShadows = true;

	// From a low one, what the heights say.
	stage.Scene->TryGet<Transform>(sun)->Rotation = FromEulerDegrees({-12, 65, 0});
	const vec3 toSun = stage.Scene->TryGet<Transform>(sun)->Rotation * vec3(0, 0, 1);
	const Image low = stage.Picture({480, 300});
	light.CastsShadows = false;
	const Image open = stage.Picture({480, 300});
	SaveOutput("RayGroundShadow", low);
	SaveOutput("RayGroundOpen", open);
	// How far it stays above the ground at least, from so far on: in metres, and more of them where the sun's edge is
	// wide.
	const auto clearance = [&](vec3 from, vec3 way, float begin, float end)
	{
		float least = 1000;
		for (float along = begin; along < end; along += 0.25f)
		{
			const vec3 at = from + way * along;
			if (at.x < 0 || at.z < 0 || at.x > 255 || at.z > 255)
				break;
			least = std::min(least, (at.y - ground->HeightAt({at.x, at.z}).value()) / (1 + 0.03f * along));
		}
		return least;
	};
	std::vector<uvec2> pixels;
	for (uint32_t y = 4; y < 300; y += 8)
		for (uint32_t x = 4; x < 480; x += 8)
			pixels.push_back({x, y});
	const std::vector<vec3> directions = DirectionsOf(stage, {480, 300}, pixels);
	int dark = 0, bright = 0, wrong = 0;
	for (size_t i = 0; i < pixels.size(); i++)
	{
		const int unshaded = open.At(pixels[i].x, pixels[i].y)[1], shaded = low.At(pixels[i].x, pixels[i].y)[1];
		if (unshaded < 40)
			continue; // It looks away from the sun, or there is nothing.
		float along = 1;
		while (along < 250 && clearance(stage.Eye.Position, directions[i], along, along + 0.2f) > 0)
			along += 0.1f;
		const vec3 at = stage.Eye.Position + directions[i] * along;
		if (along >= 250 || at.x < 2 || at.z < 2 || at.x > 253 || at.z > 253)
			continue;
		const float room = clearance(at, toSun, 3, 200);
		if (std::abs(room) < 0.4f) // At the edge of a shadow.
			continue;
		(room > 0 ? bright : dark)++;
		if (room > 0 ? std::abs(shaded - unshaded) > 3 : shaded > 3)
		{
			wrong++;
			MESSAGE(pixels[i].x << " " << pixels[i].y << " at " << at.x << " " << at.y << " " << at.z << " room "
								<< room << " is " << shaded << " of " << unshaded);
		}
	}
	MESSAGE(dark << " places in shade and " << bright << " in the sun, " << wrong << " wrong");
	CHECK_GT(dark, 100);
	CHECK_GT(bright, 100);
	CHECK_LE(wrong, (dark + bright) / 200);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A blurred mirror image of the stars is no brighter than a clear one")
{
	Stage stage({"Skies"});
	if (!CanTrace(stage))
		return;
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	const Entity air = stage.Scene->Create("Air");
	Atmosphere& night = stage.Scene->Add<Atmosphere>(air, {.Time = 0});
	stage.Put("Mirror", "Plane", {.Metallic = 1, .Roughness = 0.17f}, vec3(0), vec3(0), vec3(100));
	stage.Look(vec3(0, 3, 0), vec3(0, 0, -3), 60);
	stage.Graphics = {.RayTracedReflections = true};
	const auto average = [&](const char* name)
	{
		const Image picture = stage.Picture({320, 200});
		SaveOutput(name, picture);
		double sum = 0;
		for (uint32_t y = 0; y < 200; y++)
			for (uint32_t x = 0; x < 320; x++)
				sum += LightAt(picture, x, y).g;
		return sum / (320 * 200);
	};
	const double with = average("RayStars");
	night.Stars = 0;
	const double without = average("RayStars.without");
	MESSAGE(std::format("with stars {:.5f}, without {:.5f}", with, without));
	CHECK_GT(without, 0.002);
	CHECK_LT(with, without * 1.12);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Without a perspective it does not matter how far away the eye is")
{
	Stage stage;
	if (!CanTrace(stage))
		return;
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = vec3(0.1f)});
	const Material pale{.Color = vec4(0.8f, 0.8f, 0.8f, 1), .Roughness = 1};
	const Entity sun = stage.Put("Sun", vec3(0), vec3(-50, 30, 0));
	stage.Scene->Add<DirectionalLight>(sun, {.Intensity = 2, .CastsShadows = true, .Size = 12});
	stage.Put("Post", "Cube", {.Color = vec4(0.9f, 0.2f, 0.1f, 1), .Roughness = 1}, vec3(-0.4f, 1, -0.8f), vec3(0),
		vec3(0.3f, 2, 0.3f));
	SUBCASE("shelves, and something that mirrors")
	{
		// The soft edge of the roof's shadow lies on the shelves, and right beside their rims one sees the floor.
		stage.Put("Floor", "Plane", pale, vec3(0), vec3(0), vec3(30));
		for (int i = 0; i < 12; i++)
			stage.Put("Shelf", "Cube", pale, vec3(0.6f + float(i) * 0.25f, 0.6f, 0.3f), vec3(0), vec3(0.1f, 0.05f, 3));
		stage.Put("Roof", "Cube", pale, vec3(2.2f, 3.5f, 2.6f), vec3(0), vec3(2.5f, 0.05f, 1.5f));
		stage.Put("Metal", "Cube", {.Metallic = 1, .Roughness = 0.25f}, vec3(-1.4f, 0.1f, 0.5f), vec3(0),
			vec3(1.6f, 0.2f, 2));
	}
	SUBCASE("ground, whose bumps throw long shadows")
	{
		stage.Scene->TryGet<Transform>(sun)->Rotation = FromEulerDegrees(vec3(-14, 30, 0));
		const Ground flat(ivec2(8));
		stage.Scene->Add<Terrain>(stage.Put("Ground", vec3(0))).Dug =
			std::make_shared<const Ground>(flat.WithHeights({0, 0}, flat.Cells(), [](ivec2 corner, float)
				{ return 0.4f * std::sin(float(corner.x) * 1.7f) * std::cos(float(corner.y)); }));
	}
	stage.Graphics = s_Both;
	stage.Eye.Lens = {.Kind = Projection::Orthographic, .Height = 5};
	const vec3 target(0.6f, 0.5f, 0.2f), way = glm::normalize(vec3(0.2f, 1, 0.9f));
	stage.Look(target + way * 8.0f, target);
	const Image near = stage.Picture({320, 200});
	stage.Look(target + way * 400.0f, target);
	const Image far = stage.Picture({320, 200});
	SaveOutput("RayFlatNear", near);
	SaveOutput("RayFlatFar", far);
	const auto difference = Compare(near, far, 6);
	MESSAGE(std::format("{:.3f} % differ", difference.Share * 100));
	CHECK_LT(difference.Share, 0.0005);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("What rays do not do is still done by shadow maps")
{
	Stage stage;
	if (!CanTrace(stage))
		return;
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = vec3(0.02f)});
	stage.Put("Floor", "Plane", {.Color = vec4(0.8f, 0.8f, 0.8f, 1), .Roughness = 1}, vec3(0), vec3(0), vec3(30));
	stage.Put("Roof", "Cube", {.Color = vec4(0.8f, 0.8f, 0.8f, 1), .Roughness = 1}, vec3(-1, 2, 0), vec3(0),
		vec3(1.6f, 0.1f, 4));
	const PointLight lamp{.Intensity = 40, .Range = 20, .CastsShadows = true, .Size = 0.05f};
	SUBCASE("a lamp more than a place can have")
	{
		for (uint32_t i = 0; i < Shaders::RayShadowsAtOnce; i++)
			stage.Scene->Add<SpotLight>(stage.Put("Dim", vec3(0, 3 + 0.1f * float(i), 2)),
				{.Intensity = 1e-5f, .Range = 25, .CastsShadows = true});
		stage.Scene->Add<PointLight>(stage.Put("Lamp", vec3(-1, 4, 0)), lamp);
	}
	SUBCASE("on something that one sees through")
	{
		stage.Scene->Add<PointLight>(stage.Put("Lamp", vec3(-1, 4, 0)), lamp);
		stage.Put("Pane", "Plane",
			{.Mode = MaterialMode::Transparent, .Color = vec4(0.8f, 0.8f, 0.8f, 0.9f), .Roughness = 1},
			vec3(0, 0.1f, 0), vec3(0), vec3(8));
	}
	SUBCASE("on a picture that is lit")
	{
		stage.Scene->Add<PointLight>(stage.Put("Lamp", vec3(-1, 4, 0)), lamp);
		const Entity flat = stage.Put("Flat", vec3(0, 0.1f, 0), vec3(-90, 0, 0));
		stage.Scene->Add<SpriteRenderer>(flat, {.Size = vec2(8), .IsLit = true});
	}
	// Straight from above: the left half lies below the roof.
	stage.Look(vec3(0, 1.8f, 0.001f), vec3(0), 70);
	const Image without = stage.Picture({200, 200});
	stage.Graphics = s_Shadows;
	const Image with = stage.Picture({200, 200});
	SaveOutput("RayBesideMaps.without", without);
	SaveOutput("RayBesideMaps.with", with);
	CHECK_LT(with.At(40, 100)[1], 60);
	CHECK_GT(with.At(190, 100)[1], 120);
	CHECK_LT(Compare(without, with, 8).Share, 0.02);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("It is dark under the ground")
{
	Stage stage;
	if (!CanTrace(stage))
		return;
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = vec3(0)});
	const Entity terrain = stage.Put("Terrain", vec3(0));
	stage.Scene->Add<Terrain>(terrain).Dug = std::make_shared<const Ground>(ivec2(2, 2));
	stage.Put(
		"Cellar", "Plane", {.Color = vec4(0.8f, 0.8f, 0.8f, 1), .Roughness = 1}, vec3(0, -5, 0), vec3(0), vec3(30));
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-70, 0, 0)), {.Intensity = 2});
	stage.Look({0, -3, 2}, {0, -5, 0});
	stage.Graphics = s_Shadows;
	CHECK_EQ(stage.Picture({64, 64}).At(32, 32)[1], 0);
	stage.Scene->Destroy(terrain);
	CHECK_GT(stage.Picture({64, 64}).At(32, 32)[1], 100);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Views of one world do not disturb each other")
{
	Stage stage({"Mannequin"});
	if (!CanTrace(stage))
		return;
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.Scene->Add<Terrain>(stage.Put("Terrain", vec3(0))).Dug = Make({2, 2}, Hills, 0.3f);
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-30, 60, 0)), {.Intensity = 2});
	stage.Put("Ball", "Sphere", {.Metallic = 1, .Roughness = 0.1f}, vec3(1.5f, 3, 0));
	const Entity figure = stage.PutModel("Mannequin/Mannequin.glb");
	stage.Scene->TryGet<Transform>(figure)->Position.y = 2;
	stage.Graphics = s_Both;
	const auto look = [&](bool isFar)
	{ stage.Look(isFar ? vec3(-90, 12, 60) : vec3(2, 4, 6), isFar ? vec3(-60, 0, 20) : vec3(0, 2, 0)); };
	std::array<Image, 2> alone;
	for (const size_t i : {0, 1})
	{
		look(i == 1);
		alone[i] = Draw(stage, *stage.Renderer->MakeBuffers());
	}
	const std::array<std::shared_ptr<ViewBuffers>, 2> buffers{
		stage.Renderer->MakeBuffers(), stage.Renderer->MakeBuffers()};
	for (const size_t i : {0, 1, 0, 1, 1, 0})
	{
		look(i == 1);
		CHECK_LE(LargestDifference(Draw(stage, *buffers[i]), alone[i]), 1);
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Where there is nothing at all, rays are no trouble")
{
	Stage stage;
	if (!CanTrace(stage))
		return;
	const Image off = stage.Picture({64, 64});
	stage.Graphics = s_Both;
	CHECK(stage.Picture({64, 64}).Pixels == off.Pixels);
	const Entity ball = stage.Put("Ball", "Sphere", {.Metallic = 1, .Roughness = 0}, vec3(0, 0, -3));
	CHECK(stage.Picture({64, 64}).Pixels != off.Pixels);
	stage.Scene->Destroy(ball);
	CHECK(stage.Picture({64, 64}).Pixels == off.Pixels);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Without a card that traces rays the settings change nothing")
{
	const auto build = [](Stage& stage)
	{
		stage.PutModel("Showcase/Showcase.gltf");
		stage.SetSky({.Texture = stage.Id("Skies/kloofendal_48d_partly_cloudy_puresky.hdr"), .Intensity = 0.5f});
	};
	Stage stage({"Showcase", "Skies"}, true, false);
	build(stage);
	const Image without = stage.Picture();
	stage.Graphics = s_Both;
	CHECK(stage.Picture().Pixels == without.Pixels);
	CHECK_EQ(stage.Renderer->Statistics().RayShadows, 0);
	CHECK_EQ(stage.Errors(), 0);

	// And where it does, nothing is left of them once they are off again.
	Stage other({"Showcase", "Skies"});
	if (!CanTrace(other))
		return;
	build(other);
	const Image before = other.Picture();
	CHECK(before.Pixels == without.Pixels);
	other.Graphics = s_Both;
	const Image traced = other.Picture();
	CHECK(traced.Pixels != before.Pixels);
	CHECK(other.Picture().Pixels == traced.Pixels); // Nothing in it is left to chance.
	other.Graphics = {};
	CHECK(other.Picture().Pixels == before.Pixels);
	CHECK_EQ(other.Errors(), 0);
}

TEST_SUITE_END();
