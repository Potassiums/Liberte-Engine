// Decals: materials that lie on whatever is solid in a box.
#include "Engine/Terrain/Terrain.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cstdlib>

using namespace Engine;
using namespace Tests;

TEST_SUITE_BEGIN("Decals");

namespace
{

using Rgb = std::array<int, 3>;

constexpr vec3 s_Down(-90, 0, 0); // The upper edge of what is thrown onto a floor points to -Z.

Entity PutDecal(Stage& stage, const char* name, const Decal& decal, vec3 position, vec3 degrees = s_Down,
	vec3 scale = vec3(1), Entity parent = Entity::None)
{
	const Entity entity = stage.Put(name, position, degrees, scale, parent);
	stage.Scene->Add<Decal>(entity, decal);
	return entity;
}

// Colours come out as they are in materials without light.
void SetPlain(Stage& stage)
{
	stage.Scene->Add<PostProcessing>(
		stage.Scene->Create("Effects"), {.Tone = Tonemapper::None, .Bloom = 0, .Occlusion = 0, .AntiAliasing = false});
	stage.SetSky({.Color = vec3(0)});
}

AssetId Unlit(Stage& stage, const std::string& name, vec4 color, MaterialMode mode = MaterialMode::Opaque)
{
	return stage.Add(name, {.Mode = mode, .IsUnlit = true, .Color = color});
}

Rgb At(const Image& image, uint32_t x, uint32_t y)
{
	const uint8_t* pixel = image.At(x, y);
	return {pixel[0], pixel[1], pixel[2]};
}

bool IsNear(Rgb found, Rgb wanted, int most = 3)
{
	INFO(found[0], " ", found[1], " ", found[2], " instead of ", wanted[0], " ", wanted[1], " ", wanted[2]);
	const bool isNear = std::abs(found[0] - wanted[0]) <= most && std::abs(found[1] - wanted[1]) <= most &&
						std::abs(found[2] - wanted[2]) <= most;
	CHECK(isNear);
	return isNear;
}

constexpr Rgb s_Red{255, 0, 0}, s_Green{0, 255, 0}, s_Blue{0, 0, 255}, s_Grey{188, 188, 188};

// A grey floor seen from straight above, 4 m wide in a square picture of 128 pixels: 32 for each metre.
struct Floor : Stage
{
	Floor()
	{
		SetPlain(*this);
		Put("Floor", "Plane", {.IsUnlit = true, .Color = vec4(0.5f, 0.5f, 0.5f, 1)}, vec3(0), vec3(0), vec3(10));
		Eye.Position = vec3(0, 5, 0);
		Eye.Rotation = FromEulerDegrees({-90, 0, 0});
		Eye.Lens.Kind = Projection::Orthographic;
		Eye.Lens.Height = 4;
	}
	Image Seen() { return Picture({128, 128}); }
};

} // namespace

