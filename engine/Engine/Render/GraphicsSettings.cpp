#include "Engine/Render/GraphicsSettings.h"

namespace Engine
{

void Describe(StructBuilder<GraphicsSettings>& type)
{
	type.Name("GraphicsSettings");
	type.Field("RayTracedShadows", &GraphicsSettings::RayTracedShadows,
		{.Note = "Shadows are sharp where things touch and grow softer the farther they fall. Without a graphics card "
				 "that can trace rays they stay as they are"});
	type.Field("RayTracedReflections", &GraphicsSettings::RayTracedReflections,
		{.Note = "Smooth surfaces mirror what is around them, also what is not in the picture. Without a graphics card "
				 "that can trace rays they stay as they are"});
}

} // namespace Engine
