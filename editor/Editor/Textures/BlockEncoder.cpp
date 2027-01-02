#include "Editor/Textures/BlockEncoder.h"

#ifdef _WIN32
#include <bc7enc.h>
#include <rgbcx.h>

#include <algorithm>
#include <cstring>
#include <mutex>

namespace Engine::Editor
{

uvec2 LimitedSize(uvec2 original, uint32_t limit)
{
	const uint32_t longest = std::max(original.x, original.y);
	if (!limit || longest <= limit)
		return original;
	return glm::max((original * limit + longest / 2) / longest, uvec2(1));
}

namespace
{

void EncodeBlocks(const Image& image, TextureUse use, std::byte* out)
{
	static std::once_flag s_Init;
	std::call_once(s_Init,
		[]
		{
			bc7enc_compress_block_init();
			rgbcx::init();
		});
	bc7enc_compress_block_params params;
	bc7enc_compress_block_params_init(&params);
	params.m_uber_level = 1;
	params.m_max_partitions = 64;
	if (use == TextureUse::Data)
		bc7enc_compress_block_params_init_linear_weights(&params);
	for (uint32_t y = 0; y < image.Height; y += 4)
		for (uint32_t x = 0; x < image.Width; x += 4)
		{
			alignas(16) uint8_t block[64];
			for (uint32_t j = 0; j < 4; j++)
				for (uint32_t i = 0; i < 4; i++)
					std::memcpy(block + (4 * j + i) * 4,
						image.At(std::min(x + i, image.Width - 1), std::min(y + j, image.Height - 1)), 4);
			if (use == TextureUse::Normal)
				rgbcx::encode_bc5(out, block);
			else
				bc7enc_compress_block(out, block, &params);
			out += 16;
		}
}

} // namespace

CompressedTexture EncodeTexture(const Image& source, const TextureDescription& description)
{
	Image multiplied, smaller;
	const Image* top = &source;
	if (description.Use == TextureUse::Sprite)
	{
		MultiplyOpacity(multiplied = source);
		top = &multiplied;
	}
	if (description.Size != description.Original)
	{
		smaller = ShrinkTexture(*top, description.Use, description.Size.x, description.Size.y);
		top = &smaller;
	}
	CompressedTexture out{description};
	out.Data.resize(description.Bytes());
	const auto mips = MakeMips(*top, description.Use);
	std::byte* data = out.Data.data();
	for (uint32_t i = 0; i < description.Levels(); i++)
	{
		const Image& image = i == 0 ? *top : mips[i - 1];
		if (description.Format == TextureFormat::Rgba8)
			std::memcpy(data, image.Pixels.data(), image.Pixels.size());
		else
			EncodeBlocks(image, description.Use, data);
		data += description.MipBytes(i);
	}
	return out;
}

} // namespace Engine::Editor
#endif
