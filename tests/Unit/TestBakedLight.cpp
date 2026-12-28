#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Core/File.h"
#include "Engine/Render/BakedLight.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

#include <bit>
#include <cstring>

using namespace Engine;

TEST_SUITE_BEGIN("Render");

static BakedLight Sample()
{
	BakedLight light;
	light.Count = {3, 2, 4};
	light.Spacing = {1, 0.5f, 0.75f};
	light.Words.resize(size_t(light.Probes()) * Shaders::ProbeWords);
	for (size_t i = 0; i < light.Words.size(); i++)
	{
		const size_t own = i % Shaders::ProbeWords;
		light.Words[i] = static_cast<uint32_t>(i * 2654435761u);
		if (own < 4)
			light.Words[i] = std::bit_cast<uint32_t>(static_cast<float>(own) * 0.25f);
		else if (own < 4 + Shaders::ProbeTexels * Shaders::ProbeTexels * 2)
			light.Words[i] &= 0x7fffffff; // The upper bits of each second one say how bright it is.
	}
	return light;
}

TEST_CASE("Baked light comes back from its file as it was")
{
	const BakedLight light = Sample();
	const std::vector<std::byte> bytes = WriteBakedLight(light);
	const Result<BakedLight> read = ReadBakedLight(bytes);
	REQUIRE_MESSAGE(read.IsOk(), read.GetError().Describe());
	CHECK(*read == light);

	Tests::TemporaryFolder folder;
	REQUIRE(WriteFile(folder / "Room.bakedlight", bytes).IsOk());
	AssetDatabase assets;
	CHECK(assets.Open(folder.Path()).empty());
	const AssetEntry* entry = assets.FindFile("Room.bakedlight");
	REQUIRE(entry);
	CHECK_EQ(entry->Kind, "BakedLight");
	const Result<std::shared_ptr<const BakedLight>> loaded = assets.Load<BakedLight>(entry->Id);
	REQUIRE_MESSAGE(loaded.IsOk(), loaded.GetError().Describe());
	CHECK(**loaded == light);
}

TEST_CASE("Damaged baked light is refused with what is wrong with it")
{
	const auto refusal = [](std::vector<std::byte> bytes)
	{
		const Result<BakedLight> read = ReadBakedLight(bytes);
		return read ? std::string("read") : read.GetError().Message;
	};
	const auto has = [](const std::string& message, const char* words)
	{ return message.find(words) != std::string::npos ? std::string() : message; };
	const std::vector<std::byte> good = WriteBakedLight(Sample());
	CHECK_EQ(has(refusal({}), "too short"), "");
	for (const size_t length : {size_t(39), size_t(40), size_t(60), good.size() / 2, good.size() - 1})
		CHECK_NE(refusal({good.begin(), good.begin() + static_cast<std::ptrdiff_t>(length)}), "read");
	const auto with = [&](size_t at, uint32_t value)
	{
		std::vector<std::byte> bytes = good;
		std::memcpy(bytes.data() + at, &value, 4);
		return refusal(bytes);
	};
	CHECK_EQ(has(with(0, 0), "is not a baked light file"), "");
	CHECK_EQ(has(with(4, 99), "Bake it again"), "");
	CHECK_EQ(has(with(8, 6), "Bake it again"), "");
	CHECK_EQ(has(with(16, 0), "0 x 2 x 4 probes"), "");
	CHECK_EQ(has(with(16, 0x80000000), "probes, but 1 to"), "");
	CHECK_EQ(has(with(16, 4), "bytes of light"), "");
	CHECK_EQ(has(with(28, 0x7fc00000), "apart"), ""); // Not a number.
	CHECK_EQ(has(with(28, 0xbf800000), "-1 m apart"), "");
	CHECK_EQ(has(with(28, 0x7e967699), "m apart"), ""); // 1e38
	for (const auto& [word, value] : {std::pair(size_t(1), 0x7fc00000u), {2, 0x7f800000u}, {5, 0xff000000u},
			 {101, 0xa1000000u}, {size_t(Shaders::ProbeWords) + 7, 0xffffffffu}})
	{
		BakedLight light = Sample();
		light.Words[word] = value;
		CAPTURE(word);
		CHECK_EQ(has(refusal(WriteBakedLight(light)), "an invalid position or light"), "");
	}
}

TEST_SUITE_END();
