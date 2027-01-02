// How clouds that somebody puts somewhere go together with what stands, shines and moves around them.
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Render/BetweenSteps.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/Sky/Daylight.h"
#include "Render/CloudStage.h"
#include "Render/Outside.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <vector>

using namespace Engine;
using namespace Tests;

TEST_SUITE_BEGIN("CloudsAmongThings");

namespace
{

constexpr std::array Qualities{CloudQuality::High, CloudQuality::Low};

Material Unlit(vec3 color)
{
	return {.IsUnlit = true, .Color = vec4(color, 1)};
}

// How much light a pixel shows, when no tone curve changes it.
double LightAt(const Image& image, uint32_t x, uint32_t y)
{
	const double shown = Bright(image, x, y);
	return shown <= 0.04045 ? shown / 12.92 : std::pow((shown + 0.055) / 1.055, 2.4);
}

// On average, of the part of a picture that lies so far from its middle: 1 is all of it.
double LightAround(const Image& image, vec2 middle, vec2 reach)
{
	double sum = 0;
	int count = 0;
	for (uint32_t y = 0; y < image.Height; y++)
		for (uint32_t x = 0; x < image.Width; x++)
		{
			const vec2 at = (vec2(x, y) + 0.5f) / vec2(image.Width, image.Height) * 2.0f - 1.0f;
			if (glm::any(glm::greaterThan(glm::abs(at - middle), reach)))
				continue;
			sum += LightAt(image, x, y);
			count++;
		}
	return sum / count;
}

} // namespace

