#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/File.h"
#include "Engine/Particles/ParticleModules.h"
#include "Engine/Render/GlobalIllumination.h"
#include "Engine/Render/LightBaker.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/Render/TerrainRays.h"
#include "Engine/Terrain/GroundMesh.h"
#include "Engine/Terrain/Terrain.h"
#include "Render/PathTracer.h"
#include "Render/ReferenceImage.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

using namespace Engine;
using namespace Tests;

TEST_SUITE_BEGIN("GlobalIllumination");

namespace
{

// Light that follows what happens needs a card that traces rays. The others show what was baked.
bool CanFollow(const Stage& stage)
{
	if (!stage.Card->Adapter().RayTracing)
		MESSAGE("not tried: this card traces no rays");
	return stage.Card->Adapter().RayTracing;
}

PostEffects Plain() // Only what a surface sends back.
{
	PostEffects effects;
	effects.Tone = Tonemapper::None;
	effects.Bloom = 0;
	effects.Occlusion = 0;
	effects.AntiAliasing = false;
	return effects;
}

vec3 LightAt(const Image& image, uint32_t x, uint32_t y)
{
	vec3 light;
	for (int channel = 0; channel < 3; channel++)
	{
		const float value = static_cast<float>(image.At(x, y)[channel]) / 255;
		light[channel] = value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
	}
	return light;
}

// Builds what the path tracer looks at out of the engine's own things.
void Build(Stage& stage, const TracedRoom& room)
{
	stage.Scene->Add<PostEffects>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = room.Sky});
	int number = 0;
	for (const TracedBox& box : room.Boxes)
		stage.Put(std::format("Box{}", number++).c_str(), "Cube",
			{.Color = vec4(box.Color, 1), .Roughness = 1, .Emission = box.Emission}, (box.Min + box.Max) * 0.5f,
			vec3(0), box.Max - box.Min);
	for (const TracedLamp& lamp : room.Lamps)
		stage.Scene->Add<PointLight>(stage.Put("Lamp", lamp.Position),
			{.Color = lamp.Color, .Intensity = 1, .Range = 1000, .CastsShadows = true, .ShadowSoftness = 0.01f});
	if (room.Sun != vec3(0))
	{
		const Entity sun = stage.Put("Sun", vec3(0));
		stage.Scene->TryGet<Transform>(sun)->Rotation = LookRotation(-room.ToSun);
		stage.Scene->Add<DirectionalLight>(sun, {.Color = room.Sun, .Intensity = 1, .CastsShadows = true});
	}
}

Entity AddLight(Stage& stage, vec3 center, vec3 size, float spacing = 1)
{
	const Entity entity = stage.Put("Light that bounces", center);
	stage.Scene->Add<GlobalIllumination>(entity, {.Size = size, .Spacing = spacing});
	return entity;
}

// Four metres wide and deep and three high, with walls 20 cm thick, one red and one green, and a box on the floor.
TracedRoom ColouredRoom()
{
	const vec3 white(0.75f), red(0.75f, 0.06f, 0.05f), green(0.08f, 0.55f, 0.08f);
	TracedRoom room;
	room.Boxes = {
		{vec3(-2.2f, -0.2f, -2.2f), vec3(2.2f, 0, 2.2f), white},
		{vec3(-2.2f, 3, -2.2f), vec3(2.2f, 3.2f, 2.2f), white},
		{vec3(-2.2f, 0, -2.2f), vec3(-2, 3, 2.2f), red},
		{vec3(2, 0, -2.2f), vec3(2.2f, 3, 2.2f), green},
		{vec3(-2, 0, -2.2f), vec3(2, 3, -2), white},
		{vec3(-2, 0, 2), vec3(2, 3, 2.2f), white},
		{vec3(0.4f, 0, -1.2f), vec3(1.3f, 1.2f, -0.3f), white},
	};
	room.Lamps = {{vec3(-0.3f, 2.3f, -0.2f), vec3(2)}};
	return room;
}

float Brightest(const Image& image)
{
	float brightest = 0;
	for (uint32_t y = 0; y < image.Height; y++)
		for (uint32_t x = 0; x < image.Width; x++)
			for (int channel = 0; channel < 3; channel++)
				brightest = std::max(brightest, LightAt(image, x, y)[channel]);
	return brightest;
}

float Average(const Image& image)
{
	double sum = 0;
	for (uint32_t y = 0; y < image.Height; y++)
		for (uint32_t x = 0; x < image.Width; x++)
			sum += LightAt(image, x, y).y;
	return static_cast<float>(sum / (double(image.Width) * image.Height));
}

// On average, as a share of how bright the second one is.
float Difference(const Image& one, const Image& other)
{
	double sum = 0, all = 0;
	for (uint32_t y = 0; y < one.Height; y++)
		for (uint32_t x = 0; x < one.Width; x++)
			for (int channel = 0; channel < 3; channel++)
			{
				sum += std::abs(LightAt(one, x, y)[channel] - LightAt(other, x, y)[channel]);
				all += LightAt(other, x, y)[channel];
			}
	return static_cast<float>(sum / all);
}

// A view that sees one picture after the other, as in a game, and no single one that has to be right at once.
class Player
{
public:
	Player(Stage& stage, uvec2 size)
		: m_Stage(stage),
		  m_Size(size),
		  m_Buffers(stage.Renderer->MakeBuffers())
	{
		nvrhi::IDevice* device = stage.Card->Nvrhi();
		m_Picture = device->createTexture(nvrhi::TextureDesc()
				.setWidth(size.x)
				.setHeight(size.y)
				.setFormat(nvrhi::Format::RGBA8_UNORM)
				.setIsRenderTarget(true)
				.enableAutomaticStateTracking(nvrhi::ResourceStates::RenderTarget));
		m_Target = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(m_Picture));
	}

	void Play(int pictures, float seconds = 1.0f / 60)
	{
		nvrhi::IDevice* device = m_Stage.Card->Nvrhi();
		for (int i = 0; i < pictures; i++)
		{
			const nvrhi::CommandListHandle commands = device->createCommandList();
			commands->open();
			m_Stage.Renderer->Render(commands, m_Target, GatherScene(*m_Stage.Scene, m_Stage.Renderer->Animations()),
				{.Eye = m_Stage.Eye, .Seconds = seconds, .Dither = false}, *m_Buffers);
			commands->close();
			device->executeCommandList(commands);
			device->waitForIdle();
			device->runGarbageCollection();
		}
	}

	Image Look() const
	{
		Result<Image> image = m_Stage.Card->ReadBack(m_Picture);
		REQUIRE_MESSAGE(image.IsOk(), image.GetError().Describe());
		return image.Take();
	}

private:
	Stage& m_Stage;
	uvec2 m_Size;
	std::shared_ptr<ViewBuffers> m_Buffers;
	nvrhi::TextureHandle m_Picture;
	nvrhi::FramebufferHandle m_Target;
};

struct Agreement
{
	double Average = 0; // How far the light that bounced is off, as a share of what there is on average.
	double Worst = 0;
	double Lean = 0; // How much more of it there is altogether than there should be.
};

Agreement CompareWithPaths(Stage& stage, const TracedRoom& room, uvec2 size, uint32_t step, uint32_t paths)
{
	const Image with = stage.Picture(size);
	Entity entity = Entity::None;
	stage.Scene->Each<GlobalIllumination>([&](Entity one, GlobalIllumination&) { entity = one; });
	const GlobalIllumination light = *stage.Scene->TryGet<GlobalIllumination>(entity);
	stage.Scene->Remove<GlobalIllumination>(entity);
	const Image without = stage.Picture(size);
	stage.Scene->Add<GlobalIllumination>(entity, light);

	std::vector<vec3> directions;
	std::vector<uvec2> pixels;
	const float height = std::tan(glm::radians(stage.Eye.Lens.FieldOfView) * 0.5f);
	const float width = height * static_cast<float>(size.x) / static_cast<float>(size.y);
	for (uint32_t y = step / 2; y < size.y; y += step)
		for (uint32_t x = step / 2; x < size.x; x += step)
		{
			const vec2 at = (vec2(x, y) + 0.5f) / vec2(size) * 2.0f - 1.0f;
			directions.push_back(stage.Eye.Rotation * glm::normalize(vec3(at.x * width, -at.y * height, -1)));
			pixels.push_back({x, y});
		}
	const std::vector<TracedLight> traced = TracePaths(room, stage.Eye.Position, directions, paths);
	double sum = 0, off = 0, worst = 0, more = 0;
	for (size_t i = 0; i < pixels.size(); i++)
	{
		// Without probes everything gets the whole light of the sky, so that is taken away too.
		const vec3 drawn = LightAt(with, pixels[i].x, pixels[i].y),
				   straight = LightAt(without, pixels[i].x, pixels[i].y);
		if (std::max({drawn.x, drawn.y, drawn.z}) >= 1)
			continue; // Brighter than a picture can be.
		const vec3 bounced = room.Sky == vec3(0) ? drawn - straight : drawn - traced[i].Straight;
		for (int channel = 0; channel < 3; channel++)
		{
			const double difference = double(bounced[channel]) - double(traced[i].Bounced[channel]);
			sum += traced[i].Bounced[channel];
			more += difference;
			off += std::abs(difference);
			worst = std::max(worst, std::abs(difference));
		}
	}
	const double average = sum / double(pixels.size() * 3);
	return {off / sum, worst / average, more / sum};
}