TEST_CASE("Decals on a floor, a wall and what stands there")
{
	Stage stage({"Showcase"});
	const auto file = [&](const char* name) { return stage.Id(std::string("Showcase/") + name); };
	const Material plaster{.Color = vec4(0.62f, 0.58f, 0.52f, 1), .Roughness = 0.85f};
	stage.Put("Floor", "Plane", {.Color = vec4(0.42f, 0.42f, 0.44f, 1), .Roughness = 0.8f}, vec3(0), vec3(0), vec3(12));
	stage.Put("Wall", "Cube", plaster, vec3(0, 1.5f, -2), vec3(0), vec3(8, 3, 0.2f));
	stage.Put("Box", "Cube", {.Color = vec4(0.55f, 0.36f, 0.2f, 1), .Roughness = 0.7f}, vec3(1.5f, 0.4f, -0.2f),
		vec3(0, 28, 0), vec3(0.8f));
	stage.Put("Ball", "Sphere", {.Color = vec4(0.8f, 0.8f, 0.8f, 1), .Roughness = 0.35f}, vec3(-1.6f, 0.5f, -0.4f));

	const AssetId sign = stage.Add("Sign", {.ColorTexture = file("SignColor.png"), .Roughness = 0.4f});
	const AssetId tiles = stage.Add("Tiles", {.ColorTexture = file("TileColor.png"),
												 .MetalRoughTexture = file("TileOrm.png"),
												 .NormalTexture = file("TileNormal.png")});
	const AssetId leaf = stage.Add("Leaves", {.Mode = MaterialMode::Cutout, .ColorTexture = file("Leaf.png")});
	const AssetId puddle = stage.Add("Puddle", {.Color = vec4(0.05f, 0.06f, 0.07f, 1), .Roughness = 0.03f});
	const AssetId glow =
		stage.Add("Glow", {.Color = vec4(0, 0, 0, 1), .Emission = vec3(0.1f, 0.9f, 1), .EmissionStrength = 4});
	const AssetId paint = stage.Add("Paint", {.Color = vec4(0.75f, 0.08f, 0.05f, 1), .Roughness = 0.5f});

	PutDecal(stage, "Sign on the wall", {.Material = sign, .Size = {1, 1, 0.5f}}, vec3(-0.6f, 1.6f, -1.9f), vec3(0));
	PutDecal(stage, "Mirrored", {.Material = sign, .Size = {1, 1, 0.5f}}, vec3(0.7f, 1.6f, -1.9f), vec3(0, 0, 12),
		vec3(-1, 1, 1));
	PutDecal(stage, "Leaves", {.Material = leaf, .Size = {1, 1, 0.5f}}, vec3(2.2f, 1.7f, -1.9f), vec3(0));
	PutDecal(stage, "Tiles", {.Material = tiles, .Size = {1.6f, 1.6f, 0.5f}}, vec3(0.1f, 0, 0.6f), vec3(-90, 20, 0));
	PutDecal(stage, "Puddle", {.Material = puddle, .Size = {1.4f, 0.8f, 0.5f}}, vec3(-1.3f, 0, 0.9f));
	PutDecal(stage, "Glow", {.Material = glow, .Size = {0.3f, 0.3f, 0.5f}, .SortOrder = 1}, vec3(0.1f, 0, 0.6f));
	// Over the edges of the box and onto the floor, and around the ball.
	PutDecal(stage, "Over", {.Material = sign, .Size = {0.9f, 0.9f, 1.4f}, .MaxAngle = 89}, vec3(1.45f, 0.7f, 0.1f),
		vec3(-50, 10, 0));
	PutDecal(stage, "Stripe", {.Material = paint, .Size = {1.6f, 0.22f, 1.2f}, .Opacity = 0.9f},
		vec3(-1.6f, 0.55f, -0.2f), vec3(-20, 0, 25));
	PutDecal(stage, "Nothing in it", {.Size = {0.5f, 0.5f, 0.5f}}, vec3(2.4f, 0, 0.9f));

	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-48, 38, 0)));
	stage.SetSky({.Color = {0.13f, 0.17f, 0.25f}});
	stage.Look(vec3(0.3f, 2.1f, 4.6f), vec3(0.2f, 0.75f, -0.5f));
	CHECK_EQ(CheckAgainstReference("Decals", stage.Picture(), stage.WithTextures()), "");
	CHECK_EQ(stage.Renderer->Statistics().Decals, 9);
	CHECK_EQ(CheckAgainstReference("DecalsNormals", stage.Picture({640, 360}, RenderShow::Normals)), "");
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("What is all covered by a decal looks as if it were made of its material")
{
	Stage stage({"Showcase", "Skies"});
	const auto file = [&](const char* name) { return stage.Id(std::string("Showcase/") + name); };
	const Entity floor = stage.Put("Floor", "Plane", {}, vec3(0), vec3(0), vec3(4));
	// Too rough to be a mirror: what is seen in one by rays has no decals.
	stage.Put("Red", "Cube", {.Color = vec4(0.9f, 0.1f, 0.1f, 1), .Roughness = 1}, vec3(0.4f, 0.4f, -0.5f),
		vec3(0, 20, 0), vec3(0.6f));
	stage.Scene->TryGet<MeshRenderer>(stage.Find("Red"))->ReceivesDecals = false;
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-40, 60, 0)));
	stage.Scene->Add<PointLight>(stage.Put("Lamp", vec3(-0.6f, 0.7f, 0.3f)), {.Color = {1, 0.7f, 0.4f}, .Range = 5});
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), {.AntiAliasing = false});
	stage.SetSky({.Texture = stage.Id("Skies/kloofendal_48d_partly_cloudy_puresky.hdr"), .Intensity = 0.5f});
	stage.Look(vec3(0, 1.1f, 1.5f), vec3(0, 0, 0), 50);

	const Material materials[] = {
		{.Color = vec4(0.2f, 0.5f, 0.3f, 1), .Roughness = 0.3f},
		{.Color = vec4(0.9f, 0.7f, 0.4f, 1), .Metallic = 1, .Roughness = 0.2f}, // 51 of 255.
		{.Color = vec4(0.3f, 0.3f, 0.3f, 1), .Emission = vec3(0.2f, 0.5f, 1), .EmissionStrength = 3},
		{.ColorTexture = file("TileColor.png"),
			.MetalRoughTexture = file("TileOrm.png"),
			.NormalTexture = file("TileNormal.png"),
			.OcclusionTexture = file("TileOrm.png"),
			.Tiling = vec2(3, 2),
			.Offset = vec2(0.2f, 0.1f),
			.Rotation = 35},
		{.Color = vec4(0.8f, 0.9f, 1, 1),
			.ColorTexture = file("TileColor.png"),
			.NormalTexture = file("TileNormal.png"),
			.NormalStrength = 2,
			.Detail = MaterialDetail::Multiply,
			.DetailTexture = file("SignColor.png"),
			.DetailStrength = 0.8f,
			.DetailTiling = vec2(1.5f, 3),
			.Tiling = vec2(2)},
		{.IsUnlit = true, .Color = vec4(0.3f, 0.8f, 0.5f, 1)},
	};
	const bool canTrace = stage.Card->Adapter().RayTracing;
	int number = 0;
	const Entity decal = PutDecal(stage, "Decal", {.Size = {4, 4, 1}}, vec3(0));
	for (const Material& material : materials)
		for (const bool withRays : {false, true})
		{
			if (withRays && !canTrace)
				continue;
			CAPTURE(number);
			CAPTURE(withRays);
			stage.Graphics.RayTracedReflections = withRays;
			const AssetId id = stage.Add("Material" + std::to_string(number++), material);
			std::vector<AssetId>& own = stage.Scene->TryGet<MeshRenderer>(floor)->Materials;
			own = {id};
			stage.Scene->TryGet<Decal>(decal)->Opacity = 0;
			const Image wanted = stage.Picture();
			own.clear();
			stage.Scene->TryGet<Decal>(decal)->Material = id;
			stage.Scene->TryGet<Decal>(decal)->Opacity = 1;
			const ImageDifference difference = Compare(stage.Picture(), wanted, 6);
			// Roughness is kept in 8 bits, so rays spread a little less or more, which edges in a mirror show.
			CHECK_LT(difference.Share, withRays ? 0.01 : 0.0005);
			MESSAGE(number, ": at most ", difference.Greatest, ", more than 6: ", difference.Share * 100, " %");
		}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A decal lies in its box, on what faces it and takes it")
{
	Floor stage;
	const AssetId red = Unlit(stage, "Red", {1, 0, 0, 1});
	const Entity decal = PutDecal(stage, "Decal", {.Material = red, .Size = {2, 1, 0.5f}}, vec3(0));
	const Image image = stage.Seen();
	IsNear(At(image, 64, 64), s_Red);
	IsNear(At(image, 34, 64), s_Red); // A metre to each side, less a little.
	IsNear(At(image, 94, 64), s_Red);
	IsNear(At(image, 29, 64), s_Grey);
	IsNear(At(image, 99, 64), s_Grey);
	IsNear(At(image, 64, 50), s_Red); // And half a one up and down.
	IsNear(At(image, 64, 45), s_Grey);
	IsNear(At(image, 64, 83), s_Grey);
	CHECK_EQ(stage.Renderer->Statistics().Decals, 1);

	stage.Scene->TryGet<Transform>(decal)->Position.y = 0.26f; // Ends above the floor.
	IsNear(At(stage.Seen(), 64, 64), s_Grey);
	stage.Scene->TryGet<Transform>(decal)->Position.y = 0.24f;
	IsNear(At(stage.Seen(), 64, 64), s_Red);
	stage.Scene->TryGet<Transform>(decal)->Position = vec3(30, 0, 0); // Not in the picture.
	IsNear(At(stage.Seen(), 64, 64), s_Grey);
	CHECK_EQ(stage.Renderer->Statistics().Decals, 0);
	stage.Scene->TryGet<Transform>(decal)->Position = vec3(0);

	// From the side it lies on nothing that it only grazes, unless it is told to.
	stage.Scene->TryGet<Transform>(decal)->Rotation = quat(1, 0, 0, 0);
	stage.Scene->TryGet<Decal>(decal)->Size = {2, 1, 1};
	IsNear(At(stage.Seen(), 64, 64), s_Grey);
	stage.Scene->TryGet<Decal>(decal)->MaxAngle = 180;
	IsNear(At(stage.Seen(), 64, 64), s_Red);
	stage.Scene->TryGet<Transform>(decal)->Rotation = FromEulerDegrees({90, 0, 0}); // From below, through the floor.
	IsNear(At(stage.Seen(), 64, 64), s_Red);
	stage.Scene->TryGet<Decal>(decal)->MaxAngle = 80;
	IsNear(At(stage.Seen(), 64, 64), s_Grey);
	// Halfway into the last 15 degrees it is half there.
	stage.Scene->TryGet<Transform>(decal)->Rotation = FromEulerDegrees({-90 + 40, 0, 0});
	stage.Scene->TryGet<Decal>(decal)->MaxAngle = 47.5f;
	const Rgb half = At(stage.Seen(), 64, 64);
	CHECK_GT(half[0], 200);
	CHECK_GT(half[1], 110);
	CHECK_LT(half[1], 160);
	stage.Scene->TryGet<Transform>(decal)->Rotation = FromEulerDegrees(s_Down);
	stage.Scene->TryGet<Decal>(decal)->MaxAngle = 80;
	stage.Scene->TryGet<Decal>(decal)->Size = {2, 1, 2};

	const Entity table = stage.Put("Table", "Cube", {.IsUnlit = true, .Color = vec4(0, 0, 1, 1)}, vec3(0.5f, 0.2f, 0),
		vec3(0), vec3(0.5f, 0.4f, 0.5f));
	IsNear(At(stage.Seen(), 80, 64), s_Red);
	stage.Scene->TryGet<MeshRenderer>(table)->ReceivesDecals = false;
	IsNear(At(stage.Seen(), 80, 64), s_Blue);
	IsNear(At(stage.Seen(), 48, 64), s_Red);
	// Glass takes none, and what is under it is seen through it.
	stage.Scene->TryGet<MeshRenderer>(table)->ReceivesDecals = true;
	stage.Scene->TryGet<MeshRenderer>(table)->Materials = {
		Unlit(stage, "Glass", {0, 0, 1, 0.5f}, MaterialMode::Transparent)};
	IsNear(At(stage.Seen(), 80, 64), {188, 0, 188});
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Decals cover each other by their order, then as they stand in the outliner")
{
	Floor stage;
	const AssetId red = Unlit(stage, "Red", {1, 0, 0, 1}), green = Unlit(stage, "Green", {0, 1, 0, 1}),
				  veil = Unlit(stage, "Veil", {0, 0, 1, 0.5f}); // Its opacity counts, although it is Opaque.
	const Entity first = PutDecal(stage, "First", {.Material = red}, vec3(0));
	const Entity second = PutDecal(stage, "Second", {.Material = green}, vec3(0));
	IsNear(At(stage.Seen(), 64, 64), s_Green);
	stage.Scene->TryGet<Decal>(first)->SortOrder = 1;
	IsNear(At(stage.Seen(), 64, 64), s_Red);
	stage.Scene->TryGet<Decal>(second)->SortOrder = 2;
	IsNear(At(stage.Seen(), 64, 64), s_Green);
	stage.Scene->TryGet<Decal>(second)->Opacity = 0.5f; // Of light, not of what is written into the picture.
	IsNear(At(stage.Seen(), 64, 64), {188, 188, 0});
	stage.Scene->TryGet<Decal>(second)->Opacity = 1;
	stage.Scene->TryGet<Decal>(second)->Material = veil;
	IsNear(At(stage.Seen(), 64, 64), {188, 0, 188});
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A picture lies upright and turned as its decal is, mirrored too, and whatever looks at it")
{
	Stage stage({"Showcase"});
	SetPlain(stage);
	stage.Put("Wall", "Cube", {.IsUnlit = true, .Color = vec4(0, 1, 0, 1)}, vec3(0, 0, -0.5f), vec3(0), vec3(8, 8, 1));
	// An F: its stroke is on the left, and nothing is at its lower right.
	const AssetId sign = stage.Add("Sign", {.IsUnlit = true, .ColorTexture = stage.Id("Showcase/SignColor.png")});
	const Entity decal = PutDecal(stage, "Sign", {.Material = sign, .Size = {2, 2, 0.5f}}, vec3(0), vec3(0));
	stage.Look(vec3(0, 0, 3), vec3(0));
	stage.Eye.Lens.Kind = Projection::Orthographic;
	stage.Eye.Lens.Height = 2;
	const auto isStroke = [&](uint32_t x, uint32_t y)
	{
		const Rgb color = At(stage.Picture({128, 128}), x, y);
		return color[2] > 100 && color[0] < 100 && color[1] < 120;
	};
	CHECK(isStroke(40, 96));
	CHECK_FALSE(isStroke(88, 96));
	CHECK(isStroke(80, 28));
	stage.Scene->TryGet<Transform>(decal)->Scale = {-1, 1, 1};
	CHECK_FALSE(isStroke(40, 96));
	CHECK(isStroke(88, 96));
	stage.Scene->TryGet<Transform>(decal)->Scale = vec3(1);
	stage.Scene->TryGet<Transform>(decal)->Rotation = FromEulerDegrees({0, 0, 180});
	CHECK(isStroke(88, 32));
	CHECK_FALSE(isStroke(40, 32));
	stage.Scene->TryGet<Transform>(decal)->Rotation = quat(1, 0, 0, 0);

	// Also from inside the box, whose sides are partly behind the eye then.
	stage.Eye.Lens.Kind = Projection::Perspective;
	stage.Look(vec3(0, 0, 1.5f), vec3(0), 2 * glm::degrees(std::atan(1 / 1.5f)));
	stage.Scene->TryGet<Decal>(decal)->Size.z = 8;
	CHECK(isStroke(40, 96));
	CHECK_FALSE(isStroke(88, 96));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Terrain takes decals, sprites do not, and what cannot be read is seen to be missing")
{
	Stage stage;
	SetPlain(stage);
	Terrain& terrain = stage.Scene->Add<Terrain>(stage.Put("Land", vec3(0)));
	terrain.Dug = std::make_shared<const Ground>(Ground({1, 1}));
	const Entity decal = PutDecal(stage, "Decal", {.Material = Unlit(stage, "Red", {1, 0, 0, 1})}, vec3(0));
	const Entity sprite = stage.Put("Sprite", vec3(0.25f, 0.2f, 0), s_Down, vec3(0.4f));
	stage.Scene->Add<SpriteRenderer>(sprite, {.Color = vec4(0, 1, 0, 1)});
	stage.Look(vec3(0, 3, 0.001f), vec3(0), 40);
	const Image image = stage.Picture({128, 128});
	IsNear(At(image, 50, 64), s_Red);
	IsNear(At(image, 76, 64), s_Green);
	CHECK(At(image, 20, 64) != s_Red);

	stage.Scene->TryGet<Decal>(decal)->Material = {12345};
	const Image missing = stage.Picture({128, 128});
	size_t loud = 0;
	for (uint32_t x = 45; x < 60; x++)
		for (uint32_t y = 56; y < 72; y++)
			loud += At(missing, x, y)[0] > 200 && At(missing, x, y)[1] < 30 && At(missing, x, y)[2] > 200 ? 1u : 0u;
	CHECK_GT(loud, 60);
	CHECK_LT(loud, 180);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A decal without light is as bright on what has none either, whatever the exposure")
{
	Floor floor;
	PutDecal(floor, "Gray", {.Material = Unlit(floor, "Gray", {0.2f, 0.2f, 0.2f, 1})}, vec3(-1, 0, 0));
	PutDecal(floor, "Missing", {.Material = {12345}}, vec3(1, 0, 0));
	const Image usual = floor.Seen();
	IsNear(At(usual, 32, 64), {124, 124, 124});
	for (const float exposure : {2.0f, -2.0f})
	{
		CAPTURE(exposure);
		floor.Scene->TryGet<PostProcessing>(floor.Find("Effects"))->Exposure = exposure;
		CHECK_LE(Compare(floor.Seen(), usual, 3).Greatest, 3);
	}
	CHECK_EQ(floor.Errors(), 0);
}

TEST_CASE("Two views in one list of commands both write their decals, also if one of them shows none")
{
	Floor floor;
	PutDecal(floor, "Red", {.Material = Unlit(floor, "Red", {1, 0, 0, 1})}, vec3(0));
	nvrhi::IDevice* const device = floor.Card->Nvrhi();
	const nvrhi::TextureHandle picture = device->createTexture(nvrhi::TextureDesc()
			.setWidth(128)
			.setHeight(128)
			.setFormat(nvrhi::Format::RGBA8_UNORM)
			.setIsRenderTarget(true)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::RenderTarget));
	const nvrhi::FramebufferHandle target =
		device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(picture));
	const std::shared_ptr<ViewBuffers> first = floor.Renderer->MakeBuffers(), second = floor.Renderer->MakeBuffers();
	const RenderScene scene = GatherScene(*floor.Scene, floor.Renderer->Animations());
	for (const RenderShow show : {RenderShow::Wireframe, RenderShow::Occlusion})
	{
		const nvrhi::CommandListHandle commands = device->createCommandList();
		commands->open();
		floor.Renderer->Render(commands, target, scene, {.Eye = floor.Eye, .Show = show}, *first);
		floor.Renderer->Render(commands, target, scene, {.Eye = floor.Eye}, *second);
		commands->close();
		device->executeCommandList(commands);
		device->waitForIdle();
	}
	CHECK_EQ(floor.Errors(), 0);
}

TEST_CASE("Without decals nothing is kept for them, and the picture is the same as if there had never been one")
{
	Stage stage;
	stage.Put("Floor", "Plane", {.Color = vec4(0.5f, 0.5f, 0.5f, 1)}, vec3(0), vec3(0), vec3(10));
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-40, 60, 0)));
	stage.Look(vec3(0, 2, 3), vec3(0));
	const Image before = stage.Picture();
	const Entity decal = PutDecal(stage, "Decal", {}, vec3(0));
	CHECK(stage.Picture().Pixels != before.Pixels);
	stage.Scene->TryGet<Decal>(decal)->Opacity = 0;
	CHECK_EQ(stage.Picture().Pixels, before.Pixels);
	stage.Scene->TryGet<Decal>(decal)->Opacity = 1;
	stage.Scene->TryGet<Transform>(decal)->Scale = {1, 0, 1}; // Of no size.
	CHECK_EQ(stage.Picture().Pixels, before.Pixels);
	stage.Scene->Destroy(decal);
	CHECK_EQ(stage.Picture().Pixels, before.Pixels);
	CHECK_EQ(stage.Renderer->Statistics().Decals, 0);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_SUITE_END();
