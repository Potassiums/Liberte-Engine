// The small pictures of assets as far as no graphics card is needed for them. What they look like is in tests/Render.
#include "Editor/CountedAssets.h"
#include "Editor/Window/AssetPictures.h"
#include "Editor/Window/SmallPicture.h"
#include "Editor/Window/ThinMesh.h"
#include "Editor/WindowFixture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Model.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Terrain/GroundFile.h"
#include "Engine/Terrain/Terrain.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <map>
#include <span>
#include <thread>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

using Pixel = std::array<uint8_t, 4>;

Image Plain(uvec2 size, Pixel color)
{
	Image image(size.x, size.y);
	for (uint32_t y = 0; y < size.y; y++)
		for (uint32_t x = 0; x < size.x; x++)
			std::ranges::copy(color, image.At(x, y));
	return image;
}

Pixel PixelOf(const Image& image, uint32_t x, uint32_t y)
{
	Pixel pixel;
	std::copy_n(image.At(x, y), 4, pixel.begin());
	return pixel;
}

// A project's assets, and pictures of the window of which nothing is seen.
struct ShelfFixture
{
	explicit ShelfFixture(uintmax_t largestFile = 128 << 20, size_t room = 64 << 20)
		: Shelf(Assets, largestFile, room)
	{
		Log::SetEcho(false);
	}
	std::filesystem::path At(const char* path) const { return Folder.Path() / path; }
	void Paint(const char* path, uvec2 size, Pixel color) { REQUIRE(SavePng(At(path), Plain(size, color)).IsOk()); }
	AssetId IdOf(const char* path) const
	{
		const AssetEntry* entry = Assets.FindFile(path);
		REQUIRE_MESSAGE(entry, path);
		return entry->Id;
	}
	bool Round(std::span<const AssetId> wanted) // Whether all of these are there.
	{
		Shelf.Take();
		int missing = 0;
		for (const AssetId id : wanted)
			missing += Shelf.Has(id) ? 0 : 1;
		Shelf.Read();
		return missing == 0;
	}
	bool Round(std::initializer_list<AssetId> wanted) { return Round(std::span(wanted.begin(), wanted.size())); }
	int Bring(std::span<const AssetId> wanted) // Returns how many pictures of the window it took.
	{
		for (int i = 1; i <= 5000; i++)
		{
			if (Round(wanted))
				return i;
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
		}
		FAIL("it was not read in ten seconds");
		return 0;
	}
	int Bring(std::initializer_list<AssetId> wanted) { return Bring(std::span(wanted.begin(), wanted.size())); }
	std::vector<AssetId> PartsOf(AssetId whole) const // And itself.
	{
		std::vector<AssetId> parts = {whole};
		for (const AssetEntry* entry : Assets.All())
			if (entry->Whole == whole)
				parts.push_back(entry->Id);
		return parts;
	}

	Tests::TemporaryFolder Folder;
	AssetDatabase Assets;
	Ui::AssetShelf Shelf;
};

// A file with many pictures or meshes in it, each with its number: "12 Texture".
struct Album : AssetFile
{
	explicit Album(const std::string& text)
		: Count(std::stoi(text)),
		  Kind(text.substr(text.find(' ') + 1))
	{
	}
	std::vector<AssetPart> Parts() const override
	{
		std::vector<AssetPart> parts;
		for (int i = 0; i < Count; i++)
			parts.push_back({Kind, std::to_string(i)});
		return parts;
	}
	Result<std::shared_ptr<const void>> Read(const AssetPart* part) override
	{
		if (!part)
			return std::shared_ptr<const void>(std::make_shared<int>(Count));
		const auto texture = std::make_shared<Texture>();
		const auto mesh = std::make_shared<Mesh>();
		texture->Picture = Plain(uvec2(Side), {uint8_t(std::stoi(part->Name)), 0, 0, 255});
		Given.push_back(texture);
		mesh->Positions = {vec3(std::stof(part->Name))};
		return Kind == Mesh::s_AssetKind ? std::shared_ptr<const void>(mesh) : std::shared_ptr<const void>(texture);
	}
	static AssetImporter Importer(std::string owner, std::function<void()> whenOpened = {})
	{
		return {.Kind = "Album",
			.Extensions = {".album"},
			.Open = [whenOpened](const AssetSource& source) -> Result<std::unique_ptr<AssetFile>>
			{
				if (whenOpened)
					whenOpened();
				return std::unique_ptr<AssetFile>(std::make_unique<Album>(*ReadTextFile(source.Path)));
			},
			.Owner = std::move(owner)};
	}

	static inline uint32_t Side = 1;
	static inline std::vector<std::weak_ptr<const void>> Given; // Only looked at when nobody reads.

	int Count;
	std::string Kind;
};

float AreaOf(const Mesh& mesh, const MeshPart& part)
{
	float area = 0;
	for (uint32_t i = part.FirstIndex; i < part.FirstIndex + part.IndexCount; i += 3)
	{
		const vec3 a = mesh.Positions[mesh.Indices[i]], b = mesh.Positions[mesh.Indices[i + 1]],
				   c = mesh.Positions[mesh.Indices[i + 2]];
		area += glm::length(glm::cross(b - a, c - a)) / 2;
	}
	return area;
}