std::string Describe(const Agreement& agreement)
{
	return std::format("off by {:.1f} % on average, {:.1f} % at worst, {:+.1f} % altogether", agreement.Average * 100,
		agreement.Worst * 100, agreement.Lean * 100);
}

// A material that the stage has put into the folder gets another colour.
void Paint(Stage& stage, const char* name, vec4 color)
{
	const AssetId id = stage.Scene->TryGet<MeshRenderer>(stage.Find(name))->Materials[0];
	AnyValue values = stage.Assets.ReadValues(id).Take();
	static_cast<Material*>(values.Data())->Color = color;
	REQUIRE(stage.Assets.WriteValues(id, values).IsOk());
}

// The light of all boxes from nothing, as if the scene had never been seen before.
Image Anew(Stage& stage, uvec2 size)
{
	std::vector<std::pair<Entity, GlobalIllumination>> boxes;
	stage.Scene->Each<GlobalIllumination>(
		[&](Entity entity, const GlobalIllumination& box) { boxes.push_back({entity, box}); });
	for (const auto& [entity, box] : boxes)
		stage.Scene->TryGet<GlobalIllumination>(entity)->Size *= 0.5f;
	stage.Picture(size);
	for (const auto& [entity, box] : boxes)
		*stage.Scene->TryGet<GlobalIllumination>(entity) = box;
	return stage.Picture(size);
}

} // namespace

