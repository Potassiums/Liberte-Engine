#pragma once
// A thick cloud that somebody puts somewhere, unlike those that an Atmosphere spreads over its sky. PlacedClouds.h
// makes it for the graphics card, and docs/ATMOSPHERE.md tells how it is drawn.
#include "Engine/Math/Bounds.h"
#include "Engine/Math/Math.h"
#include "Engine/Reflect/Type.h"

#include <optional>

namespace Engine
{

enum class CloudType : uint8_t
{
	Cumulus, // A heap on a flat bottom.
	Round,
	Flat,
	Storm, // A tower that spreads out into a sheet at its top.
	Lens,
};
void Describe(EnumBuilder<CloudType>& type);

struct Cloud
{
	CloudType Type = CloudType::Cumulus;
	vec3 Size{20, 9, 20}; // Of the box that it fills.
	float Density = 1;
	float Detail = 1;
	vec3 Color{1.0f};
	int Seed = 0;

	bool operator==(const Cloud&) const = default;
};
void Describe(StructBuilder<Cloud>& type);

// Its box, which reaches from -1 to 1 on each axis, in the world.
mat4 WorldFromCloudBox(const Cloud& cloud, const mat4& worldFromLocal);
// How far along a ray one sees it, in lengths of the direction, and which way it faces there. Without its bumps, so
// only about right. None: the ray passes it, or begins in it.
struct CloudHit
{
	float Distance = 0;
	vec3 Normal{0, 1, 0};
};
std::optional<CloudHit> HitCloud(const Cloud& cloud, const mat4& worldFromLocal, vec3 from, vec3 direction);

} // namespace Engine
