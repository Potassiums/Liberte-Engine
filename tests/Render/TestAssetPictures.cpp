// Small pictures of assets, and where the editor's window shows them.
#include "Editor/CountedAssets.h"
#include "Engine/Animation/Animation.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Core/File.h"
#include "Engine/Terrain/GroundFile.h"
#include "Engine/Terrain/Terrain.h"
#include "Engine/World/PrefabAsset.h"
#include "Render/ReferenceImage.h"
#include "Render/WindowStage.h"
#include "TemporaryFolder.h"
#include "Unit/GltfMaker.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <thread>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

struct PictureStage : WindowStage
{
	explicit PictureStage(std::vector<System> systems = {MakeMover()}, PluginFolders plugins = {})
		: WindowStage({1600, 900}, 1, std::move(systems), std::move(plugins))
	{
		MakeProject();
	}

	std::filesystem::path At(const char* path) const { return Editor->ProjectFolder() / PathFromUtf8(path); }
	AssetId IdOf(const char* path) const
	{
		const AssetEntry* entry = Editor->Assets().FindFile(path);
		REQUIRE_MESSAGE(entry, path);
		return entry->Id;
	}
	AssetId Make(std::string_view command, std::string_view arguments, const char* answer = "Asset")
	{
		return *AssetId::Parse(Run(command, arguments).Find(answer)->AsString());
	}
	// `isSeenThrough`: from its middle on.
	void Paint(const char* path, uvec2 size, vec3 color, bool isSeenThrough = false)
	{
		Image image(size.x, size.y);
		for (uint32_t y = 0; y < size.y; y++)
			for (uint32_t x = 0; x < size.x; x++)
			{
				for (int i = 0; i < 3; i++)
					image.At(x, y)[i] = uint8_t(color[i]);
				image.At(x, y)[3] = isSeenThrough && x >= size.x / 2 ? 0 : 255;
			}
		REQUIRE(SavePng(At(path), image).IsOk());
		Editor->Assets().Refresh(); // Not the command, which a game that is played would refuse.
	}
	// A model with one mesh: a sail with its top there.
	void Sail(const char* path, vec3 top)
	{
		Tests::GltfMaker maker;
		maker.Add(std::vector<vec3>{{0, 0, 0}, {1, 0, 0}, top}, "VEC3", 5126);
		maker.Set("meshes", R"([{"name": "Sail", "primitives": [{"attributes": {"POSITION": 0}}]}])");
		maker.Set("nodes", R"([{"name": "Boat", "mesh": 0}])");
		maker.Set("scenes", R"([{"nodes": [0]}])");
		REQUIRE(WriteFile(At(path), maker.AsBinary()).IsOk());
		Editor->Assets().Refresh();
	}
	// A post with a ball on it, both of one material. Returns the prefab.
	AssetId Lamp(AssetId material)
	{
		const auto put = [&](const char* name, const std::string& parent, const std::string& components)
		{
			return Run("Entity.Create", std::format(R"({{"Name": "{}", "Parent": {}, "Components": {}}})", name,
											parent.empty() ? "null" : "\"" + parent + "\"", components))
				.Find("Entity")
				->AsString();
		};
		const auto shape = [&](const char* mesh, const char* place)
		{
			return std::format(R"({{"Transform": {}, "MeshRenderer": {{"Mesh": "{}", "Materials": ["{}"]}}}})", place,
				BuiltInMesh(mesh).ToText(), material.ToText());
		};
		const std::string lamp = put("Lamp", "", R"({"Transform": {"Position": [40, 0, 7]}})");
		put("Post", lamp, shape("Cylinder", R"({"Position": [0, 0.5, 0], "Scale": [0.1, 1, 0.1]})"));
		Bulb = put("Bulb", lamp, shape("Sphere", R"({"Position": [0, 1.2, 0], "Scale": [0.5, 0.5, 0.5]})"));
		return Make("Prefab.Create", std::format(R"({{"Entity": "{}", "Path": "Lamp.prefab"}})", lamp), "Prefab");
	}

	// Something in the scene, of which there is a prefab afterwards and nothing else.
	AssetId MakePrefab(const char* path, const std::string& components)
	{
		const std::string thing =
			Run("Entity.Create", std::format(R"({{"Name": "Thing", "Components": {}}})", components))
				.Find("Entity")
				->AsString();
		return MakePrefabOf(path, thing);
	}
	AssetId MakePrefabOf(const char* path, const std::string& thing)
	{
		const AssetId prefab =
			Make("Prefab.Create", std::format(R"({{"Entity": "{}", "Path": "{}"}})", thing, path), "Prefab");
		Run("Entity.Delete", R"({"Entities": [")" + thing + "\"]}");
		return prefab;
	}
	void Enlarge(const char* path, uintmax_t size) // With what nobody reads.
	{
		std::filesystem::resize_file(At(path), size);
		Editor->Assets().Refresh();
	}

	// How it is shown when nothing more is to be done about it. Nothing: by its icon.
	Image PictureOf(AssetId asset)
	{
		Ui::AssetPictures& pictures = Shared().Pictures();
		for (int i = 0; i < 2000 && (i == 0 || pictures.IsBusy()); i++)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(i == 0 ? 0 : 5));
			pictures.Find(asset);
			Step();
		}
		CHECK_FALSE(pictures.IsBusy());
		const Ui::AssetPicture picture = pictures.Find(asset);
		if (!picture)
			return {};
		Result<Image> image =
			Card->ReadBack(reinterpret_cast<nvrhi::ITexture*>(static_cast<uintptr_t>(picture.Texture)));
		REQUIRE_MESSAGE(image.IsOk(), image.GetError().Describe());
		return image.Take();
	}

	std::string Bulb;
};

// Balls full of bumps, as they come out of a scanner: the same one with as many corners as it says, times itself.
struct Bumps : AssetProvider
{
	static AssetId Id(int across) { return ProvidedId("Tests", "Bumps", Mesh::s_AssetKind, std::to_string(across)); }

