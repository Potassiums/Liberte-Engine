// How long pictures take. Skipped by the tests, because a busy computer says nothing about it; docs/RENDERER.md says
// how to run it, and what came out.
#include "Editor/ProjectFixture.h"
#include "Editor/ShaderGraph/ShaderMaker.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Interface/InterfaceLayout.h"
#include "Engine/Particles/ParticleModules.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/Render/BetweenSteps.h"
#include "Engine/Render/GlobalIllumination.h"
#include "Engine/ShaderGraph/ShaderNodes.h"
#include "Engine/Terrain/Terrain.h"
#include "Engine/World/Scene.h"
#include "Render/Stage.h"
#include "Unit/GltfMaker.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <format>
#include <functional>
#include <iostream>
#include <random>

using namespace Engine;
using Tests::Stage;
using Color = std::array<uint8_t, 4>;

TEST_SUITE_BEGIN("Scenes");

static float Percentile(std::vector<float> values, float share)
{
	std::ranges::sort(values);
	return values[static_cast<size_t>(share * static_cast<float>(values.size() - 1))];
}

// Everything has come from the side, and the camera has turned.
static void Rush(RenderScene& scene, const RenderCamera& eye)
{
	RenderMotion& motion = scene.Motion.emplace();
	motion.Seconds = 1.0 / 60;
	motion.Eye = eye;
	motion.Eye.Rotation = FromEulerDegrees({0, 2, 0}) * eye.Rotation;
	const auto before = [](mat4 place)
	{
		place[3].x -= 0.05f;
		return place;
	};
	for (const RenderThing& thing : scene.Things)
		motion.Things.push_back(before(thing.WorldFromLocal));
	for (const RenderTerrain& terrain : scene.Terrains)
		motion.Terrains.push_back(before(terrain.WorldFromLocal));
	for (const RenderCharacter& character : scene.Characters)
	{
		motion.Characters.push_back(before(character.WorldFromModel));
		motion.Poses.push_back(character.Places);
	}
}

// Pictures as a game draws them: a new one each time, no more than two of them waiting for the card. `change`: what
// happens in the scene before each.
static void Measure(Stage& stage, const char* name, uvec2 size, const std::function<void(int)>& change = {})
{
	using Clock = std::chrono::steady_clock;
	nvrhi::IDevice* device = stage.Card->Nvrhi();
	const nvrhi::TextureHandle picture = device->createTexture(nvrhi::TextureDesc()
			.setWidth(size.x)
			.setHeight(size.y)
			.setFormat(nvrhi::Format::RGBA8_UNORM)
			.setIsRenderTarget(true)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::RenderTarget));
	const nvrhi::FramebufferHandle target =
		device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(picture));
	const std::shared_ptr<ViewBuffers> buffers = stage.Renderer->MakeBuffers();
	const nvrhi::CommandListHandle commands = device->createCommandList();
	std::array<nvrhi::EventQueryHandle, 2> done{device->createEventQuery(), device->createEventQuery()};

	std::vector<float> frames, processor, gathering;
	std::vector<std::pair<std::string, std::vector<float>>> passes;
	const RenderCamera start = stage.Eye;
	RenderScene scene;
	constexpr int Warmup = 240, Count = 600; // First light that bounces comes to rest.
	constexpr float Enough = 8000;           // Milliseconds. A slow card has shown by then how slow it is.
	Clock::time_point last = Clock::now(), first = last;
	for (int i = 0; i < Warmup + Count; i++)
	{
		if (i == Warmup)
			first = last;
		else if (i > Warmup + 60 && std::chrono::duration<float, std::milli>(last - first).count() > Enough)
			break;
		const float way = std::sin(static_cast<float>(i) * 0.02f);
		if (start.Lens.Kind == Projection::Orthographic) // A flat scene: along it.
			stage.Eye.Position = start.Position + vec3(way, 0, 0);
		else
			stage.Eye.Rotation = FromEulerDegrees({0, 15 * way, 0}) * start.Rotation;
		if (change)
			change(i);
		const Clock::time_point begin = Clock::now();
		MoveClocks(*stage.Scene, 1.0 / 60);
		StepParticles(*stage.Scene, stage.Assets, 1.0 / 60);
		GatherScene(*stage.Scene, stage.Renderer->Animations(), scene);
		if (stage.Eye.Lens.MotionBlur > 0)
			Rush(scene, stage.Eye);
		const Clock::time_point gathered = Clock::now();
		commands->open();
		RenderView view{.Eye = stage.Eye, .Seconds = 1.0f / 60, .Clock = i / 60.0, .Graphics = stage.Graphics};
		InterfaceLayout over;
		if (stage.Scene->HasAny<Canvas>())
		{
			over = LayOut(*stage.Scene, stage.Assets.Kept<TextBook>(), vec2(size));
			view.Interface = &over;
		}
		stage.Renderer->Render(commands, target, scene, view, *buffers);
		commands->close();
		device->executeCommandList(commands);
		const Clock::time_point drawn = Clock::now();
		const nvrhi::EventQueryHandle& event = done[static_cast<size_t>(i) % 2];
		device->resetEventQuery(event);
		device->setEventQuery(event, nvrhi::CommandQueue::Graphics);
		if (i > 0)
			device->waitEventQuery(done[static_cast<size_t>(i + 1) % 2]);
		device->runGarbageCollection();
		const Clock::time_point now = Clock::now();
		if (i >= Warmup)
		{
			frames.push_back(std::chrono::duration<float, std::milli>(now - last).count());
			processor.push_back(std::chrono::duration<float, std::milli>(drawn - begin).count());
			gathering.push_back(std::chrono::duration<float, std::milli>(gathered - begin).count());
			for (const PassTimer::Pass& pass : stage.Renderer->Statistics().Passes)
			{
				auto found = std::ranges::find(passes, pass.Name, &std::pair<std::string, std::vector<float>>::first);
				if (found == passes.end())
					found = passes.insert(passes.end(), {pass.Name, {}});
				found->second.push_back(pass.Milliseconds);
			}
		}
		last = now;
	}
	device->waitForIdle();
	stage.Eye = start;
	const RenderStatistics& statistics = stage.Renderer->Statistics();
	std::cout << std::format("{}, {} x {}: {} parts, {} draws, {:.1f} million triangles, {} lamps, {} lamp shadow maps",
					 name, size.x, size.y, statistics.Parts, statistics.DrawCalls,
					 static_cast<double>(statistics.Triangles) / 1e6, statistics.Lamps, statistics.LampShadowMaps)
			  << '\n';
	if (statistics.RayThings > 0)
		std::cout << std::format("  {} things for rays, {} of them characters; {} lights with shadows by rays",
						 statistics.RayThings, statistics.RayCharacters, statistics.RayShadows)
				  << '\n';
	if (statistics.Probes > 0)
		std::cout << std::format("  {} probes, {} rays for the last picture", statistics.Probes, statistics.ProbeRays)
				  << '\n';
	std::cout << std::format("  a picture: {:.2f} ms, 99 of 100 within {:.2f} ms, longest {:.2f} ms",
					 Percentile(frames, 0.5f), Percentile(frames, 0.99f), Percentile(frames, 1))
			  << '\n';
	std::cout << std::format("  processor: {:.2f} ms, 99 of 100 within {:.2f} ms, at best {:.2f} ms; {:.2f} ms of it, "
							 "at best {:.2f} ms, for "
							 "reading the world\n",
		Percentile(processor, 0.5f), Percentile(processor, 0.99f), Percentile(processor, 0.05f),
		Percentile(gathering, 0.5f), Percentile(gathering, 0.05f));
	float sum = 0;
	for (auto& [pass, times] : passes)
	{
		times.resize(frames.size()); // It took no time in those pictures that did without it.
		sum += Percentile(times, 0.5f);
		std::cout << std::format(
						 "    {:<18}{:.3f} ms, longest {:.3f} ms", pass, Percentile(times, 0.5f), Percentile(times, 1))
				  << '\n';
	}
	std::cout << std::format("    {:<18}{:.3f} ms on the card", "together", sum) << '\n';
}