// Gives out one small texture.
struct Lender : AssetProvider
{
	std::string Name() const override { return "Lender"; }
	Result<std::vector<ProvidedAsset>> List() override
	{
		return std::vector<ProvidedAsset>{{.Key = "Leaf", .Kind = Texture::s_AssetKind, .Path = "Leaf", .Size = Size}};
	}
	Result<std::shared_ptr<const void>> Read(const ProvidedAsset&) override
	{
		return std::shared_ptr<const void>(Leaf);
	}
	static AssetId Id() { return ProvidedId("Tests", "Lender", Texture::s_AssetKind, "Leaf"); }

	std::shared_ptr<const Texture> Leaf;
	uintmax_t Size = 0;
};

} // namespace

TEST_SUITE_BEGIN("AssetPictures");

TEST_CASE("A texture is made as small as its picture, and a sprite of it stays as large")
{
	const auto wall = std::make_shared<Texture>();
	wall->Picture = Plain({1024, 512}, {200, 100, 50, 255});
	wall->Settings.Sheet.PixelsPerMeter = 100;
	wall->Settings.Sheet.Border = vec4(40);
	const std::shared_ptr<const Texture> small = Ui::Shrunk(wall, 256);
	CHECK_EQ(small->Size(), uvec2(256, 128));
	CHECK_EQ(small->Settings.Sheet.PixelsPerMeter, 25);
	CHECK_EQ(small->Settings.Sheet.Border, vec4(10));
	CHECK_EQ(int(PixelOf(small->Picture, 100, 50)[0]), doctest::Approx(200).epsilon(0.01));

	// Nothing is copied where nothing has to be done.
	CHECK_EQ(Ui::Shrunk(small, 256), small);
	// The frames of a sheet are counted in its pixels, so these stay whole, and as many as the picture has.
	SpriteSheet& sheet = wall->Settings.Sheet;
	sheet.CellSize = vec2(64);
	CHECK_EQ(Ui::Shrunk(wall, 256), wall);
	sheet = {.PixelsPerMeter = 100, .CellSize = {500, 250}, .Margin = vec2(8), .Spacing = vec2(8, 0)};
	const std::shared_ptr<const Texture> sheetAfter = Ui::Shrunk(wall, 100);
	CHECK_EQ(sheetAfter->Size(), uvec2(512, 256));
	CHECK_EQ(sheetAfter->Settings.Sheet.CellSize, vec2(250, 125));
	CHECK_EQ(sheetAfter->Settings.Sheet.Margin, vec2(4));
	CHECK_EQ(sheetAfter->Settings.Sheet.Spacing, vec2(4, 0));
	CHECK_EQ(sheetAfter->Settings.Sheet.PixelsPerMeter, 50);
	CHECK_EQ(sheetAfter->Settings.Sheet.Cells(sheetAfter->Size()), sheet.Cells(wall->Size()));
	sheet = {.Frames = {{.At = {0, 0}, .Size = {512, 256}, .Border = vec4(16)}, {.At = {512, 2}, .Size = {500, 500}}}};
	const std::shared_ptr<const Texture> framesAfter = Ui::Shrunk(wall, 100);
	CHECK_EQ(framesAfter->Size(), uvec2(512, 256)); // Once more, and the second would begin at half a pixel.
	CHECK_EQ(framesAfter->Settings.Sheet.Frames[0].Border, vec4(8));
	CHECK_EQ(framesAfter->Settings.Sheet.Frames[1].At, vec2(256, 1));
	CHECK_EQ(framesAfter->Settings.Sheet.Frames[1].Size, vec2(250));

	// Of a thin one the short side is rounded, which must not say how large a sprite is.
	const auto rope = std::make_shared<Texture>();
	rope->Picture = Plain({4, 2048}, {200, 100, 50, 255});
	rope->Settings.Sheet.PixelsPerMeter = 64;
	const std::shared_ptr<const Texture> piece = Ui::Shrunk(rope, 256);
	CHECK_EQ(piece->Size(), uvec2(1, 256));
	CHECK_EQ(float(piece->Size().y) / piece->Settings.Sheet.PixelsPerMeter, 32);

	// Light becomes a picture, however bright it is.
	const auto sky = std::make_shared<Texture>();
	sky->Light = HdrImage(512, 256);
	for (uint32_t x = 256; x < 512; x++)
		for (uint32_t y = 0; y < 256; y++)
			std::fill_n(sky->Light.At(x, y), 3, 1000.0f);
	const std::shared_ptr<const Texture> seen = Ui::Shrunk(sky, 128);
	CHECK_FALSE(seen->IsHdr());
	CHECK_EQ(seen->Size(), uvec2(128, 64));
	CHECK_EQ(PixelOf(seen->Picture, 10, 10), Pixel{0, 0, 0, 255});
	CHECK_EQ(PixelOf(seen->Picture, 100, 10), Pixel{255, 255, 255, 255});
}

