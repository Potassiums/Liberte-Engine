#include "Editor/Window/SmallPicture.h"

#include "Editor/Window/Theme.h"
#include "Engine/Interface/GlyphPicture.h"
#include "Engine/Math/Color.h"
#include "Engine/Terrain/Terrain.h"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace Engine::Editor::Ui
{

namespace
{

constexpr uint32_t s_SquaresAcross = 16; // Of the ground, along the longer side.
constexpr ImU32 s_Ground = IM_COL32(44, 45, 47, 255), s_GroundSquare = IM_COL32(64, 66, 69, 255);

vec3 ColorOf(ImU32 color)
{
	return {float(color >> IM_COL32_R_SHIFT & 0xff), float(color >> IM_COL32_G_SHIFT & 0xff),
		float(color >> IM_COL32_B_SHIFT & 0xff)};
}

void Put(uint8_t* pixel, vec3 color)
{
	for (int i = 0; i < 3; i++)
		pixel[i] = static_cast<uint8_t>(std::clamp(std::lround(color[i]), 0l, 255l));
	pixel[3] = 255;
}

uvec2 Fitted(uvec2 size, uint32_t longest)
{
	const float share = float(longest) / float(std::max({size.x, size.y, 1u}));
	return glm::max(uvec2(glm::round(vec2(size) * share)), uvec2(1));
}

// Frames are counted in pixels. So a sheet becomes half as large only if all of its numbers stay whole, and none of its
// frames less than so many pixels long.
bool Halve(SpriteSheet& sheet, uvec2& picture, float least)
{
	const auto canHalve = [](const auto& numbers) { return glm::fract(numbers / 2.0f) == numbers * 0.0f; };
	const auto isLong = [&](vec2 frame) { return std::max(frame.x, frame.y) >= 2 * least; };
	if (picture.x % 2 != 0 || picture.y % 2 != 0 || !canHalve(sheet.CellSize) || !canHalve(sheet.Margin) ||
		!canHalve(sheet.Spacing) || !canHalve(sheet.Border) || (sheet.Frames.empty() && !isLong(sheet.CellSize)))
		return false;
	for (const SpriteFrame& frame : sheet.Frames)
		if (!canHalve(frame.At) || !canHalve(frame.Size) || !canHalve(frame.Border) || !isLong(frame.Size))
			return false;
	picture /= 2u;
	sheet.PixelsPerMetre /= 2;
	sheet.CellSize /= 2.0f;
	sheet.Margin /= 2.0f;
	sheet.Spacing /= 2.0f;
	sheet.Border /= 2.0f;
	for (SpriteFrame& frame : sheet.Frames)
	{
		frame.At /= 2.0f;
		frame.Size /= 2.0f;
		frame.Border /= 2.0f;
	}
	return true;
}

// Light has no upper end: the brighter it is, the closer it comes to white.
Image OnScreen(const HdrImage& light, uvec2 size)
{
	Image picture(size.x, size.y);
	const vec2 step = vec2(light.Width, light.Height) / vec2(size);
	for (uint32_t y = 0; y < size.y; y++)
		for (uint32_t x = 0; x < size.x; x++)
		{
			const uvec2 begin(vec2(x, y) * step),
				end = glm::clamp(uvec2(vec2(x + 1, y + 1) * step), begin + 1u, uvec2(light.Width, light.Height));
			vec3 sum(0);
			for (uint32_t row = begin.y; row < end.y; row++)
				for (uint32_t column = begin.x; column < end.x; column++)
				{
					const float* pixel = light.At(column, row);
					sum += vec3(pixel[0], pixel[1], pixel[2]);
				}
			const vec3 average = sum / float((end.x - begin.x) * (end.y - begin.y));
			Put(picture.At(x, y), ToSrgb(1.0f - glm::exp(-glm::max(average, vec3(0)))) * 255.0f);
		}
	return picture;
}

// Every pixel becomes a square of so many.
Image Enlarged(const Image& image, uint32_t times)
{
	Image large(image.Width * times, image.Height * times);
	for (uint32_t y = 0; y < large.Height; y++)
		for (uint32_t x = 0; x < large.Width; x++)
			std::copy_n(image.At(x / times, y / times), 4, large.At(x, y));
	return large;
}

} // namespace

std::shared_ptr<const Texture> Shrunk(std::shared_ptr<const Texture> texture, uint32_t most)
{
	const uvec2 before = texture->Size();
	SpriteSheet cut = texture->Settings.Sheet;
	uvec2 size = before;
	if (cut.CellSize != vec2(0) || !cut.Frames.empty())
		while (Halve(cut, size, float(most)))
			;
	else if (std::max(before.x, before.y) > most)
	{
		size = Fitted(before, most);
		// The longer side, because that of a thin one is rounded.
		const float share = float(std::max(size.x, size.y)) / float(std::max(before.x, before.y));
		cut.PixelsPerMetre *= share;
		cut.Border *= share;
	}
	if (size == before && !texture->IsHdr())
		return texture;
	const auto small = std::make_shared<Texture>();
	small->Picture = texture->IsHdr() ? OnScreen(texture->Light, size) : Scaled(texture->Picture, size.x, size.y);
	small->Settings = texture->Settings;
	small->Settings.Sheet = std::move(cut);
	return small;
}

Image PictureOfTexture(const Texture& texture, uint32_t side)
{
	assert(!texture.IsHdr());
	const uint32_t longest = std::max(texture.Picture.Width, texture.Picture.Height);
	if (longest == 0)
		return {};
	const bool hasSquares = texture.Settings.Filter == TextureFilter::Pixelated && longest <= side;
	const uvec2 size = Fitted(texture.Size(), side);
	Image picture = hasSquares ? Enlarged(texture.Picture, side / longest) : Scaled(texture.Picture, size.x, size.y);
	const uint32_t square = std::max(std::max(picture.Width, picture.Height) / s_SquaresAcross, 1u);
	for (uint32_t y = 0; y < picture.Height; y++)
		for (uint32_t x = 0; x < picture.Width; x++)
		{
			uint8_t* pixel = picture.At(x, y);
			if (pixel[3] == 255)
				continue;
			const vec3 ground = ColorOf((x / square + y / square) % 2 == 0 ? s_Ground : s_GroundSquare);
			Put(pixel, mix(ground, vec3(pixel[0], pixel[1], pixel[2]), float(pixel[3]) / 255));
		}
	return picture;
}

Image PictureOfFont(const Font& font, uint32_t side)
{
	const uint32_t large = font.GlyphOf(U'A'), small = font.GlyphOf(U'a');
	if (large == 0 || small == 0)
		return {};
	const float step = font.AdvanceOf(large) + font.KerningOf(large, small), width = step + font.AdvanceOf(small),
				room = float(side), size = std::min(room * 0.7f / std::max(width, 0.1f), room * 0.75f);
	vec2 at((room - width * size) / 2, (room + font.CapHeight() * size) / 2); // Where a letter begins on its line.

	Image picture(side, side);
	const vec3 ground = ColorOf(s_Colors.Well), ink = ColorOf(s_Colors.Text);
	for (uint32_t y = 0; y < side; y++)
		for (uint32_t x = 0; x < side; x++)
			Put(picture.At(x, y), ground);
	for (const uint32_t letter : {large, small})
	{
		const GlyphPicture glyph = DrawGlyph(font.OutlineOf(letter), size, at - glm::floor(at));
		const ivec2 corner = ivec2(glm::floor(at)) + glyph.Corner;
		for (int y = std::max(0, -corner.y); y < int(glyph.Size.y) && corner.y + y < int(side); y++)
			for (int x = std::max(0, -corner.x); x < int(glyph.Size.x) && corner.x + x < int(side); x++)
			{
				const uint8_t inside = glyph.Pixels[size_t(y) * glyph.Size.x + size_t(x)];
				uint8_t* pixel = picture.At(uint32_t(corner.x + x), uint32_t(corner.y + y));
				Put(pixel, mix(vec3(pixel[0], pixel[1], pixel[2]), ink, float(inside) / 255));
			}
		at.x += step * size;
	}
	return picture;
}

Image PictureOfGround(const Ground& ground, uint32_t side)
{
	if (ground.IsEmpty())
		return {};
	const vec2 cells(ground.Cells());
	const uvec2 size = Fitted(uvec2(ground.Cells()), side);
	const vec2 step = cells / vec2(size); // How many of them a pixel is wide.
	const Terrain look;
	const vec3 toLight = glm::normalize(vec3(-1, 1.6f, -1));
	Image picture(size.x, size.y);
	for (uint32_t y = 0; y < size.y; y++)
		for (uint32_t x = 0; x < size.x; x++)
		{
			const vec2 corner = vec2(x, y) * step;
			const auto height = [&](float dx, float dy)
			{ return ground.HeightAt(glm::clamp(corner + vec2(dx, dy) * step, vec2(0), cells)).value_or(0.0f); };
			// Of ground whose cells are a metre wide.
			const vec3 up = glm::normalize(
				vec3((height(0, 0.5f) - height(1, 0.5f)) / step.x, 1, (height(0.5f, 0) - height(0.5f, 1)) / step.y));
			vec4 shares(0);
			for (int i = 0; i < 4; i++)
			{
				const LayerShares one = ground.SharesIn(ivec2(corner + (vec2(i % 2, i / 2) * 0.5f + 0.25f) * step));
				shares += vec4(one[0], one[1], one[2], one[3]) / (4 * 255.0f);
			}
			vec3 color(0);
			for (int i = 0; i < Ground::Layers; i++)
				color += look.Layer(i).Color * shares[i];
			const float light = 0.35f + 1.5f * std::max(glm::dot(up, toLight), 0.0f);
			Put(picture.At(x, y), ToSrgb(glm::min(color * light, vec3(1))) * 255.0f);
		}
	return picture;
}

} // namespace Engine::Editor::Ui
