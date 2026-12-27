#include "Engine/Render/GlobalIllumination.h"

namespace Engine
{

void Describe(EnumBuilder<LightBounce>& type)
{
	type.Name("LightBounce").Value("Live", LightBounce::Live).Value("Baked", LightBounce::Baked);
}

void Describe(StructBuilder<GlobalIllumination>& type)
{
	type.Name("GlobalIllumination")
		.Note("Light that bounces off walls and floors, in a box around the entity. There it takes the place of the "
			  "light of the sky, which then only comes in where there is a way for it");
	type.Field("Mode", &GlobalIllumination::Mode,
		{.Note = "Live: follows everything that moves, on graphics cards that can trace rays; on others what is Baked "
				 "is used. Baked: stays as it was baked"});
	type.Field("Size", &GlobalIllumination::Size,
		{.Note = "Of the box. It should take in the walls around", .Unit = "m", .Min = 0.01, .Max = 100000});
	type.Field("Spacing", &GlobalIllumination::Spacing,
		{.Note =
				"Between two places where light is measured. Walls thinner than a fifth of it let light through. A box "
				"has at most 16384 such places, and they stand farther apart if it takes that",
			.Unit = "m",
			.Min = 0.05,
			.Max = 1000});
	type.Field("Intensity", &GlobalIllumination::Intensity,
		{.Note = "Of light that has bounced. Only 1 is as bright as in reality", .Min = 0, .Max = 100});
	type.Field("Fade", &GlobalIllumination::Fade,
		{.Note = "So far inside of its four sides, but not of its top and bottom, the light begins to pass into that "
				 "outside. For a box that ends on open ground, where one would see its edge. 0 where it ends at walls",
			.Unit = "m",
			.Min = 0,
			.Max = 100000});
	type.Field(
		"Baked", &GlobalIllumination::Baked, {.Note = "GlobalIllumination.Bake makes it", .AssetKind = "BakedLight"});
}

} // namespace Engine