TEST_CASE("A mesh with too many corners for a picture has fewer, and looks the same from afar")
{
	// A bowl of two parts. Where its texture ends and begins anew it has each corner twice.
	constexpr uint32_t s_Around = 1200, s_Up = 300;
	const auto bowl = std::make_shared<Mesh>();
	for (uint32_t y = 0; y <= s_Up; y++)
		for (uint32_t x = 0; x <= s_Around; x++)
		{
			const vec2 at(float(x % s_Around) / s_Around, float(y) / s_Up);
			const vec2 uv(0.13f + 0.71f * float(x) / s_Around, at.y);
			const vec2 turn(at.x * 2 * glm::pi<float>(), (at.y - 1) * glm::half_pi<float>());
			bowl->Positions.push_back(3.0f * vec3(std::cos(turn.y) * std::cos(turn.x), std::sin(turn.y),
												 std::cos(turn.y) * std::sin(turn.x)));
			bowl->Normals.push_back(glm::normalize(bowl->Positions.back()));
			bowl->Uvs.push_back(uv);
			bowl->Skin.push_back({{uint16_t(x), 0, 0, 0}, {65535, 0, 0, 0}});
		}
	for (uint32_t y = 0; y < s_Up; y++)
		for (uint32_t x = 0; x < s_Around; x++)
		{
			const uint32_t a = y * (s_Around + 1) + x, b = a + s_Around + 1;
			bowl->Indices.insert(bowl->Indices.end(), {a, b, a + 1, a + 1, b, b + 1});
		}
	const auto half = uint32_t(bowl->Indices.size() / 2);
	bowl->Parts = {{0, half, AssetId{1}}, {half, half, AssetId{2}}};
	bowl->SkinJoints = {{.Name = "Hip"}};
	bowl->Complete();
	CHECK_EQ(Ui::Thinned(bowl, bowl->Positions.size()), bowl); // Nothing is copied where nothing has to be done.
	const std::shared_ptr<const Mesh> thin = Ui::Thinned(bowl, 60000);
	const size_t corners = thin->Positions.size();
	CHECK(corners <= 60000);
	CHECK(corners > 5000);
	for (const size_t count : {thin->Normals.size(), thin->Tangents.size(), thin->Uvs.size(), thin->SecondUvs.size(),
			 thin->Colors.size(), thin->Skin.size()})
		CHECK_EQ(count, corners);
	CHECK_EQ(thin->SkinJoints.size(), 1);
	CHECK_EQ(thin->Box.Min, bowl->Box.Min);
	REQUIRE_EQ(thin->Parts.size(), 2);
	CHECK_EQ(thin->Parts[1].FirstIndex, thin->Parts[0].IndexCount);
	CHECK_EQ(thin->Parts[1].FirstIndex + thin->Parts[1].IndexCount, thin->Indices.size());
	CHECK(thin->Indices.size() < bowl->Indices.size() / 4);
	for (int i = 0; i < 2; i++)
	{
		CHECK_EQ(thin->Parts[i].Material, bowl->Parts[i].Material);
		CHECK_EQ(AreaOf(*thin, thin->Parts[i]), doctest::Approx(AreaOf(*bowl, bowl->Parts[i])).epsilon(0.03));
	}
	bool isGood = true;
	std::map<std::pair<std::array<float, 3>, std::array<float, 3>>, int> edges;
	for (size_t i = 0; i < thin->Indices.size(); i++)
	{
		REQUIRE(thin->Indices[i] < corners);
		const uint32_t from = thin->Indices[i], to = thin->Indices[i % 3 == 2 ? i - 2 : i + 1];
		isGood &= std::abs(thin->Uvs[from].x - thin->Uvs[to].x) < 0.5f; // Nothing reaches through all of the texture.
		const vec3 a = thin->Positions[from], b = thin->Positions[to];
		edges[std::minmax(std::array{a.x, a.y, a.z}, std::array{b.x, b.y, b.z})]++;
	}
	CHECK(isGood);
	int slits = 0; // An edge with a triangle at one side only, but not at the rim.
	for (const auto& [edge, count] : edges)
		slits += count % 2 != 0 && std::min(edge.first[1], edge.second[1]) < -0.1f ? 1 : 0;
	CHECK_EQ(slits, 0);
}

TEST_CASE("A mesh of many small pieces is not made of fewer large ones")
{
	const auto quads = [](int count, float size)
	{
		const auto mesh = std::make_shared<Mesh>();
		uint32_t seed = 1;
		const auto any = [&seed] { return float((seed = seed * 1664525 + 1013904223) >> 16) / 65536; };
		for (int i = 0; i < count; i++)
		{
			const vec3 at(any(), any(), any());
			const vec3 along = glm::normalize(vec3(any(), any(), any()) - 0.5f + 1e-3f) * size;
			const vec3 up = glm::normalize(glm::cross(along, vec3(any() + 0.1f, any(), any()))) * size;
			const auto first = uint32_t(mesh->Positions.size());
			mesh->Positions.insert(mesh->Positions.end(), {at, at + along, at + along + up, at + up});
			mesh->Uvs.insert(mesh->Uvs.end(), {{0, 0}, {1, 0}, {1, 1}, {0, 1}});
			mesh->Normals.insert(mesh->Normals.end(), 4, glm::normalize(glm::cross(along, up)));
			for (const uint32_t corner : {0, 1, 2, 2, 3, 0})
				mesh->Indices.push_back(first + corner);
		}
		mesh->Parts = {{0, uint32_t(mesh->Indices.size())}};
		mesh->Complete();
		return mesh;
	};
	const auto leaves = quads(30000, 0.03f), dust = quads(30000, 0.002f);
	for (const std::shared_ptr<Mesh>& mesh : {leaves, dust})
		for (const size_t most : {size_t(20000), size_t(110000)})
		{
			const std::shared_ptr<const Mesh> thin = Ui::Thinned(mesh, most);
			CHECK_EQ(AreaOf(*thin, thin->Parts[0]), doctest::Approx(AreaOf(*mesh, mesh->Parts[0])).epsilon(0.15));
		}
}

