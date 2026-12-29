// Motion blur: what moves while a picture is taken leaves a streak. The pictures are of a game between two of its
// steps.
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Particles/ParticleModules.h"
#include "Engine/Render/BetweenSteps.h"
#include "Engine/Terrain/Terrain.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

using namespace Engine;
using namespace Tests;

TEST_SUITE_BEGIN("MotionBlur");

namespace
{

constexpr vec3 s_Upright(90, 0, 0); // A plane then looks along +Z.

// A game of its own steps. Its camera stands in the middle and looks along -Z.
struct Game : Stage
{
	explicit Game(std::initializer_list<const char*> folders = {})
		: Stage(folders)
	{
		Eye.Lens.FieldOfView = 60;
		Camera = Put("Camera", vec3(0));
		Scene->Add<Engine::Camera>(Camera, {.MotionBlur = 0.5f});
	}
	Transform& PlaceOf(Entity entity) { return *Scene->TryGet<Transform>(entity); }
	Engine::Camera& Lens() { return *Scene->TryGet<Engine::Camera>(Camera); }
	// How it looks `share` of the way from the last step to this one.
	Image See(double share = 0.5)
	{
		RenderScene scene = GatherScene(*Scene, Renderer->Animations());
		RenderView view{.Eye = CameraOf(*Scene, Camera, Renderer->Animations()), .Dither = false};
		Steps.Place(scene, view, {.World = Scene->Number(), .Step = Step, .Share = share, .Eye = Camera});
		HasMotion = scene.Motion.has_value();
		Result<Image> image = Renderer->Picture(scene, view, Size);
		REQUIRE_MESSAGE(image.IsOk(), image.GetError().Describe());
		CHECK_EQ(Errors(), 0);
		return image.Take();
	}
	// The same with `change` as what happens in a step.
	Image After(const std::function<void()>& change, double share = 0.5)
	{
		See();
		Step++;
		change();
		return See(share);
	}

	BetweenSteps Steps;
	uint64_t Step = 1;
	Entity Camera = Entity::None;
	uvec2 Size{256, 256};
	bool HasMotion = false;
};

// Colors come out as they are in materials without light, with nothing around them.
struct Dark : Game
{
	Dark()
	{
		Scene->Add<PostProcessing>(
			Scene->Create("Effects"), {.Tone = Tonemapper::None, .Bloom = 0, .Occlusion = 0, .AntiAliasing = false});
		SetSky({.Color = vec3(0)});
	}
	// How long a pixel in the middle of the picture is there, in metres.
	static float PixelAt(float away) { return std::tan(glm::radians(30.0f)) * away / 128; }
	Entity Square(const char* name, float away, float pixels, vec3 color)
	{
		return Put(name, "Plane", {.IsUnlit = true, .Color = vec4(color, 1)}, vec3(0, 0, -away), s_Upright,
			vec3(pixels * PixelAt(away)));
	}
};

float LinearOf(uint8_t value)
{
	const float share = static_cast<float>(value) / 255;
	return share <= 0.04045f ? share / 12.92f : std::pow((share + 0.055f) / 1.055f, 2.4f);
}

// The light along a line of the picture through what can be seen.
struct Streak
{
	int Length = 0;    // In pixels.
	float Middle = 0;  // Of its light.
	float Light = 0;   // All of it.
	float Highest = 0; // Of a pixel, from 0 to 1.
};

Streak Along(const Image& image, bool isUp = false, int channel = 0)
{
	Streak streak;
	for (uint32_t i = 0; i < image.Width; i++)
	{
		const float light = LinearOf((isUp ? image.At(128, i) : image.At(i, 128))[channel]);
		streak.Length += light > 0.02f ? 1 : 0;
		streak.Light += light;
		streak.Middle += light * (static_cast<float>(i) + 0.5f);
		streak.Highest = std::max(streak.Highest, light);
	}
	streak.Middle /= std::max(streak.Light, 1e-6f);
	return streak;
}

// A cube of 8 pixels that is thrown when its source begins.
Entity Throw(Dark& game, vec3 velocity, bool isLocal = false)
{
	using K = ParticleModuleKind;
	ParticleEmitter one;
	one.Rate = ParticleNumber::Always(0);
	one.Loops = false;
	one.LocalSpace = isLocal;
	one.Bursts = {{.Count = 1}};
	one.Start = {MakeParticleModule(K::Life, LifeModule{ParticleNumber::Always(5)}),
		MakeParticleModule(K::Size, SizeModule{ParticleNumber::Always(8 * Dark::PixelAt(4))}),
		MakeParticleModule(K::Velocity, VelocityModule{ParticleVector::Always(velocity)})};
	one.Look = {.Kind = ParticleDrawKind::Mesh,
		.Mesh = BuiltInMesh("Cube"),
		.Material = game.Add("White", {.IsUnlit = true, .Color = vec4(1)})};
	const std::string file = "One.particles";
	const ParticleEffect effect{.Emitters = {one}};
	REQUIRE(MakeParticleEffectImporter().WriteContent(game.Assets.Folder() / file, &effect).IsOk());
	REQUIRE(game.Assets.Refresh().empty());
	const Entity source = game.Put("Source", vec3(-0.2f, 0, -4));
	game.Scene->Add<ParticleSource>(source, {.Effect = game.Id(file), .Seed = 7});
	return source;
}

// 16 pixels in a step, of which half a film's time makes as many: 1/60 s.
void CheckStreak(const Streak& streak, float middle)
{
	INFO(streak.Length, " pixels, middle ", streak.Middle, ", light ", streak.Light, ", highest ", streak.Highest);
	CHECK(std::abs(streak.Length - 24) <= 3);
	CHECK(std::abs(streak.Middle - middle) <= 1);
	CHECK(streak.Light == doctest::Approx(8).epsilon(0.12));
	CHECK(streak.Highest == doctest::Approx(0.5f).epsilon(0.2));
}

} // namespace