	std::string Name() const override { return "Bumps"; }
	Result<std::vector<ProvidedAsset>> List() override
	{
		std::vector<ProvidedAsset> all;
		for (const char* across : {"200", "700"})
			all.push_back({across, Mesh::s_AssetKind, across});
		return all;
	}
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset& asset) override
	{
		const auto at = [](vec2 uv)
		{
			const vec2 turn = uv * vec2(2, 1) * glm::pi<float>();
			const float far = 1 + 0.08f * std::sin(9 * turn.x) * std::sin(11 * turn.y);
			return far *
				   vec3(std::sin(turn.y) * std::cos(turn.x), std::cos(turn.y), -std::sin(turn.y) * std::sin(turn.x));
		};
		const auto mesh = std::make_shared<Mesh>();
		const auto across = uint32_t(std::stoi(asset.Key));
		for (uint32_t y = 0; y < across; y++)
			for (uint32_t x = 0; x < across; x++)
			{
				const vec2 uv = vec2(x, y) / float(across - 1), inside = glm::clamp(uv, 0.001f, 0.999f);
				mesh->Positions.push_back(at(uv));
				mesh->Uvs.push_back(uv);
				mesh->Normals.push_back(glm::normalize(
					glm::cross(at(inside + vec2(0, 0.001f)) - at(inside), at(inside + vec2(0.001f, 0)) - at(inside))));
				if (const uint32_t a = y * across + x, b = a + across; x + 1 < across && y + 1 < across)
					mesh->Indices.insert(mesh->Indices.end(), {a, b, a + 1, a + 1, b, b + 1});
			}
		mesh->Parts = {{0, uint32_t(mesh->Indices.size())}};
		mesh->Complete();
		return std::shared_ptr<const void>(mesh);
	}
};

vec3 ColorAt(const Image& image, float x, float y) // From 0 to 1.
{
	const uint8_t* pixel = image.At(uint32_t(x * float(image.Width - 1)), uint32_t(y * float(image.Height - 1)));
	return {pixel[0], pixel[1], pixel[2]};
}

// How many pixels are clearly not the same.
int Differences(const Image& one, const Image& other)
{
	if (one.Width != other.Width || one.Height != other.Height)
		return int(std::max(one.Width * one.Height, other.Width * other.Height));
	int count = 0;
	for (size_t i = 0; i < one.Pixels.size(); i += 4)
	{
		int most = 0;
		for (size_t k = i; k < i + 3; k++)
			most = std::max(most, std::abs(int(one.Pixels[k]) - int(other.Pixels[k])));
		count += most > 24 ? 1 : 0;
	}
	return count;
}

} // namespace

TEST_SUITE_BEGIN("AssetPictures");

