// Clouds that somebody puts somewhere. Those of the whole sky are in TestClouds.cpp.
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Particles/ParticleModules.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/Render/Cloud.h"
#include "Engine/Render/Fog.h"
#include "Engine/Render/GlobalIllumination.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/Sky/Daylight.h"
#include "Render/Outside.h"
#include "Render/ReferenceImage.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <numbers>

using namespace Engine;
using namespace Tests;

TEST_SUITE_BEGIN("PlacedClouds");

namespace
{

constexpr std::array Types{CloudType::Cumulus, CloudType::Round, CloudType::Flat, CloudType::Storm, CloudType::Lens};

Entity PutCloud(
	Stage& stage, const char* name, const Cloud& cloud, vec3 at, vec3 degrees = vec3(0), vec3 scale = vec3(1))
{
	const Entity entity = stage.Put(name, at, degrees, scale);
	stage.Scene->Add<Cloud>(entity, cloud);
	return entity;
}

// Clouds in the light of a sun, and nothing else. They can stand before a wall all around, which shows how much of it
// comes through them.
struct CloudStage : Stage
{
	CloudStage()
	{
		Scene->Add<PostProcessing>(
			Scene->Create("Effects"), {.Tone = Tonemapper::None, .Bloom = 0, .Occlusion = 0, .AntiAliasing = false});
		SetSky({.Color = vec3(0.1f, 0.13f, 0.2f)});
		Sun = Put("Sun", vec3(0), vec3(-50, 30, 0));
		Scene->Add<DirectionalLight>(Sun, {.Intensity = 1.5f});
		Scene->Add<MeshRenderer>(Put("Wall", vec3(0), vec3(0), vec3(20000)),
			{.Mesh = BuiltInMesh("Sphere"), .Materials = {m_Black}, .CastsShadows = false});
	}

	// For each pixel. 0: a cloud hides the wall completely.
	std::vector<float> Through(uvec2 size)
	{
		auto& materials = Scene->TryGet<MeshRenderer>(Find("Wall"))->Materials;
		materials = {m_Gray};
		const Image bright = Picture(size);
		materials = {m_Black};
		const Image dark = Picture(size);
		std::vector<float> through;
		for (uint32_t y = 0; y < size.y; y++)
			for (uint32_t x = 0; x < size.x; x++)
				through.push_back((LightAt(bright, x, y) - LightAt(dark, x, y)) / Gray);
		return through;
	}

	Entity Sun;

private:
	static constexpr float Gray = 0.5f;
	static float LightAt(const Image& image, uint32_t x, uint32_t y)
	{
		const float value = static_cast<float>(image.At(x, y)[1]) / 255;
		return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
	}

	AssetId m_Gray = Add("Gray", {.IsTwoSided = true, .IsUnlit = true, .Color = vec4(vec3(Gray), 1)}),
			m_Black = Add("Black", {.IsTwoSided = true, .IsUnlit = true, .Color = vec4(0, 0, 0, 1)});
};

// Asked for anew each time: they move when others are added.
Cloud& CloudOf(Stage& stage, const char* name)
{
	return *stage.Scene->TryGet<Cloud>(stage.Find(name));
}
Transform& PlaceOf(Stage& stage, const char* name)
{
	return *stage.Scene->TryGet<Transform>(stage.Find(name));
}

float Middle(const std::vector<float>& numbers, uvec2 size)
{
	return numbers[size_t(size.y / 2) * size.x + size.x / 2];
}

// Whether what a pixel shows passes a box around the middle of the world.
bool Passes(const RenderCamera& eye, vec2 at, vec3 size)
{
	const float high = std::tan(glm::radians(eye.Lens.FieldOfView) / 2);
	const vec3 way = eye.Rotation * vec3(at.x * 2 - 1, 1 - at.y * 2, -1 / high);
	const vec3 one = (-size / 2.0f - eye.Position) / way, other = (size / 2.0f - eye.Position) / way;
	const vec3 first = glm::min(one, other), last = glm::max(one, other);
	return std::max({first.x, first.y, first.z}) < std::min({last.x, last.y, last.z});
}

// The color of the middle, of which one part is the strongest: 0 is red.
int ColorOfMiddle(const Image& image)
{
	const auto pixel = image.At(image.Width / 2, image.Height / 2);
	return pixel[0] >= pixel[1] && pixel[0] >= pixel[2] ? 0 : pixel[1] >= pixel[2] ? 1 : 2;
}

} // namespace