TEST_CASE("Vertices that somebody sets leave the same streak as a thing that moves")
{
	Dark game;
	const Entity square = game.Square("Square", 4, 8, vec3(1));
	const auto renderer = [&]() -> MeshRenderer& { return *game.Scene->TryGet<MeshRenderer>(square); };
	const std::vector<vec3> own = (*game.Assets.Load<Mesh>(renderer().Mesh))->Positions;
	renderer().Shape.Positions = own;
	const float way = 16 * Dark::PixelAt(4);
	const auto shift = [&](float pixels) // The square is a meter wide as a mesh, and 8 pixels in the picture.
	{
		for (size_t i = 0; i < own.size(); i++)
			renderer().Shape.Positions[i] = own[i] + vec3(pixels / 8, 0, 0);
	};
	const Image image = game.After([&] { shift(16); });
	CHECK(game.HasMotion);
	CheckStreak(Along(image), 128 + 8);
	CHECK_EQ(Along(image, true).Length, 8);

	// Vertices that rest go along with their thing.
	game.Steps = {};
	shift(0);
	CheckStreak(Along(game.After([&] { game.PlaceOf(square).Position.x += way; })), 128 + 8);
	// And both at once: here they keep it where it is.
	game.Steps = {};
	game.PlaceOf(square).Position.x = 0;
	const Streak still = Along(game.After(
		[&]
		{
			game.PlaceOf(square).Position.x += way;
			shift(-16);
		}));
	CHECK_EQ(still.Length, 8);
	CHECK(still.Highest == doctest::Approx(1).epsilon(0.02));
}

TEST_CASE("What moves leaves a streak that is as long as its way, and as bright in all as it was")
{
	Dark game;
	const Entity square = game.Square("Square", 4, 8, vec3(1));
	const float way = 16 * Dark::PixelAt(4);
	const Image image = game.After([&] { game.PlaceOf(square).Position.x += way; });
	CheckStreak(Along(image), 128 + 8);     // Half on its way.
	CHECK_EQ(Along(image, true).Length, 8); // To the side it went, and only there.
	const Image up = game.After(
		[&]
		{
			game.PlaceOf(square).Position.x -= way / 2;
			game.PlaceOf(square).Position.y += way * 0.9f;
		});
	CHECK(up.Pixels != image.Pixels);
	// Less time, a shorter streak.
	game.PlaceOf(square).Position = vec3(0, 0, -4);
	game.Step += 10;
	game.Lens().MotionBlur = 0.25f;
	game.Steps = {};
	const Streak shorter = Along(game.After([&] { game.PlaceOf(square).Position.x += way; }));
	INFO(shorter.Length);
	CHECK(std::abs(shorter.Length - 16) <= 3);
}

