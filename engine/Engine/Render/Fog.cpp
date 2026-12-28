#include "Engine/Render/Fog.h"

#include "Engine/Render/Shaders/SharedTypes.hlsli"

namespace Engine
{

void Describe(StructBuilder<Fog>& type)
{
	type.Name("Fog").Note("Hides what is far away behind a color. A scene only needs one; a Volume can have its own");
	type.Field("Color", &Fog::Color, {.Note = "Linear", .Min = 0, .IsColor = true});
	type.Field("Intensity", &Fog::Intensity, {.Note = "The brightness of the color, as that of a light", .Min = 0});
	type.Field("Density", &Fog::Density,
		{.Note =
				"At 0.02, two thirds of the view are hidden after 50 m; twice as much hides it after half the distance",
			.Unit = "per meter",
			.Min = 0,
			.Max = 100});
	type.Field("StartDistance", &Fog::StartDistance,
		{.Note = "There is no fog up to this distance from the camera", .Unit = "m", .Min = 0});
	type.Field(
		"Height", &Fog::Height, {.Note = "In the world. Above it the fog gets thinner, by HeightFalloff", .Unit = "m"});
	type.Field("HeightFalloff", &Fog::HeightFalloff,
		{.Note = "How quickly the fog gets thinner above Height. 0: it is equally dense everywhere",
			.Unit = "per meter",
			.Min = 0,
			.Max = 100});
	type.Field(
		"MaxOpacity", &Fog::MaxOpacity, {.Note = "The most that it hides, however far away it is", .Min = 0, .Max = 1});
	type.Field(
		"SkyAffect", &Fog::SkyAffect, {.Note = "How much of the fog is in front of the sky", .Min = 0, .Max = 1});
}

Fog Blend(const Fog& from, const Fog& to, float share)
{
	// The light that comes from it is blended, so that a dark color and a bright one do not meet at a third.
	const vec3 light = glm::mix(from.Color * from.Intensity, to.Color * to.Intensity, share);
	Fog out;
	out.Intensity = glm::mix(from.Intensity, to.Intensity, share);
	out.Color = out.Intensity > 0 ? light / out.Intensity : vec3(0);
	out.Density = glm::mix(from.Density, to.Density, share);
	out.StartDistance = glm::mix(from.StartDistance, to.StartDistance, share);
	out.Height = glm::mix(from.Height, to.Height, share);
	out.HeightFalloff = glm::mix(from.HeightFalloff, to.HeightFalloff, share);
	out.MaxOpacity = glm::mix(from.MaxOpacity, to.MaxOpacity, share);
	out.SkyAffect = glm::mix(from.SkyAffect, to.SkyAffect, share);
	return out;
}

Fog WithoutDensity(Fog fog)
{
	fog.Density = 0;
	return fog;
}

void SetFog(Shaders::FrameConstants& frame, const Fog& fog)
{
	frame.FogLight = fog.Color * fog.Intensity;
	frame.FogDensity = fog.Density;
	frame.FogStart = fog.StartDistance;
	frame.FogHeight = fog.Height;
	frame.FogFalloff = fog.HeightFalloff;
	frame.FogMost = fog.MaxOpacity;
	frame.FogOnSky = fog.SkyAffect;
}

} // namespace Engine