#ifdef _WIN32
TEST_CASE("Texture resolution and block compression on the card" * doctest::skip())
{
	using Clock = std::chrono::steady_clock;
	const auto elapsed = [](Clock::time_point start)
	{ return std::chrono::duration<double, std::milli>(Clock::now() - start).count(); };
	const auto folder = PathFromUtf8(TESTS_FOLDER).parent_path() / "editor/Resources/Start";
	for (const char* name : {"Splash.jpg", "Logo.png"})
		for (int limit : {0, std::string_view(name) == "Splash.jpg" ? 1000 : 512})
			for (TextureCompression compression : {TextureCompression::Never, TextureCompression::Always})
			{
				Stage stage({}, false);
				std::filesystem::copy_file(folder / name, stage.Folder / name);
				REQUIRE(stage.Assets.Refresh().empty());
				const AssetId id = stage.Id(name);
				TextureSettings settings;
				settings.MaxSize = limit;
				settings.Compression = compression;
				REQUIRE(stage.Assets.WriteValues(id, AnyValue(TypeOf<TextureSettings>(), &settings)).IsOk());
				stage.Put("Box", "Cube", {.IsUnlit = true, .ColorTexture = id}, {0, 0, 0});
				stage.Look({0, 0, 2}, {0, 0, 0});
				Editor::TextureMaker maker(stage.Assets);
				stage.Renderer->TakeTexturesFrom(maker);
				constexpr uvec2 size{1280, 720};
				stage.Picture(size);
				maker.Finish();
				const auto start = Clock::now();
				stage.Picture(size);
				const double swap = elapsed(start);
				const auto desc = maker.Of({id, TextureUse::Color}).Description;
				const auto bytes = stage.Renderer->TextureBytes();
				stage.Renderer.reset();
				stage.Renderer = SceneRenderer::Create(*stage.Card, stage.Assets).Take();
				Editor::TextureMaker again(stage.Assets);
				stage.Renderer->TakeTexturesFrom(again);
				const auto opening = Clock::now();
				stage.Picture(size);
				const double first = elapsed(opening);
				again.Finish();
				REQUIRE(stage.Renderer->TextureBytes() == bytes);
				std::cout << std::format(
					"{}: {} x {} {}, {} bytes in mips, {} bytes on card, swap frame {:.2f} ms, first frame {:.2f} ms\n",
					stage.Card->Adapter().Name, desc.Size.x, desc.Size.y, desc.FormatName(), desc.Bytes(), bytes, swap,
					first);
				Measure(stage, desc.FormatName(), size);
			}
}
#endif

TEST_CASE("How long light that bounces takes at 1920 x 1080" * doctest::skip())
{
	Stage stage({"Showcase", "Skies"}, false);
	MESSAGE(stage.Card->Adapter().Name);
	stage.PutModel("Showcase/Showcase.gltf");
	stage.SetSky({.Texture = stage.Id("Skies/kloofendal_48d_partly_cloudy_puresky.hdr"), .Intensity = 0.5f});
	const uvec2 size(1920, 1080);
	Measure(stage, "Showcase without", size);
	const Entity box = stage.Put("Bounces", vec3(0, 2, 0));
	stage.Scene->Add<GlobalIllumination>(box, {.Size = vec3(12, 5, 12)});
	Measure(stage, "Showcase in a box, at rest", size);
	const Entity lamp = stage.Put("Lamp", vec3(0, 2, 2));
	stage.Scene->Add<PointLight>(lamp, {.Intensity = 5, .Range = 20, .CastsShadows = false});
	const auto moveLamp = [&](int i)
	{ stage.Scene->TryGet<Transform>(lamp)->Position.x = std::sin(static_cast<float>(i) * 0.05f) * 3; };
	Measure(stage, "The same with a lamp that never rests", size, moveLamp);

	// Things that never rest: probes near them have to look around again as well.
	std::vector<Entity> crates;
	for (int i = 0; i < 10; i++)
		crates.push_back(stage.Put(std::format("Crate {}", i).c_str(), "Cube", {.Color = vec4(0.8f, 0.4f, 0.2f, 1)},
			vec3(float(i % 5) * 2 - 4, 1, float(i / 5) * 4 - 2), vec3(0), vec3(0.5f)));
	const auto moveAll = [&](int i)
	{
		moveLamp(i);
		for (size_t crate = 0; crate < crates.size(); crate++)
			stage.Scene->TryGet<Transform>(crates[crate])->Position.y =
				1 + 0.5f * std::sin(static_cast<float>(i) * 0.05f + static_cast<float>(crate));
	};
	Measure(stage, "And ten crates that never rest", size, moveAll);

	for (int i = 1; i < 100; i++)
	{
		const Entity copy = stage.PutModel("Showcase/Showcase.gltf");
		stage.Scene->TryGet<Transform>(copy)->Position = vec3((i % 10) * 12 - 54, 0, (i / 10) * 12 - 54);
	}
	stage.Scene->Remove<GlobalIllumination>(box);
	Measure(stage, "A hundred of them without", size, moveAll);
	stage.Scene->Add<GlobalIllumination>(box, {.Size = vec3(120, 6, 120)});
	Measure(stage, "A hundred of them in one box, with the lamp and the crates", size, moveAll);
	Measure(stage, "The same at rest", size);
}