TEST_CASE("Turning a mesh in Details reuses its geometry and paint")
{
	PictureStage stage;
	const auto counted = Tests::CountedAssets::AddTo(stage.Editor->Assets());
	stage.Shared().IsAssetInDetails = true;
	stage.Shared().SelectedAssets = {Tests::CountedAssets::Mesh()};
	const Image first = stage.Picture();
	const int reads = counted->Reads;
	REQUIRE(reads >= 2);
	const auto at = stage.PlaceOf("Details/mesh preview");
	CHECK(first.At(uint32_t(at.x), uint32_t(at.y))[0] > 150);
	stage.Drag(at, {at.x + 50, at.y - 35});
	stage.MoveTo({0, 0});
	const Image turned = stage.Picture();
	CHECK(Differences(first, turned) > 2000);
	CHECK_EQ(counted->Reads, reads);
	REQUIRE(SavePng(PathFromUtf8(OUTPUT_FOLDER) / "ReadOnlyMesh.png", first).IsOk());
	stage.Click("Details/Make Editable");
	stage.MoveTo({0, 0});
	const Image copy = stage.Picture();
	const auto center = stage.PlaceOf("Details/mesh preview");
	CHECK(copy.At(uint32_t(center.x), uint32_t(center.y))[0] > 150);
	CHECK(stage.Has("Details/Paint"));
	REQUIRE(SavePng(PathFromUtf8(OUTPUT_FOLDER) / "EditableMesh.png", copy).IsOk());
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The mesh preview turns under front lighting and follows each material of a model and its mesh")
{
	PictureStage stage;
	Tests::GltfMaker maker;
	for (float x : {4.0f, 5.0f})
		maker.Add(std::vector<vec3>{{x, 0, 0}, {x + 1, 0, 0}, {x + 1, 1, 0}, {x, 0, 0}, {x + 1, 1, 0}, {x, 1, 0}},
			"VEC3", 5126);
	maker.Set("materials", R"([
		{"name":"Left","doubleSided":true,"pbrMetallicRoughness":{"baseColorFactor":[1,0,0,1],"metallicFactor":0}},
		{"name":"Right","doubleSided":true,"pbrMetallicRoughness":{"baseColorFactor":[0,1,0,1],"metallicFactor":0}}])");
	maker.Set("meshes", R"([{"name":"Board","primitives":[{"attributes":{"POSITION":0},"material":0},
		{"attributes":{"POSITION":1},"material":1}]}])");
	maker.Set("nodes", R"([{"mesh":0,"translation":[0,20,0]}])");
	maker.Set("scenes", R"([{"nodes":[0]}])");
	REQUIRE(WriteFile(stage.At("Board.glb"), maker.AsBinary()).IsOk());
	stage.Run("Asset.Refresh");
	const AssetId model = stage.IdOf("Board.glb"), mesh = PartId(model, "Mesh", "Board");
	const AssetId blue =
		stage.Make("Asset.Create", R"({"Path":"Blue.material","Values":{"Color":[0,0,1,1],"IsTwoSided":true}})");
	stage.Shared().IsAssetInDetails = true;
	stage.Shared().SelectedAssets = {model};
	const auto colors = [&]
	{
		stage.MoveTo({0, 0});
		const Image screen = stage.Picture();
		const auto at = stage.PlaceOf("Details/mesh preview");
		const auto sample = [&](int offset)
		{
			const auto* pixel = screen.At(uint32_t(int(at.x) + offset), uint32_t(at.y));
			return vec3(pixel[0], pixel[1], pixel[2]);
		};
		return std::pair{sample(-20), sample(20)};
	};
	const auto red = [](vec3 c) { return c.r > 120 && c.r > c.g + 70 && c.r > c.b + 70; };
	const auto green = [](vec3 c) { return c.g > 120 && c.g > c.r + 70 && c.g > c.b + 70; };
	const auto blueSeen = [](vec3 c) { return c.b > 120 && c.b > c.r + 70 && c.b > c.g + 70; };
	const auto front = colors();
	CHECK(red(front.first));
	CHECK(green(front.second));
	const auto thumbnail = stage.PictureOf(model);
	REQUIRE_FALSE(thumbnail.Pixels.empty());
	const auto center = stage.PlaceOf("Details/mesh preview");
	stage.Drag(center, {center.x - 286, center.y}); // Half a turn. The other side is lit too.
	const auto back = colors();
	CHECK(green(back.first));
	CHECK(red(back.second));
	CHECK_EQ(Differences(thumbnail, stage.PictureOf(model)), 0);
	stage.Run("Asset.Set", stage.With(R"({"Asset":$1,"Values":{"Materials":[{"Name":"Left","Material":$2}]}})",
							   {model.ToText(), blue.ToText()}));
	const auto replaced = colors();
	CHECK(green(replaced.first));
	CHECK(blueSeen(replaced.second));
	stage.Press(ImGuiMod_Ctrl | ImGuiKey_Z);
	CHECK(red(colors().second));
	stage.Press(ImGuiMod_Ctrl | ImGuiKey_Y);
	stage.Shared().SelectedAssets = {mesh};
	const auto part = colors();
	CHECK(blueSeen(part.first));
	CHECK(green(part.second));
	const auto at = stage.PlaceOf("Details/mesh preview");
	stage.Drag(at, {at.x - 286, at.y});
	CHECK(blueSeen(colors().second));
	stage.DoubleClick("Details/mesh preview");
	CHECK(blueSeen(colors().first));
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("Turning a material in Details changes its view alone and a double-click restores it")
{
	PictureStage stage;
	Image pattern(128, 64);
	for (uint32_t y = 0; y < pattern.Height; y++)
		for (uint32_t x = 0; x < pattern.Width; x++)
		{
			auto* pixel = pattern.At(x, y);
			pixel[0] = x % 32 < 16 ? 230 : 20;
			pixel[1] = y % 16 < 8 ? 230 : 20;
			pixel[2] = 60;
			pixel[3] = 255;
		}
	const AssetId map = stage.Editor->Assets().Create("Map.png", EncodePng(pattern)).Take();
	AssetId paint;
	SUBCASE("Editable")
	{
		paint = stage.Make("Asset.Create",
			stage.With(R"({"Path":"Paint.material","Values":{"ColorTexture":$1,"IsUnlit":true}})", {map.ToText()}));
	}
	SUBCASE("Read-only")
	{
		REQUIRE(WriteTextFile(stage.At("Model.gltf"), R"({"asset":{"version":"2.0"},
			"images":[{"uri":"Map.png"}],"textures":[{"source":0}],
			"materials":[{"name":"Paint","pbrMetallicRoughness":{"baseColorTexture":{"index":0},"metallicFactor":0}}]})")
				.IsOk());
		stage.Run("Asset.Refresh");
		paint = PartId(stage.IdOf("Model.gltf"), "Material", "Paint");
	}
	stage.Shared().SelectedAssets = {paint};
	stage.Shared().IsAssetInDetails = true;
	const auto view = [&]
	{
		stage.MoveTo({0, 0});
		const Image screen = stage.Picture();
		const auto at = stage.PlaceOf("Details/material preview");
		Image middle(60, 60);
		for (uint32_t y = 0; y < middle.Height; y++)
			std::copy_n(screen.At(uint32_t(at.x) - 30, uint32_t(at.y) - 30 + y), middle.Width * 4, middle.At(0, y));
		return middle;
	};
	const Image first = view(), thumbnail = stage.PictureOf(paint);
	REQUIRE_FALSE(thumbnail.Pixels.empty());
	const auto at = stage.PlaceOf("Details/material preview");
	stage.Drag(at, {at.x + 80, at.y});
	const Image turned = view();
	CHECK(Differences(first, turned) > 500);
	stage.Drag(at, {at.x, at.y + 45});
	const Image tilted = view();
	CHECK(Differences(turned, tilted) > 500);
	const char* output = stage.Editor->Assets().CanChange(paint) ? "EditableMaterial.png" : "ReadOnlyMaterial.png";
	REQUIRE(SavePng(PathFromUtf8(OUTPUT_FOLDER) / output, stage.Picture()).IsOk());
	CHECK_EQ(Differences(thumbnail, stage.PictureOf(paint)), 0);
	stage.Click("Details/Preview");
	stage.Rest();
	stage.Click("Details/Preview");
	CHECK_EQ(Differences(tilted, view()), 0);
	if (stage.Editor->Assets().CanChange(paint))
	{
		stage.Run("Asset.Set", stage.With(R"({"Asset":$1,"Values":{"Color":[0,0,0,1]}})", {paint.ToText()}));
		CHECK(Differences(tilted, view()) > 500);
		stage.Press(ImGuiMod_Ctrl | ImGuiKey_Z);
		CHECK_EQ(Differences(tilted, view()), 0);
	}
	stage.DoubleClick("Details/material preview");
	CHECK_EQ(Differences(first, view()), 0);
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("Details shows a read-only material on its preview sphere and the texture on its own")
{
	PictureStage stage;
	stage.Paint("Map.png", {64, 32}, {220, 24, 18});
	stage.Enlarge("Map.png", 130 << 20); // The browser alone would leave the model's parts as icons.
	REQUIRE(WriteTextFile(stage.At("Model.gltf"), R"({"asset":{"version":"2.0"},
		"images":[{"uri":"Map.png"}],"textures":[{"name":"Map","source":0}],
		"materials":[{"name":"Paint","pbrMetallicRoughness":{"baseColorTexture":{"index":0},"metallicFactor":0}}]})")
			.IsOk());
	stage.Run("Asset.Refresh");
	const AssetId paint = PartId(stage.IdOf("Model.gltf"), "Material", "Paint");
	CHECK(stage.PictureOf(paint).Pixels.empty());
	stage.Shared().SelectedAssets = {paint};
	stage.Shared().IsAssetInDetails = true;
	const Image seen = stage.Picture();
	const auto at = stage.PlaceOf("Details/material preview");
	const auto* center = seen.At(uint32_t(at.x), uint32_t(at.y));
	CHECK(center[0] > center[1] + 40);
	CHECK(center[0] > center[2] + 40);
	const AssetId map = PartId(stage.IdOf("Model.gltf"), "Texture", "Map");
	stage.Shared().SelectedAssets = {map};
	stage.Step();
	stage.Editor->Textures().Finish();
	const Image texture = stage.Picture();
	const auto sheet = stage.Item("Details/sheet").Place;
	const auto* pixel = texture.At(uint32_t(sheet.GetCenter().x), uint32_t(sheet.Min.y + 12));
	CHECK_EQ(int(pixel[0]), 220);
	CHECK_EQ(int(pixel[1]), 24);
	CHECK_EQ(int(pixel[2]), 18);
	CHECK_EQ(stage.Complaints(), "");
}

