#include "Editor/ShaderGraph/ShaderMaker.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/Log.h"
#include "Engine/Particles/ParticleModules.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/Render/GlobalIllumination.h"
#include "Engine/Render/NodePictures.h"
#include "Engine/ShaderGraph/ShaderNodes.h"
#include "Engine/Terrain/Terrain.h"
#include "Render/ReferenceImage.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

using namespace Engine;
using Engine::Editor::ShaderMaker;
using Tests::CheckAgainstReference;
using Tests::Stage;

namespace
{

struct GraphStage : Stage // With the editor's compiler.
{
	explicit GraphStage(std::initializer_list<const char*> folders = {})
		: Stage(folders),
		  Maker(Assets)
	{
		Renderer->TakeShadersFrom(Maker);
	}
	~GraphStage() { Renderer.reset(); } // It asks the other one.

	AssetId AddShader(const std::string& name, const ShaderGraph& graph)
	{
		AnyValue content(TypeOf<ShaderGraph>());
		*static_cast<ShaderGraph*>(content.Data()) = graph;
		const std::string file = name + ".shader";
		if (const AssetEntry* there = Assets.FindFile(file))
		{
			REQUIRE(Assets.WriteValues(there->Id, content).IsOk());
			return there->Id;
		}
		const Result<AssetId> made = Assets.Create(file, content);
		REQUIRE_MESSAGE(made.IsOk(), made.GetError().Describe());
		return *made;
	}
	Image Drawn(uvec2 size = {640, 360})
	{
		Maker.Finish();
		return Picture(size);
	}

	ShaderMaker Maker;
};

uint32_t Add(ShaderGraph& graph, ShaderNodeKind kind, std::initializer_list<Json::Member> values = {})
{
	ShaderNode node = MakeShaderNode(kind);
	node.Id = graph.FreeId();
	for (const Json::Member& value : values)
		node.Values.Set(value.Name, value.Value);
	graph.Nodes.push_back(std::move(node));
	return graph.Nodes.back().Id;
}

void Wire(ShaderGraph& graph, uint32_t from, const char* output, uint32_t to, const char* input)
{
	const Result<void> good = graph.Connect({from, output, to, input});
	REQUIRE_MESSAGE(good.IsOk(), good.GetError().Describe());
}

float ToScreen(float light)
{
	return light <= 0.0031308f ? light * 12.92f : 1.055f * std::pow(light, 1 / 2.4f) - 0.055f;
}

int LargestDifference(const Image& a, const Image& b)
{
	int largest = 0;
	for (size_t i = 0; i < a.Pixels.size(); i++)
		largest = std::max(largest, std::abs(int(a.Pixels[i]) - int(b.Pixels[i])));
	return largest;
}

PostProcessing Plain()
{
	PostProcessing effects;
	effects.Tone = Tonemapper::None;
	effects.Bloom = 0;
	effects.Occlusion = 0;
	effects.AntiAliasing = false;
	return effects;
}

// A cube before the eye that shows its colour as it is.
void SetCube(Stage& stage, const Material& material)
{
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = vec3(0)});
	stage.Look(vec3(0, 0, 3), vec3(0));
	stage.Put("Cube", "Cube", material, vec3(0));
}

// A square of 2 x 2 meters that faces +Z, in the middle of its second texture coordinates on the right and with an
// opacity of 128 painted on it.
struct PaintedSquare : AssetProvider
{
	static AssetId Id() { return ProvidedId("Tests", "Square", Mesh::s_AssetKind, "Painted"); }

	std::string Name() const override { return "Square"; }
	Result<std::vector<ProvidedAsset>> List() override
	{
		return std::vector<ProvidedAsset>{{"Painted", Mesh::s_AssetKind, "Painted"}};
	}
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset&) override
	{
		const auto mesh = std::make_shared<Mesh>();
		for (const vec2 uv : {vec2(0, 1), vec2(1, 1), vec2(1, 0), vec2(0, 0)})
		{
			mesh->Positions.push_back(vec3(uv.x * 2 - 1, 1 - uv.y * 2, 0));
			mesh->Uvs.push_back(uv);
			mesh->SecondUvs.push_back(vec2(uv.x + 0.25f, uv.y));
			mesh->Colors.push_back(0x80ffffff);
		}
		mesh->Indices = {0, 1, 2, 0, 2, 3};
		mesh->Parts = {{0, 6}};
		mesh->Complete();
		return std::shared_ptr<const void>(mesh);
	}
};

std::array<int, 3> MiddleOf(const Image& image)
{
	const uint8_t* pixel = image.At(image.Width / 2 + 2, image.Height / 2 + 2);
	return {pixel[0], pixel[1], pixel[2]};
}

} // namespace

TEST_SUITE_BEGIN("Shaders");

