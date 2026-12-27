#include "Engine/Assets/Pack.h"
#include "Engine/Core/File.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <random>

using namespace Engine;

namespace
{

std::vector<std::byte> BytesOf(std::string_view text)
{
	const auto bytes = std::as_bytes(std::span(text));
	return {bytes.begin(), bytes.end()};
}

std::vector<std::byte> Noise(size_t size)
{
	std::mt19937 random(7);
	std::vector<std::byte> bytes(size);
	for (std::byte& one : bytes)
		one = static_cast<std::byte>(random());
	return bytes;
}

struct PackFixture
{
	Tests::TemporaryFolder Folder;
	std::filesystem::path Path = Folder / "Game" / "Game.pack";
	std::string Long = std::string(300'000, 'a') + "b";

	void Make()
	{
		Result<std::unique_ptr<PackWriter>> writer = PackWriter::Begin(Path);
		REQUIRE(writer);
		CHECK_EQ(*(*writer)->Add("Scenes/Main.scene", BytesOf("{}")), 2);
		CHECK_LT(*(*writer)->Add("Scripts/Long.lua", BytesOf(Long)), 3000);
		CHECK_EQ(*(*writer)->Add("Sounds/Rain.wav", BytesOf(Long), PackHow::AsItIs), Long.size());
		CHECK_EQ(*(*writer)->Add("Noise.bin", Noise(200'000)), 200'000);
		CHECK_EQ(*(*writer)->Add("Bilder/Grün.png", {}), 0);
		REQUIRE((*writer)->Finish(Json::MakeObject({{"name", "Lanterns"}})));
	}
	std::shared_ptr<const Pack> Open()
	{
		Result<std::shared_ptr<const Pack>> pack = Pack::Open(Path);
		REQUIRE(pack);
		return *pack;
	}
	void Change(int64_t at, char to) // From the end, if it is negative.
	{
		std::fstream stream(Path, std::ios::binary | std::ios::in | std::ios::out);
		stream.seekp(at, at < 0 ? std::ios::end : std::ios::beg);
		stream.put(to);
	}
};

} // namespace

TEST_SUITE_BEGIN("Pack");

TEST_CASE_FIXTURE(PackFixture, "What is put into a pack comes out of it as it was")
{
	Make();
	const std::shared_ptr<const Pack> pack = Open();
	CHECK_EQ(*ReadTextFile("Scenes/Main.scene", pack.get()), "{}");
	CHECK_EQ(*ReadTextFile("Scripts/Long.lua", pack.get()), Long);
	CHECK(*pack->Read("Noise.bin") == Noise(200'000));
	CHECK(pack->Read(PathFromUtf8("Bilder/Grün.png"))->empty());
	CHECK_EQ(pack->Notes().Find("name")->AsString(), "Lanterns");
	CHECK_EQ(pack->Paths().size(), 5);
	CHECK_EQ(*ReadJsonFile("Scenes/Main.scene", pack.get()), Json::MakeObject());
}

TEST_CASE_FIXTURE(PackFixture, "Files in a pack are found as on a disk of Windows")
{
	Make();
	const std::shared_ptr<const Pack> pack = Open();
	CHECK(pack->Has("scenes/MAIN.scene"));
	CHECK(pack->Has("Scripts/../Scenes/./Main.scene"));
	CHECK_FALSE(pack->Has("../Scenes/Main.scene"));
	const auto missing = pack->Read("Scenes/Other.scene");
	REQUIRE_FALSE(missing);
	CHECK_EQ(missing.GetError().Describe(), "Scenes/Other.scene: is not in Game.pack");
}

TEST_CASE_FIXTURE(PackFixture, "Two files that Windows would not tell apart do not both go into a pack")
{
	Result<std::unique_ptr<PackWriter>> writer = PackWriter::Begin(Path);
	REQUIRE(writer);
	REQUIRE((*writer)->Add("Scenes/Main.scene", BytesOf("{}")));
	CHECK((*writer)->Has("scenes/MAIN.scene"));
	CHECK_EQ(Pack::KeyOf(PathFromUtf8("Bilder/Grün/ÉTÉ.png")), Pack::KeyOf(PathFromUtf8("bilder/GRÜN/été.PNG")));
	CHECK_NE(Pack::KeyOf(PathFromUtf8("Grün.png")), Pack::KeyOf(PathFromUtf8("Grun.png")));
	const auto second = (*writer)->Add("scenes/main.scene", BytesOf("[]"));
	REQUIRE_FALSE(second);
	CHECK_EQ(second.GetError().Describe(), "scenes/main.scene: is already in the pack");
}

TEST_CASE_FIXTURE(PackFixture, "Music can be read out of a pack little by little")
{
	Make();
	const std::shared_ptr<const Pack> pack = Open();
	const Result<FilePart> place = PlaceOfFile("Sounds/Rain.wav", pack.get());
	REQUIRE(place);
	CHECK_EQ(place->Size, Long.size());
	std::ifstream stream(place->Path, std::ios::binary);
	stream.seekg(static_cast<std::streamoff>(place->Offset + place->Size - 2));
	CHECK_EQ(stream.get(), 'a');
	CHECK_EQ(stream.get(), 'b');
	const Result<FilePart> small = pack->PlaceOf("Scripts/Long.lua");
	REQUIRE_FALSE(small);
	CHECK_EQ(small.GetError().Message, "is compressed in Game.pack, so it can only be read completely");
}

TEST_CASE_FIXTURE(PackFixture, "A damaged pack is told from a good one")
{
	Make();
	const uintmax_t size = std::filesystem::file_size(Path);
	SUBCASE("in one of its files")
	{
		Change(41, 'x'); // The second letter of the first one, right behind the header.
		const std::shared_ptr<const Pack> pack = Open();
		CHECK_EQ(pack->Read("Scenes/Main.scene").GetError().Describe(), "Scenes/Main.scene: is damaged in Game.pack");
		CHECK(pack->Read("Scripts/Long.lua"));
	}
	SUBCASE("in its list")
	{
		Change(-20, 'x');
		CHECK(Pack::Open(Path).GetError().Message == "is damaged or incomplete");
	}
	SUBCASE("cut off")
	{
		for (const uintmax_t left : {size - 1, size / 2, uintmax_t(40), uintmax_t(10), uintmax_t(0)})
		{
			std::filesystem::resize_file(Path, left);
			CHECK_FALSE(Pack::Open(Path));
		}
	}
	SUBCASE("something else")
	{
		REQUIRE(WriteTextFile(Path, std::string(200, 'x')));
		CHECK_EQ(Pack::Open(Path).GetError().Message, "is not a pack file");
	}
	SUBCASE("not there")
	{
		std::filesystem::remove(Path);
		CHECK_EQ(Pack::Open(Path).GetError().File, PathToUtf8(Path));
	}
}

TEST_CASE_FIXTURE(PackFixture, "A pack that is not finished leaves the one before as it is")
{
	Make();
	{
		Result<std::unique_ptr<PackWriter>> writer = PackWriter::Begin(Path);
		REQUIRE(writer);
		REQUIRE((*writer)->Add("Other.txt", BytesOf("other")));
	}
	CHECK(Open()->Has("Scenes/Main.scene"));
	CHECK_EQ(std::distance(std::filesystem::directory_iterator(Path.parent_path()), {}), 1);
	Result<std::unique_ptr<PackWriter>> writer = PackWriter::Begin(Path);
	REQUIRE(writer);
	REQUIRE((*writer)->Finish({}));
	CHECK(Open()->Paths().empty());
}

TEST_SUITE_END();