TEST_CASE("Clouds of every type fill their box, stay in it, and nothing is seen through them from any side")
{
	CloudStage stage;
	PutCloud(stage, "Cloud", {}, vec3(0));
	stage.Eye.Lens.FieldOfView = 45;
	constexpr uvec2 Size(96, 96);
	for (const CloudType type : Types)
	{
		const vec3 box(20, type == CloudType::Storm ? 24 : 9, 20);
		CloudOf(stage, "Cloud") = {.Type = type, .Size = box, .Seed = 3};
		for (const float up : {-80.0f, -30.0f, 0.0f, 30.0f, 80.0f})
		{
			float last = 0;
			for (int turn = 0; turn <= 360; turn += 30)
			{
				stage.Eye.Rotation = FromEulerDegrees({up, turn, 0});
				stage.Eye.Position = stage.Eye.Rotation * vec3(0, 0, 40);
				const std::vector<float> through = stage.Through(Size);
				int inBox = 0, hidden = 0, beside = 0;
				for (uint32_t i = 0; i < through.size(); i++)
				{
					const vec2 at = (vec2(i % Size.x, i / Size.x) + 0.5f) / vec2(Size);
					inBox += Passes(stage.Eye, at, box);
					hidden += through[i] < 0.05f;
					// The picture of clouds is smaller than that of the rest, so it reaches a little farther.
					beside += through[i] < 0.95f && !Passes(stage.Eye, at, box + 1.5f);
				}
				const float share = float(hidden) / float(inBox);
				INFO(std::format("type {}, up {}, turn {}: {:.3f}, {} beside", int(type), up, turn, share, beside));
				CHECK_EQ(beside, 0);
				CHECK_GT(share, 0.12); // The box is seen from its corners too, and no cloud has any.
				if (turn > 0)          // Nothing comes and goes with the angle.
					CHECK_LT(std::abs(share - last), 0.12);
				last = share;
			}
		}
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Who flies through a cloud goes into it and comes out again little by little")
{
	CloudStage stage;
	PutCloud(stage, "Cloud", {.Size = {60, 27, 60}, .Seed = 3}, vec3(0));
	constexpr uvec2 Size(64, 36);
	stage.Eye.Rotation = FromEulerDegrees({0, 0, 0});
	const auto see = [&](float z)
	{
		stage.Eye.Position = vec3(0, -3, z);
		return stage.Through(Size);
	};
	CHECK_LT(Middle(see(60), Size), 0.02);
	for (const float inside : {12.0f, 0.0f, -12.0f})
	{
		const std::vector<float> through = see(inside);
		CHECK_LT(*std::ranges::max_element(through), 0.02);
	}
	for (const float share : see(-31))
		CHECK_GT(share, 0.98);

	// No step of 5 cm changes much, neither at the surface nor behind it.
	double most = 0;
	float mostAt = 0;
	for (const float side : {31.0f, -18.0f})
	{
		std::vector<float> last;
		for (int i = 0; i < 260; i++)
		{
			const float z = side - static_cast<float>(i) * 0.05f;
			std::vector<float> through = see(z);
			double step = 0;
			for (size_t k = 0; k < last.size(); k++)
				step += std::abs(through[k] - last[k]) / static_cast<double>(last.size());
			if (step > most)
			{
				most = step;
				mostAt = z;
			}
			last = std::move(through);
		}
	}
	INFO("most at " << mostAt << ": " << most);
	CHECK_LT(most, 0.12);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("The edge of a cloud is the same before the ground up to the horizon as before a wall")
{
	CloudStage stage;
	PutCloud(stage, "Cloud", {.Size = {40, 22, 36}, .Seed = 2}, vec3(0, 14, 0));
	constexpr uvec2 Size(320, 180);
	stage.Eye.Position = {5, 14, 60};
	stage.Eye.Rotation = FromEulerDegrees({0, 0, 0});
	stage.Through({8, 8}); // The wall is black now, and so will be the ground.
	for (const CloudQuality quality : {CloudQuality::High, CloudQuality::Low})
	{
		stage.Graphics.CloudQuality = quality;
		const Image wall = stage.Picture(Size);
		const Entity ground = stage.Put(
			"Ground", "Plane", {.IsUnlit = true, .Color = vec4(0, 0, 0, 1)}, vec3(0), vec3(0), vec3(20000, 1, 20000));
		const Image plane = stage.Picture(Size);
		stage.Scene->Destroy(ground);
		CHECK_GT(Average(wall), 0.03);
		CHECK_LT(ShareThatDiffers(plane, wall, 0.03), 0.0002);
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A cloud looks the same wherever it is and however it got its size, and whatever was there before it")
{
	CloudStage stage;
	const Cloud shape{.Size = {20, 9, 16}, .Seed = 5};
	PutCloud(stage, "Cloud", shape, vec3(0), vec3(0, 40, 0));
	const auto draw = [&](float distance = 30, vec3 middle = vec3(0))
	{
		stage.Look(middle + vec3(0, 0.1f, 1) * distance, middle);
		return stage.Picture({320, 180});
	};
	const Image first = draw();
	PlaceOf(stage, "Cloud").Position = {300, -50, 800};
	CHECK_LT(Apart(draw(30, PlaceOf(stage, "Cloud").Position), first), 0.1);
	PlaceOf(stage, "Cloud").Position = {};

	PlaceOf(stage, "Cloud").Scale = vec3(2);
	const Image scaled = draw(60);
	CHECK_LT(Apart(scaled, first), 0.1);
	PlaceOf(stage, "Cloud").Scale = vec3(1);
	CloudOf(stage, "Cloud").Size *= 2.0f;
	CHECK_LT(Apart(draw(60), scaled), 0.05);
	CloudOf(stage, "Cloud") = shape;

	CloudOf(stage, "Cloud").Seed = 6;
	CHECK_GT(ShareThatDiffers(draw(), first, 0.05), 0.02);
	CloudOf(stage, "Cloud").Type = CloudType::Storm;
	draw();
	CloudOf(stage, "Cloud").Density = 0.1f;
	draw();
	std::vector<Entity> others;
	for (int i = 0; i < 20; i++) // More than there is room for at first.
		others.push_back(PutCloud(stage, "Other", {.Seed = i}, vec3(i * 30 - 300, 0, -80)));
	draw();
	stage.Scene->TryGet<Transform>(stage.Sun)->Rotation = FromEulerDegrees({-10, 100, 0});
	draw();
	stage.Scene->TryGet<Transform>(stage.Sun)->Rotation = FromEulerDegrees({-50, 30, 0});
	CloudOf(stage, "Cloud") = shape;
	draw();
	for (const Entity other : others)
		stage.Scene->Destroy(other);
	CHECK_EQ(Apart(draw(), first), 0);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Clouds stand before and behind each other, solid things and those of the sky")
{
	CloudStage stage;
	PutCloud(stage, "Red", {.Color = {1, 0.05f, 0.05f}}, vec3(0, 0, 12));
	PutCloud(stage, "Blue", {.Color = {0.05f, 0.05f, 1}}, vec3(0, 0, -12));
	stage.Put("Green", "Cube", {.IsUnlit = true, .Color = vec4(0, 1, 0, 1)}, vec3(0), vec3(0), vec3(60, 6, 1));
	const auto seen = [&](float z, float side = 0)
	{
		stage.Look(vec3(side, 0, z), vec3(side, 0, 0));
		return ColorOfMiddle(stage.Picture({160, 90}));
	};
	CHECK_EQ(seen(60), 0);
	CHECK_EQ(seen(-60), 2);
	CHECK_EQ(seen(60, 18), 1); // Beside both of them.
	PlaceOf(stage, "Red").Position.z = -40;
	CHECK_EQ(seen(60), 1);
	PlaceOf(stage, "Green").Position.z = -80;
	CHECK_EQ(seen(60), 2);
	CHECK_EQ(seen(-60), 0);
	PlaceOf(stage, "Green").Position.z = -12; // In the middle of the blue one.
	CHECK_EQ(seen(60), 2);
	CHECK_EQ(stage.Errors(), 0);

	Outside outside;
	PutCloud(outside.On, "Red", {.Size = {300, 150, 300}, .Color = {1, 0.05f, 0.05f}}, vec3(0));
	const auto isSeen = [&](float height, float cover, vec3 from, float up)
	{
		PlaceOf(outside.On, "Red").Position.y = height;
		outside.Look(from, up, 0, 30);
		const auto draw = [&](float density)
		{
			CloudOf(outside.On, "Red").Density = density;
			const Image image = outside.Draw({.Time = 12,
				.HighClouds = 0,
				.CloudCover = cover,
				.CloudHeight = 1000,
				.CloudThickness = 800,
				.CloudDensity = 2});
			const auto pixel = image.At(image.Width / 2, image.Height / 2);
			return vec3(pixel[0], pixel[1], pixel[2]);
		};
		const vec3 change =
			glm::abs(draw(1) - draw(0)); // Red alone does not tell: far away the air makes everything blue.
		return std::max({change.x, change.y, change.z}) > 10;
	};
	constexpr vec3 Ground(0, 2, 0), Above(0, 4000, 0);
	for (const CloudQuality quality : {CloudQuality::High, CloudQuality::Low})
	{
		outside.On.Graphics.CloudQuality = quality;
		CHECK(isSeen(600, 1, Ground, 90));
		CHECK_FALSE(isSeen(600, 1, Above, -90));
		CHECK(isSeen(2500, 0, Ground, 90));
		CHECK_FALSE(isSeen(2500, 1, Ground, 90));
		CHECK(isSeen(2500, 1, Above, -90));
	}
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_CASE("Clouds shade the ground and each other, with an atmosphere and without")
{
	Outside outside;
	Stage& on = outside.On;
	on.SetSky({.Color = vec3(0.1f)});
	const Entity sun = on.Put("Sun", vec3(0), vec3(-90, 0, 0));
	DirectionalLight& light = on.Scene->Add<DirectionalLight>(sun, {.Intensity = 2});
	outside.Look(vec3(0, 4, 12), -20, 0, 20); // Below the cloud, at the ground under it.
	const double bright = Average(outside.DrawAsItIs());
	light.Intensity = 0;
	const double dark = Average(outside.DrawAsItIs());
	light.Intensity = 2;
	REQUIRE_GT(bright, 1.5 * dark);
	PutCloud(on, "Cloud", {.Size = {30, 9, 30}}, vec3(0, 20, 0));
	CHECK_EQ(Average(outside.DrawAsItIs()), doctest::Approx(dark).epsilon(0.02));
	CloudOf(on, "Cloud").Density = 0.04f;
	const double thin = Average(outside.DrawAsItIs());
	CHECK_GT(thin, 1.1 * dark);
	CHECK_LT(thin, 0.95 * bright);
	CloudOf(on, "Cloud").Density = 0;
	CHECK_EQ(Average(outside.DrawAsItIs()), bright);
	CloudOf(on, "Cloud").Density = 1;
	light.CastsShadows = false;
	CHECK_EQ(Average(outside.DrawAsItIs()), bright);
	light.CastsShadows = true;
	PlaceOf(on, "Cloud").Position.x = 100;
	CHECK_EQ(Average(outside.DrawAsItIs()), doctest::Approx(bright).epsilon(0.01));

	// A cloud high above another one, and out of the picture.
	CloudOf(on, "Cloud").Size = {60, 20, 60};
	PutCloud(on, "Lower", {.Size = {20, 9, 20}}, vec3(0, 10, 0));
	PlaceOf(on, "Cloud").Position = {500, 100, 0};
	outside.Look(vec3(0, 12, 30), -4, 0, 20);
	const double alone = Average(outside.DrawAsItIs());
	PlaceOf(on, "Cloud").Position.x = 0;
	CHECK_LT(Average(outside.DrawAsItIs()), 0.8 * alone);

	on.Scene->Destroy(on.Find("Lower"));
	on.Scene->Destroy(sun);
	outside.Look(vec3(0, 4, 12), -20, 0, 20);
	CloudOf(on, "Cloud").Size = {30, 9, 30};
	PlaceOf(on, "Cloud").Position = {500, 20, 0};
	Atmosphere atmosphere{.HighClouds = 0};
	atmosphere.Time = TimeOfSun(atmosphere, 50, true);
	const double clear = Average(outside.Draw(atmosphere));
	const vec3 toSun = HeavensOf(atmosphere).ToSun;
	PlaceOf(on, "Cloud").Position = toSun * (20 / toSun.y);
	const double shaded = Average(outside.Draw(atmosphere));
	CHECK_LT(shaded, 0.7 * clear);
	atmosphere.CastsShadows = false;
	CHECK_EQ(Average(outside.Draw(atmosphere)), doctest::Approx(clear).epsilon(0.01));
	CHECK_EQ(on.Errors(), 0);
}

TEST_CASE("Clouds hide glass, sprites and particles behind them, and none that are before them")
{
	CloudStage stage;
	PutCloud(stage, "Cloud", {}, vec3(0));
	const vec4 orange(0.9f, 0.4f, 0.05f, 0.7f);
	const auto sprite = [&](const char* name, SpriteRenderer look)
	{
		look.Size = vec2(3);
		look.Color = orange;
		stage.Scene->Add<SpriteRenderer>(stage.Put(name, vec3(0)), look);
	};
	sprite("Sprite", {});
	sprite("Lit sprite", {.IsLit = true});
	sprite("Light", {.Additive = true});
	stage.Put("Glass", "Cube", {.Mode = MaterialMode::Transparent, .Color = orange, .Roughness = 0.3f}, vec3(0),
		vec3(0), vec3(3, 3, 0.1f));
	ParticleEmitter emitter;
	emitter.LocalSpace = true;
	emitter.Rate = ParticleNumber::Always(0);
	emitter.Bursts = {{.Count = 1}};
	emitter.Start = {MakeParticleModule(ParticleModuleKind::Life, LifeModule{ParticleNumber::Always(100)}),
		MakeParticleModule(ParticleModuleKind::Size, SizeModule{ParticleNumber::Always(3)}),
		MakeParticleModule(ParticleModuleKind::Color, ColorModule{ParticleColor::Always(orange)})};
	ParticleEffect effect;
	effect.Emitters = {emitter};
	REQUIRE(MakeParticleEffectImporter().WriteContent(stage.Assets.Folder() / "Dot.particles", &effect));
	REQUIRE(stage.Assets.Refresh().empty());
	stage.Scene->Add<ParticleSource>(stage.Put("Particle", vec3(0)), {.Effect = stage.Id("Dot.particles")});
	StepParticles(*stage.Scene, stage.Assets, 1.0 / 60);

	constexpr std::array Things{"Glass", "Sprite", "Lit sprite", "Light", "Particle"};
	const auto place = [&](const char* thing, vec3 at)
	{
		for (const char* one : Things)
			stage.Scene->TryGet<Transform>(stage.Find(one))->Position = one == thing ? at : vec3(0, 0, 5000);
	};
	for (const CloudQuality quality : {CloudQuality::High, CloudQuality::Low})
	{
		stage.Graphics.CloudQuality = quality;
		const auto changes = [&](const char* thing, vec3 at)
		{
			place("", vec3(0));
			const Image without = stage.Picture({160, 90});
			place(thing, at);
			return ShareThatDiffers(stage.Picture({160, 90}), without, 0.01);
		};
		for (const char* thing : Things)
		{
			CAPTURE(thing);
			CloudOf(stage, "Cloud").Density = 1;
			stage.Look(vec3(0, -1, 40), vec3(0, -1, 0));
			CHECK_GT(changes(thing, vec3(0, -1, 14)), 0.004);
			CHECK_LT(changes(thing, vec3(0, -1, -14)), 0.0005);
			CHECK_LT(changes(thing, vec3(0, -1, 0)), 0.0005);
			stage.Look(vec3(0, -1, -40), vec3(0, -1, 0));
			CHECK_GT(changes(thing, vec3(0, -1, -14)), 0.004);
			CloudOf(stage, "Cloud").Density = 0.01f; // One sees through it.
			CHECK_GT(changes(thing, vec3(0, -1, 14)), 0.001);
		}
	}
	CHECK_EQ(stage.Errors(), 0);

	Outside outside; // It is the same with those of the sky.
	const Atmosphere closed{
		.Time = 12, .HighClouds = 0, .CloudCover = 1, .CloudHeight = 1000, .CloudThickness = 800, .CloudDensity = 2};
	outside.Look(vec3(0, 5000, 0), -90, 0, 30);
	const Image none = outside.Draw(closed);
	const Entity pane = outside.On.Put("Glass", "Cube", {.Mode = MaterialMode::Transparent, .Color = orange},
		vec3(0, 500, 0), vec3(0), vec3(1000, 1, 1000));
	CHECK_LT(ShareThatDiffers(outside.Draw(closed), none, 0.01), 0.001);
	outside.On.Scene->TryGet<Transform>(pane)->Position.y = 3000;
	CHECK_GT(ShareThatDiffers(outside.Draw(closed), none, 0.01), 0.2);
	CHECK_EQ(outside.On.Errors(), 0);
}

TEST_CASE("A cloud hides the grid of an editor behind it, and none that is before it")
{
	CloudStage stage;
	PutCloud(stage, "Cloud", {.Size = {60, 20, 60}}, vec3(0));
	// How opaque the grid is on average: how far a white one and a black one are apart.
	const auto opacity = [&]
	{
		const RenderScene scene = GatherScene(*stage.Scene, stage.Renderer->Animations());
		const auto draw = [&](float shade)
		{
			RenderOverlay overlay{.HasGrid = true};
			overlay.GridColor = vec4(vec3(shade), 1);
			overlay.AxisX = overlay.AxisZ = vec3(shade);
			Result<Image> image = stage.Renderer->Picture(scene,
				RenderView{.Eye = stage.Eye, .Graphics = stage.Graphics, .Overlay = overlay, .Dither = false},
				{160, 90});
			REQUIRE(image);
			return image.Take();
		};
		return Apart(draw(1), draw(0));
	};
	stage.Eye.Position = {0, 60, 0};
	stage.Eye.Rotation = FromEulerDegrees({-90, 0, 0});
	stage.Eye.Lens.FieldOfView = 25;
	PlaceOf(stage, "Cloud").Position.y = 1000;
	const double whole = opacity();
	CHECK_GT(whole, 2);
	PlaceOf(stage, "Cloud").Position.y = 20;
	CHECK_LT(opacity(), 0.03 * whole);
	PlaceOf(stage, "Cloud").Position.y = -30;
	CHECK_EQ(opacity(), doctest::Approx(whole).epsilon(0.02));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Clouds are seen without perspective, through fog, and by rays in mirrors")
{
	CloudStage stage;
	PutCloud(stage, "Cloud", {.Seed = 2}, vec3(0));
	constexpr uvec2 Size(160, 90);
	stage.Look(vec3(0, 0, 30), vec3(0));
	stage.Eye.Lens.Kind = Projection::Orthographic;
	stage.Eye.Lens.Height = 18;
	const std::vector<float> flat = stage.Through(Size);
	CHECK_LT(Middle(flat, Size), 0.02);
	int hidden = 0, beside = 0; // The box is 100 pixels wide and 45 high.
	for (uint32_t i = 0; i < flat.size(); i++)
	{
		const vec2 at = glm::abs(vec2(i % Size.x, i / Size.x) + 0.5f - vec2(Size) / 2.0f);
		hidden += flat[i] < 0.02f;
		beside += flat[i] < 0.95f && (at.x > 53 || at.y > 26);
	}
	CHECK_GT(hidden, 100 * 45 * 0.45);
	CHECK_EQ(beside, 0);
	stage.Eye.Lens.Kind = Projection::Perspective;

	// Where fog hides the wall, it hides the cloud as well.
	const Entity fog = stage.Scene->Create("Fog");
	stage.Scene->Add<Fog>(fog, {.Color = {0.4f, 0.3f, 0.2f}, .Density = 0.3f, .Height = 100000});
	const Image lost = stage.Picture(Size);
	CloudOf(stage, "Cloud").Density = 0;
	CHECK_LT(ShareThatDiffers(stage.Picture(Size), lost, 0.006), 0.001);
	CloudOf(stage, "Cloud").Density = 1;
	stage.Scene->TryGet<Fog>(fog)->Density = 0.02f;
	const Image dim = stage.Picture(Size);
	stage.Scene->Destroy(fog);
	const Image clear = stage.Picture(Size);
	CHECK_GT(ShareThatDiffers(dim, clear, 0.02), 0.9);

	if (stage.Renderer->CanTraceRays())
	{
		stage.Graphics.RayTracedReflections = true;
		stage.Eye.Lens.FieldOfView = 20;
		stage.Put(
			"Mirror", "Plane", {.Color = vec4(1), .Metallic = 1, .Roughness = 0}, vec3(0, -20, 0), vec3(0), vec3(500));
		stage.Eye.Position = {0, -10, 60};
		stage.Eye.Rotation = FromEulerDegrees({-26.565f, 0, 0}); // Where the cloud is in the mirror.
		const Image mirrored = stage.Picture(Size);
		stage.Scene->Destroy(stage.Find("Mirror"));
		stage.Eye.Position = {0, -30, 60};
		stage.Eye.Rotation = FromEulerDegrees({26.565f, 0, 0});
		const Image itself = stage.Picture(Size);
		double apart = 0;
		uint32_t differ = 0;
		for (uint32_t y = 0; y < itself.Height; y++)
			for (uint32_t x = 0; x < itself.Width; x++)
			{
				const double one = std::abs(Bright(itself, x, y) - Bright(mirrored, x, itself.Height - 1 - y));
				apart += one;
				differ += one > 0.15;
			}
		apart /= itself.Width * itself.Height;
		INFO(apart << ", " << differ);
		CHECK_GT(Average(itself), 0.02);
		CHECK_LT(apart, 0.03);
		CHECK_LT(differ, 0.03 * itself.Width * itself.Height);
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("The shadow of a cloud counts for light that bounces and for light shafts")
{
	Outside outside;
	Stage& on = outside.On;
	Atmosphere atmosphere{.Haze = 4, .HighClouds = 0, .ShadowDistance = 1, .LightShafts = 5};
	atmosphere.Time = TimeOfSun(atmosphere, 40, true);
	const vec3 toSun = HeavensOf(atmosphere).ToSun;
	const float turn = glm::degrees(std::atan2(toSun.x, toSun.z)); // The sun is behind one.
	outside.Look(vec3(0, 2, 0), 40, turn, 60);
	PutCloud(on, "Cloud", {.Size = {900, 300, 900}}, toSun * 1500.0f);
	const Image shaded = outside.Draw(atmosphere);
	CloudOf(on, "Cloud").Density = 0;
	const Image clear = outside.Draw(atmosphere);
	CHECK_LT(Average(shaded), 0.99 * Average(clear));
	atmosphere.LightShafts = 0;
	const Image plain = outside.Draw(atmosphere);
	CloudOf(on, "Cloud").Density = 1;
	CHECK_LT(Apart(outside.Draw(atmosphere), plain), 0.1); // The cloud itself is not in the picture.

	if (!on.Renderer->CanTraceRays())
		return;
	// The lower side of a roof gets all its light from the ground in the sun around it.
	on.Scene->Each<Atmosphere>([&](Entity sky, Atmosphere&) { on.Scene->Destroy(sky); });
	on.SetSky({.Color = vec3(0)});
	const Entity sun = on.Put("Sun", vec3(0), vec3(-50, 0, 0));
	on.Scene->Add<DirectionalLight>(sun, {.Intensity = 6});
	on.Put("Roof", "Cube", {.Color = vec4(1)}, vec3(0, 4, 0), vec3(0), vec3(4, 0.5f, 4));
	on.Scene->Add<GlobalIllumination>(on.Put("Light", vec3(0, 3, 0)), {.Size = {16, 8, 16}});
	CloudOf(on, "Cloud").Size = {80, 30, 80};
	PlaceOf(on, "Cloud").Position = FromEulerDegrees({-50, 0, 0}) * vec3(0, 0, 100);
	outside.Look(vec3(0, 1, 0), 90, 0, 40);
	const auto rest = [&]
	{
		for (int i = 0; i < 120; i++)
			outside.DrawAsItIs({32, 32});
		return Average(outside.DrawAsItIs({32, 32}));
	};
	const double below = rest();
	CloudOf(on, "Cloud").Density = 0;
	const double inSun = rest();
	INFO(below << " and in the sun " << inSun);
	CHECK_GT(inSun, 0.05);
	CHECK_LT(below, 0.3 * inSun);
	CHECK_EQ(on.Errors(), 0);
}

TEST_CASE("The shading of clouds that are close by has neither stripes nor holes")
{
	CloudStage stage;
	PutCloud(stage, "Cloud", {}, vec3(0));
	for (const CloudType type : Types)
		for (const float detail : {0.0f, 1.0f})
		{
			const float high = type == CloudType::Storm ? 24.0f : 9.0f;
			CloudOf(stage, "Cloud") = {.Type = type, .Size = {20, high, 20}, .Detail = detail, .Seed = 1};
			int calm = 0, uneven = 0, holes = 0;
			for (const float turn : {0.0f, 90.0f, 180.0f, 270.0f})
			{
				const quat around = FromEulerDegrees({0, turn, 0});
				stage.Look(around * vec3(0, 0.2f * high, 17), around * vec3(0, -0.1f * high, 0), 45);
				const Image image = stage.Picture({384, 216});
				const CalmPlaces found = FindUneven(image);
				calm += found.All;
				uneven += found.Uneven;
				holes += CountHoles(image);
			}
			INFO("type " << int(type) << ", detail " << detail << ": " << uneven << " of " << calm << ", " << holes);
			CHECK_GT(calm, 30000);
			CHECK_LT(uneven, (detail == 0 ? 0.065 : 0.09) * calm); // Small shapes are uneven by themselves.
			CHECK_LT(holes, 40);
		}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Any number of clouds can be drawn, with every setting at its limits")
{
	Outside outside;
	Stage& on = outside.On;
	// Of too many of them those are left out that look small.
	const Entity large = PutCloud(on, "Large", {.Size = {60, 40, 60}, .Color = {1, 0, 0}}, vec3(0, 30, -500));
	for (int i = 0; i < 200; i++)
		PutCloud(on, "Small", {.Size = vec3(4), .Seed = i}, vec3(i % 20 * 10 - 100, 5 + i / 20 * 5, -20 - i / 20 * 5));
	outside.Look(vec3(0, 30, -430), 0);
	Atmosphere atmosphere{.Time = 12};
	CHECK_EQ(ColorOfMiddle(outside.Draw(atmosphere)), 0);
	outside.Look(vec3(0, 20, 30), 0);
	CHECK_GT(ShareThatDiffers(outside.Draw(atmosphere), outside.Draw({.Time = 12, .Haze = 0}), 0), 0);
	std::vector<Entity> all;
	on.Scene->Each<Cloud>([&](Entity entity, Cloud&) { all.push_back(entity); });
	for (const Entity entity : all)
		if (entity != large)
			on.Scene->Destroy(entity);

	Cloud& cloud = *on.Scene->TryGet<Cloud>(large);
	Transform& place = *on.Scene->TryGet<Transform>(large);
	place.Position = {0, 10, 0};
	const auto draw = [&]
	{
		for (const vec3 from : {vec3(0, 10, 0), vec3(0, 10, 20), vec3(3000, 4000, 2000)})
		{
			on.Look(from, vec3(1, 9, 0), 60);
			outside.Draw(atmosphere, {96, 54});
		}
	};
	for (const CloudType type : Types)
	{
		cloud = {.Type = type, .Density = 10, .Detail = 2, .Seed = -2147483647};
		draw();
		cloud = {.Type = type, .Density = 0.001f, .Detail = 0, .Color = vec3(0), .Seed = 2147483647};
		draw();
		for (const vec3 size : {vec3(0.01f), vec3(100000), vec3(100000, 0.01f, 1), vec3(0.01f, 5000, 0.01f)})
		{
			cloud = {.Type = type, .Size = size};
			draw();
		}
	}
	cloud = {};
	place.Scale = {-1, 2, 1}; // As in a mirror.
	draw();
	outside.Look(vec3(0, 10, 45), 0);
	const Image mirrored = outside.Draw(atmosphere);
	place.Scale = {0, 1, 1}; // It has no volume.
	draw();
	outside.Look(vec3(0, 10, 45), 0);
	CHECK_GT(ShareThatDiffers(outside.Draw(atmosphere), mirrored, 0.05), 0.02);
	atmosphere.Time = 0;
	place.Scale = vec3(1);
	draw();
	CHECK_EQ(on.Errors(), 0);
}

TEST_CASE("Clouds that were put somewhere look as they were accepted")
{
	Outside outside;
	Stage& on = outside.On;
	on.Scene->Each<PostProcessing>([](Entity, PostProcessing& effects) { effects = {}; });
	Atmosphere atmosphere{.North = -90, .MoonFollowsDate = false};
	const auto check = [&](const char* name, float sunHeight)
	{
		atmosphere.Time = TimeOfSun(atmosphere, sunHeight, true);
		CHECK_EQ(CheckAgainstReference(name, outside.Draw(atmosphere, {800, 450}), on.WithTextures()), "");
	};
	const auto clear = [&]
	{
		std::vector<Entity> all;
		on.Scene->Each<Cloud>([&](Entity entity, Cloud&) { all.push_back(entity); });
		for (const Entity entity : all)
			on.Scene->Destroy(entity);
	};
	PutCloud(on, "Cumulus", {.Size = {26, 13, 26}, .Seed = 5}, vec3(-34, 27, 0));
	PutCloud(on, "Round", {.Type = CloudType::Round, .Size = {16, 13, 16}}, vec3(-4, 27, 0));
	PutCloud(on, "Storm", {.Type = CloudType::Storm, .Size = {30, 30, 30}}, vec3(30, 22, 0));
	PutCloud(on, "Flat", {.Type = CloudType::Flat, .Size = {40, 7, 24}}, vec3(-30, 9, 10));
	PutCloud(on, "Lens", {.Type = CloudType::Lens, .Size = {24, 6, 20}}, vec3(4, 9, 10));
	outside.Look(vec3(0, 6, 72), 9, 0, 50);
	check("PlacedCloudTypes", 40);

	clear();
	int seed = 0;
	const auto put = [&](vec3 at, vec3 size) { PutCloud(on, "Cloud", {.Size = size, .Seed = ++seed}, at); };
	put({-22, 20, 20}, {40, 18, 40});
	put({24, 22, 5}, {40, 22, 36});
	put({0, 18, -40}, {60, 30, 50});
	put({-60, 30, -60}, {60, 30, 60});
	put({70, 26, -70}, {70, 30, 60});
	outside.Look(vec3(0, 21, 60), 4, 0, 60);
	check("PlacedCloudsBetween", 35);
	outside.Look(vec3(0, 20, 60), 8, 0, 60);
	atmosphere.North = 180; // The sun is behind them.
	check("PlacedCloudsSunset", 3);
	on.Graphics.CloudQuality = CloudQuality::Low;
	atmosphere.CloudCover = 0.4f;
	atmosphere.North = -90;
	check("PlacedCloudsLowQuality", 35);
	CHECK_EQ(on.Errors(), 0);
}

TEST_SUITE_END();