TEST_CASE("A room with coloured walls agrees with paths of light that were followed one by one")
{
	Stage stage;
	if (!CanFollow(stage))
		return;
	const TracedRoom room = ColouredRoom();
	Build(stage, room);
	AddLight(stage, vec3(0, 1.5f, 0), vec3(4.4f, 3.4f, 4.4f));
	stage.Look(vec3(0, 1.6f, 1.9f), vec3(0, 1.3f, -2), 75);
	const Agreement agreement = CompareWithPaths(stage, room, {320, 200}, 20, 1000);
	MESSAGE(Describe(agreement));
	CHECK_LT(agreement.Average, 0.1);
	CHECK_EQ(stage.Errors(), 0);
	CHECK_EQ(CheckAgainstReference("ColouredRoom", stage.Picture()), "");

	// However the probes stand: in a box that is turned against the room, and higher along one side than along another.
	const Entity light = stage.Find("Light that bounces");
	stage.Scene->TryGet<Transform>(light)->Rotation = FromEulerDegrees({10, 30, 5});
	stage.Scene->TryGet<GlobalIllumination>(light)->Size = vec3(7.4f, 5, 7.4f);
	const Agreement turned = CompareWithPaths(stage, room, {320, 200}, 20, 1000);
	MESSAGE("turned: " << Describe(turned));
	CHECK_LT(turned.Average, 0.12);

	// And of twice the brightness there is twice as much, on top of what comes straight from the lamp.
	GlobalIllumination& box = *stage.Scene->TryGet<GlobalIllumination>(light);
	const float once = Average(stage.Picture({160, 100}));
	box.Intensity = 0;
	const float none = Average(stage.Picture({160, 100}));
	box.Intensity = 0.5f;
	CHECK_EQ(Average(stage.Picture({160, 100})) - none, doctest::Approx((once - none) / 2).epsilon(0.02));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Sky and sun come into a room through its window, and only there")
{
	Stage stage;
	if (!CanFollow(stage))
		return;
	TracedRoom room = ColouredRoom();
	room.Lamps.clear();
	TracedBox& wall = room.Boxes[3]; // The green one, with a hole in it.
	const vec3 green = wall.Color;
	wall = {vec3(2, 0, -2.2f), vec3(2.2f, 0.8f, 2.2f), green};
	room.Boxes.push_back({vec3(2, 2.2f, -2.2f), vec3(2.2f, 3, 2.2f), green});
	room.Boxes.push_back({vec3(2, 0.8f, -2.2f), vec3(2.2f, 2.2f, -0.8f), green});
	room.Boxes.push_back({vec3(2, 0.8f, 0.8f), vec3(2.2f, 2.2f, 2.2f), green});
	room.Sky = vec3(0.5f, 0.7f, 1);
	room.Sun = vec3(4, 3.5f, 3);
	room.ToSun = glm::normalize(vec3(1, 0.7f, 0.1f));
	Build(stage, room);
	AddLight(stage, vec3(0, 1.5f, 0), vec3(4.4f, 3.4f, 4.4f), 0.5f);
	stage.Look(vec3(0, 1.6f, 1.9f), vec3(-0.6f, 1.3f, -2), 75);
	const Agreement agreement = CompareWithPaths(stage, room, {320, 200}, 20, 2000);
	MESSAGE(Describe(agreement));
	CHECK_LT(agreement.Average, 0.15);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Light goes on bouncing between walls that glow as long as it does in reality")
{
	// All walls are alike, so each place sees the same everywhere: what glows, and the share that comes back of that
	// sum.
	Stage stage;
	if (!CanFollow(stage))
		return;
	TracedRoom room = ColouredRoom();
	room.Lamps.clear();
	room.Boxes.pop_back();
	for (TracedBox& box : room.Boxes)
	{
		box.Color = vec3(0.5f);
		box.Emission = vec3(0.2f);
	}
	Build(stage, room);
	AddLight(stage, vec3(0, 1.5f, 0), vec3(4.4f, 3.4f, 4.4f));
	stage.Look(vec3(0, 1.6f, 1.9f), vec3(0, 1.3f, -2), 75);
	const Agreement agreement = CompareWithPaths(stage, room, {320, 200}, 20, 200);
	MESSAGE(Describe(agreement));
	CHECK_LT(agreement.Average, 0.05);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Characters, glass, sprites and particles receive the light that bounces as walls do")
{
	// In a room whose walls all glow alike there is the same light everywhere and from everywhere: what glows, and the
	// half of that sum which each wall sends back. So whatever is grey sends back a half of it, turned to any side.
	Stage stage({"Mannequin"});
	if (!CanFollow(stage))
		return;
	const vec3 glow(0.3f, 0.15f, 0.08f), sentBack = glow * 2.0f * 0.5f;
	TracedRoom room = ColouredRoom();
	room.Lamps.clear();
	room.Boxes.pop_back();
	for (TracedBox& box : room.Boxes)
	{
		box.Color = vec3(0.5f);
		box.Emission = glow;
	}
	Build(stage, room);
	const Entity light = AddLight(stage, vec3(0, 1.5f, 0), vec3(4.4f, 3.4f, 4.4f));

	const Material grey{.Color = vec4(0.5f, 0.5f, 0.5f, 1), .Roughness = 1};
	Material glass = grey;
	glass.Mode = MaterialMode::Transparent;
	const vec3 character(-1.1f, 1.2f, -1), ball(-0.4f, 1.5f, -0.5f), pane(0, 1.5f, -0.5f), sprite(0.4f, 1.5f, -0.5f),
		particle(0.8f, 1.5f, -0.5f);
	const Entity figure = stage.PutModel("Mannequin/Mannequin.glb");
	stage.Scene->TryGet<Transform>(figure)->Position = vec3(character.x, 0, character.z);
	for (const Entity part : stage.Scene->ChildrenOf(figure))
		if (MeshRenderer* renderer = stage.Scene->TryGet<MeshRenderer>(part))
			renderer->Materials.assign(8, stage.Add("Skin", grey));
	stage.Put("Ball", "Sphere", grey, ball, vec3(0), vec3(0.25f));
	stage.Put("Pane", "Cube", glass, pane, vec3(0), vec3(0.25f, 0.25f, 0.02f));
	stage.Scene->Add<SpriteRenderer>(
		stage.Put("Sprite", sprite), {.Color = grey.Color, .Size = vec2(0.25f), .IsLit = true});

	ParticleEmitter emitter;
	emitter.Rate = ParticleNumber::Always(0);
	emitter.Bursts = {{.Count = 1}};
	emitter.Loops = false;
	emitter.Look.IsLit = true;
	emitter.Start = {MakeParticleModule(ParticleModuleKind::Life, LifeModule{ParticleNumber::Always(100)}),
		MakeParticleModule(ParticleModuleKind::Size, SizeModule{ParticleNumber::Always(0.25f)}),
		MakeParticleModule(ParticleModuleKind::Color, ColorModule{ParticleColor::Always(grey.Color)})};
	const ParticleEffect effect{.Emitters = {emitter}};
	REQUIRE(MakeParticleEffectImporter().WriteContent(stage.Assets.Folder() / "One.particles", &effect).IsOk());
	REQUIRE(stage.Assets.Refresh().empty());
	stage.Scene->Add<ParticleSource>(stage.Put("Particle", particle), {.Effect = stage.Id("One.particles")});

	stage.Look(vec3(0, 1.5f, 1.9f), vec3(0, 1.4f, -2), 60);
	const uvec2 size(480, 360);
	const auto lightOf = [&](const Image& image, vec3 place)
	{
		const vec3 seen = glm::inverse(stage.Eye.Rotation) * (place - stage.Eye.Position);
		const float scale = float(size.y) / 2 / (-seen.z * std::tan(glm::radians(stage.Eye.Lens.FieldOfView) / 2));
		return LightAt(
			image, uint32_t(float(size.x) / 2 + seen.x * scale), uint32_t(float(size.y) / 2 - seen.y * scale));
	};
	const std::pair<const char*, vec3> things[] = {
		{"character", character}, {"ball", ball}, {"glass", pane}, {"sprite", sprite}, {"particle", particle}};
	const Image with = stage.Picture(size);
	CHECK_EQ(stage.Renderer->Statistics().Skinned, 1);
	stage.Scene->Remove<GlobalIllumination>(light);
	const Image without = stage.Picture(size);
	for (const auto& [name, place] : things)
	{
		const vec3 is = lightOf(with, place), dark = lightOf(without, place);
		const float shinesThrough = place == particle ? 0.005f : 0; // It is a soft dot before a wall that glows.
		MESSAGE(std::format("{}: {:.3f}, {:.3f}, {:.3f}", name, is.x, is.y, is.z));
		for (int channel = 0; channel < 3; channel++)
		{
			CHECK_MESSAGE(is[channel] == doctest::Approx(sentBack[channel]).epsilon(0.1), name);
			CHECK_MESSAGE(dark[channel] <= shinesThrough, name);
		}
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Light bounces the same by night as under a sun, once the exposure is right for it")
{
	Stage stage;
	if (!CanFollow(stage))
		return;
	Build(stage, ColouredRoom());
	AddLight(stage, vec3(0, 1.5f, 0), vec3(4.4f, 3.4f, 4.4f));
	stage.Look(vec3(0, 1.6f, 1.9f), vec3(0, 1.3f, -2), 75);
	PointLight& lamp = *stage.Scene->TryGet<PointLight>(stage.Find("Lamp"));
	PostEffects& effects = *stage.Scene->TryGet<PostEffects>(stage.Find("Effects"));
	const Image before = stage.Picture({160, 100});
	const float intensity = lamp.Intensity;
	for (const float stops : {-15.0f, 16.0f}) // Some thousandths of a lux, and some hundred thousand.
	{
		CAPTURE(stops);
		lamp.Intensity = intensity * std::exp2(stops);
		effects.Exposure = -stops;
		CHECK_LT(Difference(stage.Picture({160, 100}), before), 0.01f);
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("In a closed white room light comes to rest only when all of it is there")
{
	Stage stage;
	if (!CanFollow(stage))
		return;
	TracedRoom room = ColouredRoom();
	for (TracedBox& box : room.Boxes)
		box.Color = vec3(1);
	room.Lamps[0].Color = vec3(0.05f);
	Build(stage, room);
	AddLight(stage, vec3(0, 1.5f, 0), vec3(4.4f, 3.4f, 4.4f));
	stage.Look(vec3(0, 1.6f, 1.9f), vec3(0, 1.3f, -2), 75);
	const Image atOnce = stage.Picture({160, 100});
	CHECK_LT(Brightest(atOnce), 1);
	PointLight& lamp = *stage.Scene->TryGet<PointLight>(stage.Find("Lamp"));
	Player player(stage, {160, 100});
	lamp.Intensity = 0;
	player.Play(200);
	const float dark = Average(player.Look());
	lamp.Intensity = 1;
	player.Play(200); // Until it rests.
	CHECK_EQ(stage.Renderer->Statistics().ProbeRays, 0);
	const float once = Average(player.Look());
	for (int i = 0; i < 4; i++) // It would go on getting brighter if there were still something missing.
	{
		lamp.Range += 1;
		player.Play(200);
	}
	const float finally = Average(player.Look());
	CHECK_GT(finally, dark * 1.2f);
	CHECK_EQ(once, doctest::Approx(finally).epsilon(0.03));
	CHECK_EQ(Average(atOnce), doctest::Approx(finally).epsilon(0.03));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("No light leaks through a wall that is 20 cm thick")
{
	// A closed room in the brightest sun, and beside it another one with a lamp in it, turned and moved in all ways
	// against the probes. Whatever is seen in the dark one has come through a wall.
	for (const float degrees : {0.0f, 30.0f, 45.0f})
		for (const float moved : {0.0f, 0.23f, 0.5f, 0.71f})
		{
			CAPTURE(degrees);
			CAPTURE(moved);
			Stage stage;
			if (!CanFollow(stage))
				return;
			TracedRoom room;
			const vec3 white(0.9f);
			room.Boxes = {
				{vec3(-2.2f, -0.2f, -2.2f), vec3(6.4f, 0, 2.2f), white},
				{vec3(-2.2f, 3, -2.2f), vec3(6.4f, 3.2f, 2.2f), white},
				{vec3(-2.2f, 0, -2.2f), vec3(-2, 3, 2.2f), white},
				{vec3(2, 0, -2), vec3(2.2f, 3, 2), white},
				{vec3(6.2f, 0, -2.2f), vec3(6.4f, 3, 2.2f), white},
				{vec3(-2, 0, -2.2f), vec3(6.2f, 3, -2), white},
				{vec3(-2, 0, 2), vec3(6.2f, 3, 2.2f), white},
			};
			room.Lamps = {{vec3(4.2f, 1.5f, 0), vec3(1000)}};
			room.Sky = vec3(100);
			room.Sun = vec3(1000);
			room.ToSun = glm::normalize(vec3(-0.6f, 1, 0.4f));
			Build(stage, room);
			const Entity light = AddLight(stage, vec3(2 + moved, 1.5f + moved * 0.6f, moved * 0.8f), vec3(13, 9, 11));
			stage.Scene->TryGet<Transform>(light)->Rotation = FromEulerDegrees({0, degrees, degrees * 0.5f});
			stage.Look(vec3(-1.5f, 1.6f, 1.5f), vec3(2, 1.4f, -2), 90);
			CHECK_EQ(Brightest(stage.Picture({160, 100})), 0);
			stage.Look(vec3(1.5f, 0.4f, -1.5f), vec3(-2, 1.8f, 2), 90);
			CHECK_EQ(Brightest(stage.Picture({160, 100})), 0);
			CHECK_EQ(stage.Errors(), 0);
			// And that it is dark there is not because nothing is computed at all.
			stage.Look(vec3(3, 1.6f, 1.5f), vec3(6, 1.4f, -2), 90);
			CHECK_GT(Average(stage.Picture({160, 100})), 0.9f);
		}
}

TEST_CASE("Light that bounces has followed a lamp within half a second")
{
	Stage stage;
	if (!CanFollow(stage))
		return;
	Build(stage, ColouredRoom());
	AddLight(stage, vec3(0, 1.5f, 0), vec3(4.4f, 3.4f, 4.4f));
	stage.Look(vec3(0, 1.6f, 1.9f), vec3(0, 1.3f, -2), 75);
	Transform& lamp = *stage.Scene->TryGet<Transform>(stage.Find("Lamp"));
	lamp.Position = vec3(-1.4f, 0.6f, -1);
	Player player(stage, {160, 100});
	player.Play(60);
	const Image before = player.Look();
	CHECK_LT(Difference(before, stage.Picture({160, 100})), 0.02f);

	lamp.Position = vec3(1.5f, 2.4f, 1);
	const Image right = stage.Picture({160, 100});
	CHECK_GT(Difference(before, right), 0.2f); // Else there would be nothing to follow.
	lamp.Position = vec3(-1.4f, 0.6f, -1);
	player.Play(60);
	lamp.Position = vec3(1.5f, 2.4f, 1);
	player.Play(30);
	CHECK_LT(Difference(player.Look(), right), 0.03f);

	// Then the light comes to rest, and costs nothing more.
	player.Play(200);
	CHECK_EQ(stage.Renderer->Statistics().ProbeRays, 0);
	CHECK_FALSE(stage.Renderer->Statistics().HasMotion);
	CHECK_LT(Difference(player.Look(), right), 0.02f);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Light finds its way through a door as soon as it opens, and stays out once it is shut")
{
	Stage stage;
	if (!CanFollow(stage))
		return;
	TracedRoom room = ColouredRoom();
	room.Boxes.pop_back();
	room.Boxes.push_back({vec3(-0.1f, 0, -2), vec3(0.1f, 3, 2), vec3(0.75f)});
	room.Lamps[0].Position = vec3(-1, 1.6f, 0);
	Build(stage, room);
	AddLight(stage, vec3(0, 1.5f, 0), vec3(4.4f, 3.4f, 4.4f), 0.5f);
	stage.Look(vec3(0.4f, 1.6f, 1.8f), vec3(2, 1.3f, -2), 75);
	const Image shut = stage.Picture({160, 100});
	CHECK_EQ(Brightest(shut), 0);
	Transform& door = *stage.Scene->TryGet<Transform>(stage.Find("Box6"));
	const vec3 place = door.Position;
	door.Position.y = 2.9f; // Up through the ceiling, but for a rest.
	const Image open = stage.Picture({160, 100});
	CHECK_GT(Average(open), 0.02f);
	CHECK_EQ(Compare(open, Anew(stage, {160, 100}), 0).Greatest, 0);

	door.Position = place;
	Player player(stage, {160, 100});
	player.Play(60);
	door.Position.y = 2.9f;
	player.Play(30);
	CHECK_LT(Difference(player.Look(), open), 0.05f);
	door.Position = place;
	player.Play(30);
	CHECK_LT(Average(player.Look()), 0.01f * Average(open));
	// What was moved to and fro leaves nothing behind.
	CHECK_EQ(Compare(stage.Picture({160, 100}), shut, 0).Greatest, 0);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Light of lamps does not come through what has two sides, whichever of them faces the lamp")
{
	Stage stage;
	if (!CanFollow(stage))
		return;
	Build(stage, ColouredRoom());
	stage.Scene->TryGet<Transform>(stage.Find("Lamp"))->Position = vec3(-1.6f, 1.5f, 0);
	stage.Scene->Destroy(stage.Find("Box6"));
	AddLight(stage, vec3(0, 1.5f, 0), vec3(4.4f, 3.4f, 4.4f), 0.5f);
	stage.Look(vec3(-0.6f, 1.6f, 1.9f), vec3(2, 1.3f, -1.5f), 75);
	const float without = Average(stage.Picture({160, 100}));
	for (const float degrees : {90.0f, -90.0f})
	{
		const std::string name = std::format("Curtain {}", degrees);
		const Entity curtain =
			stage.Put(name.c_str(), "Plane", {.IsTwoSided = true, .Color = vec4(0.5f, 0.5f, 0.5f, 1)},
				vec3(-1.05f, 1.5f, 0), vec3(0, 0, degrees), vec3(3.4f, 1, 4.4f));
		CHECK_LT(Average(stage.Picture({160, 100})), 0.05f * without);
		stage.Scene->Destroy(curtain);
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Another colour shows in the light that bounces, whatever was drawn in between")
{
	Stage stage;
	if (!CanFollow(stage))
		return;
	Build(stage, ColouredRoom());
	AddLight(stage, vec3(0, 1.5f, 0), vec3(4.4f, 3.4f, 4.4f));
	stage.Look(vec3(0, 1.6f, 1.9f), vec3(0, 1.3f, -2), 75);
	const uvec2 size(160, 100);
	const std::unique_ptr<World> copy = stage.Scene->Copy();
	const auto drawCopy = [&]
	{ return stage.Renderer->Picture(GatherScene(*copy, stage.Renderer->Animations()), stage.Eye, size).Take(); };
	const Image before = stage.Picture(size);
	CHECK_EQ(Compare(before, drawCopy(), 0).Greatest, 0);

	Paint(stage, "Box2", vec4(0.1f, 0.2f, 0.9f, 1));
	stage.Picture(size, RenderShow::Normals); // Hears of it first, and has no use for it.
	const Image after = stage.Picture(size);
	CHECK_GT(Difference(after, before), 0.05f);
	CHECK_EQ(Compare(after, drawCopy(), 0).Greatest, 0); // Another scene with the same material.
	CHECK_EQ(Compare(after, Anew(stage, size), 0).Greatest, 0);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Things without a place or a thickness are no trouble for light that bounces")
{
	Stage stage;
	if (!CanFollow(stage))
		return;
	Build(stage, ColouredRoom());
	const Entity light = AddLight(stage, vec3(0, 1.5f, 0), vec3(4.4f, 3.4f, 4.4f));
	stage.Look(vec3(0, 1.6f, 1.9f), vec3(0, 1.3f, -2), 75);
	const uvec2 size(160, 100);
	const Image before = stage.Picture(size);
	const float none = std::numeric_limits<float>::quiet_NaN(), endless = std::numeric_limits<float>::infinity();
	stage.Put("Flat", "Cube", {}, vec3(0, -3, 0), vec3(0), vec3(1, 0, 1));
	stage.Put("Nowhere", "Cube", {}, vec3(none));
	stage.Put("Far", "Cube", {}, vec3(endless, 0, 0));
	stage.Put("Large", "Cube", {}, vec3(0, -3, 0), vec3(0), vec3(1e30f));
	stage.Scene->Add<GlobalIllumination>(stage.Put("Box nowhere", vec3(0, none, 0)), {});
	stage.Scene->Add<GlobalIllumination>(stage.Put("Endless box", vec3(0), vec3(0), vec3(1e20f)), {});
	for (const vec3 place : {vec3(none), vec3(endless, 0, 0)})
		stage.Scene->Add<Terrain>(stage.Put("Ground without a place", place)).Dug =
			std::make_shared<const Ground>(ivec2(2));
	CHECK_LT(Difference(stage.Picture(size), before), 1e-3f);
	CHECK_EQ(stage.Renderer->Statistics().TerrainPiecesForRays, 0);
	CHECK_EQ(stage.Renderer->Statistics().ProbeVolumes, 1);
	stage.Scene->Destroy(light);
	stage.Picture(size);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("White things in white surroundings cannot be seen where light bounces either")
{
	// The sky must not count twice, neither in what falls on things nor in what they mirror.
	Stage stage;
	if (!CanFollow(stage))
		return;
	stage.SetSky({.Color = vec3(0.5f)});
	stage.Scene->Add<PostEffects>(stage.Scene->Create("Effects"), Plain());
	for (const float metalness : {0.0f, 1.0f})
		for (const float roughness : {0.1f, 0.5f, 1.0f})
		{
			const std::string name = std::format("Ball {} {}", metalness, roughness);
			stage.Put(name.c_str(), "Sphere", {.Color = vec4(1), .Metalness = metalness, .Roughness = roughness},
				vec3(roughness * 3 - 1.5f, metalness * 1.4f, 0));
		}
	AddLight(stage, vec3(0, 0.7f, 0), vec3(5, 4, 3));
	stage.Look(vec3(0, 0.7f, 5), vec3(0, 0.7f, 0));
	const Image image = stage.Picture({200, 120});
	for (uint32_t y = 0; y < image.Height; y++)
		for (uint32_t x = 0; x < image.Width; x++)
			REQUIRE_EQ(LightAt(image, x, y).y, doctest::Approx(0.5).epsilon(0.06));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("What stands at the side of a box and looks out of it is as bright as without the box")
{
	Stage stage;
	if (!CanFollow(stage))
		return;
	stage.Scene->Add<PostEffects>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = vec3(0.6f)});
	stage.Look(vec3(5, 4, 6), vec3(0), 40);
	// A room that is open in front and above, seen from outside, and a box that ends just where it does.
	const Material white{.Color = vec4(0.75f, 0.75f, 0.75f, 1), .Roughness = 1};
	stage.Put("Floor", "Cube", white, vec3(0, -1.1f, 0), vec3(0), vec3(4, 0.2f, 4));
	stage.Put("Left", "Cube", white, vec3(-1.9f, 0.1f, 0), vec3(0), vec3(0.2f, 2.2f, 4));
	stage.Put("Right", "Cube", white, vec3(1.9f, 0.1f, 0), vec3(0), vec3(0.2f, 2.2f, 4));
	const Image before = stage.Picture({320, 200});
	AddLight(stage, vec3(0, 0, 0), vec3(4, 2.4f, 4));
	const Image after = stage.Picture({320, 200});
	const auto lightOf = [&](const Image& image, vec3 place)
	{
		const vec3 seen = glm::inverse(stage.Eye.Rotation) * (place - stage.Eye.Position);
		const float scale = 100 / (-seen.z * std::tan(glm::radians(stage.Eye.Lens.FieldOfView) / 2));
		return LightAt(image, uint32_t(160 + seen.x * scale), uint32_t(100 - seen.y * scale)).y;
	};
	for (const vec3 place : {vec3(2, 0.2f, 0.5f), vec3(2, 0.2f, 1.7f), vec3(1.9f, 1.2f, 0), vec3(1.9f, 0.2f, 2),
			 vec3(-1.9f, 0.2f, 2), vec3(0, -1.1f, 2)})
		CHECK_MESSAGE(lightOf(after, place) == doctest::Approx(lightOf(before, place)).epsilon(0.03),
			std::format("at {}, {}, {}", place.x, place.y, place.z));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Where light bounces, too, a scene gives the same picture every time")
{
	Stage stage;
	if (!CanFollow(stage))
		return;
	Build(stage, ColouredRoom());
	const Entity light = AddLight(stage, vec3(0, 1.5f, 0), vec3(4.4f, 3.4f, 4.4f));
	stage.Look(vec3(0, 1.6f, 1.9f), vec3(0, 1.3f, -2), 75);
	const Image first = stage.Picture({160, 100});
	CHECK_EQ(Compare(first, stage.Picture({160, 100}), 0).Greatest, 0);
	Transform& lamp = *stage.Scene->TryGet<Transform>(stage.Find("Lamp"));
	const vec3 place = lamp.Position;
	lamp.Position = vec3(1, 1, 1);
	Player player(stage, {160, 100});
	player.Play(3);
	CHECK_GT(Compare(first, stage.Picture({160, 100}), 0).Greatest, 0);
	lamp.Position = place;
	CHECK_EQ(Compare(first, stage.Picture({160, 100}), 0).Greatest, 0);
	CHECK_EQ(stage.Renderer->Statistics().ProbeVolumes, 1);
	stage.Scene->Destroy(light);
	stage.Picture({160, 100});
	CHECK_EQ(stage.Renderer->Statistics().ProbeVolumes, 0);
	CHECK_EQ(stage.Errors(), 0);
}

namespace
{

AssetId Bake(Stage& stage, Entity entity, const std::string& name)
{
	Result<std::unique_ptr<LightBaker>> baker =
		LightBaker::Begin(*stage.Card, *stage.Renderer, *stage.Scene, stage.Scene->IdOf(entity));
	REQUIRE_MESSAGE(baker.IsOk(), baker.GetError().Describe());
	float share = 0;
	for (int steps = 0;; steps++)
	{
		REQUIRE_LT(steps, 100000);
		const Result<bool> isDone = (*baker)->Step();
		REQUIRE_MESSAGE(isDone.IsOk(), isDone.GetError().Describe());
		CHECK_GE((*baker)->Share(), share);
		share = (*baker)->Share();
		if (*isDone)
			break;
		stage.Card->Nvrhi()->waitForIdle();
	}
	CHECK_EQ(share, 1);
	const Result<void> written = WriteFile(stage.Assets.Folder() / name, WriteBakedLight((*baker)->Take()));
	REQUIRE_MESSAGE(written.IsOk(), written.GetError().Describe());
	CHECK(stage.Assets.Refresh().empty());
	return stage.Id(name);
}

} // namespace

TEST_CASE("Baked light looks as the live one does, also on a card that traces no rays")
{
	TemporaryFolder folder;
	Image live, baked;
	std::vector<std::byte> file;
	const auto look = [](Stage& stage) { stage.Look(vec3(0, 1.6f, 1.9f), vec3(0, 1.3f, -2), 75); };
	{
		Stage stage;
		if (!CanFollow(stage))
			return;
		Build(stage, ColouredRoom());
		const Entity entity = AddLight(stage, vec3(0, 1.5f, 0), vec3(4.4f, 3.4f, 4.4f));
		look(stage);
		live = stage.Picture({160, 100});
		GlobalIllumination& light = *stage.Scene->TryGet<GlobalIllumination>(entity);
		light.Baked = Bake(stage, entity, "Room.bakedlight");
		file = ReadFile(stage.Assets.Folder() / "Room.bakedlight").Take();
		CHECK_EQ(Compare(live, stage.Picture({160, 100}), 0).Greatest, 0); // It is still live.
		light.Mode = LightBounce::Baked;
		baked = stage.Picture({160, 100});
		CHECK_LT(Difference(baked, live), 0.02f);
		CHECK_EQ(stage.Renderer->Statistics().ProbeVolumes, 1);
		// Another size counts from the next time it is baked. Until then no light is lost to a fade that belongs to it.
		light.Fade = 6;
		CHECK_LT(Average(stage.Picture({160, 100})), 0.8f * Average(baked));
		const Image faded = stage.Picture({160, 100});
		light.Size = vec3(3.4f);
		CHECK_EQ(Compare(stage.Picture({160, 100}), faded, 0).Greatest, 0);
		light.Size = vec3(16.4f, 3.4f, 16.4f);
		CHECK_EQ(Compare(stage.Picture({160, 100}), baked, 0).Greatest, 0);
		light.Size = vec3(4.4f, 3.4f, 4.4f);
		light.Fade = 0;
		CHECK_EQ(stage.Renderer->Statistics().ProbeRays, 0);

		// The whole room somewhere else, and turned: the light goes along.
		const quat turn = FromEulerDegrees({20, 70, 10});
		const vec3 away(30, -5, 12);
		stage.Scene->Each<Transform>(
			[&](Entity, Transform& at)
			{
				at.Position = turn * at.Position + away;
				at.Rotation = turn * at.Rotation;
			});
		stage.Eye.Position = turn * stage.Eye.Position + away;
		stage.Eye.Rotation = turn * stage.Eye.Rotation;
		CHECK_LT(Difference(stage.Picture({160, 100}), baked), 0.02f);

		// It stays as it was baked, whatever happens in the room.
		stage.Scene->TryGet<PointLight>(stage.Find("Lamp"))->Intensity = 0;
		CHECK_GT(Average(stage.Picture({160, 100})), 0.1f * Average(live));
		light.Mode = LightBounce::Live;
		CHECK_EQ(Brightest(stage.Picture({160, 100})), 0);
		CHECK_EQ(stage.Errors(), 0);
	}

	Stage other({}, true, false);
	CHECK_FALSE(other.Renderer->CanTraceRays());
	Build(other, ColouredRoom());
	const Entity entity = AddLight(other, vec3(0, 1.5f, 0), vec3(4.4f, 3.4f, 4.4f));
	look(other);
	const Image without = other.Picture({160, 100});
	CHECK_EQ(other.Renderer->Statistics().ProbeVolumes, 0);
	CHECK_GT(Difference(without, live), 0.2f);
	REQUIRE(WriteFile(other.Assets.Folder() / "Room.bakedlight", file).IsOk());
	CHECK(other.Assets.Refresh().empty());
	other.Scene->TryGet<GlobalIllumination>(entity)->Baked = other.Id("Room.bakedlight");
	CHECK_EQ(Compare(other.Picture({160, 100}), baked, 0).Greatest, 0);

	const Result<std::unique_ptr<LightBaker>> baker =
		LightBaker::Begin(*other.Card, *other.Renderer, *other.Scene, other.Scene->IdOf(entity));
	REQUIRE_FALSE(baker.IsOk());
	CHECK_NE(baker.GetError().Message.find("with ray tracing"), std::string::npos);
	CHECK_EQ(other.Errors(), 0);
}

TEST_CASE("Light in a very large box is computed in several goes, and baked beside a box that is baked already")
{
	Stage stage;
	if (!CanFollow(stage))
		return;
	Build(stage, ColouredRoom());
	const Entity small = AddLight(stage, vec3(0, 1.5f, 0), vec3(4.4f, 3.4f, 4.4f));
	stage.Look(vec3(0, 1.6f, 1.9f), vec3(0, 1.3f, -2), 75);
	const Image live = stage.Picture({160, 100});
	GlobalIllumination& light = *stage.Scene->TryGet<GlobalIllumination>(small);
	light.Baked = Bake(stage, small, "Small.bakedlight");
	light.Mode = LightBounce::Baked;
	const Entity large = AddLight(stage, vec3(0, 1.5f, 0), vec3(30), 1.1f);
	const Image both = stage.Picture({160, 100});
	CHECK_FALSE(stage.Renderer->Statistics().HasUnsettledLight);
	CHECK_GT(stage.Renderer->Statistics().Probes, 10000); // More than one picture computes from nothing.
	CHECK_LT(Difference(both, live), 0.02f);              // The finer box has the say.
	// The large one by itself, which is a little coarser.
	stage.Scene->Remove<GlobalIllumination>(small);
	const Image alone = stage.Picture({160, 100});
	CHECK_FALSE(stage.Renderer->Statistics().HasUnsettledLight);
	CHECK_LT(Difference(alone, live), 0.12f);
	// In a game that begins it is there after a moment, too, though not all of it was computed at once.
	Player player(stage, {160, 100});
	stage.Scene->TryGet<GlobalIllumination>(large)->Size = vec3(29);
	player.Play(40);
	CHECK_LT(Difference(player.Look(), alone), 0.12f);
	stage.Scene->Add<GlobalIllumination>(
		small, {.Mode = LightBounce::Baked, .Size = vec3(4.4f, 3.4f, 4.4f), .Baked = stage.Id("Small.bakedlight")});
	stage.Scene->TryGet<GlobalIllumination>(large)->Size = vec3(8);
	const AssetId baked = Bake(stage, large, "Large.bakedlight");
	const Result<std::shared_ptr<const BakedLight>> read = stage.Assets.Load<BakedLight>(baked);
	REQUIRE(read.IsOk());
	CHECK_EQ((*read)->Count, uvec3(8));
	GlobalIllumination& around = *stage.Scene->TryGet<GlobalIllumination>(large);
	around.Baked = baked;
	around.Mode = LightBounce::Baked;
	CHECK_LT(Difference(stage.Picture({160, 100}), live), 0.02f);
	stage.Scene->Remove<GlobalIllumination>(small);
	CHECK_LT(Difference(stage.Picture({160, 100}), live), 0.12f);
	CHECK_EQ(stage.Renderer->Statistics().ProbeRays, 0);
	CHECK_EQ(stage.Errors(), 0);
}

namespace
{

// So fine that it can stand nearly as steep as a wall.
constexpr float s_FineCells = 0.025f;

Ground MakeFineGround(float (*height)(vec2 place))
{
	const Ground flat({2, 2});
	return flat.WithHeights(
		{0, 0}, flat.Cells(), [&](ivec2 corner, float) { return height(vec2(corner - flat.Origin()) * s_FineCells); });
}

// The room without its floor and the box on it. Both are one piece of ground instead.
Terrain& BuildOnGround(Stage& stage)
{
	TracedRoom room = ColouredRoom();
	room.Boxes.pop_back();
	room.Boxes.erase(room.Boxes.begin());
	Build(stage, room);
	Terrain& ground = stage.Scene->Add<Terrain>(stage.Put("Ground", vec3(0)));
	ground.Spacing = s_FineCells;
	ground.Layer1 = {.Color = vec3(0.75f), .Roughness = 1};
	ground.Dug = std::make_shared<const Ground>(MakeFineGround(
		[](vec2 at) { return at.x > 0.39f && at.x < 1.31f && at.y > -1.21f && at.y < -0.29f ? 1.2f : 0.0f; }));
	return ground;
}

} // namespace

TEST_CASE("Ground throws light back and stops it as walls do")
{
	Stage stage;
	if (!CanFollow(stage))
		return;
	BuildOnGround(stage);
	AddLight(stage, vec3(0, 1.5f, 0), vec3(4.4f, 3.4f, 4.4f));
	stage.Look(vec3(0, 1.6f, 1.9f), vec3(0, 1.3f, -2), 75);
	const Agreement agreement = CompareWithPaths(stage, ColouredRoom(), {320, 200}, 20, 1000);
	MESSAGE(Describe(agreement));
	CHECK_LT(agreement.Average, 0.1);

	// Stretched, mirrored and with its corner somewhere else it is the same ground.
	const Image before = stage.Picture({160, 100});
	Terrain& ground = *stage.Scene->TryGet<Terrain>(stage.Find("Ground"));
	Transform& place = *stage.Scene->TryGet<Transform>(stage.Find("Ground"));
	ground.Spacing *= 0.5f;
	place.Scale = {2, 1, 2};
	CHECK_LT(Difference(stage.Picture({160, 100}), before), 0.005f);
	ground.Spacing *= 2;
	place.Scale = {-1, 1, 1};
	const std::shared_ptr<const Ground> as = ground.Dug;
	ground.Dug = std::make_shared<const Ground>(as->WithHeights(
		{0, 0}, as->Cells(), [&](ivec2 corner, float) { return as->CornerAt({as->Cells().x - corner.x, corner.y}); }));
	CHECK_LT(Difference(stage.Picture({160, 100}), before), 0.01f);
	place.Scale = vec3(1);
	place.Position = vec3(-128, 0, -128) * s_FineCells;
	ground.Dug = std::make_shared<const Ground>(as->WithOrigin({0, 0}));
	CHECK_LT(Difference(stage.Picture({160, 100}), before), 0.005f);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("What is painted on ground colours the light that it throws back, as the same material on a mesh does")
{
	Stage stage({"Showcase"});
	if (!CanFollow(stage))
		return;
	TracedRoom room = ColouredRoom();
	room.Boxes.pop_back();
	room.Boxes.erase(room.Boxes.begin());
	for (TracedBox& box : room.Boxes)
		box.Color = vec3(0.75f);
	Build(stage, room);
	AddLight(stage, vec3(0, 1.5f, 0), vec3(4.4f, 3.4f, 4.4f));
	stage.Look(vec3(0, 1.2f, 1.9f), vec3(0, 2.4f, -2), 70);
	// Only the floor is lit, so all that is seen comes from there.
	stage.Scene->Destroy(stage.Find("Lamp"));
	stage.Scene->Add<SpotLight>(stage.Put("Torch", vec3(0, 2.6f, 0), vec3(-90, 0, 0)),
		{.Intensity = 20, .Range = 20, .OuterAngle = 35, .CastsShadows = true});
	Material tiles{.Color = {0.9f, 0.3f, 0.2f, 1}, .ColorTexture = stage.Id("Showcase/TileColor.png"), .Roughness = 1};
	const AssetId layer = stage.Add("Tiles", tiles);
	tiles.Tiling = {8, 8};
	const Entity plane = stage.Put("Floor", vec3(0), vec3(0), vec3(6.4f, 1, 6.4f));
	stage.Scene->Add<MeshRenderer>(plane, {BuiltInMesh("Plane"), {stage.Add("Floor", tiles)}, true});
	const Image mesh = stage.Picture({160, 100});
	stage.Scene->Destroy(plane);
	CHECK_EQ(Brightest(stage.Picture({160, 100})), 0);

	Terrain& ground = stage.Scene->Add<Terrain>(stage.Put("Ground", vec3(0)));
	ground.Spacing = s_FineCells;
	ground.Dug = std::make_shared<const Ground>(ivec2(2));
	ground.Layer1 = {.Material = layer, .Size = 0.8f};
	CHECK_LT(Difference(stage.Picture({160, 100}), mesh), 0.01f);

	// Two layers half and half are as bright as one between them, and one that is not there shines through nowhere.
	ground.Layer1 = {.Color = vec3(0.6f, 0.4f, 0.2f)};
	ground.Layer4 = {.Color = vec3(1, 0, 1)};
	const Image even = stage.Picture({160, 100});
	ground.Layer1 = {.Color = vec3(0.8f, 0.8f, 0)};
	ground.Layer3 = {.Color = vec3(0.4f, 0, 0.4f)};
	ground.Dug = std::make_shared<const Ground>(ground.Dug->WithShares(
		{0, 0}, ground.Dug->Cells(), [](ivec2, LayerShares) { return LayerShares{128, 0, 127, 0}; }));
	CHECK_LT(Difference(stage.Picture({160, 100}), even), 0.02f);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Light follows within half a second when a game paints the ground or digs in it")
{
	Stage stage;
	if (!CanFollow(stage))
		return;
	Terrain& ground = BuildOnGround(stage);
	ground.Layer2 = {.Color = vec3(0.7f, 0.05f, 0.02f), .Roughness = 1};
	AddLight(stage, vec3(0, 1.5f, 0), vec3(4.4f, 3.4f, 4.4f));
	stage.Look(vec3(0, 1.6f, 1.9f), vec3(0, 1.3f, -2), 75);
	const uvec2 size(160, 100);
	Player player(stage, size);
	player.Play(60);
	const std::shared_ptr<const Ground> before = ground.Dug;
	const Image first = stage.Picture(size);
	CHECK_EQ(stage.Renderer->Statistics().TerrainPiecesForRays, 0);
	const auto painted = std::make_shared<const Ground>(
		before->WithShares({40, 100}, {256, 250}, [](ivec2, LayerShares) { return LayerShares{0, 255, 0, 0}; }));
	const auto dug = std::make_shared<const Ground>(before->WithHeights(
		{60, 150}, {200, 160}, [](ivec2, float height) { return std::max(height, 2.5f); })); // A wall across the room.
	for (const std::shared_ptr<const Ground>& now : {painted, dug})
	{
		ground.Dug = now;
		const Image after = stage.Picture(size);
		CHECK_GT(Difference(after, first), 0.05f);
		CHECK_EQ(Compare(after, Anew(stage, size), 0).Greatest, 0);
		ground.Dug = before;
		player.Play(60);
		ground.Dug = now;
		player.Play(30);
		CHECK_LT(Difference(player.Look(), after), 0.04f);
		player.Play(200);
		CHECK_EQ(stage.Renderer->Statistics().ProbeRays, 0);
		ground.Dug = before;
		CHECK_EQ(Compare(stage.Picture(size), first, 0).Greatest, 0);
	}
	stage.Scene->Destroy(stage.Find("Ground"));
	stage.Picture(size);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Of a large ground only what changed is made anew for light")
{
	Stage stage;
	if (!CanFollow(stage))
		return;
	Build(stage, ColouredRoom());
	const Entity entity = stage.Put("Ground", vec3(0, -0.1f, 0));
	Terrain& ground = stage.Scene->Add<Terrain>(entity);
	const auto flat = std::make_shared<const Ground>(ivec2(16));
	ground.Dug = flat;
	const Entity light = AddLight(stage, vec3(0, 1.5f, 0), vec3(300, 3.4f, 4.4f), 4);
	stage.Look(vec3(0, 1.6f, 1.9f), vec3(0, 1.3f, -2), 75);
	const uvec2 size(64, 40);
	const auto made = [&]
	{
		stage.Picture(size);
		return stage.Renderer->Statistics().TerrainPiecesForRays;
	};
	CHECK_GT(made(), 10);
	CHECK_EQ(made(), 0);
	ground.Dug = std::make_shared<const Ground>(flat->WithHeights(
		flat->Origin() + 10, flat->Origin() + 20, [](ivec2, float height) { return height - 0.05f; }));
	CHECK_EQ(made(), 1);
	ground.Dug = std::make_shared<const Ground>(ground.Dug->WithShares(
		flat->Origin() - 20, flat->Origin() + 20, [](ivec2, LayerShares) { return LayerShares{0, 0, 255, 0}; }));
	CHECK_EQ(made(), 4);
	ground.Layer3.Color = vec3(1, 0, 0); // That is in none of them.
	CHECK_EQ(made(), 0);
	stage.Scene->TryGet<Transform>(entity)->Position.y = -0.2f;
	CHECK_EQ(made(), 0);
	// Whoever has no light that bounces, or a baked one, has nothing made for it.
	stage.Scene->Remove<GlobalIllumination>(light);
	CHECK_EQ(made(), 0);
	// Of many boxes only the finest are shown, and only for those the ground is exact.
	const auto add = [&](int count, vec3 place, float spacing)
	{
		for (int i = 0; i < count; i++)
			AddLight(stage, place + vec3(20 * i, 1.5f, 0), vec3(4), spacing);
	};
	add(8, vec3(-500, 0, 500), 1);
	CHECK_GT(made(), 0);
	CHECK_EQ(stage.Renderer->Statistics().ProbeVolumes, 8);
	add(5, vec3(500, 0, -500), 4);
	CHECK_EQ(made(), 0);
	CHECK_EQ(stage.Renderer->Statistics().ProbeVolumes, 8);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Ground is made for rays the same way whatever box was there before, and no finer than a flat box knows it")
{
	Stage stage;
	if (!CanFollow(stage))
		return;
	stage.SetSky({.Color = vec3(0.6f)});
	stage.Scene->Add<PostEffects>(stage.Scene->Create("Effects"), Plain());
	const Entity entity = stage.Put("Ground", vec3(0));
	Terrain& ground = stage.Scene->Add<Terrain>(entity);
	const Ground flat(ivec2(16));
	ground.Dug = std::make_shared<const Ground>(flat.WithHeights({0, 0}, flat.Cells(), [](ivec2 corner, float)
		{ return 12 * std::sin(corner.x * 0.05f) * std::cos(corner.y * 0.04f) + std::sin(corner.x * 0.5f); }));
	const vec3 room(40, 24, 40);
	const auto cutAround = [&](vec3 place)
	{
		const std::vector<GroundPlace> places =
			PlacesOf(MakeProbeGrid(glm::translate(mat4(1.0f), place), room, 4, s_MostProbesInBox),
				glm::translate(mat4(1.0f), vec3(flat.Origin().x, 0, flat.Origin().y)));
		return GroundCut(flat.Blocks(), vec2(1), places);
	};
	GroundCut before = cutAround(vec3(-300, 0, -200));
	const Entity light = AddLight(stage, vec3(-300, 0, -200), room, 4);
	const uvec2 size(160, 100);
	stage.Look(vec3(-300, 40, -160), vec3(-300, 0, -200), 60);
	stage.Picture(size);
	CHECK_EQ(stage.Renderer->Statistics().TerrainPiecesForRays, before.Pieces().size());
	bool hasNewEdge = false;
	for (const vec3 place : {vec3(-150, 0, -200), vec3(-60, 0, 20), vec3(300, 0, 250)})
	{
		stage.Scene->TryGet<Transform>(light)->Position = place;
		stage.Look(place + vec3(0, 40, 40), place, 60);
		const Image moved = stage.Picture(size);
		// New is what was cut in another way, and what has other pieces beside it.
		const GroundCut now = cutAround(place);
		size_t made = 0;
		for (const GroundPiece& piece : now.Pieces())
		{
			const bool isKept = std::ranges::find(before.Pieces(), piece) != before.Pieces().end();
			const bool hasSameAround = isKept && before.StepsAround(piece) == now.StepsAround(piece);
			made += !hasSameAround;
			hasNewEdge |= isKept && !hasSameAround;
		}
		CHECK_EQ(stage.Renderer->Statistics().TerrainPiecesForRays, made);
		before = now;
		// Without the ground for a picture nothing of it is kept.
		const Terrain land = *stage.Scene->TryGet<Terrain>(entity);
		stage.Scene->Remove<Terrain>(entity);
		stage.Picture(size);
		stage.Scene->Add<Terrain>(entity, land);
		const Image anew = stage.Picture(size);
		CHECK_EQ(stage.Renderer->Statistics().TerrainPiecesForRays, now.Pieces().size());
		CHECK_EQ(Compare(moved, anew, 0).Greatest, 0);
	}
	CHECK(hasNewEdge);
	// Only two metres high, but its probes stand 128 m apart along the ground.
	*stage.Scene->TryGet<GlobalIllumination>(light) = {.Size = vec3(2048, 2, 2048), .Spacing = 128};
	stage.Scene->TryGet<Transform>(light)->Position = vec3(0);
	stage.Picture({16, 16});
	CHECK_GT(stage.Renderer->Statistics().TerrainPiecesForRays, 0);
	CHECK_LE(stage.Renderer->Statistics().TerrainPiecesForRays, 16);
	CHECK_EQ(stage.Errors(), 0);
}

namespace
{

float Darkest(const Image& image)
{
	float darkest = 1;
	for (uint32_t y = 0; y < image.Height; y++)
		for (uint32_t x = 0; x < image.Width; x++)
			darkest = std::min(darkest, LightAt(image, x, y).y);
	return darkest;
}

} // namespace

TEST_CASE("Ground that is drawn coarsely from far away has no holes in its light, and neither has a narrow ditch")
{
	Stage stage;
	if (!CanFollow(stage))
		return;
	stage.SetSky({.Color = vec3(0.6f)});
	stage.Scene->Add<PostEffects>(stage.Scene->Create("Effects"), Plain());
	Terrain& ground = stage.Scene->Add<Terrain>(stage.Put("Ground", vec3(0)));
	ground.Layer1 = {.Color = vec3(0.75f), .Roughness = 1};
	const Ground flat(ivec2(2));
	const auto dig = [&](float (*height)(vec2 place))
	{
		ground.Dug = std::make_shared<const Ground>(flat.WithHeights(
			{0, 0}, flat.Cells(), [&](ivec2 corner, float) { return height(vec2(corner - flat.Origin())); }));
	};
	const uvec2 size(320, 200);
	// Rocks a few metres wide, of which the coarser squares that are drawn far away leave out most.
	dig([](vec2 at)
		{ return 1.5f * std::sin(at.x * 0.9f + at.y * 0.3f) * std::cos(at.y * 0.8f) + std::sin(at.x * 0.2f); });
	const Entity light = AddLight(stage, vec3(0, 0, 0), vec3(60, 20, 60));
	stage.Look(vec3(0, 220, 280), vec3(0), 50);
	const float coarse = Darkest(stage.Picture({640, 400}));
	ground.Detail = 4; // Here the drawn ground is the exact one.
	const float exact = Darkest(stage.Picture({640, 400}));
	MESSAGE("darkest: " << coarse << ", drawn exactly " << exact);
	CHECK_GT(exact, 0.05f);
	CHECK_GT(coarse, 0.6f * exact);
	ground.Detail = 1;
	stage.Eye.Lens.Kind = Projection::Orthographic;
	stage.Eye.Lens.Height = 200; // A metre for each pixel.
	CHECK_GT(Darkest(stage.Picture(size)), 0.6f * exact);

	stage.Eye.Lens.Kind = Projection::Perspective;

	// Between two corners of the triangles that rays know where probes stand so far apart.
	dig([](vec2 at) { return at.x > 0.5f && at.x < 3.5f ? -6.0f : 0.0f; });
	*stage.Scene->TryGet<GlobalIllumination>(light) = {.Size = vec3(256, 64, 256), .Spacing = 16};
	stage.Look(vec3(2, 25, 6), vec3(2, 0, 0), 50);
	const Image ditch = stage.Picture(size);
	MESSAGE("darkest in the ditch: " << Darkest(ditch));
	CHECK_GT(Darkest(ditch), 0.1f * Brightest(ditch));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("On open ground nobody sees where a box ends that fades")
{
	Stage stage;
	if (!CanFollow(stage))
		return;
	stage.SetSky({.Color = vec3(0.6f)});
	stage.Scene->Add<PostEffects>(stage.Scene->Create("Effects"), Plain());
	Terrain& ground = stage.Scene->Add<Terrain>(stage.Put("Ground", vec3(0)));
	ground.Layer1 = {.Color = vec3(0.75f), .Roughness = 1};
	const Ground flat(ivec2(2));
	// In a wide valley, whose sides hide some of the sky everywhere.
	ground.Dug = std::make_shared<const Ground>(flat.WithHeights(
		{0, 0}, flat.Cells(), [&](ivec2 corner, float) { return std::abs(corner.x - flat.Origin().x) * 2.0f; }));
	const Entity light = AddLight(stage, vec3(0, 20, 0), vec3(40, 44, 40));
	GlobalIllumination& box = *stage.Scene->TryGet<GlobalIllumination>(light);
	stage.Look(vec3(0, 60, 0.01f), vec3(0, 0, 0), 60);
	const uvec2 size(240, 240);
	// The largest step from one pixel to the next along the middle of the valley, across the side of the box.
	const auto steepest = [&]
	{
		const Image image = stage.Picture(size);
		float most = 0;
		for (uint32_t y = 1; y < size.y; y++)
			most = std::max(
				most, std::abs(LightAt(image, size.x / 2 + 20, y).y - LightAt(image, size.x / 2 + 20, y - 1).y));
		return most;
	};
	const float hard = steepest();
	box.Fade = 10;
	const float soft = steepest();
	MESSAGE("from pixel to pixel at most " << hard << ", with a fade " << soft);
	CHECK_GT(hard, 0.015f);
	CHECK_LT(soft, 0.35f * hard);
	// In the middle it is as it was: what bounces there from the sides knows nothing of the fade.
	const Image faded = Anew(stage, size);
	box.Fade = 0;
	const Image whole = Anew(stage, size);
	CHECK_EQ(faded.At(140, 120)[1], whole.At(140, 120)[1]);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Ground stops the light of what lies below it, as it does in shadow maps")
{
	Stage stage;
	if (!CanFollow(stage))
		return;
	stage.SetSky({.Color = vec3(0)});
	stage.Scene->Add<PostEffects>(stage.Scene->Create("Effects"), Plain());
	Terrain& ground = stage.Scene->Add<Terrain>(stage.Put("Ground", vec3(0)));
	ground.Spacing = 0.25f;
	ground.Dug = std::make_shared<const Ground>(ivec2(1));
	ground.Layer1 = {.Color = vec3(0.75f), .Roughness = 1};
	stage.Put("Wall", "Cube", {.Color = vec4(1), .Roughness = 1}, vec3(0, 1, -1), vec3(0), vec3(4, 2, 0.4f));
	const Entity light = AddLight(stage, vec3(0, 1, 0), vec3(8, 4, 8), 0.5f);
	stage.Look(vec3(0, 2, 5), vec3(0, 0.5f, 0), 60);
	const uvec2 size(160, 100);
	// All that is seen then is where shadow maps are not exact, right at the foot of the wall.
	const auto isDark = [&]
	{
		const Image with = stage.Picture(size);
		const GlobalIllumination box = *stage.Scene->TryGet<GlobalIllumination>(light);
		stage.Scene->Remove<GlobalIllumination>(light);
		const Image without = stage.Picture(size);
		stage.Scene->Add<GlobalIllumination>(light, box);
		return Average(without) < 0.01f && Compare(with, without, 0).Greatest <= 1;
	};
	const Entity lamp = stage.Put("Lamp", vec3(0, -2, 0.5f));
	stage.Scene->Add<PointLight>(lamp, {.Intensity = 200, .Range = 50, .CastsShadows = true});
	CHECK(isDark());
	stage.Scene->TryGet<Transform>(lamp)->Position.y = 2;
	CHECK_GT(Average(stage.Picture(size)), 0.05f);
	stage.Scene->Destroy(lamp);
	const Entity sun = stage.Put("Sun", vec3(0));
	stage.Scene->TryGet<Transform>(sun)->Rotation = LookRotation(glm::normalize(vec3(0, 0.7f, -0.7f)));
	stage.Scene->Add<DirectionalLight>(sun, {.Intensity = 5, .CastsShadows = true});
	CHECK(isDark());
	stage.Scene->Destroy(sun);

	// But not that of a lamp that lies right on it. It lights the wall, and what stands across from that is lit by the
	// wall alone.
	stage.Put("Across", "Cube", {.Color = vec4(1), .Roughness = 1}, vec3(0, 1, 2), vec3(0), vec3(4, 2, 0.4f));
	// Neither where triangles meet nor at a height that would be exact by chance.
	const Ground flat(ivec2(1));
	const float high = 0.37f;
	stage.Scene->TryGet<Terrain>(stage.Find("Ground"))->Dug =
		std::make_shared<const Ground>(flat.WithHeights({0, 0}, flat.Cells(), [&](ivec2, float) { return high; }));
	const Entity torch = stage.Put("Torch", vec3(0.13f, high, 0.21f));
	stage.Scene->TryGet<Transform>(torch)->Rotation = LookRotation(glm::normalize(vec3(0, 0.8f, -0.8f)));
	stage.Scene->Add<SpotLight>(torch, {.Intensity = 50, .Range = 20, .OuterAngle = 30, .CastsShadows = true});
	stage.Look(vec3(0, 1, -0.5f), vec3(0, 1, 2), 60);
	const float lying = Average(stage.Picture(size));
	CHECK_GT(lying, 0.01f);
	stage.Scene->TryGet<Transform>(torch)->Position.y = high + 0.02f;
	const float above = Average(stage.Picture(size));
	MESSAGE("a lamp on the ground " << lying << ", a little above it " << above);
	CHECK_EQ(lying, doctest::Approx(above).epsilon(0.01));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_SUITE_END();