TEST_CASE("A camera that turns or goes blurs what stands still, near and far")
{
	for (const float away : {4.0f, 400.0f})
	{
		CAPTURE(away);
		Dark game;
		game.Square("Square", away, 8, vec3(1));
		const float angle = glm::degrees(std::atan(16 * Dark::PixelAt(1)));
		CheckStreak(
			Along(game.After([&] { game.PlaceOf(game.Camera).Rotation = FromEulerDegrees({0, angle, 0}); })), 128 + 8);
	}
	Dark game;
	game.Square("Square", 4, 8, vec3(1));
	CheckStreak(Along(game.After([&] { game.PlaceOf(game.Camera).Position.x -= 16 * Dark::PixelAt(4); })), 128 + 8);
	// Without a perspective as well.
	Dark flat;
	flat.Lens().Kind = Projection::Orthographic;
	flat.Lens().Height = 256 * Dark::PixelAt(4);
	flat.Square("Square", 4, 8, vec3(1));
	CheckStreak(Along(flat.After([&] { flat.PlaceOf(flat.Camera).Position.x -= 16 * Dark::PixelAt(4); })), 128 + 8);
	// Nothing is drawn where the sky is, and yet it goes by.
	Game outside({"Skies"});
	outside.SetSky({.Texture = outside.Id("Skies/kloofendal_48d_partly_cloudy_puresky.hdr")});
	outside.PlaceOf(outside.Camera).Rotation = FromEulerDegrees({25, 0, 0});
	const auto turn = [&] { outside.PlaceOf(outside.Camera).Rotation = FromEulerDegrees({25, 4, 0}); };
	const Image blurred = outside.After(turn);
	outside.Lens().MotionBlur = 0;
	CHECK(Compare(blurred, outside.See(), 6).Share > 0.02);
}

TEST_CASE("What goes along with the camera stays sharp, before a wall that does not")
{
	Dark game;
	game.Square("Wall", 30, 2000, vec3(0, 0.4f, 0));
	const Entity hand = game.Square("Hand", 1, 60, vec3(1, 0, 0));
	const Image image = game.After(
		[&]
		{
			game.PlaceOf(game.Camera).Position.x += 1;
			game.PlaceOf(hand).Position.x += 1;
		});
	CHECK(game.HasMotion);
	game.Lens().MotionBlur = 0;
	CHECK(Compare(image, game.See(), 2).Greatest <= 2);
	CHECK_FALSE(game.HasMotion);
}

TEST_CASE("Where nothing moves, and in single pictures, nothing changes at all")
{
	Dark game;
	game.Square("Wall", 30, 2000, vec3(0, 0.4f, 0));
	const Entity square = game.Square("Square", 4, 30, vec3(1, 0, 0));
	const auto check = [&](const char* what, const Image& image)
	{
		CAPTURE(what);
		const float blur = std::exchange(game.Lens().MotionBlur, 0.0f);
		CHECK(image.Pixels == game.See(1).Pixels);
		game.Lens().MotionBlur = blur;
	};
	check("the first picture", game.See());
	check("nothing moves", game.After([] {}));
	check("the step itself", game.After([&] { game.PlaceOf(square).Position.x += 0.2f; }, 1));
	check("it goes on slowly", game.After([&] { game.PlaceOf(square).Position.x += 0.0001f; }));
	check("it is put elsewhere", game.After([&] { game.PlaceOf(square).Position.x -= 1; }));
	check("the camera is put elsewhere", game.After(
											 [&]
											 {
												 game.PlaceOf(game.Camera).Position.x += 0.5f;
												 game.PlaceOf(game.Camera).Rotation = FromEulerDegrees({0, 120, 0});
											 }));
}

TEST_CASE("Pixels of a camera that keeps to whole ones stay sharp while it stands still")
{
	Dark game;
	game.Lens().Kind = Projection::Orthographic;
	game.Lens().Height = 4.7f; // Which is no whole number of pixels: it is seen as 5.12.
	game.Lens().PixelsPerMeter = 10;
	game.PlaceOf(game.Camera).Position = vec3(0.03f, 0.02f, 0);
	game.Put("Square", "Plane", {.IsUnlit = true, .Color = vec4(1)}, vec3(1.9f, 1.9f, -4), s_Upright, vec3(0.4f));
	const Image image = game.After([] {});
	CHECK(game.HasMotion);
	CHECK(image.At(223, 33)[0] == 255);
	game.Lens().MotionBlur = 0;
	CHECK(image.Pixels == game.See().Pixels);
}

