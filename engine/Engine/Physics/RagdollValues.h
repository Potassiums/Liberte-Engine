#pragma once
// What can be said of a part of a Ragdoll: by whoever changes one, by what found it, and by Ragdoll.Read.
#include "Engine/Math/Math.h"
#include "Engine/Reflect/Type.h"

namespace Engine
{

// What a part is to a body, as far as the name of its joint says it. It decides how far it bends.
enum class RagdollPlace : uint8_t
{
	Other,
	Hips,
	Spine,
	Neck,
	Head,
	Collar,
	UpperArm,
	Forearm,
	Hand,
	Thigh,
	Shin,
	Foot,
};
void Describe(EnumBuilder<RagdollPlace>& type);

enum class RagdollPartShape : uint8_t
{
	Capsule,
	Box,
};
void Describe(EnumBuilder<RagdollPartShape>& type);

// All that can be set of a part, as people say it: lengths as they are without the scale of the entity, angles in
// degrees. A Ragdoll keeps of it only what is not as it was found.
struct RagdollPartValues
{
	bool IsPart = true;
	RagdollPlace Place = RagdollPlace::Other;
	RagdollPartShape Shape = RagdollPartShape::Capsule;
	float Radius = 0.05f;
	float Height = 0.2f;
	vec3 Size{0.1f};
	vec3 Position{0.0f};
	quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
	float Share = 1; // In percent.
	quat Towards{1.0f, 0.0f, 0.0f, 0.0f};
	float Swing = 0;
	float Aside = 0;
	float Twist = 0;
};
void Describe(StructBuilder<RagdollPartValues>& type);

} // namespace Engine