TEST_CASE("How long the project with everything there is takes at 1920 x 1080" * doctest::skip())
{
	using Clock = std::chrono::steady_clock;
	Editor::ProjectFixture stage("Features");
	stage.Start();
	stage.Step(60);
	SceneRenderer& renderer = **stage.Editor->Renderer();
	stage.Editor->Shaders().Finish();
	nvrhi::IDevice* device = (*stage.Editor->Card())->Nvrhi();
	MESSAGE((*stage.Editor->Card())->Adapter().Name);
	const nvrhi::TextureHandle picture = device->createTexture(nvrhi::TextureDesc()
			.setWidth(1920)
			.setHeight(1080)
			.setFormat(nvrhi::Format::RGBA8_UNORM)
			.setIsRenderTarget(true)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::RenderTarget));
	const nvrhi::FramebufferHandle target =
		device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(picture));
	const std::shared_ptr<ViewBuffers> buffers = renderer.MakeBuffers();
	RenderScene scene;
	std::vector<float> frames, onCard, bouncing, tracing;
	for (int i = 0; i < 600; i++)
	{
		const Clock::time_point begin = Clock::now();
		stage.Step(1);
		const World& world = stage.Editor->Shown();
		GatherScene(world, renderer.Animations(), scene);
		const RenderCamera eye = CameraOf(world, FindCamera(world), renderer.Animations());
		const nvrhi::CommandListHandle commands = device->createCommandList();
		commands->open();
		renderer.Render(commands, target, scene,
			{.Eye = eye, .Seconds = 1.0f / 60, .Graphics = stage.Editor->Graphics()}, *buffers);
		commands->close();
		device->executeCommandList(commands);
		device->waitForIdle();
		device->runGarbageCollection();
		frames.push_back(std::chrono::duration<float, std::milli>(Clock::now() - begin).count());
		float all = 0, light = 0, rays = 0;
		for (const PassTimer::Pass& pass : renderer.Statistics().Passes)
		{
			all += pass.Milliseconds;
			if (const std::string_view name = pass.Name;
				name == "RayScene" || name == "ProbeSight" || name == "ProbeRays")
				light += pass.Milliseconds;
			else if (name == "ViewRays" || name == "RayShadows" || name == "RayMirrors")
				rays += pass.Milliseconds;
		}
		onCard.push_back(all);
		bouncing.push_back(light);
		tracing.push_back(rays);
	}
	std::cout << std::format("{} probes, {} rays for the last picture\n  a step and its picture: {:.2f} ms, 99 of 100 "
							 "within {:.2f} ms\n  on the card: {:.2f} ms, 99 of 100 within {:.2f} ms; {:.3f} ms of it, "
							 "99 of 100 within {:.3f} ms, for light that bounces, and {:.3f} ms, 99 of 100 within "
							 "{:.3f} ms, for shadows and mirror images\n",
		renderer.Statistics().Probes, renderer.Statistics().ProbeRays, Percentile(frames, 0.5f),
		Percentile(frames, 0.99f), Percentile(onCard, 0.5f), Percentile(onCard, 0.99f), Percentile(bouncing, 0.5f),
		Percentile(bouncing, 0.99f), Percentile(tracing, 0.5f), Percentile(tracing, 0.99f));
}

TEST_CASE("How long ray tracing takes at 1920 x 1080" * doctest::skip())
{
	Stage stage({"Showcase", "Skies", "Mannequin"}, false);
	MESSAGE(stage.Card->Adapter().Name);
	stage.PutModel("Showcase/Showcase.gltf");
	stage.SetSky({.Texture = stage.Id("Skies/kloofendal_48d_partly_cloudy_puresky.hdr"), .Intensity = 0.5f});
	const uvec2 size(1920, 1080);
	const auto measure = [&](const std::string& name, const std::function<void(int)>& change = {})
	{
		stage.Graphics = {};
		Measure(stage, (name + ", without").c_str(), size, change);
		stage.Graphics = {.RayTracedShadows = true};
		Measure(stage, (name + ", shadows").c_str(), size, change);
		stage.Graphics = {.RayTracedShadows = true, .RayTracedReflections = true};
		Measure(stage, (name + ", both").c_str(), size, change);
	};
	measure("Showcase");
	std::vector<Entity> figures;
	for (int i = 0; i < 20; i++)
	{
		figures.push_back(stage.PutModel("Mannequin/Mannequin.glb"));
		stage.Scene->TryGet<Transform>(figures.back())->Position = vec3(float(i % 5) - 2, 0, float(i / 5) - 1);
		stage.Scene->TryGet<Animator>(figures.back())->Playing = "Run";
	}
	const auto run = [&](int i)
	{
		for (const Entity figure : figures)
			stage.Scene->TryGet<Animator>(figure)->Start = float(i % 60) / 60;
	};
	measure("With twenty who run", run);
	for (int i = 1; i < 100; i++)
	{
		const Entity copy = stage.PutModel("Showcase/Showcase.gltf");
		stage.Scene->TryGet<Transform>(copy)->Position = vec3((i % 10) * 12 - 54, 0, (i / 10) * 12 - 54);
	}
	stage.Look(vec3(0, 6, 50), vec3(0, 0, 0), 60);
	measure("A hundred showcases", run);
}

