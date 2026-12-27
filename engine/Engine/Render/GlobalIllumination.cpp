#include "Engine/Render/GlobalIllumination.h"

namespace Engine
{

void Describe(EnumBuilder<LightBounce>& type)
{
	type.Name("LightBounce").Value("RealTime", LightBounce::RealTime, "", "Live").Value("Baked", LightBounce::Baked);
}

void Describe(StructBuilder<GlobalIllumination>& type)
{
	type.Name("GlobalIllumination")
		.Note("Light that bounces off walls and floors, in a box around the entity. Inside the box it replaces the "
			  "light of the sky, which then only reaches places that it has a way to");
	type.Field("Mode", &GlobalIllumination::Mode,
		{.Note = "RealTime: follows everything that moves, on graphics cards with ray tracing; other cards use Baked. "
				 "Baked: does not change"});
	type.Field("Size", &GlobalIllumination::Size,
		{.Note = "The size of the box. It should include the surrounding walls",
			.Unit = "m",
			.Min = 0.01,
			.Max = 100000});
	type.Field("Spacing", &GlobalIllumination::Spacing,
		{.Note = "The distance between two light probes. Walls thinner than a fifth of it let light through. A box has "
				 "at most 16384 probes, which are placed further apart if necessary",
			.Unit = "m",
			.Min = 0.05,
			.Max = 1000});
	type.Field("Intensity", &GlobalIllumination::Intensity,
		{.Note = "The strength of the bounced light. Only 1 is realistic", .Min = 0, .Max = 100});
	type.Field("Fade", &GlobalIllumination::Fade,
		{.Note = "The distance from its four sides, but not its top and bottom, over which the light blends into that "
				 "outside. For a box that ends on open ground, where its edge would be visible. 0 if it ends at walls",
			.Unit = "m",
			.Min = 0,
			.Max = 100000});
	type.Field(
		"Baked", &GlobalIllumination::Baked, {.Note = "Created by GlobalIllumination.Bake", .AssetKind = "BakedLight"});
}

} // namespace Engine
