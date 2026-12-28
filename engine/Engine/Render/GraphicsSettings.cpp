#include "Engine/Render/GraphicsSettings.h"

namespace Engine
{

void Describe(EnumBuilder<CloudQuality>& type)
{
	type.Name("CloudQuality").Value("High", CloudQuality::High);
	type.Value("Low", CloudQuality::Low);
}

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
	type.Field("CloudQuality", &GraphicsSettings::CloudQuality,
		{.Note = "How finely thick clouds are drawn. Low takes about a third of the time, and their edges are softer"});
}

} // namespace Engine