TEST_CASE("The nodes of a material look like the material")
{
	GraphStage stage({"Showcase", "Skies"});
	stage.PutModel("Showcase/Showcase.gltf");
	stage.SetSky({.Texture = stage.Id("Skies/kloofendal_48d_partly_cloudy_puresky.hdr"), .Intensity = 0.5f});
	const Image before = stage.Picture();
	int count = 0;
	std::map<AssetId, AssetId> replaced;
	stage.Scene->Each<MeshRenderer>(
		[&](Entity, MeshRenderer& renderer)
		{
			const std::shared_ptr<const Mesh> mesh = *stage.Assets.Load<Mesh>(renderer.Mesh);
			renderer.Materials.resize(mesh->Parts.size());
			for (size_t i = 0; i < mesh->Parts.size(); i++)
			{
				const AssetId old = renderer.Materials[i] ? renderer.Materials[i] : mesh->Parts[i].Material;
				AssetId& now = replaced[old];
				if (!now)
				{
					const std::string name = "Nodes" + std::to_string(count++);
					Material material = **stage.Assets.Load<Material>(old);
					ShaderGraph graph = ShaderGraphOf(material);
					// What is painted on the corners of a mesh is not in its material, and so not in its nodes either.
					if (stage.Assets.Find(old)->Name == "Clay")
					{
						const Json base = *graph.Output().Values.Find("BaseColor");
						const uint32_t painted = Add(graph, ShaderNodeKind::VertexColor),
									   mix = Add(graph, ShaderNodeKind::Mix,
										   {{"Blend", "Multiply"}, {"Factor", 1}, {"B", base}});
						Wire(graph, painted, "Color", mix, "A");
						Wire(graph, mix, "Color", 1, "BaseColor");
					}
					material.Shader = stage.AddShader(name, graph);
					now = stage.Add(name, material);
				}
				renderer.Materials[i] = now;
			}
		});
	REQUIRE(count >= 5);
	const Image after = stage.Drawn();
	// All of it: colours, normal maps, holes with their shadows, glass, glow, both sides, and mirrored things.
	CHECK_EQ(CheckAgainstReference("Showcase", after, stage.WithTextures()), "");
	CHECK_LE(LargestDifference(before, after), 12);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Decals made of nodes look like the material that they were made of")
{
	GraphStage stage({"Showcase"});
	const auto file = [&](const char* name) { return stage.Id(std::string("Showcase/") + name); };
	const auto put = [&](const char* name, vec3 place, vec3 degrees, vec3 size)
	{
		const Entity entity = stage.Put(name, place, degrees);
		return &stage.Scene->Add<Decal>(entity, {.Size = size, .MaxAngle = 89});
	};
	stage.Put("Floor", "Plane", {.Color = vec4(0.6f, 0.6f, 0.6f, 1)}, vec3(0), vec3(0), vec3(12));
	stage.Put("Box", "Cube", {.Color = vec4(0.7f, 0.5f, 0.3f, 1)}, vec3(0.9f, 0.4f, -0.3f), vec3(0, 25, 0), vec3(0.8f));
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-40, 40, 0)));
	stage.SetSky({.Color = {0.3f, 0.35f, 0.45f}});
	stage.Look(vec3(0, 1.8f, 3), vec3(0, 0.2f, 0));
	const std::pair<Decal*, Material> all[] = {
		{put("Tiles", {-1, 0, 0.4f}, {-90, 15, 0}, {1.6f, 1.6f, 0.5f}), {.ColorTexture = file("TileColor.png"),
																			.MetalRoughTexture = file("TileOrm.png"),
																			.NormalTexture = file("TileNormal.png"),
																			.Tiling = vec2(2)}},
		{put("Leaf", {0.9f, 0.7f, -0.2f}, {-60, 25, 0}, {0.9f, 0.9f, 1.5f}),
			{.Mode = MaterialMode::Cutout, .ColorTexture = file("Leaf.png")}},
		{put("Unlit", {0.2f, 0, 1.1f}, {-90, 0, 0}, {0.5f, 0.5f, 0.5f}),
			{.IsUnlit = true, .Color = vec4(0.2f, 0.9f, 0.4f, 0.6f)}},
	};
	std::vector<Material> materials;
	int number = 0;
	for (const auto& [decal, material] : all)
		decal->Material = stage.Add("Plain" + std::to_string(number++), material);
	const Image before = stage.Picture();
	number = 0;
	for (const auto& [decal, material] : all)
	{
		const std::string name = "Nodes" + std::to_string(number++);
		Material made = material;
		made.Shader = stage.AddShader(name, ShaderGraphOf(material));
		decal->Material = stage.Add(name, made);
	}
	const Image after = stage.Drawn();
	CHECK_EQ(stage.Renderer->Statistics().Decals, 3);
	size_t off = 0;
	for (size_t i = 0; i < after.Pixels.size(); i += 4)
		off += std::abs(int(after.Pixels[i]) - int(before.Pixels[i])) > 6 ||
					   std::abs(int(after.Pixels[i + 1]) - int(before.Pixels[i + 1])) > 6
				   ? 1u
				   : 0u;
	CHECK_LT(off, before.Pixels.size() / 4 / 500);
	CHECK_EQ(CheckAgainstReference("DecalNodes", after, stage.WithTextures()), "");
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Nodes that take the bumps of the material leave those of the wall if it has none")
{
	GraphStage stage({"Showcase"});
	stage.Put("Floor", "Plane",
		{.Color = vec4(0.6f, 0.6f, 0.6f, 1), .NormalTexture = stage.Id("Showcase/TileNormal.png"), .Tiling = vec2(3)},
		vec3(0), vec3(0), vec3(4));
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-25, 40, 0)));
	stage.SetSky({.Color = {0.1f, 0.1f, 0.1f}});
	stage.Look(vec3(0, 1.8f, 2), vec3(0));
	Decal& decal = stage.Scene->Add<Decal>(stage.Put("Decal", vec3(0), vec3(-90, 0, 0)), {.Size = {4, 4, 1}});
	ShaderGraph graph;
	const auto show = [&](const std::string& name)
	{
		decal.Material = stage.Add(name, {.Shader = stage.AddShader(name, graph)});
		return stage.Drawn();
	};
	const Image without = show("Flat");
	const uint32_t bumps = Add(graph, ShaderNodeKind::NormalMap, {{"Source", "NormalTexture"}});
	Wire(graph, bumps, "Normal", 1, "Normal");
	CHECK_LE(LargestDifference(show("Lent"), without), 1);
	graph.Find(bumps)->IsMuted = true;
	CHECK_LE(LargestDifference(show("Muted"), without), 1);
	graph.Find(bumps)->IsMuted = false;
	graph.Find(bumps)->Values.Set("Source", "Image"); // One of its own that is flat.
	CHECK_GT(LargestDifference(show("Own"), without), 30);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Nodes of a decal know where in its box they are")
{
	GraphStage stage;
	ShaderGraph graph; // Red to its right and green to its upper edge, from its middle on.
	const uint32_t place = Add(graph, ShaderNodeKind::TextureCoordinate);
	Wire(graph, place, "Object", 1, "BaseColor");
	Material material{.IsUnlit = true};
	material.Shader = stage.AddShader("Place", graph);
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = vec3(0)});
	stage.Put("Wall", "Cube", {.IsUnlit = true}, vec3(3, 2, -0.5f), vec3(0), vec3(8, 8, 1));
	stage.Scene->Add<Decal>(
		stage.Put("Decal", vec3(3, 2, 0)), {.Material = stage.Add("Place", material), .Size = vec3(2)});
	stage.Look(vec3(3, 2, 5), vec3(3, 2, 0));
	stage.Eye.Lens.Kind = Projection::Orthographic;
	stage.Eye.Lens.Height = 2;
	const Image image = stage.Drawn({100, 100});
	const auto linear = [&](uint32_t x, uint32_t y, int channel)
	{
		const float value = static_cast<float>(image.At(x, y)[channel]) / 255;
		return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
	};
	CHECK_EQ(linear(74, 49, 0), doctest::Approx(0.49).epsilon(0.03));
	CHECK_EQ(linear(49, 24, 1), doctest::Approx(0.51).epsilon(0.03));
	CHECK_LT(linear(24, 74, 0), 0.01);
	CHECK_LT(linear(24, 74, 1), 0.01);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A second layer over the color of a material, its nodes, and what a mirror shows of it")
{
	GraphStage stage;
	stage.Assets.AddProvider(std::make_shared<PaintedSquare>(), "Tests");
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = vec3(0)});
	const auto picture = [&](const std::string& name, std::array<uint8_t, 4> left, std::array<uint8_t, 4> right)
	{
		Image image(8, 8);
		for (uint32_t i = 0; i < 64; i++)
			std::ranges::copy(i % 8 < 4 ? left : right, image.Pixels.begin() + i * 4);
		REQUIRE(SavePng(stage.Folder / (name + ".png"), image).IsOk());
		stage.Assets.Refresh();
		return stage.Id(name + ".png");
	};
	const std::array<uint8_t, 4> below{200, 100, 50, 255}, above{120, 180, 220, 128};
	const Material plain{.IsUnlit = true, .ColorTexture = picture("Below", below, below)};
	const AssetId detail = picture("Above", above, above);
	const Entity square = stage.Scene->Create("Square");
	stage.Scene->Add<Transform>(square);
	stage.Scene->Add<MeshRenderer>(square, {.Mesh = PaintedSquare::Id()});
	const auto show = [&](const std::string& name, const Material& material)
	{ stage.Scene->TryGet<MeshRenderer>(square)->Materials = {stage.Add(name, material)}; };
	// What an image editor makes of the two with that much of the upper one.
	const auto expected = [&](MaterialDetail how, float share)
	{
		std::array<int, 3> out{};
		for (size_t i = 0; i < 3; i++)
		{
			const float a = float(below[i]) / 255, b = float(above[i]) / 255;
			const float both = how == MaterialDetail::Multiply        ? a * b
							   : how == MaterialDetail::MultiplyTwice ? 2 * a * b
							   : how == MaterialDetail::Add           ? a + b
							   : how == MaterialDetail::Subtract      ? std::max(a - b, 0.0f)
							   : how == MaterialDetail::SoftLight     ? a * (a + 2 * b * (1 - a))
																	  : b;
			out[i] = int(std::lround(std::clamp(glm::mix(a, both, share), 0.0f, 1.0f) * 255));
		}
		return out;
	};
	const auto isNear = [](const std::array<int, 3>& a, const std::array<int, 3>& b, int most)
	{ return std::ranges::equal(a, b, [&](int x, int y) { return std::abs(x - y) <= most; }); };
	const auto check = [&](const std::string& name, const Material& material, const std::array<int, 3>& wanted)
	{
		stage.Look(vec3(0, 0, 2), vec3(0));
		show(name, material);
		const std::array<int, 3> drawn = MiddleOf(stage.Picture({64, 64}));
		CHECK_MESSAGE(isNear(drawn, wanted, 1), name, ": ", drawn[0], " ", drawn[1], " ", drawn[2], " and not ",
			wanted[0], " ", wanted[1], " ", wanted[2]);
		Material nodes = material;
		nodes.Shader = stage.AddShader(name + "Nodes", ShaderGraphOf(material));
		show(name + "OfNodes", nodes);
		const std::array<int, 3> written = MiddleOf(stage.Drawn({64, 64}));
		CHECK_MESSAGE(isNear(written, wanted, 1), name, " of nodes: ", written[0], " ", written[1], " ", written[2]);
	};

	Material material = plain;
	material.DetailTexture = detail;
	check("None", material, {200, 100, 50});
	using D = MaterialDetail;
	const float whole = 128.0f / 255;
	const std::pair<const char*, D> kinds[] = {{"Mix", D::Mix}, {"Multiply", D::Multiply}, {"Twice", D::MultiplyTwice},
		{"Add", D::Add}, {"Subtract", D::Subtract}, {"Soft", D::SoftLight}};
	for (const auto& [name, how] : kinds)
	{
		material.Detail = how;
		check(name, material, expected(how, whole));
	}
	material.Detail = D::Multiply;
	material.DetailStrength = 0.5f;
	check("Weak", material, expected(D::Multiply, whole / 2));
	material.DetailMask = picture("Mask", {0, 0, 0, 64}, {0, 0, 0, 64});
	check("Masked", material, expected(D::Multiply, whole / 2 * 64 / 255));
	material.DetailMask = {};
	material.DetailUsesVertexAlpha = true;
	check("Painted", material, expected(D::Multiply, whole / 2 * 128 / 255));
	// Nor does what is painted make anything transparent then.
	material.Mode = MaterialMode::Cutout;
	material.AlphaCutoff = 0.75f;
	check("PaintedCutout", material, expected(D::Multiply, whole / 2 * 128 / 255));
	material.Mode = MaterialMode::Transparent;
	check("PaintedGlass", material, expected(D::Multiply, whole / 2 * 128 / 255));
	// Without the second layer's texture it is seen that something is missing.
	material.DetailTexture = AssetId{0x1234};
	material.AlphaCutoff = 0.75f;
	Log::SetEcho(false);
	for (const MaterialMode mode : {MaterialMode::Cutout, MaterialMode::Transparent})
	{
		material.Mode = mode;
		show(mode == MaterialMode::Cutout ? "BrokenCutout" : "BrokenGlass", material);
		const Image broken = stage.Picture({64, 64});
		bool isMagenta = false;
		for (uint32_t x = 24; x < 40; x++) // It is checkered.
			isMagenta |= broken.At(x, 32)[0] == 255 && broken.At(x, 32)[1] == 0 && broken.At(x, 32)[2] == 255;
		CHECK_MESSAGE(isMagenta, static_cast<int>(mode));
	}
	Log::SetEcho(true);
	material.DetailTexture = detail;
	material.Mode = MaterialMode::Opaque;
	material.DetailUsesVertexAlpha = false;
	material.DetailStrength = 1;
	// The middle of the square is where the two halves meet, and a quarter of the way on it is all of the right one.
	material.DetailTexture = picture("Halves", {255, 255, 255, 255}, {0, 0, 0, 255});
	material.DetailOnSecondUv = true;
	check("Second", material, {0, 0, 0});
	material.DetailTiling = vec2(2, 1);
	material.Offset = vec2(0.125f, 0); // Of all textures: 2 * (0.75 + 0.125) is the right half again.
	check("Tiled", material, {0, 0, 0});
	material.Offset = vec2(-0.125f, 0);
	check("TiledBack", material, {200, 100, 50});

	// Seen by rays in a mirror, it is as bright as something plain of that color.
	if (stage.Card->Adapter().RayTracing)
	{
		stage.Graphics = {.RayTracedReflections = true};
		stage.Put("Mirror", "Cube", {.Metallic = 1, .Roughness = 0}, vec3(0, 0, 3), vec3(0), vec3(6, 6, 0.1f));
		stage.Look(vec3(0, 0, 1.2f), vec3(0, 0, 3));
		const auto mirrored = [&](const std::string& name, const Material& shown)
		{
			show(name, shown);
			return MiddleOf(stage.Picture({64, 64}));
		};
		material = plain;
		material.DetailTexture = detail;
		material.Detail = D::Multiply;
		const std::array<int, 3> color = expected(D::Multiply, whole);
		const std::array<uint8_t, 4> same{uint8_t(color[0]), uint8_t(color[1]), uint8_t(color[2]), 255};
		const std::array<int, 3> seen = mirrored("InMirror", material);
		CHECK_GT(seen[0], 20);
		CHECK(
			isNear(seen, mirrored("PlainInMirror", {.IsUnlit = true, .ColorTexture = picture("Same", same, same)}), 2));
		CHECK_FALSE(isNear(seen, mirrored("BelowInMirror", plain), 6));
		// What is painted cuts no holes into it there either.
		material.DetailUsesVertexAlpha = true;
		const std::array<int, 3> solid = mirrored("PaintedInMirror", material);
		CHECK_GT(solid[0], 20);
		material.Mode = MaterialMode::Cutout;
		material.AlphaCutoff = 0.75f;
		CHECK(isNear(mirrored("CutoutInMirror", material), solid, 2));
	}
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("The strength of a normal texture is that of its slopes, however steep they get")
{
	GraphStage stage;
	stage.Assets.AddProvider(std::make_shared<PaintedSquare>(), "Tests");
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = vec3(0)});
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0)), {.Intensity = 3});
	stage.Look(vec3(0, 0, 2), vec3(0));
	const Entity square = stage.Scene->Create("Square");
	stage.Scene->Add<Transform>(square);
	stage.Scene->Add<MeshRenderer>(square, {.Mesh = PaintedSquare::Id()});
	// A side that rises by so much for each meter to the right.
	const auto drawn = [&](const std::string& name, float slope, float strength)
	{
		const vec3 normal = glm::normalize(vec3(-slope, 0, 1)) * 127.5f + 127.5f;
		Image image(4, 4);
		for (uint32_t i = 0; i < 16; i++)
			for (int channel = 0; channel < 3; channel++)
				image.Pixels[i * 4 + static_cast<size_t>(channel)] = static_cast<uint8_t>(std::lround(normal[channel]));
		REQUIRE(SavePng(stage.Folder / (name + ".png"), image).IsOk());
		stage.Assets.Refresh();
		Material material{.Roughness = 1, .NormalTexture = stage.Id(name + ".png"), .NormalStrength = strength};
		stage.Scene->TryGet<MeshRenderer>(square)->Materials = {stage.Add(name, material)};
		const int own = MiddleOf(stage.Picture({64, 64}))[1];
		material.Shader = stage.AddShader(name + "Nodes", ShaderGraphOf(material));
		stage.Scene->TryGet<MeshRenderer>(square)->Materials = {stage.Add(name + "OfNodes", material)};
		CHECK(std::abs(MiddleOf(stage.Drawn({64, 64}))[1] - own) <= 1);
		return own;
	};
	for (const float slope : {0.1f, 0.5f, 1.0f})
	{
		CAPTURE(slope);
		CHECK(std::abs(drawn("Steeper", slope, 3) - drawn("AsSteep", slope * 3, 1)) <= 3);
		CHECK(std::abs(drawn("Flatter", slope, 0.5f) - drawn("AsFlat", slope / 2, 1)) <= 2);
	}
	CHECK(drawn("Steep", 1, 3) + 40 < drawn("Flat", 1, 1));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Light bounces off nodes as it does off the material that they were made of")
{
	GraphStage stage({"Showcase"});
	if (!stage.Card->Adapter().RayTracing)
	{
		MESSAGE("not tried: this card traces no rays");
		return;
	}
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = vec3(0)});
	stage.Look(vec3(0, 1.4f, 4), vec3(0, 1.4f, 0), 60);
	const Entity light = stage.Put("Light", vec3(0, 1.4f, 0));
	stage.Scene->Add<GlobalIllumination>(light, {.Size = vec3(6, 4, 6), .Spacing = 0.5f});

	// What sends light out or back stands beside what is looked at, and none of it is in the picture.
	const Material white{.Color = vec4(0.8f, 0.8f, 0.8f, 1), .Roughness = 1};
	stage.Put("Wall", "Cube", white, vec3(0, 1.4f, -1), vec3(0), vec3(2.4f, 2.4f, 0.2f));
	std::map<std::string, Material> materials;
	materials["Glow"] = {.Color = vec4(0, 0, 0, 1), .Emission = vec3(0.1f, 0.4f, 1), .EmissionStrength = 3};
	materials["Colour"] = {.Color = vec4(0.9f, 0.3f, 0.05f, 1), .Roughness = 0.7f, .Tiling = vec2(3)};
	materials["Metal"] = {.Color = vec4(0.2f, 0.9f, 0.3f, 1), .Metallic = 1, .Roughness = 0.4f};
	std::map<std::string, Entity> things;
	things["Glow"] = stage.Put("Glow", "Cube", materials["Glow"], vec3(-2.4f, 1.4f, 0), vec3(0), vec3(0.2f, 2, 1));
	things["Colour"] = stage.Put("Colour", "Cube", materials["Colour"], vec3(2.4f, 1.4f, 0), vec3(0), vec3(0.2f, 3, 3));
	things["Metal"] = stage.Put("Metal", "Cube", materials["Metal"], vec3(0, -0.5f, 0), vec3(0), vec3(3, 0.2f, 3));
	stage.Scene->Add<PointLight>(
		stage.Put("Lamp", vec3(0.8f, 1.4f, 1.8f)), {.Color = vec3(1), .Intensity = 0.7f, .Range = 100});

	const auto sum = [](const Image& image)
	{
		std::array<double, 3> all{};
		for (uint32_t y = 0; y < image.Height; y++)
			for (uint32_t x = 0; x < image.Width; x++)
				for (size_t channel = 0; channel < 3; channel++)
					all[channel] += image.At(x, y)[channel];
		return all;
	};
	const Image before = stage.Picture({160, 120});
	for (auto& [name, material] : materials)
	{
		material.Shader = stage.AddShader(name + "Nodes", ShaderGraphOf(material));
		stage.Scene->TryGet<MeshRenderer>(things[name])->Materials = {stage.Add(name + "OfNodes", material)};
	}
	const Image after = stage.Drawn({160, 120});
	CHECK_LE(LargestDifference(before, after), 3);

	// That says something only if each of them counts.
	for (const auto& [name, thing] : things)
	{
		const std::vector<AssetId> own = stage.Scene->TryGet<MeshRenderer>(thing)->Materials;
		const AssetId black = stage.Add(name + "Black", {.Color = vec4(0, 0, 0, 1), .Roughness = 1});
		stage.Scene->TryGet<MeshRenderer>(thing)->Materials = {black};
		CHECK_GT(LargestDifference(after, stage.Picture({160, 120})), 6);
		stage.Scene->TryGet<MeshRenderer>(thing)->Materials = own;
	}

	// Nodes that change are followed: what was a glow of one colour is now one of another.
	Material other = materials["Glow"];
	other.Emission = vec3(1, 0.1f, 0.1f);
	stage.AddShader("GlowNodes", ShaderGraphOf(other));
	const std::array<double, 3> now = sum(stage.Drawn({160, 120})), then = sum(after);
	CHECK_GT(now[0], then[0] * 1.05);
	CHECK_LT(now[2], then[2] * 0.95);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Materials out of nodes alone")
{
	GraphStage stage;
	stage.Put("Floor", "Plane", {.Color = vec4(0.4f, 0.4f, 0.4f, 1), .Roughness = 0.9f}, vec3(0), vec3(0), vec3(20));
	const auto put = [&](const char* name, const char* shape, const ShaderGraph& graph, vec3 position,
						 MaterialMode mode = MaterialMode::Opaque)
	{
		Material material{.Mode = mode};
		material.Shader = stage.AddShader(name, graph);
		stage.Put(name, shape, material, position, vec3(0, 30, 0));
	};
	ShaderGraph rust; // Two colours by a noise, rough where it is brown, and bumpy.
	{
		const uint32_t place = Add(rust, ShaderNodeKind::TextureCoordinate);
		const uint32_t noise = Add(rust, ShaderNodeKind::NoiseTexture, {{"Scale", 4}, {"Detail", 5}});
		const uint32_t ramp = Add(rust, ShaderNodeKind::ColorRamp);
		rust.Find(ramp)->Stops = {{0.45f, vec4(0.6f, 0.62f, 0.65f, 1)}, {0.55f, vec4(0.35f, 0.1f, 0.03f, 1)}};
		const uint32_t metal =
			Add(rust, ShaderNodeKind::MapRange, {{"FromMin", 0.45f}, {"FromMax", 0.55f}, {"ToMin", 1}, {"ToMax", 0}});
		const uint32_t rough = Add(rust, ShaderNodeKind::MapRange,
			{{"FromMin", 0.45f}, {"FromMax", 0.55f}, {"ToMin", 0.25f}, {"ToMax", 0.95f}});
		const uint32_t bump = Add(rust, ShaderNodeKind::Bump, {{"Distance", 0.05f}});
		Wire(rust, place, "Object", noise, "Vector");
		Wire(rust, noise, "Factor", ramp, "Factor");
		Wire(rust, noise, "Factor", metal, "Value");
		Wire(rust, noise, "Factor", rough, "Value");
		Wire(rust, noise, "Factor", bump, "Height");
		Wire(rust, ramp, "Color", 1, "BaseColor");
		Wire(rust, metal, "Value", 1, "Metallic");
		Wire(rust, rough, "Value", 1, "Roughness");
		Wire(rust, bump, "Normal", 1, "Normal");
	}
	put("Rust", "Sphere", rust, vec3(-2.4f, 0.5f, 0));
	ShaderGraph tiles;
	{
		const uint32_t checker = Add(tiles, ShaderNodeKind::CheckerTexture,
			{{"Scale", 4}, {"Color1", Json::MakeArray({0.8f, 0.8f, 0.75f})},
				{"Color2", Json::MakeArray({0.02f, 0.1f, 0.12f})}});
		Wire(tiles, checker, "Color", 1, "BaseColor");
		tiles.Find(1)->Values.Set("Roughness", 0.15f);
	}
	put("Tiles", "Cube", tiles, vec3(-1.2f, 0.5f, 0));
	ShaderGraph cells; // Holes where the cells' middles are.
	{
		const uint32_t voronoi = Add(cells, ShaderNodeKind::VoronoiTexture, {{"Scale", 6}});
		const uint32_t more = Add(cells, ShaderNodeKind::Math, {{"Operation", "GreaterThan"}, {"B", 0.3f}});
		Wire(cells, voronoi, "Distance", more, "A");
		Wire(cells, more, "Value", 1, "Alpha");
		cells.Find(1)->Values.Set("BaseColor", Json::MakeArray({0.7f, 0.5f, 0.1f}));
	}
	put("Cells", "Cube", cells, vec3(0, 0.5f, 0), MaterialMode::Cutout);
	ShaderGraph glow; // Brighter toward its edge.
	{
		const uint32_t fresnel = Add(glow, ShaderNodeKind::Fresnel, {{"IOR", 1.3f}});
		const uint32_t waves = Add(glow, ShaderNodeKind::WaveTexture, {{"Scale", 3}, {"Distortion", 1}});
		const uint32_t mix = Add(glow, ShaderNodeKind::Mix, {{"Blend", "Screen"}, {"Factor", 1}});
		Wire(glow, fresnel, "Factor", mix, "A");
		Wire(glow, waves, "Factor", mix, "B");
		Wire(glow, mix, "Color", 1, "Alpha");
		glow.Find(1)->Values.Set("BaseColor", Json::MakeArray({0.05f, 0.3f, 0.6f}));
		glow.Find(1)->Values.Set("EmissionColor", Json::MakeArray({0.1f, 0.5f, 1}));
		glow.Find(1)->Values.Set("EmissionStrength", 0.6f);
	}
	put("Glow", "Sphere", glow, vec3(1.2f, 0.5f, 0), MaterialMode::Transparent);
	ShaderGraph normals; // The world's X, Y and Z as colours.
	{
		const uint32_t geometry = Add(normals, ShaderNodeKind::Geometry),
					   own = Add(normals, ShaderNodeKind::Expression);
		normals.Find(own)->Code = "a * 0.5 + 0.5";
		Wire(normals, geometry, "Normal", own, "A");
		Wire(normals, own, "Vector", 1, "BaseColor");
	}
	put("Normals", "Cone", normals, vec3(2.4f, 0.5f, 0));
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), vec3(-40, 50, 0)));
	stage.Look(vec3(0.3f, 2.2f, 5), vec3(0, 0.45f, 0));
	CHECK_EQ(CheckAgainstReference("Shaders", stage.Drawn(), stage.WithTextures()), "");
	CHECK_FALSE(stage.Renderer->Statistics().HasMotion);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_SUITE_END();