TEST_CASE("Something that rushes by does not smear what is sharp behind it, and one sees through its ends")
{
	Dark game;
	game.Square("Wall", 30, 2000, vec3(0, 0.4f, 0));
	const Entity square = game.Square("Square", 4, 40, vec3(1, 0, 0));
	const float way = 16 * Dark::PixelAt(4);
	const Image image = game.After([&] { game.PlaceOf(square).Position.x += way; });
	// From 116 to 156, and eight pixels more to each side, over which it gets weaker.
	for (int x = 0; x < 256; x++)
	{
		CAPTURE(x);
		const float red = LinearOf(image.At(static_cast<uint32_t>(x), 128)[0]),
					green = LinearOf(image.At(static_cast<uint32_t>(x), 128)[1]) / 0.4f;
		const float middle = std::abs(static_cast<float>(x) + 0.5f - 136);
		const float wanted = glm::clamp((28 - middle) / 16, 0.0f, 1.0f);
		CHECK(std::abs(red - wanted) <= 0.13f);
		CHECK(std::abs(red + green - 1) <= 0.03f); // Nothing gets lost between the two.
	}
	CHECK(image.At(128, 60)[0] == 0); // Above it nothing moves.
}

TEST_CASE("Two things that go different ways past each other both leave their streaks")
{
	// The square goes sideways, and close to it something else up and faster.
	Dark game;
	const Entity square = game.Square("Square", 4, 8, vec3(1, 0, 0));
	const Entity other = game.Square("Other", 4, 8, vec3(0, 1, 0));
	const float pixel = Dark::PixelAt(4);
	game.PlaceOf(other).Position = vec3(22 * pixel, -10 * pixel, -4);
	const Image image = game.After(
		[&]
		{
			game.PlaceOf(square).Position.x += 12 * pixel;
			game.PlaceOf(other).Position.y += 20 * pixel;
		});
	const Streak red = Along(image);
	INFO(red.Length, " pixels, middle ", red.Middle, ", light ", red.Light);
	CHECK(std::abs(red.Length - 20) <= 3);
	CHECK(std::abs(red.Middle - 134) <= 1);
	CHECK(red.Light == doctest::Approx(8).epsilon(0.12));
}

TEST_CASE("Ground that goes by under the camera is blurred, whatever it is made of")
{
	const auto ground = std::make_shared<Ground>(ivec2(1));
	for (const bool isTerrain : {false, true})
	{
		CAPTURE(isTerrain);
		Game game({"Showcase"});
		// A tile is a metre wide.
		const Material tiles{.IsUnlit = true,
			.ColorTexture = game.Id("Showcase/TileColor.png"),
			.Tiling = vec2(isTerrain ? 1.0f : 40.0f)};
		Entity floor;
		if (isTerrain)
		{
			floor = game.Put("Floor", vec3(0, -2, 0));
			Terrain& terrain = game.Scene->Add<Terrain>(floor);
			terrain.Dug = ground;
			terrain.Spacing = 0.5f;
			terrain.Layer1.Material = game.Add("Tiles", tiles);
			terrain.Layer1.Size = 1;
		}
		else
			floor = game.Put("Floor", "Plane", tiles, vec3(0, -2, 0), vec3(0), vec3(40));
		game.Put("Sun", vec3(0), vec3(-60, 20, 0));
		game.Scene->Add<DirectionalLight>(game.Find("Sun"));
		const auto go = [&] { game.PlaceOf(floor).Position.z += 0.5f; };
		const Image blurred = game.After(go);
		game.Lens().MotionBlur = 0;
		const Image sharp = game.See();
		// How much neighbors differ, down the picture and across it, in what is near.
		const auto edges = [](const Image& image, uint32_t right, uint32_t down)
		{
			double sum = 0;
			for (uint32_t y = 180; y < 250; y++)
				for (uint32_t x = 90; x < 160; x++)
				{
					const double step = double(image.At(x, y)[0]) - image.At(x + right, y + down)[0];
					sum += step * step; // A soft edge has as many levels as a hard one, but smaller ones.
				}
			return sum;
		};
		INFO("down ", edges(blurred, 0, 1), " of ", edges(sharp, 0, 1), ", across ", edges(blurred, 1, 0), " of ",
			edges(sharp, 1, 0));
		CHECK(edges(blurred, 0, 1) < 0.5 * edges(sharp, 0, 1));
		CHECK(edges(blurred, 1, 0) > 0.5 * edges(sharp, 1, 0));
	}
}

TEST_CASE("Particles that are bodies leave streaks as other things do")
{
	Dark game;
	Throw(game, vec3(16 * 60 * Dark::PixelAt(4), 0, 0));
	const auto step = [&] { StepParticles(*game.Scene, game.Assets, 1.0 / 60); };
	step();
	game.After(step);
	const Streak streak = Along(game.After(step));
	INFO(streak.Length, " pixels, light ", streak.Light);
	CHECK(streak.Length >= 20);
	CHECK(streak.Length <= 34); // A cube that is turned is up to 14 pixels wide.
	game.Lens().MotionBlur = 0;
	CHECK(Along(game.See()).Length <= 15);
}

