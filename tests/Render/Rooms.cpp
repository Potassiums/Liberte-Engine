#include "Render/Rooms.h"

#include "Engine/Core/File.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Tests
{

PostProcessing Plain()
{
	PostProcessing effects;
	effects.Tone = Tonemapper::None;
	effects.Bloom = 0;
	effects.Occlusion = 0;
	effects.AntiAliasing = false;
	return effects;
}

vec3 LightAt(const Image& image, uint32_t x, uint32_t y)
{
	vec3 light;
	for (int channel = 0; channel < 3; channel++)
	{
		const float value = static_cast<float>(image.At(x, y)[channel]) / 255;
		light[channel] = value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
	}
	return light;
}

int LargestDifference(const Image& a, const Image& b)
{
	REQUIRE_EQ(a.Pixels.size(), b.Pixels.size());
	int largest = 0;
	for (size_t i = 0; i < a.Pixels.size(); i++)
		largest = std::max(largest, std::abs(int(a.Pixels[i]) - int(b.Pixels[i])));
	return largest;
}

void SaveOutput(const std::string& name, const Image& image)
{
	CHECK(SavePng(PathFromUtf8(OUTPUT_FOLDER) / (name + ".png"), image).IsOk());
}

void Build(Stage& stage, const TracedRoom& room)
{
	stage.Scene->Add<PostProcessing>(stage.Scene->Create("Effects"), Plain());
	stage.SetSky({.Color = room.Sky});
	int number = 0;
	for (const TracedBox& box : room.Boxes)
		stage.Put(std::format("Box{}", number++).c_str(), "Cube",
			{.Color = vec4(box.Color, 1),
				.Metallic = box.Metal >= 0 ? 1.0f : 0.0f,
				.Roughness = box.Metal >= 0 ? box.Metal : 1.0f,
				.Emission = box.Emission},
			(box.Min + box.Max) * 0.5f, vec3(0), box.Max - box.Min);
	for (const TracedLamp& lamp : room.Lamps)
		stage.Scene->Add<PointLight>(stage.Put("Lamp", lamp.Position), {.Color = lamp.Color,
																		   .Intensity = 1,
																		   .Range = 1000,
																		   .CastsShadows = true,
																		   .ShadowSoftness = 0.01f,
																		   .Size = lamp.Width});
	if (room.Sun != vec3(0))
	{
		const Entity sun = stage.Put("Sun", vec3(0));
		stage.Scene->TryGet<Transform>(sun)->Rotation = LookRotation(-room.ToSun);
		stage.Scene->Add<DirectionalLight>(
			sun, {.Color = room.Sun, .Intensity = 1, .CastsShadows = true, .Size = glm::degrees(room.SunWidth)});
	}
}

std::vector<vec3> DirectionsOf(const Stage& stage, uvec2 size, const std::vector<uvec2>& pixels)
{
	const float height = std::tan(glm::radians(stage.Eye.Lens.FieldOfView) * 0.5f);
	const float width = height * static_cast<float>(size.x) / static_cast<float>(size.y);
	std::vector<vec3> directions;
	for (const uvec2 pixel : pixels)
	{
		const vec2 at = (vec2(pixel) + 0.5f) / vec2(size) * 2.0f - 1.0f;
		directions.push_back(stage.Eye.Rotation * glm::normalize(vec3(at.x * width, -at.y * height, -1)));
	}
	return directions;
}

} // namespace Tests
