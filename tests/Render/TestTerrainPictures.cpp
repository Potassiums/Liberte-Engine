#include "Editor/CountedAssets.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Math/Color.h"
#include "Engine/Terrain/Terrain.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

using namespace Engine;
using namespace Tests;

TEST_SUITE_BEGIN("TerrainPictures");

namespace
{

// Between -1 and 1, and wholly different from one corner to the next: nothing shows a hole sooner.
float Rough(ivec2 corner)
{
	const uint32_t mixed = (static_cast<uint32_t>(corner.x) * 73856093u ^ static_cast<uint32_t>(corner.y) * 19349663u);
	const uint32_t random = (mixed ^ mixed >> 13) * 1274126177u;
	return static_cast<float>((random ^ random >> 16) & 0xffff) / 32767.5f - 1;
}

float Hills(ivec2 corner)
{
	const vec2 at = vec2(corner) * 0.02f;
	return 14 * std::sin(at.x) * std::cos(at.y * 1.3f) + 6 * std::sin(at.x * 2.7f + at.y * 1.9f);
}

std::shared_ptr<const Ground> Make(ivec2 blocks, float (*height)(ivec2), float strength)
{
	const Ground flat(blocks);
	return std::make_shared<const Ground>(
		flat.WithHeights({0, 0}, flat.Cells(), [=](ivec2 corner, float) { return height(corner) * strength; }));
}

Terrain& PutTerrain(Stage& stage, std::shared_ptr<const Ground> ground, vec3 scale = vec3(1))
{
	Terrain& terrain = stage.Scene->Add<Terrain>(stage.Put("Terrain", vec3(0), vec3(0), scale));
	terrain.Dug = std::move(ground);
	return terrain;
}

void PutLight(Stage& stage, vec3 degrees)
{
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), degrees), {.Intensity = 3, .ShadowDistance = 300});
	stage.SetSky({.Color = {0.32f, 0.45f, 0.7f}});
}

// Pixels in which nothing was drawn, in a picture of the normals: the ground looks up, so each has some green.
size_t Holes(const Image& image)
{
	size_t holes = 0;
	for (size_t i = 0; i < image.Pixels.size(); i += 4)
		holes += image.Pixels[i + 1] < 60 ? 1u : 0u;
	return holes;
}

} // namespace

