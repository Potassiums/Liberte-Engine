#pragma once
// Light that bounces off walls and floors, in a box. docs/GLOBAL_ILLUMINATION.md says how it is computed.
#include "Engine/Core/Id.h"
#include "Engine/Math/Math.h"
#include "Engine/Reflect/Type.h"

namespace Engine
{

enum class LightBounce : uint8_t
{
	RealTime, // It follows whatever happens, on cards that can trace rays.
	Baked,    // It stays as it was when it was baked.
};
void Describe(EnumBuilder<LightBounce>& type);

struct GlobalIllumination
{
	LightBounce Mode = LightBounce::RealTime;
	vec3 Size{10.0f, 4.0f, 10.0f};
	float Spacing = 1;
	float Intensity = 1;
	float Fade = 0;
	AssetId Baked;

	bool operator==(const GlobalIllumination&) const = default;
};
void Describe(StructBuilder<GlobalIllumination>& type);

} // namespace Engine