TEST_CASE("Things as thin as a pixel are seen before clouds, and clouds are whole beside them")
{
	constexpr uvec2 Size(320, 180);
	CloudStage stage;
	PutCloud(stage, "Cloud", {.Size = {24, 12, 20}}, vec3(0));
	stage.Look(vec3(0, -1, 40), vec3(0, -1, 0));
	const auto check = [&](const Image& alone, const Image& bare, const Image& both)
	{
		int ofPoles = 0, hidden = 0, changed = 0;
		for (uint32_t y = 0; y < alone.Height; y++)
			for (uint32_t x = 0; x < alone.Width; x++)
			{
				const auto pole = bare.At(x, y), pixel = both.At(x, y), cloud = alone.At(x, y);
				const bool isPole = pole[1] > 200 && pole[0] < 60;
				ofPoles += isPole;
				if (isPole)
					hidden += pixel[1] < pole[1] - 12 || pixel[0] > pole[0] + 12;
				else
					changed += std::abs(pixel[0] - cloud[0]) > 25;
			}
		INFO(std::format("{} of {} hidden, {} beside them changed", hidden, ofPoles, changed));
		CHECK_GT(ofPoles, 500);
		CHECK_EQ(hidden, 0);
		CHECK_LT(changed, 60);
	};
	std::vector<Entity> poles;
	const auto put = [&](Stage& on, vec3 first, vec3 apart, vec3 scale)
	{
		const AssetId green = on.Add("Green", Unlit(vec3(0, 1, 0)));
		for (int i = 0; i < 8; i++)
		{
			const Entity pole = on.Put("Pole", first + apart * float(i), vec3(0), scale);
			on.Scene->Add<MeshRenderer>(
				pole, {.Mesh = BuiltInMesh("Cube"), .Materials = {green}, .CastsShadows = false});
			poles.push_back(pole);
		}
	};
	const auto clear = [&](Stage& on)
	{
		for (const Entity pole : poles)
			on.Scene->Destroy(pole);
		poles.clear();
	};
	for (const CloudQuality quality : Qualities)
	{
		stage.Graphics.CloudQuality = quality;
		CloudOf(stage, "Cloud").Density = 1;
		const Image alone = stage.Picture(Size);
		put(stage, vec3(-4, 0, 20), vec3(1.13f, 0, 0), vec3(0.1f, 30, 0.1f)); // A pixel is 9 cm wide there.
		const Image both = stage.Picture(Size);
		CloudOf(stage, "Cloud").Density = 0;
		check(alone, stage.Picture(Size), both);
		clear(stage);
	}
	CHECK_EQ(stage.Errors(), 0);

	// The same before those of the sky, as soon as another one is in the picture.
	Outside outside;
	Atmosphere atmosphere{
		.Time = 12, .HighClouds = 0, .CloudCover = 1, .CloudHeight = 1000, .CloudThickness = 800, .CloudDensity = 2};
	outside.Look(vec3(0, 2, 0), 60, 0, 45);
	const vec3 ahead = outside.On.Eye.Rotation * vec3(0, 0, -1), side(1, 0, 0);
	PutCloud(outside.On, "Cloud", {.Size = vec3(8)}, ahead * 60.0f + side * 36.0f);
	for (const CloudQuality quality : Qualities)
	{
		outside.On.Graphics.CloudQuality = quality;
		atmosphere.CloudCover = 1;
		const Image alone = outside.Draw(atmosphere);
		put(outside.On, vec3(0, 2, 0) + ahead * 20.0f - side * 5.0f, side * 1.13f, vec3(0.1f, 0.1f, 30));
		const Image both = outside.Draw(atmosphere);
		atmosphere.CloudCover = 0;
		check(alone, outside.Draw(atmosphere), both);
		clear(outside.On);
	}
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_CASE("A small cloud is whole in the box of a large one and behind it")
{
	constexpr uvec2 Size(160, 90);
	CloudStage stage;
	struct Pair
	{
		CloudType Type;
		vec3 Large, Eye;
		float Small, Away;
		float Behind = 0; // How far behind the front of another large one it begins. 0: there is none.
	};
	// In a corner that is empty, looking out of the box. Then the large one is seen nowhere.
	for (const Pair& pair : {Pair{CloudType::Storm, vec3(3000), vec3(1400, -1400, 1400), 20, 60},
			 Pair{CloudType::Storm, vec3(3000), vec3(1400, -1400, 1400), 20, 170},
			 Pair{CloudType::Storm, vec3(1000), vec3(460, -460, 460), 4, 12},
			 Pair{CloudType::Cumulus, vec3(200, 90, 200), vec3(92, 41, 92), 1, 3},
			 Pair{CloudType::Cumulus, vec3(200, 90, 200), vec3(92, 41, 92), 1, 9},
			 Pair{CloudType::Storm, vec3(3000), vec3(1400, -1400, 1400), 4, 52, 2},
			 Pair{CloudType::Storm, vec3(3000), vec3(1400, -1400, 1400), 10, 300, 5}})
	{
		PutCloud(stage, "Large", {.Type = pair.Type, .Size = pair.Large}, vec3(0));
		PutCloud(stage, "Small", {.Size = vec3(1, 0.45f, 1) * pair.Small}, pair.Eye + vec3(pair.Away, 0, 0));
		if (pair.Behind > 0)
		{
			const float begin = pair.Eye.x + pair.Away - pair.Small / 2 - pair.Behind;
			PutCloud(stage, "Other", {.Type = pair.Type, .Size = pair.Large}, vec3(begin + pair.Large.x / 2, 0, 0));
		}
		const auto setLarge = [&](float density)
		{
			CloudOf(stage, "Large").Density = density;
			if (pair.Behind > 0)
				CloudOf(stage, "Other").Density = density;
		};
		stage.Look(pair.Eye, pair.Eye + vec3(1, 0, 0), 38 * pair.Small / pair.Away);
		for (const CloudQuality quality : Qualities)
		{
			stage.Graphics.CloudQuality = quality;
			const std::vector<float> both = stage.Through(Size);
			setLarge(0);
			const std::vector<float> alone = stage.Through(Size);
			setLarge(1);
			int hidden = 0, differ = 0;
			for (size_t i = 0; i < both.size(); i++)
			{
				hidden += alone[i] < 0.5f;
				differ += std::abs(both[i] - alone[i]) > 0.15f;
			}
			INFO(std::format("{} m in {} m, {} m away, {} m behind another: {} of {} differ", pair.Small, pair.Large.x,
				pair.Away, pair.Behind, differ, hidden));
			CHECK_GT(hidden, 2000);
			CHECK_LT(differ, 0.02 * hidden);
		}
		stage.Scene->Destroy(stage.Find("Large"));
		stage.Scene->Destroy(stage.Find("Small"));
		if (pair.Behind > 0)
			stage.Scene->Destroy(stage.Find("Other"));
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Nothing is left of the last cloud when it is gone")
{
	Outside outside;
	Stage& on = outside.On;
	const Atmosphere atmosphere{.Time = 12, .HighClouds = 0, .CloudCover = 0.1f};
	outside.Look(vec3(0, 4, 12), -20, 0, 40);
	const Image before = outside.Draw(atmosphere);
	const Entity cloud = PutCloud(on, "Cloud", {.Size = {30, 9, 30}}, vec3(0, 20, 0));
	CHECK_GT(Apart(outside.Draw(atmosphere), before), 5);
	on.Scene->Destroy(cloud);
	CHECK_EQ(Apart(outside.Draw(atmosphere), before), 0);
	CHECK_EQ(on.Errors(), 0);
}

TEST_CASE("Mirrors show clouds whether or not a sun casts shadows, and none that is gone")
{
	CloudStage stage;
	if (!stage.Renderer->CanTraceRays())
		return;
	constexpr uvec2 Size(160, 90);
	stage.Graphics.RayTracedReflections = true;
	stage.Put(
		"Mirror", "Plane", {.Color = vec4(1), .Metallic = 1, .Roughness = 0}, vec3(0, -20, 0), vec3(0), vec3(500));
	stage.Look(vec3(0, -10, 60), vec3(0, -40, 0), 20); // Where the cloud is in the mirror.
	const Image before = stage.Picture(Size);
	const auto change = [&]
	{
		PutCloud(stage, "Cloud", {.Seed = 2}, vec3(0));
		const double share = ShareThatDiffers(stage.Picture(Size), before, 0.05);
		stage.Scene->Destroy(stage.Find("Cloud"));
		return share;
	};
	CHECK_GT(change(), 0.1);
	CHECK_EQ(Apart(stage.Picture(Size), before), 0);
	stage.Scene->TryGet<DirectionalLight>(stage.Sun)->CastsShadows = false;
	CHECK_GT(change(), 0.1);
	stage.Scene->Destroy(stage.Sun);
	CHECK_GT(change(), 0.1);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Haze is before a cloud as it is before a house that is as far away")
{
	Outside outside;
	Stage& on = outside.On;
	outside.Look(vec3(0, 20, 0), 2, 0, 20);
	Atmosphere atmosphere{.Time = 12, .Haze = 30, .HighClouds = 0};
	const auto changes = [&](float distance, float scale)
	{
		atmosphere.Distance = distance;
		const Image none = outside.Draw(atmosphere);
		const vec3 at = vec3(0, 20, 0) + vec3(0, 0.05f, -1) * 300.0f * scale;
		Entity thing = PutCloud(on, "Cloud", {.Size = vec3(60, 40, 60) * scale}, at);
		const double cloud = Apart(outside.Draw(atmosphere), none);
		on.Scene->Destroy(thing);
		thing = on.Put("House", "Cube", {.Color = vec4(1)}, at, vec3(0), vec3(50, 30, 30) * scale);
		const double house = Apart(outside.Draw(atmosphere), none);
		on.Scene->Destroy(thing);
		return vec2(cloud, house);
	};
	const vec2 clear = changes(1, 1), hazy = changes(20, 1), far = changes(1, 10), none = changes(0, 10);
	INFO(std::format("clear {} {}, hazy {} {}, far {} {}, none {} {}", clear.x, clear.y, hazy.x, hazy.y, far.x, far.y,
		none.x, none.y));
	CHECK_GT(clear.x, 0.5);
	CHECK_LT(hazy.y, 0.1 * clear.y);
	CHECK_LT(hazy.x, 0.1 * clear.x);
	CHECK_LT(far.x, 0.6 * clear.x);
	CHECK_GT(none.y, 1.5 * far.y);
	CHECK_GT(none.x, 1.5 * far.x);
	CHECK_EQ(on.Errors(), 0);
}

TEST_CASE("Light shafts behind a cloud are hidden by it, and those before it are not")
{
	constexpr vec2 Reach(0.15f, 0.12f); // Of the middle of the picture, where the cloud lets nothing through.
	const auto check = [&](Stage& stage, const char* what)
	{
		INFO(what);
		const vec3 middle(0, 40, 0);
		PutCloud(stage, "Cloud", {.Size = {30, 14, 20}, .Density = 3}, middle);
		stage.Look(middle + vec3(0, 0, 40), middle);
		const Entity lamp = stage.Put("Lamp", vec3(0), vec3(0, 90, 0));
		SpotLight& light = stage.Scene->Add<SpotLight>(lamp, {.Intensity = 1000, .Range = 12, .CastsShadows = false});
		const auto added = [&](vec3 at, float density)
		{
			PlaceOf(stage, "Lamp").Position = at;
			CloudOf(stage, "Cloud").Density = density;
			light.LightShafts = 0;
			const Image plain = stage.Picture({160, 90});
			light.LightShafts = 5;
			return LightAround(stage.Picture({160, 90}), vec2(0), Reach) - LightAround(plain, vec2(0), Reach);
		};
		const vec3 behind = middle + vec3(5, 0, -25), before = middle + vec3(3, 0, 25);
		const double open = added(behind, 0), hidden = added(behind, 3), near = added(before, 0),
					 nearCloud = added(before, 3);
		INFO(std::format("behind {} and {}, before {} and {}", open, hidden, near, nearCloud));
		CHECK_GT(open, 0.01);
		CHECK_LT(hidden, 0.02 * open);
		CHECK_GT(near, 0.01);
		CHECK_EQ(nearCloud, doctest::Approx(near).epsilon(0.1));
		CHECK_EQ(stage.Errors(), 0);
	};
	for (const CloudQuality quality : Qualities)
	{
		CloudStage bare;
		bare.Graphics.CloudQuality = quality;
		check(bare, "no atmosphere");
		Outside outside;
		outside.On.Graphics.CloudQuality = quality;
		outside.On.Scene->Add<Atmosphere>(outside.On.Scene->Create("Atmosphere"), {.Time = 22, .HighClouds = 0});
		check(outside.On, "an atmosphere");
	}

	// Of a sun: as much as before a wall in the same place.
	CloudStage stage;
	DirectionalLight& sun = *stage.Scene->TryGet<DirectionalLight>(stage.Sun);
	stage.Look(vec3(0, 0, 25), vec3(0));
	const auto added = [&]
	{
		sun.LightShafts = 0;
		const Image plain = stage.Picture({160, 90});
		sun.LightShafts = 3;
		return LightAround(stage.Picture({160, 90}), vec2(0), Reach) - LightAround(plain, vec2(0), Reach);
	};
	const double open = added();
	stage.Put("Front", "Cube", Unlit(vec3(0)), vec3(0, 0, 4), vec3(0), vec3(60, 40, 0.1f));
	const double wall = added();
	stage.Scene->Destroy(stage.Find("Front"));
	PutCloud(stage, "Cloud", {.Size = {30, 14, 20}, .Density = 3}, vec3(0));
	const double cloud = added();
	INFO(std::format("open {}, wall {}, cloud {}", open, wall, cloud));
	CHECK_GT(open, 1.8 * wall);
	CHECK_EQ(cloud, doctest::Approx(wall).epsilon(0.2));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A small cloud takes light shafts away where its shadow is, wherever the camera stands")
{
	CloudStage stage;
	DirectionalLight& sun = *stage.Scene->TryGet<DirectionalLight>(stage.Sun);
	sun.LightShafts = 3;
	PlaceOf(stage, "Sun").Rotation = FromEulerDegrees({-60, 90, 0});
	const vec3 toSun = PlaceOf(stage, "Sun").Rotation * vec3(0, 0, 1);
	PutCloud(stage, "Cloud", {.Size = {10, 5, 10}, .Density = 3}, toSun * 30.0f);
	const auto left = [&](vec3 from)
	{
		stage.Look(from, from + vec3(0, 0, -1), 30);
		CloudOf(stage, "Cloud").Density = 3;
		const double with = LightAround(stage.Picture({160, 90}), vec2(0), vec2(0.1f));
		CloudOf(stage, "Cloud").Density = 0;
		return with / LightAround(stage.Picture({160, 90}), vec2(0), vec2(0.1f));
	};
	// Within the shadow, which ends a few metres before it. Then in the sun, looking through the shadow of a longer
	// one.
	const double inside = left(vec3(0));
	CloudOf(stage, "Cloud").Size = {10, 5, 40};
	const double beside = left(vec3(0, 0, 25)), far = left(vec3(0, 0, -25));
	INFO(std::format("inside {}, beside {}, far {}", inside, beside, far));
	CHECK_GT(inside, 0.7);
	CHECK_LT(beside, 0.75);
	CHECK_GT(far, 0.98);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("The shadow of a cloud stays in the haze when the cloud leaves the picture")
{
	Outside outside;
	Stage& on = outside.On;
	Atmosphere atmosphere{.Haze = 4, .HighClouds = 0, .LightShafts = 3};
	atmosphere.Time = TimeOfSun(atmosphere, 40, true);
	const vec3 toSun = HeavensOf(atmosphere).ToSun, side = glm::normalize(glm::cross(toSun, vec3(0, 1, 0)));
	PutCloud(on, "Cloud", {.Size = {900, 300, 900}}, toSun * 1500.0f);
	on.Look(side * 2500.0f + vec3(0, 2, 0), vec3(0, 400, 0), 10); // Above the ground, and below the cloud.
	const Image shaded = outside.Draw(atmosphere);
	CloudOf(on, "Cloud").Density = 0;
	const Image clear = outside.Draw(atmosphere);
	CloudOf(on, "Cloud").Density = 1;
	CHECK_LT(Average(shaded), Average(clear));
	CHECK_GT(Apart(shaded, clear), 0.5);
	// It is the same when any other one is seen.
	PutCloud(on, "Speck", {.Size = vec3(1)}, on.Eye.Position + on.Eye.Rotation * vec3(-13, 7, -100));
	CHECK_LT(Apart(outside.Draw(atmosphere), shaded), 0.1);
	CHECK_EQ(on.Errors(), 0);
}

TEST_CASE("Clouds look the same in a sun of real strength")
{
	CloudStage stage;
	stage.SetSky({.Color = vec3(0)});
	PutCloud(stage, "Cloud", {}, vec3(0));
	PlaceOf(stage, "Sun").Rotation = FromEulerDegrees({-8, 180, 0}); // Behind the cloud.
	stage.Look(vec3(0, 0, 40), vec3(0));
	PostProcessing* effects = nullptr;
	stage.Scene->Each<PostProcessing>([&](Entity, PostProcessing& found) { effects = &found; });
	const auto draw = [&](float strength)
	{
		stage.Scene->TryGet<DirectionalLight>(stage.Sun)->Intensity = strength;
		effects->Exposure = -std::log2(strength);
		return stage.Picture({320, 180});
	};
	const Image weak = draw(1);
	CHECK_GT(Average(weak), 0.01);
	CHECK_LT(ShareThatDiffers(draw(100000), weak, 0.02), 0.0002);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A cloud before a sprite looks as it does before a wall of the same color")
{
	CloudStage stage;
	PutCloud(stage, "Cloud", {}, vec3(0));
	stage.Look(vec3(0, 0, 40), vec3(0));
	constexpr vec3 Color(0.6f, 0.2f, 0.05f);
	stage.Put("Behind", "Cube", Unlit(Color), vec3(0), vec3(0), vec3(80, 60, 0.1f));
	const Entity sprite = stage.Put("Sprite", vec3(0));
	stage.Scene->Add<SpriteRenderer>(sprite, {.Color = vec4(Color, 1), .Size = {80, 60}});
	for (const CloudQuality quality : Qualities)
		for (const float density : {0.0f, 0.02f, 0.1f, 1.0f})
		{
			stage.Graphics.CloudQuality = quality;
			CloudOf(stage, "Cloud").Density = density;
			const auto draw = [&](const char* behind)
			{
				for (const char* one : {"Behind", "Sprite"})
					PlaceOf(stage, one).Position.z = one == std::string_view(behind) ? -20.0f : 5000.0f;
				return stage.Picture({160, 90});
			};
			const Image before = draw("Behind"), beforeSprite = draw("Sprite");
			INFO("density " << density << ": " << Apart(before, beforeSprite));
			CHECK_LT(Apart(before, beforeSprite), 0.5);
		}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Nothing shines through a cloud around the edge of what stands before it")
{
	CloudStage stage;
	PutCloud(stage, "Cloud", {.Size = {90, 50, 40}, .Density = 5}, vec3(0));
	stage.Look(vec3(0, 0, 50), vec3(0), 25);
	stage.Put("Pole", "Cube", Unlit(vec3(0)), vec3(0, 0, 35), vec3(0, 0, 20), vec3(1.5f, 40, 0.1f));
	for (const bool additive : {false, true})
	{
		const Entity sprite = stage.Put("Sprite", vec3(0, 0, -30));
		stage.Scene->Add<SpriteRenderer>(sprite, {.Color = vec4(1), .Size = {200, 120}, .Additive = additive});
		for (const CloudQuality quality : Qualities)
		{
			stage.Graphics.CloudQuality = quality;
			// How much brighter each pixel is with the sprite.
			const auto shine = [&](bool hasPole)
			{
				PlaceOf(stage, "Pole").Position.z = hasPole ? 35.0f : 5000.0f;
				PlaceOf(stage, "Sprite").Position.z = -30;
				const Image with = stage.Picture({320, 180});
				PlaceOf(stage, "Sprite").Position.z = 5000;
				const Image without = stage.Picture({320, 180});
				std::vector<double> more;
				for (uint32_t y = 0; y < with.Height; y++)
					for (uint32_t x = 0; x < with.Width; x++)
						more.push_back(Bright(with, x, y) - Bright(without, x, y));
				return more;
			};
			const std::vector<double> open = shine(false), beside = shine(true);
			double most = 0;
			for (size_t i = 0; i < open.size(); i++)
				most = std::max(most, open[i] < 0.004 ? beside[i] : 0);
			CHECK_GT(std::ranges::count_if(open, [](double one) { return one < 0.004; }), 0.6 * double(open.size()));
			CHECK_LT(most, 0.02);
		}
		stage.Scene->Destroy(sprite);
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Tables of clouds are not made again when clouds only drift, or when only the camera moves")
{
	CloudStage stage;
	const auto place = [&](int i, float along)
	{ return vec3(i % 12 * 30.0f - 165 + along, i / 12 * 12.0f, -100.0f - float(i % 5) * 9); };
	constexpr int Drifting = 40;
	for (int i = 0; i < Drifting; i++)
		PutCloud(stage, "Cloud", {.Size = {31, 9 + i % 7, 28}, .Seed = i}, place(i, 0), vec3(i * 3, i * 37, 0),
			vec3(1 + float(i % 4) * 0.37f));
	BetweenSteps between;
	const auto draw = [&](uint64_t step, double share)
	{
		RenderScene scene = GatherScene(*stage.Scene, stage.Renderer->Animations());
		RenderView view{.Eye = stage.Eye, .Graphics = stage.Graphics};
		between.Place(scene, view, {.World = stage.Scene->Number(), .Step = step, .Share = share});
		REQUIRE(stage.Renderer->Picture(scene, view, {32, 18}));
		return stage.Renderer->Statistics().CloudTables;
	};
	CHECK_EQ(draw(1, 1), 4 * Drifting);
	for (int step = 2; step < 12; step++)
	{
		int number = 0;
		stage.Scene->Each<Cloud>([&](Entity entity, Cloud&)
			{ stage.Scene->TryGet<Transform>(entity)->Position = place(number++, float(step) * 0.13f); });
		for (const double share : {0.137, 0.52, 0.91})
			CHECK_LE(draw(step, share), Drifting); // What shades them is another place of each.
	}

	// Of too many clouds those are left out that look small, and the camera says which.
	for (int i = Drifting; i < 128; i++)
		PutCloud(stage, "Cloud", {.Size = {31, 9 + i % 7, 28}, .Seed = i}, place(i, 0));
	for (int i = 0; i < 2; i++)
		PutCloud(stage, "Speck", {.Size = vec3(0.1f)}, vec3(i * 9, 0, -50));
	draw(20, 1);
	for (int i = 1; i < 8; i++)
	{
		stage.Look(vec3(i * 13, i * 7, i * 5), vec3(0, 0, -100));
		CHECK_EQ(draw(20, 1), 0);
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_SUITE_END();
