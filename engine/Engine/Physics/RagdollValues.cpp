#include "Engine/Physics/RagdollValues.h"

namespace Engine
{

void Describe(EnumBuilder<RagdollPlace>& type)
{
	type.Name("RagdollPlace");
	type.Value("Other", RagdollPlace::Other, "Its name says nothing. It bends a little to all sides");
	type.Value("Hips", RagdollPlace::Hips).Value("Spine", RagdollPlace::Spine).Value("Neck", RagdollPlace::Neck);
	type.Value("Head", RagdollPlace::Head).Value("Collar", RagdollPlace::Collar);
	type.Value("UpperArm", RagdollPlace::UpperArm).Value("Forearm", RagdollPlace::Forearm);
	type.Value("Hand", RagdollPlace::Hand).Value("Thigh", RagdollPlace::Thigh).Value("Shin", RagdollPlace::Shin);
	type.Value("Foot", RagdollPlace::Foot);
}

void Describe(EnumBuilder<RagdollPartShape>& type)
{
	type.Name("RagdollPartShape");
	type.Value("Capsule", RagdollPartShape::Capsule, "Round at both ends: of the Radius and the Height");
	type.Value("Box", RagdollPartShape::Box, "As large as Size");
}

void Describe(StructBuilder<RagdollPartValues>& type)
{
	using Values = RagdollPartValues;
	type.Name("RagdollPartValues");
	type.Field("IsPart", &Values::IsPart,
		{.Note = "It moves by itself. Off: it goes along with the part above it, as fingers do with a hand"});
	type.Field("Place", &Values::Place,
		{.Note = "What it is to the body, which says how it bends. Set it first if the name of its joint does not tell",
			.GoesWith = "IsPart: true"});
	type.Field("Shape", &Values::Shape, {.GoesWith = "IsPart: true"});
	type.Field(
		"Radius", &Values::Radius, {.Unit = "m", .Min = 1e-3, .Max = 1e3, .GoesWith = "IsPart: true; Shape: Capsule"});
	type.Field("Height", &Values::Height,
		{.Note = "With both round ends",
			.Unit = "m",
			.Min = 1e-3,
			.Max = 1e3,
			.GoesWith = "IsPart: true; Shape: Capsule"});
	type.Field("Size", &Values::Size, {.Unit = "m", .Min = 1e-3, .Max = 1e3, .GoesWith = "IsPart: true; Shape: Box"});
	type.Field("Position", &Values::Position,
		{.Note = "Of its middle, seen from its joint",
			.Unit = "m",
			.Min = -1e3,
			.Max = 1e3,
			.GoesWith = "IsPart: true"});
	type.Field("Rotation", &Values::Rotation,
		{.Note = "Of its shape, seen from its joint. A capsule is long along its Y", .GoesWith = "IsPart: true"});
	type.Field("Share", &Values::Share,
		{.Note = "Of the Mass of the whole. The other parts share what is left",
			.Unit = "%",
			.Min = 0.1,
			.Max = 100,
			.GoesWith = "IsPart: true"});
	type.Field("Towards", &Values::Towards,
		{.Note = "The middle of all that its joint can do, seen from the joint of the part above it. X is where its "
				 "bone points then, or what a knee turns around; Z is the side of the Swing",
			.GoesWith = "IsPart: true"});
	type.Field("Swing", &Values::Swing,
		{.Note = "How far its bone can go from there to that side, and back",
			.Unit = "degrees",
			.Min = 0,
			.Max = 180,
			.GoesWith = "IsPart: true"});
	type.Field("Aside", &Values::Aside,
		{.Note = "The same at a right angle to that",
			.Unit = "degrees",
			.Min = 0,
			.Max = 180,
			.GoesWith = "IsPart: true"});
	type.Field("Twist", &Values::Twist,
		{.Note = "How far it turns around its bone to each side. Of a knee or an elbow: how far it bends",
			.Unit = "degrees",
			.Min = 0,
			.Max = 180,
			.GoesWith = "IsPart: true"});
}

} // namespace Engine