TEST_CASE("Terrain has no holes, however rough it is and wherever one looks from")
{
	Stage stage;
	const vec2 half = vec2(384, 640) * 0.5f;
	Terrain& terrain = PutTerrain(stage, Make({3, 5}, Rough, 1.5f));
	for (const float detail : {0.75f, 1.0f})
		for (const vec3 from : {vec3(0.3f, 4, 0.7f), vec3(-60, 9, 100), vec3(90.5f, 30, -170.25f), vec3(0, 160, 0)})
			for (const vec3 way : {vec3(1, -1.2f, 0.4f), vec3(-0.6f, -1.1f, 1), vec3(0.1f, -1, -0.8f)})
			{
				terrain.Detail = detail;
				stage.Look(from, from + way, 50);
				const vec2 seen = vec2(from.x, from.z) + vec2(way.x, way.z) * from.y * 3.0f;
				if (glm::any(glm::greaterThan(glm::abs(seen), half)))
					continue;
				CAPTURE(from.x);
				CAPTURE(from.y);
				CAPTURE(way.x);
				const Image image = stage.Picture({480, 300}, RenderShow::Normals);
				CHECK_EQ(Holes(image), 0);
				CHECK_GT(stage.Renderer->Statistics().TerrainPatches, 0);
			}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A terrain that is mirrored, stretched or seen without a perspective is whole and faces up")
{
	Stage stage;
	Terrain& terrain = PutTerrain(stage, Make({3, 2}, Hills, 1), {-1, 1, 1});
	const auto check = [&](const char* what)
	{
		CAPTURE(what);
		const Image image = stage.Picture({320, 200}, RenderShow::Normals);
		CHECK_EQ(Holes(image), 0);
		double up = 0;
		for (size_t i = 0; i < image.Pixels.size(); i += 4)
			up += image.Pixels[i + 1];
		CHECK_GT(up / static_cast<double>(image.Pixels.size() / 4), 200);
	};
	stage.Look({10, 60, 20}, {0, 0, -10});
	check("mirrored");
	stage.Scene->TryGet<Transform>(stage.Find("Terrain"))->Scale = {6, 0.5f, 1};
	check("stretched");
	stage.Scene->TryGet<Transform>(stage.Find("Terrain"))->Scale = vec3(1);
	stage.Scene->TryGet<Transform>(stage.Find("Terrain"))->Rotation = FromEulerDegrees({12, 40, -9});
	check("tilted");
	stage.Scene->TryGet<Transform>(stage.Find("Terrain"))->Rotation = FromEulerDegrees(vec3(0));
	terrain.Spacing = 0.5f;
	stage.Look({0, 60, 0}, {0, 0, -1});
	stage.Eye.Lens.Kind = Projection::Orthographic;
	for (const float height : {5.0f, 60.0f})
	{
		stage.Eye.Lens.Height = height;
		check("orthographic");
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A change of a terrain takes only its blocks to the card and looks as if all had been taken there")
{
	Stage stage;
	Terrain& terrain = PutTerrain(stage, Make({4, 4}, Hills, 1));
	terrain.Layer2.Color = {0.8f, 0.1f, 0.05f};
	PutLight(stage, {-40, 30, 0});
	stage.Look({0, 130, 200}, {0, 0, 10}, 60);
	const Image before = stage.Picture({480, 300});
	const auto renderAnew = [&]
	{
		Result<std::unique_ptr<SceneRenderer>> renderer = SceneRenderer::Create(*stage.Card, stage.Assets);
		REQUIRE(renderer);
		Result<Image> image =
			(*renderer)->Picture(GatherScene(*stage.Scene, (*renderer)->Animations()), stage.Eye, uvec2(480, 300));
		REQUIRE(image);
		return image.Take();
	};
	CHECK_EQ(renderAnew().Pixels, before.Pixels);
	// Over the corner of four blocks, at the terrain's edge, and painted elsewhere.
	const Ground& old = *terrain.Dug;
	Ground now = old.WithHeights({236, 230}, {290, 275}, [](ivec2, float height) { return height + 12; });
	now = now.WithHeights({500, 380}, {512, 400}, [](ivec2, float height) { return height - 9; });
	now = now.WithShares({100, 250}, {180, 420}, [](ivec2, LayerShares shares) { return MixLayer(shares, 1, 1); });
	terrain.Dug = std::make_shared<const Ground>(std::move(now));
	const Image after = stage.Picture({480, 300});
	CHECK_NE(after.Pixels, before.Pixels);
	CHECK_EQ(renderAnew().Pixels, after.Pixels);
	// Another one of another size in its place.
	terrain.Dug = Make({2, 3}, Hills, 1);
	const Image smaller = stage.Picture({480, 300});
	CHECK_EQ(renderAnew().Pixels, smaller.Pixels);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Two terrains with the same ground, and one that differs a little, are each drawn as they are")
{
	Stage stage;
	const std::shared_ptr<const Ground> ground = Make({1, 1}, Hills, 0.5f);
	for (int i = 0; i < 3; i++)
	{
		const Entity entity = stage.Put(("Terrain " + std::to_string(i)).c_str(), {(i - 1) * 140, 0, 0});
		stage.Scene->Add<Terrain>(entity).Dug =
			i < 2 ? ground
				  : std::make_shared<const Ground>(
						ground->WithHeights({0, 0}, {128, 128}, [](ivec2, float height) { return height + 40; }));
	}
	stage.Look({0, 200, 0.1f}, {0, 0, 0}, 70);
	const Image first = stage.Picture({360, 180}, RenderShow::Normals);
	const Image second = stage.Picture({360, 180}, RenderShow::Normals);
	CHECK_EQ(first.Pixels, second.Pixels);
	// The third one is nearer to the eye, so it reaches farther out than the first.
	const auto widest = [&](uint32_t from, uint32_t to)
	{
		uint32_t count = 0;
		for (uint32_t x = from; x < to; x++)
			count += first.Pixels[(size_t(90) * 360 + x) * 4 + 1] > 60 ? 1u : 0u;
		return count;
	};
	CHECK_GT(widest(180, 360), widest(0, 180) + 10);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("What lies on the card is not taken there again")
{
	Stage stage;
	const auto withHill = [](ivec2 corner)
	{
		return std::make_shared<const Ground>(Ground(ivec2(3)).WithHeights(
			corner, corner + 40, [](ivec2 at, float) { return static_cast<float>(at.x % 7); }));
	};
	const auto put = [&](const char* name, float x, std::shared_ptr<const Ground> ground) -> Terrain&
	{
		Terrain& terrain = stage.Scene->Add<Terrain>(stage.Put(name, {x, 0, 0}));
		terrain.Dug = std::move(ground);
		return terrain;
	};
	const auto blocksFor = [&](float x)
	{
		stage.Look({x, 30, 0.1f}, {x, 0, 0}, 40);
		stage.Picture({64, 48}, RenderShow::Normals);
		CHECK_GT(stage.Renderer->Statistics().TerrainPatches, 0);
		return stage.Renderer->Statistics().TerrainBlocks;
	};
	const std::shared_ptr<const Ground> ground = withHill({20, 20});
	put("Left", -1000, ground);
	Terrain& right = put("Right", 1000, withHill({150, 20}));
	CHECK_EQ(blocksFor(-1000), 9);
	// Two views, of which each sees another one: they do not take it from each other.
	CHECK_EQ(blocksFor(1000), 9);
	for (int i = 0; i < 3; i++)
	{
		CHECK_EQ(blocksFor(-1000), 0);
		CHECK_EQ(blocksFor(1000), 0);
	}
	// Two with the same ground, in one picture and for the first time.
	const std::shared_ptr<const Ground> both = withHill({280, 280});
	put("Near", 0, both);
	put("Beside", 384, both);
	stage.Look({192, 500, 0.1f}, {192, 0, 0}, 70);
	stage.Picture({64, 48}, RenderShow::Normals);
	CHECK_EQ(stage.Renderer->Statistics().TerrainBlocks, 9);

	// One that nobody has seen for a while, and that was dug in one place meanwhile, needs only that.
	right.Dug = std::make_shared<const Ground>(
		right.Dug->WithHeights({200, 200}, {210, 210}, [](ivec2, float) { return -3.0f; }));
	for (int i = 0; i < 310; i++)
		blocksFor(0);
	CHECK_EQ(blocksFor(1000), 1);
	// One that is gone is let go.
	stage.Scene->Destroy(stage.Find("Left"));
	for (int i = 0; i < 310; i++)
		blocksFor(0);
	put("Left", -1000, ground);
	CHECK_EQ(blocksFor(-1000), 9);
	stage.Renderer->ForgetGrounds();
	CHECK_EQ(blocksFor(-1000), 9);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Bumps are lit as they lie when their picture is turned or mirrored, on a mesh and on a terrain")
{
	Stage stage;
	const vec3 bent = glm::normalize(vec3(0.6f, 0.02f, 0.8f)); // Up to the right in the picture, everywhere.
	Image bumps(8, 8);
	for (size_t i = 0; i < bumps.Pixels.size(); i++)
		bumps.Pixels[i] = i % 4 == 3 ? 255 : static_cast<uint8_t>(std::lround((bent[int(i % 4)] * 0.5f + 0.5f) * 255));
	REQUIRE(SavePng(stage.Folder / "Bumps.png", bumps).IsOk());
	stage.Assets.Refresh();
	const Entity entity = stage.Put("Plane", vec3(0), vec3(0), {128, 1, 128});
	stage.Look({0, 20, 0.01f}, {0, 0, 0});
	const auto seen = [&]
	{
		const Image image = stage.Picture({32, 32}, RenderShow::Normals);
		const size_t middle = (size_t(16) * 32 + 16) * 4;
		const vec3 stored(image.Pixels[middle], image.Pixels[middle + 1], image.Pixels[middle + 2]);
		return FromSrgb(stored / 255.0f) * 2.0f - 1.0f;
	};
	int number = 0;
	for (const vec2 tiling : {vec2(3, 3), vec2(-3, 3), vec2(2, -5)})
		for (const float turn : {0.0f, 90.0f, 215.0f})
		{
			CAPTURE(tiling.x);
			CAPTURE(tiling.y);
			CAPTURE(turn);
			const AssetId material = stage.Add("Bent" + std::to_string(number++),
				{.NormalTexture = stage.Id("Bumps.png"), .Tiling = tiling, .Rotation = turn});
			// Which way over the ground right and down in the picture are: there U and V grow.
			const float c = std::cos(glm::radians(turn)), s = std::sin(glm::radians(turn));
			const vec2 right = glm::normalize(vec2(c * tiling.x, s * tiling.y) / glm::abs(tiling)),
					   down = glm::normalize(vec2(-s * tiling.x, c * tiling.y) / glm::abs(tiling));
			const vec2 along = right * bent.x - down * bent.y;
			const vec3 expected(along.x, bent.z, along.y);
			stage.Scene->Add<MeshRenderer>(entity, {BuiltInMesh("Plane"), {material}, true});
			CHECK_LT(glm::distance(seen(), expected), 0.03f);
			stage.Scene->Remove<MeshRenderer>(entity);
			stage.Scene->Add<Terrain>(entity, {.Layer1 = {.Material = material, .Size = 4}}).Dug =
				std::make_shared<const Ground>(ivec2(1));
			CHECK_LT(glm::distance(seen(), expected), 0.03f);
			stage.Scene->Remove<Terrain>(entity);
		}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Hills have their layers, their light and their shadows")
{
	Stage stage;
	std::shared_ptr<const Ground> ground = Make({4, 4}, Hills, 1);
	ground = std::make_shared<const Ground>(ground->WithShares({0, 0}, {512, 512},
		[](ivec2 cell, LayerShares shares)
		{
			const float height = Hills(cell);
			shares = MixLayer(shares, 1, glm::clamp((height - 6) / 5, 0.0f, 1.0f));
			shares = MixLayer(shares, 3, glm::clamp((-7 - height) / 3, 0.0f, 1.0f));
			return MixLayer(shares, 2, std::abs(cell.x - 256 - cell.y / 8) < 5 ? 1.0f : 0.0f);
		}));
	PutTerrain(stage, ground);
	PutLight(stage, {-24, 55, 0});
	stage.Put("Ball", "Sphere", {.Color = {0.8f, 0.2f, 0.1f, 1}, .Roughness = 0.4f}, {8, 12, 40}, vec3(0), vec3(16));
	stage.Look({-30, 42, 130}, {15, 2, 0}, 55);
	const std::string difference = CheckAgainstReference("Terrain", stage.Picture());
	CHECK_MESSAGE(difference.empty(), difference);
	const std::string wires = CheckAgainstReference("TerrainWires", stage.Picture({640, 360}, RenderShow::Wireframe));
	CHECK_MESSAGE(wires.empty(), wires);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A flat terrain looks like a flat mesh with the material of its layer")
{
	Stage stage({"Showcase"});
	const Material stones{.Color = {0.9f, 0.8f, 0.7f, 1},
		.ColorTexture = stage.Id("Showcase/TileColor.png"),
		.Metallic = 1,
		.Roughness = 1,
		.MetalRoughTexture = stage.Id("Showcase/TileOrm.png"),
		.NormalTexture = stage.Id("Showcase/TileNormal.png"),
		.NormalStrength = 0.8f,
		.OcclusionTexture = stage.Id("Showcase/TileOrm.png"),
		.Offset = {0.3f, 0.1f},
		.Rotation = 25};
	PutLight(stage, {-35, 40, 0});
	const auto put = [&](const char* name, vec3 scale) -> Entity
	{
		// The pictures of a mesh go once over all of it, those of a layer every four metres.
		Material material = stones;
		material.Tiling = {32, 32};
		const Entity entity = stage.Put(name, vec3(0), vec3(0), scale);
		stage.Scene->Add<MeshRenderer>(entity, {BuiltInMesh("Plane"), {stage.Add(name, material)}, true});
		return entity;
	};
	const Entity plane = put("Plane", {128, 1, 128});
	stage.Look({3, 6, 14}, {0, 0, 0}, 60);
	const Image mesh = stage.Picture({480, 300});
	stage.Scene->Destroy(plane);

	// From one end to the other as well: the pictures of the layers begin where the entity stands.
	Terrain& terrain = PutTerrain(stage, std::make_shared<const Ground>(Ground({1, 1}).WithOrigin({0, 0})));
	stage.Scene->TryGet<Transform>(stage.Find("Terrain"))->Position = {-64, 0, -64};
	terrain.Layer1 = {.Material = stage.Add("Stones", stones), .Size = 4};
	// Another layer that is the same makes no difference, however much of each there is.
	terrain.Layer3 = terrain.Layer1;
	terrain.Dug = std::make_shared<const Ground>(terrain.Dug->WithShares({0, 0}, {128, 128},
		[](ivec2 cell, LayerShares shares) { return MixLayer(shares, 2, static_cast<float>(cell.x) / 128); }));
	const Image ground = stage.Picture({480, 300});
	// Where the ground goes on at a side they stay as they are.
	{
		const Ground larger({2, 1});
		const std::shared_ptr<const Ground> before = std::exchange(terrain.Dug, nullptr);
		terrain.Dug = std::make_shared<const Ground>(larger
				.WithShares({0, 0}, larger.Cells(), [&](ivec2 cell, LayerShares shares)
					{ return cell.x < 128 ? shares : before->SharesIn(cell - ivec2(128, 0)); })
				.WithOrigin({128, 0}));
		const Image grown = stage.Picture({480, 300});
		size_t moved = 0;
		for (uint32_t y = 150; y < 300; y++) // Before the old edge, which lies far behind.
			for (uint32_t x = 200; x < 480; x++)
				moved += std::abs(grown.At(x, y)[0] - ground.At(x, y)[0]) > 3 ? 1u : 0u;
		CHECK_LT(moved, 42); // One in a thousand: places are rounded in another way.
	}
	size_t others = 0;
	for (size_t i = 0; i < mesh.Pixels.size(); i++)
		others += std::abs(mesh.Pixels[i] - ground.Pixels[i]) > 6 ? 1u : 0u;
	CHECK_LT(others, mesh.Pixels.size() / 200);
	if (others >= mesh.Pixels.size() / 200) // To be looked at.
	{
		CHECK(CheckAgainstReference("TerrainMaterial", ground).empty());
		CHECK(CheckAgainstReference("TerrainMaterialMesh", mesh).empty());
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("The material of a layer is not read again for every picture")
{
	Stage stage;
	const auto counted = Tests::CountedAssets::AddTo(stage.Assets);
	PutTerrain(stage, std::make_shared<const Ground>(ivec2(1))).Layer1.Material = Tests::CountedAssets::Paint();
	stage.Look({3, 6, 14}, {0, 0, 0}, 60);
	stage.Picture({64, 64});
	const int before = counted->Reads;
	CHECK_GT(before, 0);
	for (int i = 0; i < 3; i++)
		stage.Picture({64, 64});
	CHECK_EQ(counted->Reads, before);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A selected terrain has a line around it")
{
	Stage stage;
	PutTerrain(stage, Make({1, 1}, Hills, 0.3f));
	stage.Look({0, 90, 170}, {0, 0, 0}, 50);
	RenderView view{.Eye = stage.Eye, .Dither = false};
	const RenderScene scene = GatherScene(*stage.Scene, stage.Renderer->Animations());
	const auto picture = [&]
	{
		Result<Image> image = stage.Renderer->Picture(scene, view, uvec2(320, 200));
		REQUIRE(image);
		return image.Take();
	};
	const Image plain = picture();
	view.Overlay.MainOutlined = {stage.Find("Terrain")};
	view.Overlay.MainOutlineColor = {1, 0, 0, 1};
	view.Overlay.OutlineRun = {1, 0, 0};
	const Image outlined = picture();
	size_t red = 0, changed = 0;
	for (size_t i = 0; i < plain.Pixels.size(); i += 4)
	{
		changed += std::abs(plain.Pixels[i] - outlined.Pixels[i]) > 20 ? 1u : 0u;
		red += outlined.Pixels[i] > 200 && outlined.Pixels[i + 1] < 40 ? 1u : 0u;
	}
	CHECK_GT(red, 400);
	CHECK_LT(changed, 4000); // Only a line, not all of it.
	CHECK_EQ(stage.Errors(), 0);
}

TEST_SUITE_END();
