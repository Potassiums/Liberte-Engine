#pragma once
// What a game asks of the graphics card beyond what every one can do. Where it cannot do that, all is drawn as if it
// were off.
#include "Engine/Reflect/Type.h"

namespace Engine
{

struct GraphicsSettings
{
	bool RayTracedShadows = false;
	bool RayTracedReflections = false;
	bool operator==(const GraphicsSettings&) const = default;
};
void Describe(StructBuilder<GraphicsSettings>& type);

} // namespace Engine
