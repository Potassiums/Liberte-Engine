#include "Engine/Render/GraphicsSettings.h"

namespace Engine
{

void Describe(StructBuilder<GraphicsSettings>& type)
{
	type.Name("GraphicsSettings");
	type.Field("RayTracedShadows", &GraphicsSettings::RayTracedShadows,
		{.Note = "Shadows are sharp where objects touch and get softer with distance. On graphics cards without ray "
				 "tracing they stay as they are"});
	type.Field("RayTracedReflections", &GraphicsSettings::RayTracedReflections,
		{.Note = "Smooth surfaces reflect what is around them, even what is outside the frame. On graphics cards "
				 "without "
				 "ray tracing they stay as they are"});
}

} // namespace Engine
