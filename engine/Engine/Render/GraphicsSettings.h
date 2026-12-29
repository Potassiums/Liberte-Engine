#pragma once
// What a game asks of the graphics card: what is not for every one of them. Where a card cannot trace rays, all is
// drawn as if that were off.
#include "Engine/Reflect/Type.h"

namespace Engine
{

enum class CloudQuality
{
	High,
	Low,
};
void Describe(EnumBuilder<CloudQuality>& type);

struct GraphicsSettings
{
	bool RayTracedShadows = false;
	bool RayTracedReflections = false;
	Engine::CloudQuality CloudQuality = Engine::CloudQuality::High;

	bool WantRays() const { return RayTracedShadows || RayTracedReflections; }
	bool operator==(const GraphicsSettings&) const = default;
};
void Describe(StructBuilder<GraphicsSettings>& type);

} // namespace Engine
