#ifdef _WIN32
#include "Editor/Textures/BlockEncoder.h"
#include "Engine/Core/File.h"
#include "TemporaryFolder.h"

#include <bc7decomp.h>
#include <doctest/doctest.h>
#include <rgbcx.h>

using namespace Engine;
using namespace Engine::Editor;

TEST_SUITE_BEGIN("CompressedTextures");

TEST_CASE("A texture copy checks its header, dimensions, use, length and pixels")
{
	Tests::TemporaryFolder folder;
	const auto path = TexturePath(folder.Path(), {{1}, TextureUse::Data});
	for (const uvec2 size : {uvec2(1), uvec2(5, 3), uvec2(130, 7)})
	{
		TextureDescription desc{.Original = size, .Size = size, .Use = TextureUse::Data, .Format = TextureFormat::Bc7};
		const auto made = EncodeTexture(Image(size.x, size.y), desc);
		CHECK(desc.RowBytes(0) == (size.x + 3) / 4 * 16);
		CHECK(desc.MipBytes(desc.Levels() - 1) == 16);
		REQUIRE(SaveTextureCopy(path, made).IsOk());
		const auto loaded = LoadTextureCopy(path, desc.Use);
		REQUIRE(loaded.IsOk());
		CHECK(loaded->Data == made.Data);
		CHECK(loaded->Description.Size == size);
		CHECK_FALSE(LoadTextureCopy(path, TextureUse::Sprite).IsOk());
		const auto bytes = ReadFile(path).Take();
		for (const size_t offset : {size_t(0), size_t(4), size_t(32), bytes.size() - 1})
		{
			auto broken = bytes;
			broken[offset] ^= std::byte{255};
			REQUIRE(WriteFile(path, broken).IsOk());
			CHECK_FALSE(LoadTextureCopy(path, desc.Use).IsOk());
		}
		REQUIRE(WriteFile(path, std::span(bytes).first(bytes.size() - 1)).IsOk());
		CHECK_FALSE(LoadTextureCopy(path, desc.Use).IsOk());
	}
}

TEST_SUITE_END();
TEST_SUITE_BEGIN("BlockEncoder");

TEST_CASE("The blocks of every mip, including the repeated last pixels, decode close to the original")
{
	Tests::TemporaryFolder folder;
	Image image(13, 7);
	for (uint32_t y = 0; y < image.Height; y++)
		for (uint32_t x = 0; x < image.Width; x++)
		{
			uint8_t* pixel = image.At(x, y);
			pixel[0] = static_cast<uint8_t>(100 + 5 * x);
			pixel[1] = static_cast<uint8_t>(100 + 5 * y);
			pixel[2] = 240;
			pixel[3] = 128;
		}
	for (const auto use : {TextureUse::Color, TextureUse::Data, TextureUse::Normal, TextureUse::Sprite})
	{
		const auto path = TexturePath(folder.Path(), {{5}, use});
		const bool normal = use == TextureUse::Normal;
		const TextureDescription desc{.Original = {13, 7},
			.Size = {13, 7},
			.Use = use,
			.Format = normal ? TextureFormat::Bc5 : TextureFormat::Bc7};
		REQUIRE(SaveTextureCopy(path, EncodeTexture(image, desc)).IsOk());
		const auto stored = LoadTextureCopy(path, use);
		REQUIRE(stored.IsOk());
		Image top = image;
		if (use == TextureUse::Sprite)
			MultiplyOpacity(top);
		auto mips = MakeMips(top, use);
		mips.insert(mips.begin(), top);
		const std::byte* block = stored->Data.data();
		for (const Image& mip : mips)
			for (uint32_t y = 0; y < mip.Height; y += 4)
				for (uint32_t x = 0; x < mip.Width; x += 4)
				{
					bc7decomp::color_rgba decoded[16];
					if (normal)
						rgbcx::unpack_bc5(block, decoded);
					else
						REQUIRE(bc7decomp::unpack_bc7(block, decoded));
					for (uint32_t i = 0; i < 16; i++)
					{
						const auto* pixel =
							mip.At(std::min(x + i % 4, mip.Width - 1), std::min(y + i / 4, mip.Height - 1));
						for (int c = 0; c < (normal ? 2 : 4); c++)
							CHECK(std::abs(pixel[c] - decoded[i].m_comps[c]) <= (normal ? 3 : 12));
					}
					block += 16;
				}
		CHECK(block == stored->Data.data() + stored->Data.size());
	}
}

TEST_CASE("A size limit shrinks both dimensions and averages the whole area according to the use")
{
	CHECK(LimitedSize({6000, 4000}, 2048) == uvec2(2048, 1365));
	CHECK(LimitedSize({4000, 6000}, 2048) == uvec2(1365, 2048));
	CHECK(LimitedSize({1, 255}, 2) == uvec2(1, 2));
	CHECK(LimitedSize({7, 5}, 0) == uvec2(7, 5));
	CHECK(LimitedSize({7, 5}, 16) == uvec2(7, 5));
	Image image(3, 1);
	image.Pixels = {0, 0, 255, 0, 0, 0, 255, 0, 255, 0, 0, 255};
	const auto pixel = [&](TextureUse use)
	{ return EncodeTexture(image, {.Original = {3, 1}, .Size = {1, 1}, .Use = use}).Data; };
	CHECK(pixel(TextureUse::Color)[0] == std::byte{255});
	CHECK(pixel(TextureUse::Sprite)[0] == std::byte{156});
	CHECK(pixel(TextureUse::Data)[0] == std::byte{85});
	CHECK(pixel(TextureUse::Data)[3] == std::byte{85});
	CHECK(pixel(TextureUse::Normal)[2] > std::byte{160});
	CHECK(EncodeTexture(image, {.Original = {3, 1}, .Size = {2, 1}}).Data.size() == 12);
}

TEST_SUITE_END();
#endif
