#include "Engine/Render/Volume.h"

#include "Engine/Render/RenderScene.h"

#include <algorithm>
#include <functional>
#include <ranges>

namespace Engine
{

namespace
{

PostProcessing Blend(const PostProcessing& from, const PostProcessing& to, float share)
{
	PostProcessing out = share < 0.5f ? from : to; // What cannot be in between.
	out.Exposure = glm::mix(from.Exposure, to.Exposure, share);
	out.DarkestExposure = glm::mix(from.DarkestExposure, to.DarkestExposure, share);
	out.BrightestExposure = glm::mix(from.BrightestExposure, to.BrightestExposure, share);
	out.AdaptationSpeed = glm::mix(from.AdaptationSpeed, to.AdaptationSpeed, share);
	out.Contrast = glm::mix(from.Contrast, to.Contrast, share);
	out.Shadows = glm::mix(from.Shadows, to.Shadows, share);
	out.Highlights = glm::mix(from.Highlights, to.Highlights, share);
	out.Saturation = glm::mix(from.Saturation, to.Saturation, share);
	out.Bloom = glm::mix(from.Bloom, to.Bloom, share);
	out.Occlusion = glm::mix(from.Occlusion, to.Occlusion, share);
	out.OcclusionRadius = glm::mix(from.OcclusionRadius, to.OcclusionRadius, share);
	return out;
}

// One sun that turns, and not two: only one of them can have shadows.
RenderLight Blend(const RenderLight& from, const RenderLight& to, float share)
{
	RenderLight out = share < 0.5f ? from : to;
	const vec3 between = glm::mix(from.Direction, to.Direction, share);
	if (glm::dot(between, between) > 1e-6f) // Otherwise they shine against each other.
		out.Direction = glm::normalize(between);
	out.Color = glm::mix(from.Color, to.Color, share);
	out.ShadowSoftness = glm::mix(from.ShadowSoftness, to.ShadowSoftness, share);
	out.ShadowDistance = glm::mix(from.ShadowDistance, to.ShadowDistance, share);
	out.Size = glm::mix(from.Size, to.Size, share);
	out.Shafts = glm::mix(from.Shafts, to.Shafts, share);
	return out;
}

RenderLight WithoutLight(RenderLight light)
{
	light.Color = vec3(0);
	return light;
}

float BrightnessOf(const RenderLight& light)
{
	return glm::dot(light.Color, vec3(0.2126f, 0.7152f, 0.0722f));
}

} // namespace

void Describe(StructBuilder<Volume>& type)
{
	type.Name("Volume").Note(
		"A box in which the scene looks different. The Fog, PostProcessing and DirectionalLight on the entity and on "
		"those below it only apply while the camera is inside, and there they replace those of the scene");
	type.Field("IsEverywhere", &Volume::IsEverywhere,
		{.Note = "Applies wherever the camera is. Size and BlendDistance do not matter then"});
	type.Field("Size", &Volume::Size, {.Note = "The size of the box", .Unit = "m", .Min = 0, .Max = 100000});
	type.Field("BlendDistance", &Volume::BlendDistance,
		{.Note = "The distance from the box at which its effect begins. Inside it is complete",
			.Unit = "m",
			.Min = 0,
			.Max = 100000});
	type.Field(
		"Priority", &Volume::Priority, {.Note = "Where volumes overlap, the one with the highest priority applies"});
}

float ShareAt(const Volume& volume, const mat4& worldFromLocal, vec3 place)
{
	if (volume.IsEverywhere)
		return 1;
	const Placement box = FromMatrix(worldFromLocal);
	const vec3 half = glm::abs(volume.Size * box.Scale) * 0.5f;
	const vec3 at = glm::inverse(box.Rotation) * (place - box.Position);
	const float outside = glm::length(glm::max(glm::abs(at) - half, vec3(0)));
	if (!(outside > 0)) // Also where a scale is no number.
		return outside == 0 ? 1.0f : 0.0f;
	return volume.BlendDistance > 0 ? std::clamp(1 - outside / volume.BlendDistance, 0.0f, 1.0f) : 0.0f;
}

RenderLook LookFrom(const RenderScene& scene, std::optional<vec3> eye)
{
	RenderLook look{.Mist = scene.Mist, .Effects = scene.Effects, .Suns = {}};
	for (const RenderLight& light : scene.Lights)
		if (light.Kind == RenderLight::LightKind::Sun)
			look.Suns.push_back(light);
	std::ranges::stable_sort(look.Suns, std::greater(), BrightnessOf);
	if (scene.Volumes.empty())
		return look;

	std::vector<const RenderVolume*> volumes;
	for (const RenderVolume& volume : scene.Volumes)
		volumes.push_back(&volume);
	std::ranges::stable_sort(volumes, {}, [](const RenderVolume* volume) { return volume->Box.Priority; });
	for (const RenderVolume* volume : volumes)
	{
		const float share = eye                        ? ShareAt(volume->Box, volume->WorldFromLocal, *eye)
							: volume->Box.IsEverywhere ? 1.0f
													   : 0.0f;
		if (share <= 0)
			continue;
		if (volume->Mist)
			look.Mist = Blend(look.Mist.value_or(WithoutDensity(*volume->Mist)), *volume->Mist, share);
		if (volume->Effects)
			look.Effects = Blend(look.Effects, *volume->Effects, share);
		if (volume->Sun)
		{
			if (look.Suns.empty())
				look.Suns.push_back(WithoutLight(*volume->Sun));
			look.Suns.front() = Blend(look.Suns.front(), *volume->Sun, share);
		}
	}
	std::erase_if(look.Suns, [](const RenderLight& light) { return light.Color == vec3(0); });
	return look;
}

} // namespace Engine
