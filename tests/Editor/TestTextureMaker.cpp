#ifdef _WIN32
#include "Editor/SessionFixture.h"
#include "Editor/Textures/TextureMaker.h"
#include "Engine/Core/File.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

using namespace Engine;
using namespace Engine::Editor;

namespace
{
using State = CompressedTextures::State;

struct TextureFixture : SessionFixture
{
	Tests::TemporaryFolder Folder;
	const std::vector<std::byte> Original = EncodePng(Image(256, 129));
	AssetId Id;
	TextureFixture()
	{
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder / "Game")}})));
		Id = Editor->Assets().Create("Picture.png", Original).Take();
	}
	void Set(std::string values)
	{
		Run("Asset.Set", With(R"({"Asset": $1, "Values": )" + values + "}", {Id.ToText()}));
	}
	TextureMaker::Report Make(TextureUse use = TextureUse::Color)
	{
		auto& maker = Editor->Textures();
		maker.Find({Id, use});
		maker.Finish();
		return maker.Of({Id, use});
	}
};
} // namespace

TEST_SUITE_BEGIN("TextureMaker");

TEST_CASE_FIXTURE(TextureFixture, "The default caps the long side at 2K and an explicit Original survives reopening")
{
	auto& assets = Editor->Assets();
	Id = assets.Create("Wide.png", EncodePng(Image(4096, 8))).Take();
	const auto limited = Make();
	REQUIRE(limited.Is == State::Ready);
	CHECK(limited.Description.Size == uvec2(2048, 4));
	CHECK(limited.Description.Original == uvec2(4096, 8));
	Set(R"({"MaxSize":0})");
	AssetDatabase reopened;
	REQUIRE(reopened.Open(assets.Folder()).empty());
	TextureMaker other(reopened);
	other.Find({Id, TextureUse::Color});
	other.Finish();
	CHECK(other.Of({Id, TextureUse::Color}).Description.Size == uvec2(4096, 8));
}

TEST_CASE_FIXTURE(TextureFixture, "A model part uses its parent's content and an external image's pixels")
{
	auto& assets = Editor->Assets();
	const auto model = assets.Folder() / "Model.gltf";
	REQUIRE(WriteTextFile(model, R"({"asset":{"version":"2.0"},"images":[{"uri":"Picture.png"}],
		"textures":[{"name":"Paint","source":0}]})")
			.IsOk());
	REQUIRE(assets.Refresh().empty());
	const AssetId whole = assets.FindFile("Model.gltf")->Id;
	Id = PartId(whole, "Texture", "Paint");
	REQUIRE(assets.Find(Id));
	const auto before = Make();
	CHECK(before.Is == State::Ready);
	const auto picture = assets.Folder() / "Picture.png";
	const auto time = std::filesystem::last_write_time(picture);
	Image changed(256, 129);
	changed.Pixels[1] = 255;
	REQUIRE(SavePng(picture, changed).IsOk());
	std::filesystem::last_write_time(picture, time);
	REQUIRE(assets.Refresh().empty());
	const auto after = Make();
	CHECK(after.WasEncoded);
	CHECK(after.Description.Pixels != before.Description.Pixels);
}

TEST_CASE_FIXTURE(TextureFixture, "A second session loads the copy, and only changed pixels cost another encoding")
{
	const TextureCopy copy{Id, TextureUse::Color};
	auto& assets = Editor->Assets();
	const auto path = TexturePath(assets.Folder(), copy);
	CHECK(Make().WasEncoded);
	AssetDatabase reopened;
	REQUIRE(reopened.Open(assets.Folder()).empty());
	TextureMaker other(reopened);
	CHECK(other.Find(copy).Is == State::Ready);
	CHECK_FALSE(other.IsBusy());
	CHECK_FALSE(reopened.WasRead(Id));
	Set(R"({"WrapU":"Clamp","MaxSize":512})");
	const auto reused = Make();
	CHECK(reused.Is == State::Ready);
	CHECK_FALSE(reused.WasEncoded);
	CHECK(LoadTextureCopy(path, copy.Use)->Description.WrapU == TextureWrap::Clamp);
	Image changed(256, 129);
	changed.Pixels[0] = 255;
	REQUIRE(SavePng(assets.Folder() / "Picture.png", changed).IsOk());
	REQUIRE(assets.Refresh().empty());
	CHECK(Make().WasEncoded);
	const auto fake = path.parent_path() / "keep.texture";
	REQUIRE(WriteTextFile(fake, "another file").IsOk());
	std::filesystem::remove(assets.Folder() / "Picture.png");
	assets.Refresh();
	Editor->Textures().Poll();
	CHECK_FALSE(std::filesystem::exists(path));
	CHECK(std::filesystem::exists(fake));
}

TEST_CASE_FIXTURE(TextureFixture, "Resize, undo or remove the limit while a copy is being made")
{
	const TextureCopy copy{Id, TextureUse::Data};
	auto& maker = Editor->Textures();
	Set(R"({"MaxSize":64,"Compression":"Never"})");
	CHECK(maker.Find(copy).Is == State::Making);
	Set(R"({"MaxSize":160})");
	CHECK(maker.Find(copy).Is == State::Making);
	Run("Edit.Undo");
	const auto small = Make(copy.Use);
	CHECK(small.Description.Format == TextureFormat::Rgba8);
	CHECK(small.Description.Size == uvec2(64, 32));
	REQUIRE(maker.Find(copy).Is == State::Ready);
	Run("Edit.Redo");
	CHECK(Make(copy.Use).Description.Size == uvec2(160, 81));
	Set(R"({"MaxSize":0})");
	CHECK(Make(copy.Use).Is == State::None);
	CHECK(ReadFile(Editor->Assets().Folder() / "Picture.png").Take() == Original);
	CHECK(Editor->Assets().Load<Texture>(Id).Take()->Size() == uvec2(256, 129));
}

TEST_CASE_FIXTURE(TextureFixture, "Automatic considers the resized dimensions, filter and the whole sheet")
{
	Set(R"({"MaxSize":127})");
	CHECK(Make().Description.Format == TextureFormat::Rgba8);
	Set(R"({"MaxSize":128})");
	CHECK(Make(TextureUse::Normal).Description.Format == TextureFormat::Bc5);
	Set(R"({"Filter":"Pixelated","MaxSize":0})");
	CHECK(Make().Is == State::None);
	Set(R"({"Filter":"Smooth","Sheet.CellSize":[16,16]})");
	CHECK(Make(TextureUse::Sprite).Is == State::None);
	CHECK(Make().Description.Format == TextureFormat::Bc7);
	Set(R"({"MaxSize":4})");
	const auto sheet = Make(TextureUse::Sprite);
	CHECK_FALSE(sheet.Note.empty());
	CHECK(sheet.Description.Size == uvec2(256, 129));
	Set(R"({"Compression":"Always","MaxSize":128})");
	CHECK(Make(TextureUse::Sprite).Description.Format == TextureFormat::Bc7);
}

TEST_SUITE_END();
#endif
