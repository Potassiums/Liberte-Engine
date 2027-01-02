#include "Render/CloudStage.h"

#include "Engine/Assets/BuiltIn.h"
#include "Engine/Render/Components.h"

#include <cmath>

namespace Tests
{

static constexpr float s_Gray = 0.5f;

Entity PutCloud(Stage& stage, const char* name, const Cloud& cloud, vec3 at, vec3 degrees, vec3 scale)
{
	const Entity entity = stage.Put(name, at, degrees, scale);
	stage.Scene->Add<Cloud>(entity, cloud);
	return entity;
}

Cloud& CloudOf(Stage& stage, const char* name)
{
	return *stage.Scene->TryGet<Cloud>(stage.Find(name));
}

Transform& PlaceOf(Stage& stage, const char* name)
{
	return *stage.Scene->TryGet<Transform>(stage.Find(name));
}

CloudStage::CloudStage()
{
	m_Gray = Add("Gray", {.IsTwoSided = true, .IsUnlit = true, .Color = vec4(vec3(s_Gray), 1)});
	m_Black = Add("Black", {.IsTwoSided = true, .IsUnlit = true, .Color = vec4(0, 0, 0, 1)});
	Scene->Add<PostProcessing>(
		Scene->Create("Effects"), {.Tone = Tonemapper::None, .Bloom = 0, .Occlusion = 0, .AntiAliasing = false});
	SetSky({.Color = vec3(0.1f, 0.13f, 0.2f)});
	Sun = Put("Sun", vec3(0), vec3(-50, 30, 0));
	Scene->Add<DirectionalLight>(Sun, {.Intensity = 1.5f});
	Scene->Add<MeshRenderer>(Put("Wall", vec3(0), vec3(0), vec3(20000)),
		{.Mesh = BuiltInMesh("Sphere"), .Materials = {m_Black}, .CastsShadows = false});
}

static float LightAt(const Image& image, uint32_t x, uint32_t y)
{
	const float value = static_cast<float>(image.At(x, y)[1]) / 255;
	return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
}

std::vector<float> CloudStage::Through(uvec2 size)
{
	auto& materials = Scene->TryGet<MeshRenderer>(Find("Wall"))->Materials;
	materials = {m_Gray};
	const Image bright = Picture(size);
	materials = {m_Black};
	const Image dark = Picture(size);
	std::vector<float> through;
	for (uint32_t y = 0; y < size.y; y++)
		for (uint32_t x = 0; x < size.x; x++)
			through.push_back((LightAt(bright, x, y) - LightAt(dark, x, y)) / s_Gray);
	return through;
}

} // namespace Tests