TEST_CASE("Particles that are bodies are as sharp as they are still, whatever their speed would be")
{
	for (const bool isInMenu : {false, true})
	{
		CAPTURE(isInMenu);
		Dark game;
		const Entity source = Throw(game, vec3(16 * 60 * Dark::PixelAt(4), 0, 0));
		const auto step = [&] { StepParticles(*game.Scene, game.Assets, 1.0 / 60); };
		step();
		game.After(step);
		game.After(step);
		// Behind a Pause Menu the steps are counted, and nothing else happens in them.
		if (!isInMenu)
			game.Scene->TryGet<ParticleSource>(source)->Speed = 0;
		const auto rest = isInMenu ? std::function<void()>([] {}) : step;
		game.After(rest);
		const Image image = game.After(rest);
		CHECK(game.HasMotion);
		CHECK(Along(image).Light > 1);
		game.Lens().MotionBlur = 0;
		CHECK(image.Pixels == game.See().Pixels);
	}
}

TEST_CASE("Particles that belong to their source are carried along by it, with its streak")
{
	const float way = 16 * Dark::PixelAt(4);
	for (const bool doesCameraFollow : {false, true})
	{
		CAPTURE(doesCameraFollow);
		Dark game;
		const Entity source = Throw(game, vec3(0), true);
		const auto go = [&]
		{
			StepParticles(*game.Scene, game.Assets, 1.0 / 60);
			game.PlaceOf(source).Position.x += way;
			if (doesCameraFollow)
				game.PlaceOf(game.Camera).Position.x += way;
		};
		go();
		game.After(go);
		const Image image = game.After(go);
		CHECK(game.HasMotion);
		const Streak streak = Along(image);
		INFO(streak.Length, " pixels, light ", streak.Light);
		CHECK(streak.Light > 1);
		if (!doesCameraFollow)
			CHECK(streak.Length >= 20);
		game.Lens().MotionBlur = 0;
		if (doesCameraFollow)
			CHECK(Compare(image, game.See(), 2).Greatest <= 2);
	}
}

TEST_CASE("Somebody runs past, and the camera goes along with them")
{
	Game game({"Mannequin", "Showcase"});
	game.Size = {640, 360};
	game.Put("Floor", "Plane", {.ColorTexture = game.Id("Showcase/TileColor.png"), .Tiling = vec2(20)}, vec3(0),
		vec3(0), vec3(40));
	for (int i = 0; i < 9; i++)
		game.Put("Post", "Cube", {.Color = vec4(0.75f, 0.45f, 0.2f, 1)},
			vec3(-6 + 1.5f * static_cast<float>(i), 1, -2.5f), vec3(0), vec3(0.25f, 2, 0.25f));
	const Entity wheel = game.Put(
		"Wheel", "Cube", {.Color = vec4(0.2f, 0.45f, 0.8f, 1)}, vec3(1.5f, 1.1f, 0), vec3(0), vec3(1.5f, 0.2f, 0.2f));
	game.Scene->Add<DirectionalLight>(game.Put("Sun", vec3(0), vec3(-50, 35, 0)));
	game.SetSky({.Color = vec3(0.35f, 0.45f, 0.6f)});
	const Entity figure = game.PutModel("Mannequin/Mannequin.glb");
	game.PlaceOf(figure).Rotation = FromEulerDegrees({0, 90, 0});
	Animator& animator = *game.Scene->TryGet<Animator>(figure);
	animator.Playing = "Run";
	animator.Start = 0.3f;
	game.PlaceOf(game.Camera).Position = vec3(0.4f, 1.2f, 3.6f);
	AnimationPlayer& player = game.Renderer->Animations();
	const auto step = [&]
	{
		player.Advance(*game.Scene, 1.0f / 60, 0);
		game.PlaceOf(figure).Position.x += 0.08f;
		game.PlaceOf(game.Camera).Position.x += 0.08f;
		game.PlaceOf(wheel).Position.x += 0.08f;
		game.PlaceOf(wheel).Rotation = FromEulerDegrees({0, 0, 14 * static_cast<float>(game.Step)});
	};
	game.Lens().MotionBlur = 0;
	const Image sharp = game.After(step);
	game.Lens().MotionBlur = 1;
	const Image blurred = game.See();
	CHECK_EQ(CheckAgainstReference("MotionBlurOff", sharp, game.WithTextures()), "");
	CHECK_EQ(CheckAgainstReference("MotionBlur", blurred, game.WithTextures()), "");
}

TEST_SUITE_END();
