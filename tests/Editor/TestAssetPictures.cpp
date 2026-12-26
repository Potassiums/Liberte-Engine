// The small pictures of assets as far as no graphics card is needed for them. What they look like is in tests/Render.
#include "Editor/CountedAssets.h"
#include "Editor/Window/AssetPictures.h"
#include "Editor/Window/SmallPicture.h"
#include "Editor/WindowFixture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Model.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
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
	explicit ShelfFixture(uintmax_t largestFile = 128 << 20)
		: Shelf(Assets, largestFile)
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
	bool Round(const std::vector<AssetId>& wanted) // Whether all of these are there.
	{
		Shelf.Take();
		int missing = 0;
		for (const AssetId id : wanted)
			missing += Shelf.Has(id) ? 0 : 1;
		Shelf.Read();
		return missing == 0;
	}
	void Bring(const std::vector<AssetId>& wanted)
	{
		for (int i = 0; i < 5000; i++)
		{
			if (Round(wanted))
				return;
			std::this_thread::sleep_for(std::chrono::milliseconds(2));
		}
		FAIL("it was not read in ten seconds");
	}

	Tests::TemporaryFolder Folder;
	AssetDatabase Assets;
	Ui::AssetShelf Shelf;
};

} // namespace

TEST_SUITE_BEGIN("AssetPictures");

TEST_CASE("A texture is made as small as its picture, and a sprite of it stays as large")
{
	const auto wall = std::make_shared<Texture>();
	wall->Picture = Plain({1024, 512}, {200, 100, 50, 255});
	wall->Settings.Sheet.PixelsPerMetre = 100;
	wall->Settings.Sheet.Border = vec4(40);
	const std::shared_ptr<const Texture> small = Ui::Shrunk(wall, 256);
	CHECK_EQ(small->Size(), uvec2(256, 128));
	CHECK_EQ(small->Settings.Sheet.PixelsPerMetre, 25);
	CHECK_EQ(small->Settings.Sheet.Border, vec4(10));
	CHECK_EQ(int(PixelOf(small->Picture, 100, 50)[0]), doctest::Approx(200).epsilon(0.01));

	// Nothing is copied where nothing has to be done.
	CHECK_EQ(Ui::Shrunk(small, 256), small);
	// The frames of a sheet are counted in its pixels.
	wall->Settings.Sheet.CellSize = vec2(64);
	CHECK_EQ(Ui::Shrunk(wall, 256), wall);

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
	std::vector<AssetId> parts = {model};
	for (const AssetEntry* entry : project.Assets.All())
		if (entry->Whole == model)
			parts.push_back(entry->Id);
	REQUIRE(parts.size() > 4);
	project.Bring(parts);
	CHECK_FALSE((*project.Shelf.Load<Model>(model))->Nodes.empty());
	for (const AssetId part : parts)
		CHECK(project.Shelf.Load(part, project.Assets.Find(part)->Kind).IsOk());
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

	// But if somebody has it anyway there is one, also if that was later.
	const std::shared_ptr<const Texture> later = *project.Assets.Load<Texture>(large);
	project.Bring({small, large});
	CHECK(project.Shelf.PictureOf(large));
	ShelfFixture other(20000);
	std::filesystem::copy(project.At("Large.png"), other.At("Large.png"));
	other.Assets.Open(other.Folder.Path());
	const std::shared_ptr<const Texture> held = *other.Assets.Load<Texture>(other.IdOf("Large.png"));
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
