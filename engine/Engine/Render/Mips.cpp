#include "Engine/Render/Mips.h"

#include "Engine/Math/Math.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace Engine
{
namespace
{

// Tables, because a texture has millions of pixels.
constexpr size_t s_LightSteps = 4096;
struct SrgbTables
{
	std::array<float, 256> ToLight;
	std::array<uint8_t, s_LightSteps + 1> FromLight;

	SrgbTables()
	{
		for (size_t i = 0; i < ToLight.size(); i++)
		{
			const double value = static_cast<double>(i) / 255;
			ToLight[i] = static_cast<float>(value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4));
		}
		for (size_t i = 0; i < FromLight.size(); i++)
		{
			const double value = static_cast<double>(i) / s_LightSteps;
			FromLight[i] = static_cast<uint8_t>(
				std::lround(255 * (value <= 0.0031308 ? value * 12.92 : 1.055 * std::pow(value, 1 / 2.4) - 0.055)));
		}
	}
};

const SrgbTables& Tables()
{
	static const SrgbTables s_Tables;
	return s_Tables;
}

uint8_t FromLight(float light)
{
	return Tables().FromLight[static_cast<size_t>(std::min(light, 1.0f) * s_LightSteps + 0.5f)];
}

void AverageSprite(const std::array<const uint8_t*, 4>& from, uint8_t* to)
{
	for (size_t c = 0; c < 3; c++)
	{
		float sum = 0;
		for (const uint8_t* pixel : from)
			sum += Tables().ToLight[pixel[c]];
		to[c] = FromLight(sum / 4);
	}
	to[3] = static_cast<uint8_t>((from[0][3] + from[1][3] + from[2][3] + from[3][3] + 2) / 4);
}

void AverageColor(const std::array<const uint8_t*, 4>& from, uint8_t* to)
{
	float sum[3] = {}, plain[3] = {};
	uint32_t opacity = 0;
	for (const uint8_t* pixel : from)
	{
		for (size_t c = 0; c < 3; c++)
		{
			const float light = Tables().ToLight[pixel[c]];
			plain[c] += light;
			sum[c] += light * pixel[3];
		}
		opacity += pixel[3];
	}
	for (size_t c = 0; c < 3; c++)
	{
		const float light = opacity > 0 ? sum[c] / static_cast<float>(opacity) : plain[c] / 4;
		to[c] = FromLight(light);
	}
	to[3] = static_cast<uint8_t>((opacity + 2) / 4);
}

void AverageData(const std::array<const uint8_t*, 4>& from, uint8_t* to)
{
	for (size_t c = 0; c < 4; c++)
		to[c] = static_cast<uint8_t>((from[0][c] + from[1][c] + from[2][c] + from[3][c] + 2) / 4);
}

void AverageNormal(const std::array<const uint8_t*, 4>& from, uint8_t* to)
{
	vec3 sum(0);
	for (const uint8_t* pixel : from)
		sum += vec3(pixel[0], pixel[1], pixel[2]) / 127.5f - 1.0f;
	const float length = glm::length(sum);
	const vec3 normal = length > 1e-4f ? sum / length : vec3(0, 0, 1);
	for (int c = 0; c < 3; c++)
		to[c] = static_cast<uint8_t>(std::lround((normal[c] + 1) * 127.5f));
	to[3] = 255;
}

} // namespace

void MultiplyOpacity(Image& image)
{
	for (size_t i = 0; i < image.Pixels.size(); i += 4)
	{
		const uint8_t opacity = image.Pixels[i + 3];
		for (size_t c = i; c < i + 3 && opacity < 255; c++)
			image.Pixels[c] = FromLight(Tables().ToLight[image.Pixels[c]] * static_cast<float>(opacity) / 255);
	}
}

Image ShrinkTexture(const Image& image, TextureUse use, uint32_t width, uint32_t height)
{
	Image out(width, height);
	// Measure overlap in units of 1/width and 1/height of a source pixel. Even the last row adds up exactly.
	const double area = double(image.Width) * image.Height;
	for (uint32_t y = 0; y < height; y++)
		for (uint32_t x = 0; x < width; x++)
		{
			const uint32_t left = x * image.Width, right = left + image.Width;
			const uint32_t top = y * image.Height, bottom = top + image.Height;
			double sum[4]{}, plain[3]{};
			for (uint32_t j = top / height; j * height < bottom; j++)
			{
				const uint32_t rows = std::min(bottom, (j + 1) * height) - std::max(top, j * height);
				for (uint32_t i = left / width; i * width < right; i++)
				{
					const double weight = rows * (std::min(right, (i + 1) * width) - std::max(left, i * width));
					const uint8_t* pixel = image.At(i, j);
					sum[3] += weight * pixel[3];
					for (int c = 0; c < 3; c++)
					{
						if (use == TextureUse::Color || use == TextureUse::Sprite)
						{
							const double light = weight * Tables().ToLight[pixel[c]];
							plain[c] += light;
							sum[c] += light * pixel[3];
						}
						else
							sum[c] += weight * pixel[c];
					}
				}
			}
			uint8_t* pixel = out.At(x, y);
			pixel[3] = static_cast<uint8_t>(std::lround(sum[3] / area));
			if (use == TextureUse::Normal)
			{
				const vec3 direction = vec3(static_cast<float>(sum[0] / area), static_cast<float>(sum[1] / area),
										   static_cast<float>(sum[2] / area)) /
										   127.5f -
									   1.0f;
				const vec3 normal = glm::length(direction) > 1e-4f ? glm::normalize(direction) : vec3(0, 0, 1);
				for (int c = 0; c < 3; c++)
					pixel[c] = static_cast<uint8_t>(std::lround((normal[c] + 1) * 127.5f));
				pixel[3] = 255;
			}
			else
				for (int c = 0; c < 3; c++)
					if (use == TextureUse::Data)
						pixel[c] = static_cast<uint8_t>(std::lround(sum[c] / area));
					else
						pixel[c] = FromLight(static_cast<float>(
							use == TextureUse::Color && sum[3] > 0 ? sum[c] / sum[3] : plain[c] / area));
		}
	return out;
}

std::vector<Image> MakeMips(const Image& image, TextureUse use)
{
	const auto average = use == TextureUse::Color    ? AverageColor
						 : use == TextureUse::Normal ? AverageNormal
						 : use == TextureUse::Sprite ? AverageSprite
													 : AverageData;
	std::vector<Image> mips;
	const auto levels = static_cast<size_t>(std::log2(std::max({image.Width, image.Height, 1u})));
	mips.reserve(levels); // The loop holds on to the last one.
	const Image* last = &image;
	while (last->Width > 1 || last->Height > 1)
	{
		Image next(std::max(last->Width / 2, 1u), std::max(last->Height / 2, 1u));
		for (uint32_t y = 0; y < next.Height; y++)
			for (uint32_t x = 0; x < next.Width; x++)
			{
				const uint32_t left = std::min(x * 2, last->Width - 1), right = std::min(x * 2 + 1, last->Width - 1);
				const uint32_t top = std::min(y * 2, last->Height - 1), low = std::min(y * 2 + 1, last->Height - 1);
				average({last->At(left, top), last->At(right, top), last->At(left, low), last->At(right, low)},
					next.At(x, y));
			}
		mips.push_back(std::move(next));
		last = &mips.back();
	}
	return mips;
}

} // namespace Engine