#ifdef _WIN32
TEST_CASE("Details draws the prepared pixels of a texture outside the scene, with Original for comparison")
{
	PictureStage stage;
	Image image(64, 64);
	for (uint32_t y = 0; y < image.Height; y++)
		for (uint32_t x = 0; x < image.Width; x++)
		{
			auto* pixel = image.At(x, y);
			pixel[0] = x % 2 ? 255 : 0;
			pixel[1] = y % 2 ? 255 : 0;
			pixel[2] = (x + y) % 2 ? 255 : 0;
			pixel[3] = 255;
		}
	const AssetId map = stage.Editor->Assets().Create("Map.png", EncodePng(image)).Take();
	stage.Shared().SelectedAssets = {map};
	stage.Shared().IsAssetInDetails = true;
	const auto change = [&](const std::string& fields)
	{ stage.Run("Asset.Set", stage.With(R"({"Asset":$1,"Values":)" + fields + "}", {map.ToText()})); };
	const auto choose = [&](const char* use)
	{
		stage.Click("Details/##preview");
		stage.Rest();
		stage.Click(use);
		stage.MoveTo({0, 0});
	};
	const auto sample = [&]
	{
		stage.Step();
		stage.Editor->Textures().Finish();
		const Image seen = stage.Picture();
		const auto at = stage.PlaceOf("Details/sheet");
		const auto* pixel = seen.At(uint32_t(at.x), uint32_t(at.y - 24));
		return glm::ivec3(pixel[0], pixel[1], pixel[2]);
	};
	const auto color = [&] { return stage.Editor->Textures().Of({map, TextureUse::Color}); };
	change(R"({"MaxSize":4,"Compression":"Never"})");
	const auto small = sample();
	REQUIRE(color().Is == CompressedTextures::State::Ready);
	CHECK(color().Description.Size == uvec2(4, 4));
	CHECK(color().Description.Format == TextureFormat::Rgba8);
	CHECK(glm::all(glm::lessThanEqual(glm::abs(small - 188), glm::ivec3(1))));
	choose("Data");
	CHECK(glm::all(glm::lessThanEqual(glm::abs(sample() - 128), glm::ivec3(1)))); // Numbers average without sRGB.
	choose("Original");
	const auto original = sample();
	CHECK((original.x == 0 || original.x == 255));
	choose("Color");
	CHECK(sample() == small);
	change(R"({"Compression":"Always","MaxSize":0})");
	const auto compressed = sample();
	CHECK(color().Description.Format == TextureFormat::Bc7);
	CHECK(color().Description.Size == uvec2(64, 64));
	CHECK(compressed != original); // The four colors in a block cannot all be represented exactly.
	change(R"({"Compression":"Never"})");
	CHECK(sample() == original);
	stage.Paint("Map.png", {64, 64}, {128, 128, 0});
	change(R"({"Compression":"Always"})");
	choose("Normal");
	CHECK(sample().z >= 250); // Reconstructed from the two channels of BC5.
	CHECK(stage.Editor->Textures().Of({map, TextureUse::Normal}).Description.Format == TextureFormat::Bc5);
	for (size_t i = 0; i < image.Pixels.size(); i += 4)
	{
		image.Pixels[i] = 240;
		image.Pixels[i + 1] = 80;
		image.Pixels[i + 2] = 32;
		image.Pixels[i + 3] = 128;
	}
	REQUIRE(SavePng(stage.At("Map.png"), image).IsOk());
	stage.Run("Asset.Refresh");
	choose("Sprite");
	const auto sprite = sample();
	REQUIRE(stage.Editor->Textures().Of({map, TextureUse::Sprite}).Description.Format == TextureFormat::Bc7);
	choose("Original");
	CHECK(glm::all(glm::lessThanEqual(glm::abs(sprite - sample()), glm::ivec3(3))));
	CHECK_EQ(stage.Complaints(), "");
}
#endif