TEST_CASE("The picture of a texture shows where one sees through it, and pixels as squares")
{
	Texture texture;
	texture.Picture = Plain({32, 32}, {255, 0, 0, 0});
	const Image clear = Ui::PictureOfTexture(texture, 256);
	CHECK_EQ(uvec2(clear.Width, clear.Height), uvec2(256));
	CHECK_EQ(PixelOf(clear, 0, 0), PixelOf(clear, 16, 16)); // A chequered ground.
	CHECK_NE(PixelOf(clear, 0, 0), PixelOf(clear, 16, 0));
	for (const uint32_t x : {0u, 16u})
	{
		CHECK_EQ(int(PixelOf(clear, x, 0)[3]), 255);
		CHECK(int(PixelOf(clear, x, 0)[0]) < 100);
	}

	texture.Picture = Plain({4, 2}, {0, 0, 0, 255});
	texture.Picture.At(1, 0)[0] = 250;
	texture.Settings.Filter = TextureFilter::Pixelated;
	const Image squares = Ui::PictureOfTexture(texture, 256);
	CHECK_EQ(uvec2(squares.Width, squares.Height), uvec2(256, 128));
	for (const auto& [x, red] : {std::pair(63u, 0), std::pair(64u, 250), std::pair(127u, 250), std::pair(128u, 0)})
		CHECK_EQ(int(PixelOf(squares, x, 63)[0]), red);
	CHECK_EQ(int(PixelOf(squares, 64, 64)[0]), 0);

	// A line is still a line, and what is empty has no picture.
	texture.Settings.Filter = TextureFilter::Smooth;
	texture.Picture = Plain({4096, 1}, {9, 9, 9, 255});
	const Image line = Ui::PictureOfTexture(texture, 256);
	CHECK_EQ(uvec2(line.Width, line.Height), uvec2(256, 1));
	texture.Picture = {};
	CHECK(Ui::PictureOfTexture(texture, 256).Pixels.empty());
}

TEST_CASE("The picture of a terrain shows it from above, with its layers and with light from the upper left")
{
	const Ground flat({2, 1});
	const Image plain = Ui::PictureOfGround(flat, 256);
	REQUIRE_EQ(uvec2(plain.Width, plain.Height), uvec2(256, 128));
	CHECK_EQ(PixelOf(plain, 0, 0), PixelOf(plain, 255, 127));
	CHECK(int(PixelOf(plain, 0, 0)[1]) > int(PixelOf(plain, 0, 0)[0])); // Green.

	// A round hill in the left half, and sand in the lower right quarter.
	const Ground made =
		flat.WithHeights({0, 0}, flat.Cells(),
				[](ivec2 corner, float) { return std::max(40 - glm::distance(vec2(corner), vec2(64)), 0.0f); })
			.WithShares({192, 64}, {256, 128}, [](ivec2, LayerShares) { return LayerShares{0, 0, 0, 255}; });
	const Image picture = Ui::PictureOfGround(made, 256);
	const Pixel ground = PixelOf(plain, 0, 0);
	CHECK_EQ(PixelOf(picture, 2, 2), ground);
	CHECK(int(PixelOf(picture, 48, 48)[1]) > int(ground[1]) + 5);
	CHECK(int(PixelOf(picture, 80, 80)[1]) < int(ground[1]) - 20);
	CHECK_EQ(PixelOf(picture, 200, 30), ground);
	CHECK(int(PixelOf(picture, 200, 100)[0]) > int(PixelOf(picture, 200, 100)[1])); // Yellow.

	CHECK(Ui::PictureOfGround(Ground(), 256).Pixels.empty());
}

TEST_CASE("A font is shown in its own letters")
{
	const Result<std::vector<std::byte>> bytes =
		ReadFile(PathFromUtf8(TESTS_FOLDER) / "../engine/Fonts/Inter-Regular.ttf");
	REQUIRE(bytes);
	const Image picture = Ui::PictureOfFont(*Font::Parse(*bytes), 256);
	REQUIRE_EQ(uvec2(picture.Width, picture.Height), uvec2(256));
	const Pixel ground = PixelOf(picture, 0, 0), ink = std::bit_cast<Pixel>(Ui::s_Colors.Text);
	CHECK_EQ(ground, std::bit_cast<Pixel>(Ui::s_Colors.Well));
	int covered = 0;
	uvec2 low(256), high(0);
	for (uint32_t y = 0; y < 256; y++)
		for (uint32_t x = 0; x < 256; x++)
			if (PixelOf(picture, x, y) == ink)
			{
				covered++;
				low = glm::min(low, uvec2(x, y));
				high = glm::max(high, uvec2(x, y));
			}
	CHECK(covered > 2000);
	CHECK(covered < 20000);
	// In the middle, and with room around it.
	CHECK_EQ(int(low.x + high.x), doctest::Approx(256).epsilon(0.06));
	CHECK_EQ(int(low.y + high.y), doctest::Approx(256).epsilon(0.06));
	CHECK(low.x > 20);
}

