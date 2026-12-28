#pragma once
// Fog between the camera and what it sees. Shaders/Fog.hlsli computes it for each pixel.
#include "Engine/Math/Math.h"
#include "Engine/Reflect/Type.h"

namespace Engine
{

namespace Shaders
{
struct FrameConstants;
}

struct Fog
{
	vec3 Color{0.5f, 0.55f, 0.6f};
	float Intensity = 1;
	float Density = 0.02f; // For each metre.
	float StartDistance = 0;
	float Height = 0; // Of the world.
	float HeightFalloff = 0;
	float MaxOpacity = 1;
	float SkyAffect = 1;

	bool operator==(const Fog&) const = default;
};
void Describe(StructBuilder<Fog>& type);

Fog Blend(const Fog& from, const Fog& to, float share);
// The same fog, but so thin that nothing is seen of it: what a scene without any passes into and out of.
Fog WithoutDensity(Fog fog);

void SetFog(Shaders::FrameConstants& frame, const Fog& fog);

} // namespace Engine
