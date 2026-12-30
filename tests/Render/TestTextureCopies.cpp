#ifdef _WIN32
#include "Editor/SessionFixture.h"
#include "Editor/Textures/TextureMaker.h"
#include "Engine/Core/File.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

using namespace Engine;
using namespace Engine::Editor;

TEST_SUITE_BEGIN("TextureCopies");

TEST_CASE_FIXTURE(SessionFixture, "A screenshot waits for a texture, and Asset.Read keeps both sizes")
{
	Tests::TemporaryFolder folder;
	Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(folder / "Game")}})));
	const AssetId id = Editor->Assets().Create("Sprite.png", EncodePng(Image(256, 128))).Take();
	Run("Asset.Set", With(R"({"Asset":$1,"Values":{"MaxSize":128}})", {id.ToText()}));
	Run("Entity.Create", With(R"({"Name":"Sprite","Components":{"SpriteRenderer":{"Texture":$1}}})", {id.ToText()}));
	const auto shot = R"({"Width":128,"Height":128,"From":[0,0,4],"At":[0,0,0]})";
	const Json first = Run("Render.Screenshot", shot);
	CHECK_FALSE(Editor->Textures().IsBusy());
	const Json read = Run("Asset.Read", With(R"({"Assets":[$1]})", {id.ToText()}));
	REQUIRE(read.Find("Assets"));
	const Json* facts = read.Find("Assets")->AsArray().at(0).Find("Facts");
	REQUIRE(facts);
	CHECK(facts->Find("Width")->AsInteger() == 256);
	const Json* copy = facts->Find("Copies")->Find("Sprite");
	REQUIRE(copy);
	CHECK(copy->Find("Width")->AsInteger() == 128);
	CHECK(copy->Find("State")->AsString() == "Ready");
	CHECK(*first.Find("Picture") == *Run("Render.Screenshot", shot).Find("Picture"));
}

TEST_CASE("A material swaps all three uses of a picture with partial blocks and can return to the source")
{
	Tests::Stage stage;
	TextureMaker maker(stage.Assets);
	stage.Renderer->TakeTexturesFrom(maker);
	Image image(259, 137);
	for (size_t i = 0; i < image.Pixels.size(); i += 4)
	{
		image.Pixels[i] = 128;
		image.Pixels[i + 1] = 128;
		image.Pixels[i + 2] = 255;
		image.Pixels[i + 3] = 255;
	}
	const AssetId id = stage.Assets.Create("Shared.png", EncodePng(image)).Take();
	stage.Put("Box", "Cube", {.ColorTexture = id, .MetalRoughTexture = id, .NormalTexture = id}, {0, 0, 0});
	stage.Look({0, 0, 3}, {0, 0, 0});
	const Image before = stage.Picture();
	REQUIRE(maker.IsBusy());
	maker.Finish();
	for (const TextureUse use : {TextureUse::Color, TextureUse::Data, TextureUse::Normal})
		CHECK(maker.Of({id, use}).Is == CompressedTextures::State::Ready);
	const Image after = stage.Picture();
	CHECK(Compare(before, after, 6).Share < 0.01);
	const auto bytes = stage.Renderer->TextureBytes();
	TextureSettings settings;
	settings.Compression = TextureCompression::Never;
	REQUIRE(stage.Assets.WriteValues(id, AnyValue(TypeOf<TextureSettings>(), &settings)).IsOk());
	const Image restored = stage.Picture();
	maker.Finish();
	CHECK(stage.Renderer->TextureBytes() > bytes);
	CHECK(Compare(before, restored, 0).Share == 0);
	CHECK(stage.Errors() == 0);
}

TEST_CASE("A resized grid keeps its original sprite bounds and shows none of the neighboring color")
{
	Tests::Stage stage;
	TextureMaker maker(stage.Assets);
	stage.Renderer->TakeTexturesFrom(maker);
	stage.SetSky({.Color = vec3(0)});
	stage.Scene->Add<PostProcessing>(
		stage.Put("Effects", {0, 0, 0}), {.Tone = Tonemapper::None, .Bloom = 0, .Occlusion = 0, .AntiAliasing = false});
	stage.Eye.Position = {0, 0, 10};
	stage.Eye.Lens.Kind = Projection::Orthographic;
	stage.Eye.Lens.Height = 2;
	Image image(258, 129);
	for (uint32_t y = 0; y < image.Height; y++)
		for (uint32_t x = 0; x < image.Width; x++)
		{
			uint8_t* pixel = image.At(x, y);
			pixel[x < 129 ? 0 : 1] = 255;
			pixel[3] = 255;
		}
	const AssetId id = stage.Assets.Create("Frames.png", EncodePng(image)).Take();
	TextureSettings settings;
	settings.MaxSize = 95;
	settings.Sheet.CellSize = vec2(129);
	settings.Sheet.PixelsPerMeter = 129;
	settings.Sheet.Pivot = {0.25f, 0.5f};
	settings.Sheet.Border = vec4(8);
	REQUIRE(stage.Assets.WriteValues(id, AnyValue(TypeOf<TextureSettings>(), &settings)).IsOk());
	stage.Scene->Add<SpriteRenderer>(stage.Put("Frame", {0, 0, 0}), {.Texture = id, .Frame = 1});
	const Image before = stage.Picture({192, 192});
	maker.Finish();
	const Image after = stage.Picture({192, 192});
	CHECK(maker.Of({id, TextureUse::Sprite}).Description.Size == uvec2(95, 48));
	CHECK(Compare(before, after, 1).Share == 0);
	CHECK(after.At(96, 96)[1] > 250);
	CHECK(after.At(60, 96)[1] == 0);
	CHECK(stage.Errors() == 0);
}

TEST_SUITE_END();
#endif