// A suite of its own: with AddressSanitizer the compiler takes so long that all of them are too much for one.
TEST_SUITE_BEGIN("ShaderChanges");

TEST_CASE("One shader for several materials, and one that moves")
{
	GraphStage stage;
	ShaderGraph graph;
	const uint32_t own = Add(graph, ShaderNodeKind::MaterialValues);
	Wire(graph, own, "Color", 1, "EmissionColor");
	graph.Find(1)->Values.Set("EmissionStrength", 1);
	graph.Find(1)->Values.Set("BaseColor", Json::MakeArray({0, 0, 0}));
	Material material{.IsUnlit = true, .Color = vec4(1, 0, 0, 1)};
	material.Shader = stage.AddShader("Own", graph);
	SetCube(stage, material);
	CHECK(MiddleOf(stage.Drawn({64, 64})) == std::array{255, 0, 0});
	material.Color = vec4(0, 1, 0, 1);
	const AssetId green = stage.Add("Green", material);
	stage.Scene->TryGet<MeshRenderer>(stage.Find("Cube"))->Materials = {green};
	CHECK(MiddleOf(stage.Drawn({64, 64})) == std::array{0, 255, 0});
	CHECK_FALSE(stage.Maker.IsBusy());

	const uint32_t time = Add(graph, ShaderNodeKind::Time, {{"Speed", 0.5f}});
	Wire(graph, time, "Fraction", 1, "EmissionColor");
	stage.AddShader("Own", graph);
	stage.Maker.Finish();
	const auto at = [&](double seconds)
	{
		const Result<Image> image = stage.Renderer->Picture(GatherScene(*stage.Scene, stage.Renderer->Animations()),
			RenderView{.Eye = stage.Eye, .Clock = seconds, .Dither = false}, {64, 64});
		REQUIRE(image.IsOk());
		return MiddleOf(*image)[0];
	};
	CHECK(at(0) == 0);
	CHECK(at(1) == 188); // Half the light, as a screen shows it.
	CHECK(stage.Renderer->Statistics().HasMotion);
	stage.Picture({64, 64}, RenderShow::Wireframe); // In which nothing of it is seen, so nobody has to draw it again.
	CHECK_FALSE(stage.Renderer->Statistics().HasMotion);
	CHECK(at(2) == 0);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("One shader shows the textures of each material that uses it")
{
	GraphStage stage;
	const auto paint = [&](const std::string& name, std::array<uint8_t, 4> color)
	{
		Image image(4, 4);
		for (uint32_t i = 0; i < 16; i++)
			std::ranges::copy(color, image.Pixels.begin() + i * 4);
		REQUIRE(SavePng(stage.Folder / (name + ".png"), image).IsOk());
		stage.Assets.Refresh();
		return stage.Id(name + ".png");
	};
	const AssetId red = paint("Red", {200, 10, 20, 255}), blue = paint("Blue", {20, 10, 200, 255}),
				  numbers = paint("Numbers", {10, 100, 60, 255});
	SetCube(stage, {});
	const auto show = [&](const std::string& name, const Material& material)
	{
		stage.Scene->TryGet<MeshRenderer>(stage.Find("Cube"))->Materials = {stage.Add(name, material)};
		return MiddleOf(stage.Drawn({64, 64}));
	};
	ShaderGraph graph;
	const uint32_t picture = Add(graph, ShaderNodeKind::ImageTexture, {{"Source", "ColorTexture"}});
	Wire(graph, picture, "Color", 1, "BaseColor");
	const AssetId shader = stage.AddShader("Shared", graph);
	CHECK(show("First", {.IsUnlit = true, .Shader = shader, .ColorTexture = red}) == std::array{200, 10, 20});
	CHECK(show("Second", {.IsUnlit = true, .Shader = shader, .ColorTexture = blue}) == std::array{20, 10, 200});
	CHECK(show("Without", {.IsUnlit = true, .Shader = shader}) == std::array{255, 255, 255});
	CHECK_FALSE(stage.Maker.IsBusy());

	// Each of the others, with what its numbers mean.
	const auto from = [&](const char* source)
	{
		graph.Find(picture)->Values.Set("Source", source);
		return stage.AddShader("Shared", graph);
	};
	Material material{.IsUnlit = true, .Shader = from("DetailTexture"), .DetailTexture = red};
	CHECK(show("Detail", material) == std::array{200, 10, 20});
	material = {.IsUnlit = true, .Shader = from("EmissionTexture"), .EmissionTexture = blue};
	CHECK(show("Emission", material) == std::array{20, 10, 200});
	const auto light = [](int value) { return static_cast<int>(std::lround(255 * ToScreen(float(value) / 255))); };
	const std::array<int, 3> asLight{light(10), light(100), light(60)};
	material = {.IsUnlit = true, .Shader = from("MetalRoughTexture"), .MetalRoughTexture = numbers};
	CHECK(show("MetalRough", material) == asLight);
	material = {.IsUnlit = true, .Shader = from("OcclusionTexture"), .OcclusionTexture = numbers};
	CHECK(show("Occlusion", material) == asLight);
	material = {.IsUnlit = true, .Shader = from("DetailMask"), .DetailMask = numbers};
	CHECK(show("Mask", material) == asLight);

	// Bumps are as strong as the material says, times what the node says.
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0)), {.Intensity = 3});
	material = {.Roughness = 1, .NormalTexture = paint("Bumps", {180, 128, 230, 255}), .NormalStrength = 2};
	const std::array<int, 3> own = show("Bumpy", material);
	graph = {};
	const uint32_t bumps = Add(graph, ShaderNodeKind::NormalMap, {{"Source", "NormalTexture"}, {"Strength", 0.5f}});
	Wire(graph, bumps, "Normal", 1, "Normal");
	graph.Find(1)->Values.Set("BaseColor", Json::MakeArray({1, 1, 1}));
	graph.Find(1)->Values.Set("Roughness", 1);
	material.Shader = stage.AddShader("Bumps", graph);
	material.NormalStrength = 4;
	CHECK(std::abs(show("BumpyNodes", material)[1] - own[1]) <= 1);
	material.NormalStrength = 0;
	CHECK(show("Flat", material)[1] > own[1] + 10);
	CHECK_EQ(stage.Errors(), 0);
}