TEST_CASE("How long pictures of 1920 x 1080 take" * doctest::skip())
{
	Stage stage({"Showcase", "Skies"}, false);
	MESSAGE(stage.Card->Adapter().Name);
	stage.PutModel("Showcase/Showcase.gltf");
	stage.SetSky({.Texture = stage.Id("Skies/kloofendal_48d_partly_cloudy_puresky.hdr"), .Intensity = 0.5f});
	Measure(stage, "Showcase", {1920, 1080});

	// Under a sky that is another one in every picture.
	const Entity atmosphere = stage.Scene->Create("Atmosphere");
	stage.Scene->Add<Atmosphere>(atmosphere, {.Time = 17, .Speed = 1});
	Measure(stage, "Showcase with a running clock", {1920, 1080});
	stage.Scene->TryGet<Atmosphere>(atmosphere)->Speed = 0;
	Measure(stage, "Showcase with a clock that stands", {1920, 1080});
	stage.Scene->Destroy(atmosphere);

	// A hundred of them, and two hundred lamps more.
	for (int i = 1; i < 100; i++)
	{
		const Entity copy = stage.PutModel("Showcase/Showcase.gltf");
		stage.Scene->TryGet<Transform>(copy)->Position = vec3((i % 10) * 12 - 54, 0, (i / 10) * 12 - 54);
	}
	std::vector<Entity> extra;
	stage.Scene->Each<DirectionalLight>([&](Entity entity, DirectionalLight&) { extra.push_back(entity); });
	for (size_t i = 1; i < extra.size(); i++)
		stage.Scene->Remove<DirectionalLight>(extra[i]);
	for (int i = 0; i < 200; i++)
		stage.Scene->Add<PointLight>(
			stage.Put("Lamp", vec3((i % 20) * 6 - 57, 1.5f, (i / 20) * 12 - 57)), {.Intensity = 3, .Range = 6});
	stage.Look(vec3(0, 6, 50), vec3(0, 0, 0), 60);
	Measure(stage, "A hundred showcases", {1920, 1080});

	// Many different things.
	for (int i = 0; i < 20000; i++)
		stage.Scene->Add<MeshRenderer>(
			stage.Put("Box", vec3((i % 200) - 100, 4 + i % 7, (i / 200) - 50), vec3(0, i, 0), vec3(0.4f)),
			{BuiltInMesh("Cube"), {}, true});
	Measure(stage, "With 20,000 boxes above", {1920, 1080});
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("How long decals take at 1920 x 1080" * doctest::skip())
{
	Stage stage({"Showcase"}, false);
	MESSAGE(stage.Card->Adapter().Name);
	stage.PutModel("Showcase/Showcase.gltf");
	const uvec2 size(1920, 1080);
	Measure(stage, "Showcase without", size);
	const AssetId sign = stage.Add("Sign",
		{.ColorTexture = stage.Id("Showcase/TileColor.png"), .NormalTexture = stage.Id("Showcase/TileNormal.png")});
	int there = 0;
	for (const int count : {1, 100, 1000})
	{
		for (; there < count; there++)
		{
			const auto turn = static_cast<float>(there);
			const Entity decal =
				stage.Put("Decal", vec3(std::sin(turn * 2.4f), 0, std::cos(turn * 2.4f)) * std::sqrt(turn) * 0.2f,
					vec3(-90, turn * 40, 0));
			stage.Scene->Add<Decal>(decal, {.Material = sign, .Size = vec3(0.6f, 0.6f, 1), .Opacity = 0.7f});
		}
		Measure(stage, count == 1 ? "One decal" : std::format("{} decals", count).c_str(), size);
	}
	const Entity wide = stage.Put("Wide", vec3(0), vec3(-90, 0, 0));
	stage.Scene->Add<Decal>(wide, {.Material = sign, .Size = vec3(40, 40, 4), .MaxAngle = 180});
	Measure(stage, "And one over everything", size);
}

TEST_CASE("How long depth of field takes at 1920 x 1080" * doctest::skip())
{
	Stage stage({"Showcase"}, false);
	MESSAGE(stage.Card->Adapter().Name);
	stage.PutModel("Showcase/Showcase.gltf");
	for (const float strength : {0.0f, 0.3f, 1.0f})
		for (const float distance : {1.5f, 20.0f}) // Most of it behind what is sharp, and most of it in front.
		{
			stage.Eye.Lens.DepthOfField = strength;
			stage.Eye.Lens.FocusDistance = distance;
			Measure(stage, std::format("Strength {}, focused on {} m", strength, distance).c_str(), {1920, 1080});
		}
}

TEST_CASE("How long motion blur takes at 1920 x 1080" * doctest::skip())
{
	Stage stage({"Showcase"}, false);
	MESSAGE(stage.Card->Adapter().Name);
	stage.PutModel("Showcase/Showcase.gltf");
	for (const float amount : {0.0f, 0.5f, 1.0f})
	{
		stage.Eye.Lens.MotionBlur = amount;
		Measure(stage, std::format("Showcase, motion blur {}", amount).c_str(), {1920, 1080});
	}
}

TEST_CASE("How long light shafts take at 1920 x 1080" * doctest::skip())
{
	Stage stage;
	MESSAGE(stage.Card->Adapter().Name);
	const Material stone{.Color = vec4(0.4f, 0.4f, 0.4f, 1), .Roughness = 0.9f};
	stage.Put("Ground", "Plane", stone, vec3(0), vec3(0), vec3(60000));
	for (int i = 0; i < 60; i++)
		stage.Put(("Pillar" + std::to_string(i)).c_str(), "Cylinder", stone,
			{static_cast<float>(i % 10) * 3 - 13.5f, 3, -4 - 3 * static_cast<float>(i / 10)}, vec3(0), {0.6f, 6, 0.6f});
	stage.Eye.Position = {0, 2, 0};
	stage.Eye.Rotation = FromEulerDegrees({5, 0, 0});
	const Entity sky = stage.Scene->Create("Atmosphere");
	Atmosphere& air = stage.Scene->Add<Atmosphere>(sky, {.Time = 16});
	const auto measure = [&](const char* name) { Measure(stage, name, {1920, 1080}); };
	measure("The sun, without");
	air.LightShafts = 1;
	measure("The sun, with light shafts");
	air.CloudCover = 0.5f;
	air.LightShafts = 0;
	measure("Thick clouds, without");
	air.LightShafts = 1;
	measure("Thick clouds, with light shafts");
	stage.Scene->Destroy(sky);
	for (const float strength : {0.0f, 1.0f})
	{
		for (int i = 0; i < 8; i++)
		{
			const std::string name = "Lamp" + std::to_string(i);
			const bool isNew = strength == 0;
			const Entity lamp =
				isNew ? stage.Put(name.c_str(), {static_cast<float>(i % 4) * 5 - 7.5f, 6, i < 4 ? -6.0f : -14.0f},
							{-90, 0, 0})
					  : stage.Find(name);
			if (isNew)
				stage.Scene->Add<SpotLight>(lamp, {.Intensity = 100, .Range = 9, .OuterAngle = 40});
			stage.Scene->TryGet<SpotLight>(lamp)->LightShafts = strength;
		}
		measure(strength == 0 ? "Eight lamps, without" : "Eight lamps, with light shafts");
	}
}

static void MeasureClouds(CloudQuality quality)
{
	Stage stage;
	stage.Graphics.CloudQuality = quality;
	MESSAGE(stage.Card->Adapter().Name);
	stage.Put("Ground", "Plane", {.Color = vec4(0.16f, 0.18f, 0.10f, 1)}, vec3(0), vec3(0), vec3(60000));
	Atmosphere& air = stage.Scene->Add<Atmosphere>(stage.Scene->Create("Atmosphere"), {.Time = 15});
	const auto measure = [&](const char* name, const Atmosphere& clouds, vec3 from = vec3(0, 2, 0), float up = 14)
	{
		air = clouds;
		stage.Eye.Position = from;
		stage.Eye.Rotation = FromEulerDegrees({up, 60, 0});
		Measure(stage, name, {1920, 1080});
	};
	const Atmosphere fair{.Time = 15, .CloudCover = 0.35f};
	const Atmosphere storm{.Time = 15,
		.CloudCover = 0.4f,
		.CloudHeight = 900,
		.CloudThickness = 9000,
		.CloudDensity = 1.5f,
		.CloudSize = 2,
		.CloudAnvil = 0.7f};
	const Atmosphere cells{.Time = 15, .MidCloudCover = 0.75f};
	Atmosphere both = cells;
	both.CloudCover = 0.35f;
	Atmosphere gale = fair;
	gale.WindSpeed = 60;
	const Atmosphere towers{
		.Time = 15, .CloudCover = 0.4f, .CloudHeight = 0, .CloudThickness = 5000, .CloudDensity = 1.2f};
	Atmosphere meeting = towers, stormAndCells = storm;
	meeting.MidCloudCover = 0.6f;
	meeting.MidCloudHeight = 1500;
	stormAndCells.MidCloudCover = 0.6f;
	stormAndCells.MidCloudHeight = 3000;
	measure("Without clouds", {.Time = 15});
	measure("Fair", fair);
	measure("Fair, looking down", fair, vec3(0, 2, 0), -40);
	measure("Fair, in a gale", gale);
	measure("Broken", {.Time = 15, .CloudCover = 0.7f, .CloudHeight = 1000, .CloudThickness = 800});
	measure("Storm", storm);
	measure("Storm, inside", storm, vec3(0, 4000, 0));
	measure("Above them", fair, vec3(0, 3500, 0), -8);
	measure("Middle cells", cells);
	measure("Fair and middle cells", both);
	measure("Between towers", towers);
	measure("Between towers, with middle cells among them", meeting);
	measure("Storm, with middle cells in it", stormAndCells);
}

TEST_CASE("How long thick clouds take at 1920 x 1080" * doctest::skip())
{
	MeasureClouds(CloudQuality::High);
}

TEST_CASE("How long thick clouds of low quality take at 1920 x 1080" * doctest::skip())
{
	MeasureClouds(CloudQuality::Low);
}

// Clouds that somebody has put somewhere, as one flies towards them and into them.
static void MeasurePlacedClouds(CloudQuality quality)
{
	Stage stage({}, false);
	MESSAGE(stage.Card->Adapter().Name);
	stage.Graphics.CloudQuality = quality;
	stage.Put(
		"Ground", "Plane", {.Color = vec4(0.2f, 0.2f, 0.15f, 1), .Roughness = 0.9f}, vec3(0), vec3(0), vec3(20000));
	const Entity sky = stage.Scene->Create("Atmosphere");
	stage.Scene->Add<Atmosphere>(sky, {.Time = 15});
	const uvec2 size(1920, 1080);
	std::vector<Entity> clouds;
	const auto put = [&](vec3 at, vec3 cloud)
	{
		clouds.push_back(stage.Put("Cloud", at));
		stage.Scene->Add<Cloud>(clouds.back(), {.Size = cloud, .Seed = static_cast<int>(clouds.size())});
	};
	stage.Look(vec3(0, 20, 60), vec3(0, 24, 0), 60);
	Measure(stage, "No cloud", size);
	put(vec3(0, 25, 0), vec3(40, 18, 40));
	Measure(stage, "One cloud", size);
	Measure(stage, "One that changes all the time", size, [&](int i)
		{ stage.Scene->TryGet<Cloud>(clouds[0])->Detail = 1 + 0.2f * std::sin(static_cast<float>(i) * 0.1f); });
	stage.Look(vec3(0, 24, 19), vec3(0, 24, 0), 60);
	Measure(stage, "One that fills the picture", size);
	stage.Look(vec3(0, 20, 60), vec3(0, 24, 0), 60);
	for (int i = 0; i < 9; i++)
		put(vec3(35 * (i % 3) - 35, 22 + 3 * (i % 4), -40 * (i / 3) - 20), vec3(40, 18 + 2 * (i % 3), 40));
	Measure(stage, "Ten", size);
	for (int i = 0; i < 90; i++)
		put(vec3(50 * (i % 10) - 225, 30 + 5 * (i % 7), -60 * (i / 10) - 120), vec3(60, 27, 60));
	Measure(stage, "A hundred", size);
	stage.Scene->TryGet<Atmosphere>(sky)->Speed = 60;
	Measure(stage, "A hundred while the sun moves", size);
	stage.Scene->TryGet<Atmosphere>(sky)->Speed = 0;
	stage.Scene->TryGet<Atmosphere>(sky)->CloudCover = 0.45f;
	Measure(stage, "A hundred below those of the sky", size);
	while (clouds.size() > 1)
	{
		stage.Scene->Destroy(clouds.back());
		clouds.pop_back();
	}
	Measure(stage, "One below those of the sky", size);
	stage.Scene->Destroy(clouds.back());
	Measure(stage, "Only those of the sky", size);
}

TEST_CASE("How long clouds put by hand take at 1920 x 1080" * doctest::skip())
{
	MeasurePlacedClouds(CloudQuality::High);
}

TEST_CASE("How long clouds put by hand of low quality take at 1920 x 1080" * doctest::skip())
{
	MeasurePlacedClouds(CloudQuality::Low);
}

TEST_CASE("How long nodes take" * doctest::skip())
{
	Stage stage({}, false);
	Editor::ShaderMaker maker(stage.Assets);
	stage.Renderer->TakeShadersFrom(maker);
	MESSAGE(stage.Card->Adapter().Name);
	stage.Look(vec3(0, 3, 0.01f), vec3(0)); // The floor fills the picture.
	const Entity floor = stage.Put("Floor", "Plane", {}, vec3(0), vec3(0), vec3(50));
	Measure(stage, "Without nodes", {1920, 1080});
	const auto measure = [&](const char* name, ShaderNodeKind kind, const char* output, Json values)
	{
		ShaderGraph graph;
		ShaderNode node = MakeShaderNode(kind);
		node.Id = 2;
		for (const Json::Member& value : values.AsObject())
			node.Values.Set(value.Name, value.Value);
		graph.Nodes.push_back(std::move(node));
		REQUIRE(graph.Connect({2, output, 1, "BaseColor"}).IsOk());
		AnyValue content(TypeOf<ShaderGraph>());
		*static_cast<ShaderGraph*>(content.Data()) = std::move(graph);
		Material material;
		material.Shader = *stage.Assets.Create(std::string(name) + ".shader", content);
		stage.Scene->TryGet<MeshRenderer>(floor)->Materials = {stage.Add(name, material)};
		maker.Poll();
		maker.Finish();
		Measure(stage, name, {1920, 1080});
	};
	const Json detailed = Json::MakeObject({{"Scale", 12}, {"Detail", 5}});
	measure("Noise", ShaderNodeKind::NoiseTexture, "Factor", detailed);
	measure("Noise in colours", ShaderNodeKind::NoiseTexture, "Color", detailed);
	measure("Cells", ShaderNodeKind::VoronoiTexture, "Distance", Json::MakeObject({{"Scale", 12}}));
	measure("Grid", ShaderNodeKind::GridTexture, "Color", Json::MakeObject());
	stage.Renderer.reset(); // It asks the maker.
}

TEST_CASE("How long the play area takes" * doctest::skip())
{
	Stage stage({}, false);
	std::filesystem::copy(PathFromUtf8(EDITOR_PROGRAM).parent_path() / "Resources/Starters/PlayArea",
		stage.Folder.Path(), std::filesystem::copy_options::recursive);
	stage.Assets.Refresh();
	Editor::ShaderMaker maker(stage.Assets);
	stage.Renderer->TakeShadersFrom(maker);
	maker.Finish();
	MESSAGE(stage.Card->Adapter().Name);
	Result<LoadedScene> scene = LoadSceneFile(stage.Folder / "Scenes/Main.scene", stage.Components);
	REQUIRE_MESSAGE(scene.IsOk(), scene.GetError().Describe());
	stage.Scene = std::move(scene->Content);
	stage.Look(vec3(15, 9.5f, 19), vec3(-1.1f, 0.4f, -5), 40);
	Measure(stage, "All of it", {1920, 1080});
	stage.Look(vec3(0, 1.7f, 9), vec3(-3, 1, -8), 60);
	Measure(stage, "As somebody in it sees it", {1920, 1080});
	stage.Look(vec3(0, 1.2f, 9), vec3(0, 0, 8.6f), 60);
	Measure(stage, "Nothing but the floor", {1920, 1080});
	stage.Renderer.reset(); // It asks the maker.
}

TEST_CASE("How long an interface takes" * doctest::skip())
{
	Stage stage;
	MESSAGE(stage.Card->Adapter().Name);
	stage.SetSky({.Color = vec3(0.1f)});
	Measure(stage, "Nothing", {1920, 1080});

	const Entity top = stage.Scene->Create("Canvas");
	stage.Scene->Add(top, Canvas());
	const auto add = [&](const Box& box, Entity parent)
	{
		const Entity entity = stage.Scene->Create("Box", parent);
		stage.Scene->Add(entity, box);
		return entity;
	};
	const auto addPanel = [&](const char* text, int number, Entity parent)
	{
		const Entity panel = add({.Size = {180, 48}}, parent);
		stage.Scene->Add(panel, Picture{.Color = vec4(0.05f, 0.07f, 0.1f, 0.9f),
									.Radius = 8,
									.Border = 1,
									.BorderColor = vec4(1),
									.Shadow = 8});
		stage.Scene->Add(add({.Position = {12, 12}, .SizeToContent = BoxFit::Both}, panel),
			Label{.Text = std::format("{} {}", text, number)});
	};
	// What is usual while one plays, and then more than any game has at once.
	const Entity row = add({.Anchor = BoxAnchor::BottomEdge, .Size = {0, 60}, .Left = 40, .Right = 40}, top);
	stage.Scene->Add(row, Stack{.Direction = StackDirection::Row});
	for (int i = 0; i < 10; i++)
		addPanel("Slot", i, row);
	Measure(stage, "Ten panels with a text", {1920, 1080});
	const Entity grid = add({.Anchor = BoxAnchor::Everything}, top);
	stage.Scene->Add(grid, Stack{.Direction = StackDirection::Row, .Gap = 2, .PerLine = 10});
	for (int i = 0; i < 500; i++)
		addPanel("Something worth", i, grid);
	Measure(stage, "510 of them", {1920, 1080});
}

TEST_CASE("How long 100,000 sprites take" * doctest::skip())
{
	Stage stage;
	MESSAGE(stage.Card->Adapter().Name);
	stage.SetSky({.Color = vec3(0.1f)});
	stage.Scene->Add<PostProcessing>(
		stage.Put("Effects", vec3(0)), {.Tone = Tonemapper::None, .Bloom = 0, .Occlusion = 0, .AntiAliasing = false});
	stage.Eye.Position = {0, 0, 10};
	stage.Eye.Lens.Kind = Projection::Orthographic;
	stage.Eye.Lens.Height = 33.75f; // 32 pixels of the screen for a metre: two for each of a picture's.
	Measure(stage, "Nothing", {1920, 1080});

	// Eight pictures of 256 discs each, 16 pixels wide.
	std::vector<AssetId> sheets;
	for (int s = 0; s < 8; s++)
	{
		Image sheet(256, 256);
		for (uint32_t y = 0; y < 256; y++)
			for (uint32_t x = 0; x < 256; x++)
			{
				const float away = glm::length(vec2(x % 16, y % 16) - vec2(7.5f));
				const Color color{uint8_t(x), uint8_t(y), uint8_t(s * 30), uint8_t(away < 7 ? 255 : 0)};
				std::ranges::copy(color, sheet.At(x, y));
			}
		const std::string name = std::format("Sheet{}.png", s);
		REQUIRE(SavePng(stage.Folder / name, sheet).IsOk());
		REQUIRE(stage.Assets.Refresh().empty());
		sheets.push_back(stage.Id(name));
		AnyValue values = stage.Assets.ReadValues(sheets.back()).Take();
		TextureSettings& settings = *static_cast<TextureSettings*>(values.Data());
		settings.Filter = TextureFilter::Pixelated;
		settings.Sheet = {.PixelsPerMeter = 16, .CellSize = {16, 16}};
		REQUIRE(stage.Assets.WriteValues(sheets.back(), values).IsOk());
	}
	const Entity ground = stage.Put("Ground", vec3(-500, -500, 0));
	TileMap map{.Texture = sheets[0], .Layer = -1};
	for (int y = 0; y < 1000; y++)
		for (int x = 0; x < 1000; x++)
			map.Put({x, y}, (x * 7 + y * 13) % 256);
	stage.Scene->Add<TileMap>(ground, map);
	Measure(stage, "A map of 1000 x 1000 tiles", {1920, 1080});
	stage.Eye.Lens.Height = 1000;
	Measure(stage, "All of it", {1920, 1080});
	stage.Eye.Lens.Height = 33.75f;
	stage.Scene->Remove<TileMap>(ground);

	// All of them in the picture, first with a pixel of the screen for each of theirs, then with four.
	std::vector<Entity> sprites;
	std::minstd_rand random(1);
	const auto share = [&] { return static_cast<float>(random() % 65536) / 65536 - 0.5f; };
	for (int i = 0; i < 100'000; i++)
	{
		sprites.push_back(stage.Put("Sprite", vec3(share() * 58, share() * 32, 0)));
		stage.Scene->Add<SpriteRenderer>(
			sprites.back(), {.Texture = sheets[random() % 8], .Frame = int(random() % 256)});
	}
	const auto changeAll = [&](auto&& change)
	{
		for (const Entity sprite : sprites)
			change(*stage.Scene->TryGet<Transform>(sprite), *stage.Scene->TryGet<SpriteRenderer>(sprite));
	};
	changeAll([](Transform& at, SpriteRenderer&) { at.Position *= 2; });
	stage.Eye.Lens.Height = 67.5f;
	Measure(stage, "100,000 sprites 16 pixels wide, 12 deep", {1920, 1080});
	CHECK_EQ(stage.Renderer->Statistics().Sprites, 100'000);
	changeAll([](Transform&, SpriteRenderer& sprite) { sprite.SortsByHeight = true; });
	Measure(stage, "The same sorted by height", {1920, 1080});
	changeAll([](Transform& at, SpriteRenderer&) { at.Position /= 2; });
	stage.Eye.Lens.Height = 33.75f;
	Measure(stage, "32 pixels wide, 49 deep", {1920, 1080});
	stage.Eye.Lens.Height = 3.375f;
	Measure(stage, "With one of 100 in the picture", {1920, 1080});
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("How long a hundred characters take" * doctest::skip())
{
	using Clock = std::chrono::steady_clock;
	Stage stage({"Mannequin"}, false);
	MESSAGE(stage.Card->Adapter().Name);
	stage.Put("Floor", "Plane", {.Color = vec4(0.5f, 0.5f, 0.5f, 1), .Roughness = 0.9f}, vec3(0), vec3(0), vec3(60));
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-45, 40, 0)));
	stage.Look(vec3(0, 6, 17), vec3(0, 0, 0), 60);
	Measure(stage, "An empty floor", {1920, 1080});

	// Each goes between walking and running, and has something in its hand.
	const auto clip = [&](const char* name)
	{ return MotionClip{stage.Id("Mannequin/Mannequin.glb", "Animation", name)}; };
	for (int i = 0; i < 100; i++)
	{
		const Entity figure = stage.PutModel("Mannequin/Mannequin.glb");
		stage.Scene->TryGet<Transform>(figure)->Position = vec3((i % 10) * 1.6f - 7.2f, 0, (i / 10) * 1.6f - 7.2f);
		Animator& animator = *stage.Scene->TryGet<Animator>(figure);
		Motion move{
			.Name = "Move", .Clips = {clip("Walk"), clip("Run")}, .Blend = 0.1f + 0.008f * static_cast<float>(i)};
		move.Clips[1].At = 1;
		animator.Motions.push_back(move);
		animator.Playing = "Move";
		animator.Start = 0.07f * static_cast<float>(i);
		const Entity held = stage.Put("Held", vec3(0), vec3(0), vec3(0.05f, 0.05f, 0.4f), figure);
		stage.Scene->Add<JointAttachment>(held, {"RightHand"});
		stage.Scene->Add<MeshRenderer>(held, {BuiltInMesh("Cube"), {}, true});
	}
	AnimationPlayer player(stage.Assets);
	std::vector<float> steps;
	for (uint64_t i = 0; i < 1200; i++)
	{
		const Clock::time_point begin = Clock::now();
		player.Advance(*stage.Scene, 1.0f / 60, i);
		steps.push_back(std::chrono::duration<float, std::milli>(Clock::now() - begin).count());
	}
	std::cout << std::format(
		"A step of the game for a hundred characters: {:.2f} ms, 99 of 100 within {:.2f} ms, at best {:.2f} ms\n",
		Percentile(steps, 0.5f), Percentile(steps, 0.99f), Percentile(steps, 0.05f));
	Measure(stage, "A hundred characters", {1920, 1080});
	CHECK_EQ(stage.Renderer->Statistics().Skinned, 100);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("How long meshes take whose vertices somebody sets" * doctest::skip())
{
	Stage stage({"Showcase"}, false);
	MESSAGE(stage.Card->Adapter().Name);
	constexpr uint16_t Side = 128;
	Tests::GltfMaker cloth;
	std::vector<vec3> places;
	std::vector<uint16_t> corners;
	for (uint16_t y = 0; y < Side; y++)
		for (uint16_t x = 0; x < Side; x++)
		{
			places.emplace_back(float(x) / (Side - 1) * 2 - 1, float(y) / (Side - 1) * 2, 0);
			const auto at = static_cast<uint16_t>(y * Side + x);
			if (x + 1 < Side && y + 1 < Side)
				for (const int corner : {0, 1, Side + 1, 0, Side + 1, int(Side)})
					corners.push_back(static_cast<uint16_t>(at + corner));
		}
	cloth.Document.Set("extensionsUsed", Json::MakeArray({}));
	cloth.Add(places, "VEC3", 5126);
	cloth.Add(std::vector<vec3>(places.size(), vec3(0, 0, 1)), "VEC3", 5126);
	cloth.Add(corners, "SCALAR", 5123);
	cloth.Set(
		"meshes", R"([{"name": "Cloth", "primitives": [{"indices": 2, "attributes": {"POSITION": 0, "NORMAL": 1}}]}])");
	cloth.Set("nodes", R"([{"name": "Cloth", "mesh": 0}])");
	cloth.Set("scenes", R"([{"nodes": [0]}])");
	REQUIRE(WriteFile(stage.Folder / "Showcase/Cloth.glb", cloth.AsBinary()).IsOk());
	stage.Assets.Refresh();
	const AssetId id = stage.Id("Showcase/Cloth.glb", "Mesh", "Cloth");
	const std::shared_ptr<const Mesh> mesh = *stage.Assets.Load<Mesh>(id);

	stage.Put("Floor", "Plane", {.Color = vec4(0.5f, 0.5f, 0.5f, 1), .Roughness = 0.9f}, vec3(0), vec3(0), vec3(60));
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-45, 40, 0)));
	stage.Look(vec3(0, 2, 7), vec3(0, 1, 0), 60);
	std::vector<Entity> all;
	const auto wave = [&](int picture)
	{
		for (const Entity entity : all)
		{
			MeshShape& shape = stage.Scene->TryGet<MeshRenderer>(entity)->Shape;
			shape.Positions = mesh->Positions;
			shape.Normals = mesh->Normals;
			for (vec3& position : shape.Positions)
				position.z = 0.1f * std::sin(position.x * 9 + float(picture) * 0.1f);
		}
	};
	for (const int count : {1, 4})
	{
		while (all.size() < size_t(count))
		{
			all.push_back(stage.Put("Cloth", vec3(float(all.size()) * 2.2f - 3.3f, 0, 0)));
			stage.Scene->Add<MeshRenderer>(all.back(), {id, {}, true});
		}
		for (const Entity entity : all)
			stage.Scene->TryGet<MeshRenderer>(entity)->Shape = {};
		const std::string name = std::format("{} meshes of {} vertices", count, mesh->Positions.size());
		Measure(stage, (name + ", as they are").c_str(), {1920, 1080});
		Measure(stage, (name + ", set for every picture").c_str(), {1920, 1080}, wave);
		CHECK_EQ(stage.Renderer->Statistics().Skinned, count);
	}

	// What it costs besides to see them between two steps.
	BetweenSteps steps;
	RenderScene scene;
	RenderView view;
	std::vector<float> times;
	for (int i = 0; i < 300; i++)
	{
		wave(i / 2);
		GatherScene(*stage.Scene, stage.Renderer->Animations(), scene);
		const std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();
		steps.Place(scene, view,
			{.World = stage.Scene->Number(), .Step = uint64_t(i / 2), .Share = i % 2 ? 0.7 : 0.2, .Eye = Entity::None});
		times.push_back(std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - begin).count());
	}
	std::cout << std::format("Four of them between two steps: {:.2f} ms, 99 of 100 within {:.2f} ms\n",
		Percentile(times, 0.5f), Percentile(times, 0.99f));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("How long 100,000 particles take" * doctest::skip())
{
	Stage stage({}, false);
	MESSAGE(stage.Card->Adapter().Name);
	stage.Put("Floor", "Plane", {.Color = vec4(0.5f, 0.5f, 0.5f, 1), .Roughness = 0.9f}, vec3(0), vec3(0), vec3(60));
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-45, 40, 0)));
	stage.Look(vec3(0, 4, 14), vec3(0, 2, 0), 60);
	Measure(stage, "An empty floor", {1920, 1080});

	using Kind = ParticleModuleKind;
	ParticleEmitter emitter;
	emitter.Rate = ParticleNumber::Always(25000);
	emitter.Start = {MakeParticleModule(Kind::Life, LifeModule{ParticleNumber::Always(4)}),
		MakeParticleModule(Kind::Shape, ShapeModule{.Shape = ParticleShape::Box, .Size = {12, 1, 6}}),
		MakeParticleModule(Kind::Cone, ConeModule{.Speed = ParticleNumber::Between(3, 8)}),
		MakeParticleModule(Kind::Size, SizeModule{ParticleNumber::Between(0.02f, 0.05f)}),
		MakeParticleModule(Kind::Turn)};
	emitter.Update = {MakeParticleModule(Kind::Force), MakeParticleModule(Kind::Drag),
		MakeParticleModule(Kind::Color, ColorModule{ParticleColor::Along({{0, vec4(1)}, {1, vec4(1, 0.2f, 0, 0)}})})};
	const Entity source = stage.Put("Particles", vec3(0, 1, 0));
	const auto measure = [&](const char* name)
	{
		const std::string file = std::format("{}.particles", name);
		const ParticleEffect effect{.Emitters = {emitter}};
		REQUIRE(MakeParticleEffectImporter().WriteContent(stage.Assets.Folder() / file, &effect).IsOk());
		stage.Assets.Refresh();
		stage.Scene->Add<ParticleSource>(source, {.Effect = stage.Id(file), .Start = 4});
		Measure(stage, name, {1920, 1080});
		std::cout << "  " << stage.Renderer->Statistics().Particles << " particles\n";
		stage.Scene->Remove<ParticleSource>(source);
	};
	measure("Sorted");
	emitter.Look.Blend = ParticleBlend::Added;
	measure("Unsorted");
	emitter.Update.push_back(MakeParticleModule(Kind::Noise));
	emitter.Update.push_back(MakeParticleModule(Kind::Collide));
	emitter.Look.SoftDistance = 0.2f;
	measure("With turbulence, collision and soft edges");
	emitter.Look = {.Kind = ParticleDrawKind::Mesh, .Mesh = BuiltInMesh("Cube")};
	measure("Cubes with shadows");
}