TEST_CASE("What pictures are made of is read by other threads, and is there later")
{
	ShelfFixture project;
	project.Paint("Wall.png", {600, 300}, {200, 100, 50, 255});
	REQUIRE(WriteTextFile(project.At("Broken.png"), "no picture at all").IsOk());
	project.Assets.Open(project.Folder.Path());
	const AssetId wall = project.IdOf("Wall.png"), broken = project.IdOf("Broken.png");
	const uint64_t before = Log::LastNumber();

	// The first time nothing is there: the window goes on.
	CHECK_FALSE(project.Round({wall, broken}));
	CHECK_FALSE(project.Shelf.Find(wall));
	CHECK_FALSE(project.Shelf.Load<Texture>(wall).IsOk());
	CHECK_FALSE(project.Shelf.PictureOf(wall));
	project.Bring({wall, broken});
	REQUIRE(project.Shelf.Find(wall));
	CHECK_EQ((*project.Shelf.Load<Texture>(wall))->Size(), uvec2(256, 128));
	REQUIRE(project.Shelf.PictureOf(wall));
	CHECK_EQ(project.Shelf.PictureOf(wall)->Width, 256);
	CHECK_FALSE(project.Assets.Held(wall));             // It is not kept a second time as it is.
	CHECK_FALSE(project.Shelf.Load<Mesh>(wall).IsOk()); // It is none.

	// One that cannot be read is as good as done, and nobody hears of it.
	CHECK_FALSE(project.Shelf.Load<Texture>(broken).IsOk());
	CHECK_FALSE(project.Shelf.PictureOf(broken));
	CHECK_EQ(Log::LastNumber(), before);

	// What has changed is not there any more until it is read again.
	project.Paint("Wall.png", {64, 64}, {0, 0, 0, 255});
	project.Assets.Refresh();
	CHECK_FALSE(project.Shelf.Find(wall));
	CHECK_FALSE(project.Round({wall}));
	project.Bring({wall});
	CHECK_EQ((*project.Shelf.Load<Texture>(wall))->Size(), uvec2(64));
	std::filesystem::remove(project.At("Wall.png"));
	project.Assets.Refresh();
	CHECK(project.Round({wall})); // There is nothing to wait for.
	CHECK_FALSE(project.Shelf.Find(wall));
}

TEST_CASE("The ground of a terrain is there as a picture, and as a whole only if it is small")
{
	ShelfFixture project;
	project.Assets.Open(project.Folder.Path());
	const Result<AssetId> small = project.Assets.Create("Small.terrain", PackGround(Ground({2, 1}))),
						  large = project.Assets.Create("Large.terrain", PackGround(Ground({9, 8})));
	REQUIRE(small);
	REQUIRE(large);
	CHECK_FALSE(project.Round({*small, *large}));
	project.Bring({*small, *large});
	REQUIRE(project.Shelf.PictureOf(*small));
	CHECK_EQ(project.Shelf.PictureOf(*small)->Height, 128);
	CHECK(project.Shelf.PictureOf(*large));
	const uint64_t before = Log::LastNumber();
	GroundBook& grounds = project.Shelf.Kept<GroundBook>();
	CHECK(grounds.Find(*small));
	CHECK_FALSE(grounds.Find(*large));
	CHECK_EQ(Log::LastNumber(), before);

	// Somebody works on it, which its asset does not show.
	const auto hill = std::make_shared<const Ground>(
		Ground({2, 1}).WithHeights({9, 9}, {99, 99}, [](ivec2, float) { return 30.0f; }));
	project.Assets.Kept<GroundBook>().Put(*small, hill);
	const std::shared_ptr<const Image> old = project.Shelf.PictureOf(*small);
	CHECK_FALSE(project.Round({*small}));
	project.Bring({*small});
	CHECK_EQ(project.Shelf.GroundOf(*small).lock(), hill);
	CHECK_EQ(grounds.Find(*small), hill); // As whoever draws a prefab with it asks.
	CHECK_NE(project.Shelf.PictureOf(*small)->Pixels, old->Pixels);
}

TEST_CASE("What is quick to have for a picture is there at once")
{
	ShelfFixture project;
	project.Assets.Open(project.Folder.Path());
	const Result<AssetId> paint = project.Assets.Create("Paint.material", AnyValue(TypeOf<Material>()));
	REQUIRE(paint);
	CHECK(project.Round({*paint, BuiltInMesh("Cube"), AssetId{}, AssetId{17}}));
	CHECK(project.Shelf.Load<Material>(*paint).IsOk());
	CHECK(project.Shelf.Load<Mesh>(BuiltInMesh("Sphere")).IsOk()); // Nobody has to ask for those before.
}