// One that a plugin brings along.
struct ProvidedShader : AssetProvider
{
	static AssetId Id() { return ProvidedId("Tests", "Shaders", ShaderGraph::s_AssetKind, "Green"); }

	std::string Name() const override { return "Shaders"; }
	Result<std::vector<ProvidedAsset>> List() override
	{
		return std::vector<ProvidedAsset>{{"Green", ShaderGraph::s_AssetKind, "Green"}};
	}
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset&) override
	{
		const auto graph = std::make_shared<ShaderGraph>();
		graph->Find(1)->Values.Set("BaseColor", Json::MakeArray({0, 1, 0}));
		return std::shared_ptr<const void>(graph);
	}
};

TEST_CASE("A shader that a plugin provides is compiled like one of the project")
{
	GraphStage stage;
	stage.Assets.AddProvider(std::make_shared<ProvidedShader>(), "Tests");
	stage.Assets.Refresh();
	SetCube(stage, {.IsUnlit = true, .Shader = ProvidedShader::Id()});
	CHECK(MiddleOf(stage.Drawn({64, 64})) == std::array{0, 255, 0});
	CHECK(std::filesystem::exists(CompiledShaderPath(stage.Folder.Path(), ProvidedShader::Id())));
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A terrain draws a layer without the shader of its material, but with all else that this has")
{
	GraphStage stage({"Showcase"});
	stage.Scene->Add<DirectionalLight>(stage.Put("Sun", vec3(0), {-40, 30, 0}), {.Intensity = 3});
	stage.SetSky({.Color = {0.3f, 0.4f, 0.6f}});
	Terrain& terrain = stage.Scene->Add<Terrain>(stage.Put("Terrain", vec3(0)));
	terrain.Dug = std::make_shared<const Ground>(ivec2(1));
	Material tiles{.Color = {0.9f, 0.8f, 0.7f, 1}, .ColorTexture = stage.Id("Showcase/TileColor.png")};
	stage.Look({3, 6, 14}, {0, 0, 0}, 60);
	terrain.Layer1 = {.Material = stage.Add("Tiles", tiles), .Size = 4};
	const Image plain = stage.Drawn({320, 200});

	tiles.Shader = stage.AddShader("Own", ShaderGraph());
	const AssetId shaded = stage.Add("Shaded", tiles);
	// Something else shows it with its shader.
	stage.Scene->Add<MeshRenderer>(stage.Put("Cube", vec3(0, 500, 0)), {BuiltInMesh("Cube"), {shaded}});
	stage.Scene->TryGet<Terrain>(stage.Find("Terrain"))->Layer1.Material = shaded;
	CHECK(stage.Drawn({320, 200}).Pixels == plain.Pixels);
	// Whoever chooses the shader itself gets a layer that is nothing but its colour, as without a material.
	stage.Scene->TryGet<Terrain>(stage.Find("Terrain"))->Layer1.Material = tiles.Shader;
	const std::array<int, 3> middle = MiddleOf(stage.Drawn({320, 200}));
	CHECK_FALSE((middle[0] > 200 && middle[1] < 80 && middle[2] > 200)); // What is missing is magenta.
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("Particles that are meshes give their colour to the nodes")
{
	GraphStage stage;
	SetCube(stage, {});
	ShaderGraph graph;
	const uint32_t painted = Add(graph, ShaderNodeKind::VertexColor);
	Wire(graph, painted, "Color", 1, "EmissionColor");
	graph.Find(1)->Values.Set("EmissionStrength", 1);
	graph.Find(1)->Values.Set("BaseColor", Json::MakeArray({0, 0, 0}));
	Material material;
	material.Shader = stage.AddShader("Painted", graph);

	using Kind = ParticleModuleKind;
	ParticleEmitter one{.Loops = false, .Rate = ParticleNumber::Always(0), .Bursts = {{.Count = 1}}};
	one.Start = {MakeParticleModule(Kind::Life, LifeModule{ParticleNumber::Always(10)}),
		MakeParticleModule(Kind::Size, SizeModule{ParticleNumber::Always(1)}),
		MakeParticleModule(Kind::Color, ColorModule{ParticleColor::Always({1, 0, 1, 1})})};
	one.Look = {
		.Kind = ParticleDrawKind::Mesh, .Mesh = BuiltInMesh("Cube"), .Material = stage.Add("Painted", material)};
	const ParticleEffect effect{.Emitters = {one}};
	REQUIRE(MakeParticleEffectImporter().WriteContent(stage.Assets.Folder() / "One.particles", &effect).IsOk());
	REQUIRE(stage.Assets.Refresh().empty());
	const Entity cube = stage.Find("Cube");
	stage.Scene->Remove<MeshRenderer>(cube);
	stage.Scene->Add<ParticleSource>(cube, {.Effect = stage.Id("One.particles")});
	CHECK(MiddleOf(stage.Drawn({64, 64})) == std::array{255, 0, 255});
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("A shader that comes into the picture later has its numbers too")
{
	GraphStage stage;
	AssetId materials[2];
	for (int i = 0; i < 2; i++)
	{
		ShaderGraph graph;
		graph.Find(1)->Values.Set("BaseColor", Json::MakeArray({i, 1, 0}));
		Material material{.IsUnlit = true};
		material.Shader = stage.AddShader(i == 0 ? "First" : "Second", graph);
		materials[i] = stage.Add(i == 0 ? "Green" : "Yellow", material);
	}
	SetCube(stage, {});
	stage.Scene->TryGet<MeshRenderer>(stage.Find("Cube"))->Materials = {materials[0]};
	for (const AssetId material : materials)
		stage.Maker.Of((*stage.Assets.Load<Material>(material))->Shader); // Both are compiled from the start.
	CHECK(MiddleOf(stage.Drawn({64, 64})) == std::array{0, 255, 0});
	// Nothing in the project changes from here on, as in a game that puts something new into its scene.
	stage.Scene->TryGet<MeshRenderer>(stage.Find("Cube"))->Materials = {materials[1]};
	CHECK(MiddleOf(stage.Drawn({64, 64})) == std::array{255, 255, 0});
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("What is shown while a shader is made, and when that fails")
{
	GraphStage stage;
	Log::SetEcho(false);
	ShaderGraph graph;
	graph.Find(1)->Values.Set("BaseColor", Json::MakeArray({0, 0, 1}));
	Material material{.IsUnlit = true, .Color = vec4(1, 0, 0, 1)};
	material.Shader = stage.AddShader("Paint", graph);
	SetCube(stage, material);
	CHECK(MiddleOf(stage.Picture({64, 64})) == std::array{255, 0, 0}); // The material without it.
	CHECK(MiddleOf(stage.Drawn({64, 64})) == std::array{0, 0, 255});
	// A number is there at once.
	graph.Find(1)->Values.Set("BaseColor", Json::MakeArray({0, 1, 0}));
	stage.AddShader("Paint", graph);
	CHECK(MiddleOf(stage.Picture({64, 64})) == std::array{0, 255, 0});

	// The last one that could be compiled stays.
	const uint32_t own = Add(graph, ShaderNodeKind::Expression);
	graph.Find(own)->Code = "nonsense";
	Wire(graph, own, "Vector", 1, "BaseColor");
	stage.AddShader("Paint", graph);
	CHECK(MiddleOf(stage.Drawn({64, 64})) == std::array{0, 255, 0});
	graph.Find(own)->Code = "float3(1, 1, 0)";
	stage.AddShader("Paint", graph);
	CHECK(MiddleOf(stage.Drawn({64, 64})) == std::array{255, 255, 0});

	// A game has only what was kept.
	Result<std::unique_ptr<SceneRenderer>> game = SceneRenderer::Create(*stage.Card, stage.Assets);
	REQUIRE(game.IsOk());
	const auto played = [&]
	{ return MiddleOf(*(*game)->Picture(GatherScene(*stage.Scene, (*game)->Animations()), stage.Eye, {64, 64})); };
	CHECK(played() == std::array{255, 255, 0});
	graph.Find(own)->Code = "nonsense";
	stage.AddShader("Paint", graph);
	game->reset();
	game = SceneRenderer::Create(*stage.Card, stage.Assets);
	const std::array<int, 3> missing = played();
	CHECK((missing == std::array{255, 0, 255} || missing[1] == 0));
	Log::SetEcho(true);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("What comes out of single nodes is drawn into squares of one texture")
{
	GraphStage stage;
	ShaderGraph graph;
	const uint32_t place = Add(graph, ShaderNodeKind::TextureCoordinate),
				   paint = Add(graph, ShaderNodeKind::Color, {{"Color", Json::MakeArray({0, 1, 0})}}),
				   own = Add(graph, ShaderNodeKind::MaterialValues), time = Add(graph, ShaderNodeKind::Time);
	const AssetId material = stage.Add("Red", {.Color = vec4(1, 0, 0, 1)});
	nvrhi::IDevice* device = stage.Card->Nvrhi();
	const nvrhi::TextureHandle texture = device->createTexture(nvrhi::TextureDesc()
			.setWidth(128)
			.setHeight(64)
			.setFormat(nvrhi::Format::RGBA8_UNORM)
			.setIsRenderTarget(true)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::RenderTarget));
	const nvrhi::FramebufferHandle target =
		device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(texture));
	const nvrhi::CommandListHandle commands = device->createCommandList();
	const auto draw = [&](std::initializer_list<uint32_t> nodes, AssetId of, double clock)
	{
		std::vector<WrittenShader> written;
		std::vector<Editor::ShaderOutcome> made;
		for (const uint32_t node : nodes)
		{
			written.push_back(WriteShader(graph, {node, 0}));
			made.push_back(Editor::CompileGraph("NodePicture.hlsl", "PicturePixel", written.back()));
			REQUIRE(made.back().Problems.empty());
		}
		std::vector<NodePicture> pictures;
		for (uint32_t i = 0; i < written.size(); i++)
			pictures.push_back(
				{.Code = made[i].Code, .Graph = &graph, .Written = &written[i], .Corner = {i * 32, 16}, .Size = 32});
		commands->open();
		commands->clearTextureFloat(texture, nvrhi::AllSubresources, nvrhi::Color(0, 0, 1, 1));
		stage.Renderer->DrawNodes(commands, target, pictures, of, clock);
		commands->close();
		device->executeCommandList(commands);
		return stage.Card->ReadBack(texture).Take();
	};
	const auto at = [](const Image& image, uint32_t x, uint32_t y)
	{ return std::array<int, 3>{image.At(x, y)[0], image.At(x, y)[1], image.At(x, y)[2]}; };

	const Image image = draw({place, paint, own}, material, 0);
	// The place on the mesh, from the upper left corner on: 1.5 / 32 is 61 of 255 on a screen, and 30.5 / 32 is 250.
	CHECK(at(image, 1, 17) == std::array{61, 61, 0});
	CHECK(at(image, 30, 17) == std::array{250, 61, 0});
	CHECK(at(image, 1, 46) == std::array{61, 250, 0});
	CHECK(at(image, 40, 30) == std::array{0, 255, 0});
	CHECK(at(image, 80, 30) == std::array{255, 0, 0}); // Of the material it is shown for.
	for (const auto& [x, y] : {std::pair{0u, 15u}, {0u, 48u}, {96u, 30u}})
		CHECK(at(image, x, y) == std::array{0, 0, 255}); // Nothing beside the squares.

	// For a shader without a material, everything a material has of its own is plain.
	CHECK(at(draw({own}, stage.AddShader("Alone", graph), 0), 10, 30) == std::array{255, 255, 255});
	CHECK(at(draw({time}, material, 0), 10, 30) == std::array{0, 0, 0});
	CHECK(at(draw({time}, material, 3), 10, 30) == std::array{255, 255, 255});
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("The line around something follows the holes that nodes make")
{
	GraphStage stage;
	ShaderGraph graph;
	const uint32_t place = Add(graph, ShaderNodeKind::TextureCoordinate),
				   parts = Add(graph, ShaderNodeKind::SeparateXyz);
	const uint32_t left = Add(graph, ShaderNodeKind::Math, {{"Operation", "LessThan"}, {"B", 0}});
	Wire(graph, place, "Object", parts, "Vector");
	Wire(graph, parts, "X", left, "A");
	Wire(graph, left, "Value", 1, "Alpha");
	Material material{.Mode = MaterialMode::Cutout, .IsUnlit = true};
	material.Shader = stage.AddShader("Half", graph);
	SetCube(stage, material);
	stage.Maker.Finish();
	RenderView view{.Eye = stage.Eye, .Dither = false};
	view.Overlay.MainOutlined = {stage.Find("Cube")};
	const Result<Image> image =
		stage.Renderer->Picture(GatherScene(*stage.Scene, stage.Renderer->Animations()), view, {128, 128});
	REQUIRE(image.IsOk());
	const auto blueAt = [&](uint32_t x) { return int(image->At(x, 64)[2]) - int(image->At(x, 64)[0]); };
	int edge = 0; // In the middle of the cube, where the half that is there ends.
	for (uint32_t x = 60; x < 70; x++)
		edge = std::max(edge, blueAt(x));
	CHECK_GT(edge, 60);
	CHECK_LT(blueAt(100), 10);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_CASE("The edges of a thing are the same whatever its nodes make of it")
{
	GraphStage stage;
	SetCube(stage, {});
	const Image plain = stage.Picture({128, 128}, RenderShow::Wireframe);
	ShaderGraph graph; // Of which nothing is seen in the finished picture.
	graph.Find(1)->Values.Set("Alpha", 0);
	Material material{.Mode = MaterialMode::Cutout};
	material.Shader = stage.AddShader("Nothing", graph);
	stage.Scene->TryGet<MeshRenderer>(stage.Find("Cube"))->Materials = {stage.Add("Nothing", material)};
	CHECK(MiddleOf(stage.Drawn({128, 128})) == std::array{0, 0, 0});
	CHECK_EQ(stage.Picture({128, 128}, RenderShow::Wireframe).Pixels, plain.Pixels);
	CHECK_EQ(stage.Errors(), 0);
}

TEST_SUITE_END();