TEST_CASE("How long terrain takes" * doctest::skip())
{
	Stage stage({"Showcase"}, false);
	MESSAGE(stage.Card->Adapter().Name);
	const auto hill = [](ivec2 corner, float)
	{
		const vec2 at = vec2(corner) * 0.004f;
		return 60 * std::sin(at.x) * std::cos(at.y * 1.3f) + 9 * std::sin(at.x * 7 + at.y * 5) +
			   0.4f * std::sin(at.x * 90) * std::sin(at.y * 80);
	};
	Terrain& terrain = stage.Scene->Add<Terrain>(stage.Put("Terrain", vec3(0)));
	const Material stones{.ColorTexture = stage.Id("Showcase/TileColor.png"),
		.MetalRoughTexture = stage.Id("Showcase/TileOrm.png"),
		.NormalTexture = stage.Id("Showcase/TileNormal.png"),
		.OcclusionTexture = stage.Id("Showcase/TileOrm.png")};
	const char* const names[] = {"One", "Two", "Three", "Four"};
	for (int i = 0; TerrainLayer* const layer : {&terrain.Layer1, &terrain.Layer2, &terrain.Layer3, &terrain.Layer4})
		layer->Material = stage.Add(names[i++], stones);
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-35, 40, 0)), {.Intensity = 3});
	stage.SetSky({.Color = {0.32f, 0.45f, 0.7f}});
	stage.Look({0, 25, 0}, {100, 0, -100}, 60);
	const auto timed = [&](const char* what)
	{
		const auto begin = std::chrono::steady_clock::now();
		stage.Picture({1920, 1080});
		std::cout << std::format("  {}: {:.1f} ms\n", what,
			std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - begin).count());
	};
	for (const int blocks : {4, 32})
	{
		const Ground flat{ivec2(blocks)};
		terrain.Dug = std::make_shared<const Ground>(flat.WithHeights({0, 0}, flat.Cells(), hill)
				.WithShares({0, 0}, flat.Cells(),
					[](ivec2 cell, LayerShares)
					{
						return MixLayer(
							MixLayer(MixLayer({255, 0, 0, 0}, 1, 0.5f), 2, static_cast<float>(cell.x % 100) / 200), 3,
							static_cast<float>(cell.y % 100) / 200);
					}));
		timed("the first picture and reading it back");
		timed("the next one");
		for (const int reach : {10, 200})
		{
			const ivec2 middle = flat.Cells() / 2;
			terrain.Dug = std::make_shared<const Ground>(terrain.Dug->WithHeights(
				middle - reach, middle + reach, [](ivec2, float height) { return height + 1; }));
			timed(reach == 10 ? "with a stroke of 10 m" : "with a stroke of 200 m");
		}
		Measure(stage, blocks == 4 ? "512 x 512 cells" : "4096 x 4096 cells", {1920, 1080});
		std::cout << "  " << stage.Renderer->Statistics().TerrainPatches << " squares\n";
	}
}