TEST_CASE("The parts of a model come together, a few at a time")
{
	ShelfFixture project;
	std::filesystem::copy(PathFromUtf8(TESTS_FOLDER) / "Assets/Showcase", project.At("Showcase"));
	project.Assets.Open(project.Folder.Path());
	const AssetId model = project.IdOf("Showcase/Showcase.gltf");
	const std::vector<AssetId> parts = project.PartsOf(model);
	REQUIRE(parts.size() > 4);
	project.Bring(parts);
	CHECK_FALSE((*project.Shelf.Load<Model>(model))->Nodes.empty());
	for (const AssetId part : parts)
		CHECK(project.Shelf.Load(part, project.Assets.Find(part)->Kind).IsOk());
}

TEST_CASE("A part of a model that is replaced is shown as what replaces it, also while the model is read")
{
	ShelfFixture project;
	project.Assets.AddImporter(Album::Importer({}));
	REQUIRE(WriteTextFile(project.At("Holidays.album"), "3 Mesh").IsOk());
	project.Assets.Open(project.Folder.Path());
	const std::vector<AssetId> parts = project.PartsOf(project.IdOf("Holidays.album"));
	REQUIRE_EQ(parts.size(), 4);
	project.Round({parts[1]}); // The file is open for a moment longer.
	project.Assets.SetReplacements({{parts[2], BuiltInMesh("Cube")}});
	project.Bring({parts[3], parts[2]});
	CHECK_EQ((*project.Shelf.Load<Mesh>(parts[3]))->Positions[0].x, 2);
	CHECK_EQ(*project.Shelf.Load<Mesh>(parts[2]), *project.Assets.Load<Mesh>(BuiltInMesh("Cube")));
}

TEST_CASE("What is needed for the present pictures stays, however large it is, and is let go after that")
{
	ShelfFixture project(128 << 20, 1 << 20);
	std::vector<AssetId> sheets;
	for (const char* path : {"A.png", "B.png", "C.png"})
		project.Paint(path, {512, 512}, {200, 100, 50, 255});
	project.Assets.Open(project.Folder.Path());
	for (const char* path : {"A.png", "B.png", "C.png"})
	{
		sheets.push_back(project.IdOf(path));
		Result<AnyValue> settings = project.Assets.ReadValues(sheets.back());
		REQUIRE(settings);
		static_cast<TextureSettings*>(settings->Data())->Sheet.CellSize = vec2(32); // So it stays as large as it is.
		REQUIRE(project.Assets.WriteValues(sheets.back(), *settings).IsOk());
	}
	const auto count = [&]
	{ return std::ranges::count_if(sheets, [&](AssetId sheet) { return project.Shelf.Find(sheet) != nullptr; }); };
	project.Bring(sheets);
	project.Shelf.Tidy();
	CHECK_EQ(count(), 3);
	CHECK(project.Round({sheets[1]}));
	project.Shelf.Tidy();
	CHECK_EQ(count(), 1);
	CHECK(project.Shelf.Find(sheets[1]));
	project.Round({});
	project.Shelf.Tidy();
	CHECK_EQ(count(), 0);
}

TEST_CASE("What a provider calls large is not read for a small picture, unless somebody has read it anyway")
{
	ShelfFixture project(1 << 20);
	project.Assets.Open(project.Folder.Path());
	const auto lender = std::make_shared<Lender>();
	const auto leaf = std::make_shared<Texture>();
	leaf->Picture = Plain({16, 16}, {20, 200, 50, 255});
	lender->Leaf = leaf;
	lender->Size = (1 << 20) + 1;
	project.Assets.AddProvider(lender, "Tests");
	REQUIRE(project.Assets.RenewProviders("Tests").IsOk());
	CHECK_EQ(project.Assets.SizeOf(Lender::Id()), lender->Size);
	project.Bring({Lender::Id()});
	CHECK(project.Shelf.IsTooLarge(Lender::Id()));
	CHECK_FALSE(project.Assets.WasRead(Lender::Id()));
	const auto shown = project.Assets.Load<Texture>(Lender::Id());
	REQUIRE(shown);
	project.Bring({Lender::Id()});
	CHECK_FALSE(project.Shelf.IsTooLarge(Lender::Id()));
	CHECK(project.Shelf.PictureOf(Lender::Id()));
}

TEST_CASE("A model whose folder is moved while it is read is read where it is now")
{
	ShelfFixture project;
	std::filesystem::copy(PathFromUtf8(TESTS_FOLDER) / "Assets/Showcase", project.At("Showcase"));
	project.Assets.Open(project.Folder.Path());
	const std::vector<AssetId> parts = project.PartsOf(project.IdOf("Showcase/Showcase.gltf"));
	CHECK_FALSE(project.Round({parts.back()}));
	std::error_code code;
	for (int i = 0; i < 100; i++) // Another thread may have one of its files open.
	{
		std::filesystem::rename(project.At("Showcase"), project.At("Moved"), code);
		if (!code)
			break;
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
	}
	REQUIRE_FALSE(code);
	project.Assets.Refresh();
	project.Bring(parts);
	for (const AssetId part : parts)
	{
		const auto data = project.Shelf.Load(part, project.Assets.Find(part)->Kind);
		CHECK_MESSAGE(data.IsOk(), (data ? "" : data.GetError().Describe()));
	}
}

