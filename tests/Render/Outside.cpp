#include "Render/Outside.h"

#include "Engine/Render/Components.h"

#include <algorithm>
#include <cmath>

namespace Tests
{

Outside::Outside()
{
	On.Put(
		"Ground", "Plane", {.Color = vec4(0.20f, 0.19f, 0.15f, 1), .Roughness = 0.95f}, vec3(0), vec3(0), vec3(60000));
	On.Scene->Add<PostProcessing>(
		On.Scene->Create("Effects"), {.Tone = Tonemapper::None, .Bloom = 0, .Occlusion = 0, .AntiAliasing = false});
}

Image Outside::Draw(const Atmosphere& atmosphere, uvec2 size)
{
	Atmosphere* found = nullptr;
	On.Scene->Each<Atmosphere>([&](Entity, Atmosphere& one) { found = &one; });
	if (found)
		*found = atmosphere;
	else
		On.Scene->Add<Atmosphere>(On.Scene->Create("Atmosphere"), atmosphere);
	return On.Picture(size);
}

void Outside::Look(vec3 from, float up, float turn, float fieldOfView)
{
	On.Eye.Position = from;
	On.Eye.Rotation = FromEulerDegrees({up, turn, 0});
	On.Eye.Lens.FieldOfView = fieldOfView;
}

double Bright(const Image& image, uint32_t x, uint32_t y)
{
	const auto pixel = image.At(x, y);
	return (pixel[0] + pixel[1] + pixel[2]) / 765.0;
}

double Average(const Image& image)
{
	double sum = 0;
	for (uint32_t y = 0; y < image.Height; y++)
		for (uint32_t x = 0; x < image.Width; x++)
			sum += Bright(image, x, y);
	return sum / (image.Width * image.Height);
}

double Apart(const Image& a, const Image& b)
{
	double sum = 0;
	for (uint32_t y = 0; y < a.Height; y++)
		for (uint32_t x = 0; x < a.Width; x++)
			for (size_t i = 0; i < 3; i++)
				sum += std::abs(static_cast<int>(a.At(x, y)[i]) - static_cast<int>(b.At(x, y)[i]));
	return sum / (3.0 * a.Width * a.Height);
}

double ShareThatDiffers(const Image& a, const Image& b, double by)
{
	uint32_t count = 0;
	for (uint32_t y = 0; y < a.Height; y++)
		for (uint32_t x = 0; x < a.Width; x++)
			count += std::abs(Bright(a, x, y) - Bright(b, x, y)) > by;
	return double(count) / (a.Width * a.Height);
}

CalmPlaces FindUneven(const Image& image)
{
	// The mean of a pixel and its neighbors, as the brightness of one is rounded.
	const auto bright = [&](uint32_t x, uint32_t y)
	{
		double sum = 0;
		for (uint32_t i = 0; i < 9; i++)
			sum += Bright(image, x + i % 3 - 1, y + i / 3 - 1);
		return sum / 9;
	};
	CalmPlaces found;
	for (uint32_t y = 9; y < image.Height - 9; y++)
		for (uint32_t x = 9; x < image.Width - 9; x++)
		{
			double least = 1, most = 0;
			for (uint32_t i = 0; i < 9; i++)
			{
				const double around = bright(x + 8 * (i % 3) - 8, y + 8 * (i / 3) - 8);
				least = std::min(least, around);
				most = std::max(most, around);
			}
			if (most - least > 0.06)
				continue; // Here a cloud ends.
			found.All++;
			const double beside = bright(x - 4, y) + bright(x + 4, y) + bright(x, y - 4) + bright(x, y + 4);
			found.Uneven += std::abs(bright(x, y) - beside / 4) > 0.006;
		}
	return found;
}

int CountHoles(const Image& image)
{
	int holes = 0;
	for (uint32_t y = 3; y < image.Height - 3; y++)
		for (uint32_t x = 3; x < image.Width - 3; x++)
		{
			double least = 1, most = 0;
			for (uint32_t i = 0; i < 49; i++)
				if (i % 7 == 0 || i % 7 == 6 || i / 7 == 0 || i / 7 == 6)
				{
					const double around = Bright(image, x + i % 7 - 3, y + i / 7 - 3);
					least = std::min(least, around);
					most = std::max(most, around);
				}
			const double bright = Bright(image, x, y);
			holes += most - least < 0.04 && (bright > most + 0.03 || bright < least - 0.03);
		}
	return holes;
}

} // namespace Tests