TEST_CASE("How long light that bounces off terrain takes" * doctest::skip())
{
	Stage stage({"Showcase"}, false);
	MESSAGE(stage.Card->Adapter().Name);
	const auto hill = [](ivec2 corner, float)
	{
		const vec2 at = vec2(corner - 2048) * 0.004f;
		return 60 * std::sin(at.x) * std::sin(at.y * 1.3f) + 0.4f * std::sin(at.x * 90) * std::sin(at.y * 80);
	};
	stage.PutModel("Showcase/Showcase.gltf");
	Terrain& terrain = stage.Scene->Add<Terrain>(stage.Put("Terrain", vec3(0, -0.5f, 0)));
	const Ground flat(ivec2(32));
	const auto hills = std::make_shared<const Ground>(flat.WithHeights({0, 0}, flat.Cells(), hill));
	terrain.Dug = hills;
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-35, 40, 0)), {.Intensity = 3});
	stage.SetSky({.Color = {0.32f, 0.45f, 0.7f}});
	stage.Look({0, 6, 14}, {0, 0, 0}, 60);
	const uvec2 size(1920, 1080);
	Measure(stage, "4096 x 4096 cells, without a box", size);
	const Entity box = stage.Put("Bounces", vec3(0, 3, 0));
	stage.Scene->Add<GlobalIllumination>(box, {.Size = vec3(24, 8, 24)});
	const auto begin = std::chrono::steady_clock::now();
	stage.Picture({64, 64});
	std::cout << std::format("  the first picture with a box: {:.1f} ms\n",
		std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - begin).count());
	Measure(stage, "In a box of 24 m, at rest", size);
	for (const int reach : {2, 50})
		Measure(stage, std::format("While somebody digs, {} m across", reach * 2).c_str(), size,
			[&](int i)
			{
				const ivec2 at =
					ivec2(2048) + ivec2(vec2(std::cos(float(i) * 0.05f), std::sin(float(i) * 0.05f)) * 8.0f);
				terrain.Dug = std::make_shared<const Ground>(terrain.Dug->WithHeights(at - reach, at + reach,
					[&](ivec2, float height) { return height + (i % 100 < 50 ? 0.01f : -0.01f); }));
			});
	terrain.Dug = hills;
	stage.Scene->TryGet<GlobalIllumination>(box)->Size = vec3(4096, 150, 4096);
	Measure(stage, "In a box over all of it, at rest", size);
}

TEST_SUITE_END();