TEST_CASE("What was moved outside of the editor is read once it is found again")
{
	ShelfFixture project;
	std::filesystem::copy(PathFromUtf8(TESTS_FOLDER) / "Assets/Showcase", project.At("Showcase"));
	project.Paint("Wall.png", {8, 8}, {200, 100, 50, 255});
	project.Assets.Open(project.Folder.Path());
	const std::vector<AssetId> parts = project.PartsOf(project.IdOf("Showcase/Showcase.gltf"));
	std::filesystem::rename(project.At("Showcase"), project.At("Moved"));
	project.Bring(parts); // The editor does not know yet.
	CHECK_FALSE(project.Shelf.Load(parts.back(), project.Assets.Find(parts.back())->Kind).IsOk());
	SUBCASE("because somebody asks for it")
	{
		project.Assets.Refresh();
	}
	SUBCASE("because the editor moves something else")
	{
		CHECK(project.Assets.Move(project.IdOf("Wall.png"), "Moved/Wall.png").IsOk());
	}
	project.Bring(parts);
	for (const AssetId part : parts)
		CHECK(project.Shelf.Load(part, project.Assets.Find(part)->Kind).IsOk());
}

TEST_CASE("A file with very many parts is there soon")
{
	ShelfFixture project;
	project.Assets.AddImporter(Album::Importer({}));
	REQUIRE(WriteTextFile(project.At("Holidays.album"), "2000 Mesh").IsOk());
	project.Assets.Open(project.Folder.Path());
	const std::vector<AssetId> parts = project.PartsOf(project.IdOf("Holidays.album"));
	REQUIRE_EQ(parts.size(), 2001);
	const int rounds = project.Bring(parts);
	CHECK_MESSAGE(rounds < 200, rounds);
	const auto last = project.Shelf.Load<Mesh>(PartId(parts[0], Mesh::s_AssetKind, "1999"));
	REQUIRE(last);
	CHECK_EQ((*last)->Positions[0].x, 1999);
}

TEST_CASE("What a plugin has to open is not opened anew for each of its parts")
{
	ShelfFixture project;
	int opened = 0;
	project.Assets.AddImporter(Album::Importer("Tests",
		[&opened]
		{
			opened++;
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}));
	REQUIRE(WriteTextFile(project.At("Holidays.album"), "12 Texture").IsOk());
	project.Assets.Open(project.Folder.Path());
	const std::vector<AssetId> parts = project.PartsOf(project.IdOf("Holidays.album"));
	REQUIRE_EQ(parts.size(), 13);
	opened = 0;
	project.Bring(parts);
	CHECK_MESSAGE(opened <= 3, opened);
	for (int i = 0; i < 12; i++)
	{
		const AssetId part = PartId(parts[0], Texture::s_AssetKind, std::to_string(i));
		const auto texture = project.Shelf.Load<Texture>(part);
		REQUIRE(texture);
		CHECK_EQ(int((*texture)->Picture.Pixels[0]), i);
	}
}

TEST_CASE("What a plugin has read is made small once, and then it is gone")
{
	ShelfFixture project;
	project.Assets.AddImporter(Album::Importer("Tests"));
	REQUIRE(WriteTextFile(project.At("Holidays.album"), "6 Texture").IsOk());
	project.Assets.Open(project.Folder.Path());
	const std::vector<AssetId> parts = project.PartsOf(project.IdOf("Holidays.album"));
	Album::Side = 700; // Larger than their pictures, so nobody needs them as they are after that.
	Album::Given.clear();
	project.Bring(parts);
	Album::Side = 1;
	CHECK_EQ(Album::Given.size(), 6);
	CHECK(std::ranges::all_of(Album::Given, [](const auto& given) { return given.expired(); }));
}