TEST_CASE("Every asset that can be seen has a picture of its own")
{
	PictureStage stage;
	stage.Paint("Wall.png", {64, 32}, {200, 100, 50});
	const Image wall = stage.PictureOf(stage.IdOf("Wall.png"));
	REQUIRE_EQ(uvec2(wall.Width, wall.Height), uvec2(256, 128));
	CHECK(glm::distance(ColorAt(wall, 0.5f, 0.5f), vec3(200, 100, 50)) < 3);

	const AssetId red =
		stage.Make("Asset.Create", R"({"Path": "Red.material", "Values": {"Color": [0.8, 0.02, 0.02, 1]}})");
	stage.Sail("Sail.glb", {0, 1, 0});
	const AssetId model = stage.IdOf("Sail.glb");
	const Image things[] = {stage.PictureOf(red), stage.PictureOf(BuiltInMesh("Cube")),
		stage.PictureOf(BuiltInMesh("Cylinder")), stage.PictureOf(model), stage.PictureOf(stage.Lamp(red))};
	for (size_t i = 0; i < std::size(things); i++)
	{
		CAPTURE(i);
		REQUIRE_EQ(uvec2(things[i].Width, things[i].Height), uvec2(Ui::AssetShelf::PictureSide));
		// It is in the middle and has the dark of the tiles around it.
		const vec3 corner = ColorAt(things[i], 0.01f, 0.01f);
		CHECK(std::max({corner.x, corner.y, corner.z}) < 40);
		for (size_t k = 0; k < i; k++)
			CHECK(Differences(things[i], things[k]) > 1500);
	}
	const vec3 ball = ColorAt(things[0], 0.5f, 0.5f), cube = ColorAt(things[1], 0.5f, 0.5f);
	CHECK(ball.x > ball.y + 60);
	// A ball is seen whole, with as much room above it as below.
	const auto isRed = [&](uint32_t y) { return things[0].At(128, y)[0] > 40; };
	uint32_t above = 0, below = 0;
	while (above < 128 && !isRed(above))
		above++;
	while (below < 128 && !isRed(255 - below))
		below++;
	CHECK(std::min(above, below) > 8);
	CHECK(std::abs(int(above) - int(below)) < 8);
	CHECK(std::max({cube.x, cube.y, cube.z}) > 80);
	// The mesh of a model looks as the model does that has nothing else.
	CHECK(Differences(stage.PictureOf(PartId(model, "Mesh", "Sail")), things[3]) < 100);

	// These keep their icon: what is only heard, read or run, and a prefab with nothing in it to be seen.
	const AssetId script = stage.Make("Script.Create", R"({"Path": "Walk.lua", "Text": "return {}"})");
	CHECK(stage.PictureOf(script).Pixels.empty());
	const std::string empty = stage.Create("Nothing");
	const AssetId nothing =
		stage.Make("Prefab.Create", R"({"Entity": ")" + empty + R"(", "Path": "Nothing.prefab"})", "Prefab");
	CHECK(stage.PictureOf(nothing).Pixels.empty());
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("Behind glass and a sprite in one prefab is the same dark wall as behind all others")
{
	PictureStage stage;
	stage.Paint("Sign.png", {32, 32}, {250, 200, 40});
	const std::string glass =
		stage
			.Make("Asset.Create",
				R"({"Path": "Glass.material", "Values": {"Color": [0.3, 0.6, 1, 0.3], "Mode": "Transparent"}})")
			.ToText();
	const std::string mesh = std::format(R"("Transform": {{}}, "MeshRenderer": {{"Mesh": "{}", "Materials": ["{}"]}})",
		BuiltInMesh("Cube").ToText(), glass);
	const std::string sign =
		std::format(R"(, "SpriteRenderer": {{"Texture": "{}", "Size": [0.4, 0.4]}})", stage.IdOf("Sign.png").ToText());
	const Image alone = stage.PictureOf(stage.MakePrefab("Glass.prefab", "{" + mesh + "}")),
				both = stage.PictureOf(stage.MakePrefab("Sign.prefab", "{" + mesh + sign + "}"));
	REQUIRE_FALSE(alone.Pixels.empty());
	REQUIRE_FALSE(both.Pixels.empty());
	const vec3 wall = ColorAt(alone, 0.01f, 0.01f);
	CHECK(std::max({wall.x, wall.y, wall.z}) > 8);
	CHECK(glm::distance(ColorAt(both, 0.01f, 0.01f), wall) < 3);
	// The glass is there once, not twice: beside the sign it looks the same in both.
	CHECK(glm::distance(ColorAt(both, 0.5f, 0.25f), ColorAt(alone, 0.5f, 0.25f)) < 6);
	CHECK(Differences(alone, both) > 300); // The sign.
}

TEST_CASE("Fog and volumes of a prefab do not get into its picture")
{
	PictureStage stage;
	const std::string cube = std::format(R"("MeshRenderer": {{"Mesh": "{}"}})", BuiltInMesh("Cube").ToText());
	const auto pictureOf = [&](const char* path, const std::string& more)
	{ return stage.PictureOf(stage.MakePrefab(path, "{" + cube + more + "}")); };
	const Image plain = pictureOf("Plain.prefab", "");
	REQUIRE_FALSE(plain.Pixels.empty());
	const std::string fog = R"(, "Fog": {"Density": 1, "Color": [1, 0, 0]})";
	CHECK_EQ(Differences(plain, pictureOf("Misty.prefab", fog)), 0);
	CHECK_EQ(Differences(plain, pictureOf("Hall.prefab", fog + R"(, "Volume": {"Size": [40, 40, 40]})")), 0);
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("A mesh with very many corners has the picture of one with fewer")
{
	PictureStage stage;
	AssetDatabase& assets = stage.Editor->Assets();
	assets.AddProvider(std::make_shared<Bumps>(), "Tests");
	REQUIRE(assets.RenewProviders("Tests").IsOk());
	const Image few = stage.PictureOf(Bumps::Id(200)), many = stage.PictureOf(Bumps::Id(700));
	REQUIRE_FALSE(few.Pixels.empty());
	REQUIRE_FALSE(many.Pixels.empty());
	REQUIRE(SavePng(PathFromUtf8(OUTPUT_FOLDER) / "BumpsFew.png", few).IsOk());
	REQUIRE(SavePng(PathFromUtf8(OUTPUT_FOLDER) / "BumpsMany.png", many).IsOk());
	CHECK(Differences(few, many) < 200);
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("A picture is made again when its asset changes, or one that it is made of")
{
	PictureStage stage;
	Ui::AssetPictures& pictures = stage.Shared().Pictures();
	stage.Paint("Wall.png", {64, 64}, {200, 30, 30});
	const AssetId wall = stage.IdOf("Wall.png");
	const AssetId material = stage.Make(
		"Asset.Create", R"({"Path": "Wall.material", "Values": {"ColorTexture": ")" + wall.ToText() + "\"}}");
	const AssetId lamp = stage.Lamp(material);
	const Image wallBefore = stage.PictureOf(wall), ballBefore = stage.PictureOf(material),
				lampBefore = stage.PictureOf(lamp);
	CHECK(ColorAt(ballBefore, 0.5f, 0.5f).x > ColorAt(ballBefore, 0.5f, 0.5f).y + 40);

	stage.Paint("Wall.png", {64, 64}, {30, 200, 30});
	CHECK(pictures.Find(material)); // The old one stays until the new one is there.
	const Image wallAfter = stage.PictureOf(wall), ballAfter = stage.PictureOf(material),
				lampAfter = stage.PictureOf(lamp);
	CHECK(ColorAt(wallAfter, 0.5f, 0.5f).y > 190);
	CHECK(ColorAt(ballAfter, 0.5f, 0.5f).y > ColorAt(ballAfter, 0.5f, 0.5f).x + 40);
	CHECK(Differences(wallBefore, wallAfter) > 60000);
	CHECK(Differences(ballBefore, ballAfter) > 5000);
	CHECK(Differences(lampBefore, lampAfter) > 2000);

	// The prefab itself: its ball becomes a cube in all that is made of it.
	stage.Run("Component.Set",
		std::format(R"({{"Entities": ["{}"], "Component": "MeshRenderer", "Values": {{"Mesh": "{}"}}}})", stage.Bulb,
			BuiltInMesh("Cube").ToText()));
	stage.Run("Prefab.Apply", R"({"Entity": ")" + stage.Bulb + "\"}");
	CHECK(Differences(stage.PictureOf(lamp), lampAfter) > 1000);

	// A mesh, whose file was exported anew.
	stage.Sail("Sail.glb", {0, 1, 0});
	const AssetId sail = PartId(stage.IdOf("Sail.glb"), "Mesh", "Sail");
	const Image high = stage.PictureOf(sail);
	REQUIRE_FALSE(high.Pixels.empty());
	stage.Sail("Sail.glb", {0, 0.2f, 0});
	CHECK(Differences(stage.PictureOf(sail), high) > 2000);

	// What is deleted has none, and what has not changed is not made again.
	std::filesystem::remove(stage.At("Sail.glb"));
	stage.Run("Asset.Refresh");
	CHECK_FALSE(pictures.Find(sail));
	const ImTextureID same = pictures.Find(lamp).Texture;
	stage.Rest();
	CHECK_EQ(pictures.Find(lamp).Texture, same);
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The picture of a terrain follows when nobody works on it any more, and a prefab shows the terrain in it")
{
	PictureStage stage;
	AssetDatabase& assets = stage.Editor->Assets();
	const Result<AssetId> land = assets.Create("Land.terrain", PackGround(Ground({2, 1})));
	REQUIRE(land);
	const Image flat = stage.PictureOf(*land);
	REQUIRE_EQ(uvec2(flat.Width, flat.Height), uvec2(256, 128));
	assets.Kept<GroundBook>().Put(
		*land, std::make_shared<const Ground>(Ground({2, 1}).WithHeights({40, 30}, {120, 100}, [](ivec2 corner, float)
				   { return 20 * std::sin(vec2(corner).x * 0.2f) * std::cos(vec2(corner).y * 0.15f); })));
	const Image hills = stage.PictureOf(*land);
	CHECK(Differences(flat, hills) > 1000);
	const ImTextureID same = stage.Shared().Pictures().Find(*land).Texture;
	stage.Rest();
	CHECK_EQ(stage.Shared().Pictures().Find(*land).Texture, same);

	// Not after each step of a stroke, but when the file is written.
	const std::string entity = stage.Run("Terrain.Create", std::format(R"({{"TerrainData": "{}"}})", land->ToText()))
								   .Find("Entity")
								   ->AsString();
	stage.Run("Terrain.Sculpt",
		std::format(
			R"({{"Entity": "{}", "Tool": "Raise", "Points": [[60, 0, 0]], "Radius": 30, "Amount": 25}})", entity));
	REQUIRE(stage.Editor->HasUnsavedGrounds());
	stage.Step();
	stage.Step();
	CHECK_EQ(stage.Shared().Pictures().Find(*land).Texture, same);
	CHECK_FALSE(stage.Shared().Pictures().IsBusy());
	REQUIRE(stage.Editor->SaveGrounds());
	CHECK(Differences(hills, stage.PictureOf(*land)) > 300);

	const AssetId place = stage.MakePrefab("Place.prefab",
		std::format(
			R"({{"Transform": {{}}, "Terrain": {{"TerrainData": "{}", "Layer1": {{"Color": [0.6, 0.02, 0.02]}}}}}})",
			land->ToText()));
	const Image prefab = stage.PictureOf(place);
	REQUIRE_FALSE(prefab.Pixels.empty());
	REQUIRE(SavePng(PathFromUtf8(OUTPUT_FOLDER) / "TerrainPrefab.png", prefab).IsOk());
	CHECK(ColorAt(prefab, 0.5f, 0.5f).x > ColorAt(prefab, 0.5f, 0.5f).y + 60);

	// It follows as well.
	assets.Kept<GroundBook>().Put(*land, std::make_shared<const Ground>(Ground({2, 1})));
	const Image level = stage.PictureOf(place);
	CHECK(Differences(prefab, level) > 1000);
	const ImTextureID settled = stage.Shared().Pictures().Find(place).Texture;
	stage.Rest();
	CHECK_EQ(stage.Shared().Pictures().Find(place).Texture, settled);

	// Of a large ground there is only its own picture. Nobody shall take half a prefab for all of it.
	const Result<AssetId> plains = assets.Create("Plains.terrain", PackGround(Ground({9, 8})));
	REQUIRE(plains);
	CHECK_FALSE(stage.PictureOf(*plains).Pixels.empty());
	const AssetId wide = stage.MakePrefab(
		"Wide.prefab", std::format(R"({{"Transform": {{}}, "Terrain": {{"TerrainData": "{}"}}}})", plains->ToText()));
	CHECK(stage.PictureOf(wide).Pixels.empty());
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("An asset that cannot be read keeps its icon, and nobody hears of it")
{
	PictureStage stage;
	REQUIRE(WriteTextFile(stage.At("Broken.png"), "no picture at all").IsOk());
	stage.Run("Asset.Refresh");
	const uint64_t before = Log::LastNumber();
	const AssetId broken = stage.IdOf("Broken.png");
	CHECK(stage.PictureOf(broken).Pixels.empty());
	stage.Rest();
	CHECK_FALSE(stage.Shared().Pictures().IsBusy()); // Nor is it tried again and again.
	for (const LogEntry& entry : Log::ReadAfter(before))
		CHECK_EQ(entry.Message.find("Broken"), std::string::npos);
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("A picture of what is made with a plugin does not keep hold of the plugin")
{
	const Tests::TemporaryFolder user;
	PictureStage stage(MakeEngineSystems(), {.Places = {PathFromUtf8(TEST_PLUGINS)}, .User = user / "User"});
	stage.Run("Plugin.Use", R"({"Plugin": "example.buoys"})");
	const AssetId buoy = stage.MakePrefab("Buoy.prefab",
		std::format(R"({{"Transform": {{}}, "MeshRenderer": {{"Mesh": "{}"}}, "example.buoys/Buoy": {{}}}})",
			BuiltInMesh("Cube").ToText()));
	AssetId ring;
	for (const AssetEntry* entry : stage.Editor->Assets().All())
		if (entry->Kind == Prefab::s_AssetKind && entry->Name == "Ring")
			ring = entry->Id;
	const Image before = stage.PictureOf(buoy), ringBefore = stage.PictureOf(ring);
	CHECK_FALSE(before.Pixels.empty());
	CHECK_FALSE(ringBefore.Pixels.empty());

	CHECK(stage.Run("Plugin.Reload", R"({"Plugin": "example.buoys"})").Find("Problems")->AsArray().empty());
	stage.Rest();
	CHECK(Differences(stage.PictureOf(buoy), before) < 100);
	CHECK(Differences(stage.PictureOf(ring), ringBefore) < 100);
	stage.Run("Plugin.Use", R"({"Plugin": "example.buoys", "IsUsed": false})");
	stage.Rest();
	CHECK(Differences(stage.PictureOf(buoy), before) < 100);
	CHECK(stage.PictureOf(ring).Pixels.empty()); // It is gone.
	stage.Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(stage.Folder / "Other")},
									{"Name", "Other"}, {"DiscardChanges", true}})));
	stage.Rest();
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("A plugin paints the pictures of the kinds that it brings")
{
	const Tests::TemporaryFolder user;
	PictureStage stage(MakeEngineSystems(), {.Places = {PathFromUtf8(TEST_PLUGINS)}, .User = user / "User"});
	stage.Run("Plugin.Use", R"({"Plugin": "example.buoys"})");
	const AssetId slow = stage.Make("Asset.Create", R"({"Path": "Slow.wave", "Values": {"Seconds": 8}})"),
				  quick = stage.Make("Asset.Create", R"({"Path": "Quick.wave", "Values": {"Seconds": 1}})");
	const Image before = stage.PictureOf(slow);
	REQUIRE_EQ(uvec2(before.Width, before.Height), uvec2(Ui::AssetShelf::PictureSide));
	CHECK(Differences(stage.PictureOf(quick), before) > 2000);
	CHECK_EQ(before.At(128, 2)[3], 0); // Clear above the water, blue below it.
	const vec3 deep = ColorAt(before, 0.5f, 0.95f);
	CHECK(deep.z > deep.x + 40);

	stage.Run("Asset.Set", stage.With(R"({"Asset": $1, "Values": {"Seconds": 1}})", {slow.ToText()}));
	const Image after = stage.PictureOf(slow);
	CHECK(Differences(after, before) > 2000);
	CHECK(Differences(after, stage.PictureOf(quick)) < 100);

	stage.Run("Plugin.Reload", R"({"Plugin": "example.buoys"})");
	stage.Rest();
	CHECK(Differences(stage.PictureOf(slow), after) < 100);
	stage.Run("Plugin.Use", R"({"Plugin": "example.buoys", "IsUsed": false})");
	stage.Rest();
	CHECK(stage.PictureOf(slow).Pixels.empty());
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("A plugin that cannot paint a picture leaves the asset its icon, and is asked once")
{
	PictureStage stage;
	const AssetId walk = stage.Make("Asset.Create", R"({"Path": "Walk.animation"})");
	int count = 0;
	std::function<Result<Image>()> paint = [] { return Result(Image(8, 4)); };
	REQUIRE(stage.Editor->ForWindow().AddThumbnail("test", Animation::s_AssetKind,
		[&](const void*, uint32_t)
		{
			count++;
			return paint();
		}));
	const Image small = stage.PictureOf(walk);
	CHECK_EQ(uvec2(small.Width, small.Height), uvec2(8, 4));
	stage.Rest();
	CHECK_EQ(count, 1);

	const uint64_t before = Log::LastNumber();
	const std::pair<const char*, std::function<Result<Image>()>> bad[] = {
		{"it has none", [] { return Result<Image>(Error{"it has nothing to show"}); }},
		{"there is nothing in it", [] { return Result(Image()); }},
		{"it has too few pixels",
			[]
			{
				Image image(8, 8);
				image.Pixels.resize(12);
				return Result(std::move(image));
			}},
		{"it is far too large", [] { return Result(Image(4096, 4)); }},
	};
	for (const auto& [what, make] : bad)
	{
		INFO(what);
		paint = make;
		count = 0;
		stage.Editor->ForWindow().RemoveOwner("test");
		REQUIRE(stage.Editor->ForWindow().AddThumbnail("test", Animation::s_AssetKind,
			[&](const void*, uint32_t)
			{
				count++;
				return paint();
			}));
		CHECK(stage.PictureOf(walk).Pixels.empty());
		stage.Rest();
		CHECK_EQ(count, 1);
	}
	int warnings = 0;
	for (const LogEntry& entry : Log::ReadAfter(before))
		warnings += entry.Source == "Plugin" && entry.Level == LogLevel::Warning;
	CHECK_EQ(warnings, 3); // Not for the first one: that it has none is no mistake.
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("A plugin is not asked for the thumbnail of a file that is too large to be read for it")
{
	PictureStage stage;
	int count = 0;
	REQUIRE(stage.Editor->ForWindow().AddThumbnail("test", Script::s_AssetKind,
		[&](const void* script, uint32_t side)
		{
			CHECK(script);
			count++;
			return Result(Image(side, side));
		}));
	REQUIRE(WriteTextFile(stage.At("Small.lua"), "return {}"));
	REQUIRE(WriteTextFile(stage.At("Large.lua"), "return {}"));
	stage.Run("Asset.Refresh");
	stage.Enlarge("Large.lua", 130 << 20);
	REQUIRE(stage.Editor->Assets().FindFile("Large.lua")->Problem.empty());
	CHECK_FALSE(stage.PictureOf(stage.IdOf("Small.lua")).Pixels.empty());
	CHECK_EQ(count, 1);
	CHECK(stage.PictureOf(stage.IdOf("Large.lua")).Pixels.empty());
	CHECK_EQ(count, 1);
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("What needs a file that is too large for a picture keeps its icon, until somebody has read it")
{
	PictureStage stage;
	stage.Paint("Wall.png", {64, 64}, {200, 30, 30});
	stage.Enlarge("Wall.png", 130 << 20);
	const AssetId wall = stage.IdOf("Wall.png"),
				  material = stage.Make("Asset.Create",
					  R"({"Path": "Wall.material", "Values": {"ColorTexture": ")" + wall.ToText() + "\"}}"),
				  box = stage.MakePrefab("Box.prefab",
					  std::format(R"({{"Transform": {{}}, "MeshRenderer": {{"Mesh": "{}", "Materials": ["{}"]}}}})",
						  BuiltInMesh("Cube").ToText(), material.ToText()));
	CHECK(stage.PictureOf(wall).Pixels.empty());
	CHECK(stage.PictureOf(material).Pixels.empty()); // And none with a colour that says that something is missing.
	CHECK(stage.PictureOf(box).Pixels.empty());

	REQUIRE(stage.Editor->Assets().Load<Texture>(wall).IsOk()); // Nobody holds it, as with what is on the card.
	const Image wallAfter = stage.PictureOf(wall), ballAfter = stage.PictureOf(material);
	REQUIRE_FALSE(wallAfter.Pixels.empty());
	REQUIRE_FALSE(ballAfter.Pixels.empty());
	CHECK(ColorAt(wallAfter, 0.5f, 0.5f).x > 190);
	const vec3 ball = ColorAt(ballAfter, 0.5f, 0.5f);
	CHECK(ball.x > ball.y + 40);
	CHECK(ball.x > ball.z + 40);
	CHECK_FALSE(stage.PictureOf(box).Pixels.empty());
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The window does not wait long for prefabs that have to be read for their pictures")
{
	PictureStage stage;
	// Together with what is in it a prefab may be too large.
	const std::string cube =
		std::format(R"({{"Transform": {{}}, "MeshRenderer": {{"Mesh": "{}"}}}})", BuiltInMesh("Cube").ToText());
	const AssetId inner = stage.MakePrefab("Inner.prefab", cube);
	const auto put = [&](const AssetId prefab)
	{ return stage.Run("Prefab.Place", R"({"Prefab": ")" + prefab.ToText() + "\"}").Find("Entity")->AsString(); };
	const std::string holder = stage.Create("Holder");
	stage.Run("Entity.Reparent", std::format(R"({{"Entities": ["{}"], "Parent": "{}"}})", put(inner), holder));
	const AssetId outer = stage.MakePrefabOf("Outer.prefab", holder);
	CHECK_FALSE(stage.PictureOf(outer).Pixels.empty());
	for (const char* path : {"Inner.prefab", "Outer.prefab"})
	{
		std::string text = *ReadTextFile(stage.At(path));
		text.append(1200000, ' ');
		REQUIRE(WriteTextFile(stage.At(path), text).IsOk());
	}
	stage.Editor->Assets().Refresh();
	CHECK_FALSE(stage.PictureOf(inner).Pixels.empty());
	CHECK(stage.PictureOf(outer).Pixels.empty());

	// Of those that were not read before there is one at a time, also if there is nothing in them to be seen.
	std::vector<AssetId> empty;
	for (int i = 0; i < 6; i++)
		empty.push_back(stage.MakePrefab(std::format("Empty{}.prefab", i).c_str(), "{}"));
	stage.Editor->Prefabs().Forget();
	Ui::AssetPictures& pictures = stage.Shared().Pictures();
	int steps = 0;
	do
	{
		for (const AssetId id : empty)
			CHECK_FALSE(pictures.Find(id));
		stage.Step();
	} while (++steps < 100 && pictures.IsBusy());
	CHECK(steps >= int(empty.size()));
	CHECK(steps < 40);
	CHECK(stage.Editor->Prefabs().Count() >= empty.size());
	for (int i = 0; i < 110; i++) // They are not kept for long once their pictures are done.
		stage.Step();
	CHECK_EQ(stage.Editor->Prefabs().Count(), 0);
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("Only what can be seen gets a picture")
{
	PictureStage stage;
	const auto make = [&](const char* path)
	{ return stage.Make("Asset.Create", std::format(R"({{"Path": "Paints/{}.material"}})", path)); };
	const AssetId first = make("First"), last = make("Last");
	std::string slots = "\"" + first.ToText() + "\"";
	for (int i = 0; i < 60; i++)
		slots += ", null";
	const std::string box =
		stage
			.Run("Entity.Create",
				std::format(
					R"({{"Name": "Box", "Components": {{"MeshRenderer": {{"Mesh": "{}", "Materials": [{}, "{}"]}}}}}})",
					BuiltInMesh("Cube").ToText(), slots, last.ToText()))
			.Find("Entity")
			->AsString();
	stage.Run("Selection.Set", R"({"Entities": [")" + box + "\"]}");
	stage.Rest();
	stage.Click("Details/Materials");
	stage.MoveTo(stage.PlaceOf("Details/First###asset"));
	stage.Button(true); // As long as anything is held, Details draws all its rows.
	stage.Rest();
	stage.FinishPictures();
	REQUIRE(ImGui::IsAnyItemActive());
	CHECK(stage.Shared().Pictures().Find(first));
	CHECK_FALSE(stage.Shared().Pictures().Find(last));
	stage.Button(false);
}

TEST_CASE("What is wrong with an asset is not said again because of its picture")
{
	PictureStage stage;
	Tests::GltfMaker arm = Tests::Arm();
	REQUIRE(WriteFile(stage.At("Arm.glb"), arm.AsBinary()).IsOk());
	std::string nodes = WriteJson(*arm.Document.Find("nodes"));
	for (const auto& [name, other] : {std::pair("Lower", "Left"), std::pair("Upper", "Right")})
		nodes.replace(nodes.find(name), 5, other);
	arm.Set("nodes", nodes.c_str());
	REQUIRE(WriteFile(stage.At("Other.glb"), arm.AsBinary()).IsOk());
	stage.Editor->Assets().Refresh();
	const auto partOf = [&](const char* path, const char* kind)
	{
		const AssetId whole = stage.IdOf(path);
		for (const AssetEntry* entry : stage.Editor->Assets().All())
			if (entry->Whole == whole && entry->Kind == kind)
				return entry->Id.ToText();
		FAIL(path, " has no ", kind);
		return std::string();
	};
	const uint64_t before = Log::LastNumber();
	const AssetId prefab = stage.MakePrefab("Sleeve.prefab",
		std::format(R"({{"Transform": {{}}, "Animator": {{"Skeleton": "{}"}}, "MeshRenderer": {{"Mesh": "{}"}}}})",
			partOf("Other.glb", "Skeleton"), partOf("Arm.glb", "Mesh")));
	CHECK_FALSE(stage.PictureOf(prefab).Pixels.empty());
	for (const LogEntry& entry : Log::ReadAfter(before))
		CHECK_EQ(entry.Message.find("bound to the joint"), std::string::npos);
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("No picture is made while a game is running, and as soon as it rests they are")
{
	PictureStage stage;
	stage.Paint("Wall.png", {64, 64}, {200, 30, 30});
	const AssetId wall = stage.IdOf("Wall.png");
	stage.PictureOf(wall);
	stage.Run("Play.Start");
	stage.Paint("Floor.png", {64, 64}, {30, 30, 200});
	const AssetId floor = stage.IdOf("Floor.png");
	CHECK(stage.PictureOf(floor).Pixels.empty());
	CHECK_FALSE(stage.PictureOf(wall).Pixels.empty()); // It was there before.
	stage.Run("Play.Pause");
	CHECK_FALSE(stage.PictureOf(floor).Pixels.empty());
	stage.Run("Play.Stop");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_CASE("The Content Browser with pictures of what is in it, and the fields where an asset is chosen")
{
	PictureStage stage;
	stage.HalveBelowViewport();
	const std::string figure = PathToUtf8(PathFromUtf8(TESTS_FOLDER) / "Assets/Mannequin/Mannequin.glb"),
					  signs = PathToUtf8(PathFromUtf8(TESTS_FOLDER) / "Assets/Showcase/SignColor.png"),
					  leaf = PathToUtf8(PathFromUtf8(TESTS_FOLDER) / "Assets/Showcase/Leaf.png"),
					  font = PathToUtf8(PathFromUtf8(TESTS_FOLDER) / "../engine/Fonts/Inter-Regular.ttf");
	stage.Run("Asset.Import", WriteJson(Json::MakeObject({{"Files", Json::MakeArray({figure, signs, leaf, font})}})));
	stage.Paint("Half.png", {48, 32}, {220, 150, 40}, true);
	const AssetId red = stage.Make(
		"Asset.Create", R"({"Path": "Red.material", "Values": {"Color": [0.75, 0.05, 0.04, 1], "Roughness": 0.35}})");
	stage.Make("Asset.Create",
		R"({"Path": "Gold.material", "Values": {"Color": [1, 0.7, 0.25, 1], "Metallic": 1, "Roughness": 0.25}})");
	const AssetId shader = stage.Make("Shader.Create", R"({"Path": "Checks.shader"})");
	stage.Run("Shader.Add", std::format(R"({{"Shader": "{}", "Nodes": [{{"Id": 2, "Kind": "CheckerTexture",
		"Values": {{"Color1": [0.05, 0.3, 0.6], "Color2": [0.8, 0.8, 0.75]}}}}],
		"Wires": [[2, "Color", 1, "BaseColor"]]}})",
								shader.ToText()));
	stage.Make("Script.Create", R"({"Path": "Walk.lua", "Text": "return {}"})");
	stage.Lamp(red);
	stage.Run("View.Set", R"({"From": [42, 2, 10], "At": [40, 0.7, 7]})");
	stage.Run("Selection.Set", R"({"Entities": [")" + stage.Bulb + "\"]}");
	stage.FinishShaders();
	stage.Shared().LastRemark = {};
	CHECK_EQ(Tests::CheckAgainstReference("BrowserPictures", stage.Picture()), "");

	// As a list, and with the choice of the mesh open.
	stage.Shared().Settings().HasTiles = false;
	stage.Rest();
	stage.Click("Details/Sphere###asset");
	stage.Rest();
	CHECK_EQ(Tests::CheckAgainstReference("BrowserPicturesList", stage.Picture()), "");
	CHECK_EQ(stage.Complaints(), "");
}

TEST_SUITE_END();