TEST_CASE("What arrives when its plugin is gone already does not stay")
{
	ShelfFixture project;
	project.Assets.Open(project.Folder.Path());
	const auto lender = std::make_shared<Lender>();
	auto leaf = std::make_shared<Texture>();
	leaf->Picture = Plain({200, 200}, {0, 200, 0, 255});
	lender->Leaf = leaf;
	project.Assets.AddProvider(lender, "Tests");
	REQUIRE(project.Assets.RenewProviders("Tests").IsOk());
	std::shared_ptr<const void> shown = *project.Assets.Load<Texture>(Lender::Id()); // By the viewport, say.
	CHECK_FALSE(project.Round({Lender::Id()}));
	project.Assets.RemoveOwner("Tests");
	const std::weak_ptr<const void> left = shown;
	shown.reset();
	lender->Leaf.reset();
	leaf.reset();
	for (int i = 0; i < 500 && !left.expired(); i++)
	{
		project.Round({});
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	CHECK(left.expired());
}

TEST_CASE("A large file is not read for its picture alone")
{
	ShelfFixture project(20000);
	project.Paint("Small.png", {8, 8}, {200, 100, 50, 255});
	Image noise(256, 256);
	uint32_t seed = 1;
	for (uint8_t& byte : noise.Pixels)
		byte = uint8_t((seed = seed * 1664525 + 1013904223) >> 24);
	REQUIRE(SavePng(project.At("Large.png"), noise).IsOk());
	project.Assets.Open(project.Folder.Path());
	const AssetId small = project.IdOf("Small.png"), large = project.IdOf("Large.png");
	project.Bring({small, large});
	CHECK(project.Shelf.PictureOf(small));
	CHECK_FALSE(project.Shelf.PictureOf(large));
	CHECK_NE(project.Shelf.Load<Texture>(large).GetError().Message.find("too large"), std::string::npos);

	// But if somebody has used it anyway there is one, also if that was later. Nobody has to hold it: what is on the
	// graphics card is not held any more.
	REQUIRE(project.Assets.Load<Texture>(large).IsOk());
	CHECK_FALSE(project.Assets.Held(large));
	project.Bring({small, large});
	CHECK(project.Shelf.PictureOf(large));
	ShelfFixture other(20000);
	std::filesystem::copy(project.At("Large.png"), other.At("Large.png"));
	other.Assets.Open(other.Folder.Path());
	REQUIRE(other.Assets.Load<Texture>(other.IdOf("Large.png")).IsOk());
	other.Bring({other.IdOf("Large.png")});
	CHECK(other.Shelf.PictureOf(other.IdOf("Large.png")));
}

TEST_CASE("Whatever happens in a thread that reads, the editor goes on")
{
	ShelfFixture project;
	struct TroubleFile : AssetFile
	{
		Result<std::shared_ptr<const void>> Read(const AssetPart*) override { throw std::bad_alloc(); }
	};
	project.Assets.AddImporter({.Kind = "Trouble",
		.Extensions = {".trouble"},
		.Open = [](const AssetSource&) -> Result<std::unique_ptr<AssetFile>>
		{ return std::unique_ptr<AssetFile>(std::make_unique<TroubleFile>()); }});
	project.Paint("Wall.png", {8, 8}, {200, 100, 50, 255});
	REQUIRE(WriteTextFile(project.At("Large.trouble"), "more than there is room for").IsOk());
	project.Assets.Open(project.Folder.Path());
	const AssetId wall = project.IdOf("Wall.png"), trouble = project.IdOf("Large.trouble");
	project.Bring({trouble, wall});
	CHECK(project.Shelf.PictureOf(wall));
	CHECK_FALSE(project.Shelf.Load(trouble, "Trouble").IsOk());
}

TEST_CASE("What only this thread may read is read once, and nothing else is with it")
{
	ShelfFixture project;
	project.Assets.Open(project.Folder.Path());
	const auto counted = Tests::CountedAssets::AddTo(project.Assets);
	const int before = counted->Reads;
	project.Bring({Tests::CountedAssets::Mesh(), Tests::CountedAssets::Paint()});
	CHECK_EQ(counted->Reads, before + 2);
	for (int i = 0; i < 5; i++)
		CHECK(project.Round({Tests::CountedAssets::Mesh(), Tests::CountedAssets::Paint()}));
	CHECK_EQ(counted->Reads, before + 2);
}

TEST_CASE_FIXTURE(WindowFixture, "A thin texture is more than a line in the place of an icon")
{
	const auto heightOf = [&](vec2 shape)
	{
		ImDrawList list(ImGui::GetDrawListSharedData());
		list._ResetForNewFrame();
		Ui::DrawAssetSign(&list, {.Texture = ImTextureID(1), .Shape = shape}, Ui::Icon::Texture, {50, 50}, 16, ~0u);
		float low = 1000, high = 0;
		for (const ImDrawVert& corner : list.VtxBuffer)
		{
			low = std::min(low, corner.pos.y);
			high = std::max(high, corner.pos.y);
		}
		return high - low;
	};
	Interface.MakeCurrent();
	CHECK_EQ(heightOf({1, 1}), doctest::Approx(18));
	CHECK_EQ(heightOf({1, 0.5f}), doctest::Approx(9));
	CHECK(heightOf({1, 0.01f}) >= 4);
}

TEST_CASE_FIXTURE(WindowFixture, "Without a graphics card there are icons only, and nothing is waited for")
{
	MakeProject();
	REQUIRE(SavePng(Editor->ProjectFolder() / "Wall.png", Plain({64, 64}, {200, 100, 50, 255})).IsOk());
	const std::string material = Run("Asset.Create", R"({"Path": "Paint.material"})").Find("Asset")->AsString();
	Run("Asset.Refresh");
	Rest();
	CHECK(Has("Paint"));
	CHECK(Has("Wall"));
	Run("Entity.Create", R"({"Name": "Ball", "Components": {"MeshRenderer": {"Materials": [")" + material + "\"]}}}");
	Rest();
	Click("Outliner/Ball");
	Rest();
	CHECK_FALSE(Shared().Pictures().Find(*AssetId::Parse(material)));
	CHECK_FALSE(Shared().Pictures().Find(AssetId{}));
	CHECK_FALSE(Shared().Pictures().IsBusy());
}

TEST_SUITE_END();
