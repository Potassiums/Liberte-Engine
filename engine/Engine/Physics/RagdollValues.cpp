#include "Engine/Physics/RagdollValues.h"

namespace Engine
{

void Describe(EnumBuilder<RagdollPlace>& type)
{
	type.Name("RagdollPlace");
	type.Value("Other", RagdollPlace::Other, "Its name does not say what it is. It bends a little in all directions");
	type.Value("Hips", RagdollPlace::Hips).Value("Spine", RagdollPlace::Spine).Value("Neck", RagdollPlace::Neck);
	type.Value("Head", RagdollPlace::Head).Value("Collar", RagdollPlace::Collar);
	type.Value("UpperArm", RagdollPlace::UpperArm).Value("Forearm", RagdollPlace::Forearm);
	type.Value("Hand", RagdollPlace::Hand).Value("Thigh", RagdollPlace::Thigh).Value("Shin", RagdollPlace::Shin);
	type.Value("Foot", RagdollPlace::Foot);
}

void Describe(EnumBuilder<RagdollPartShape>& type)
{
	type.Name("RagdollPartShape");
	type.Value("Capsule", RagdollPartShape::Capsule, "Rounded at both ends. Its size is given by Radius and Height");
	type.Value("Box", RagdollPartShape::Box, "Its size is given by Size");
}

void Describe(StructBuilder<RagdollPartValues>& type)
{
	using Values = RagdollPartValues;
	type.Name("RagdollPartValues");
	type.Field("IsPart", &Values::IsPart,
		{.Note = "It moves by itself. Off: it moves with its parent part, as fingers do with a hand"});
	type.Field("Place", &Values::Place,
		{.Note = "Which part of the body it is, which determines how it bends. Set it first if the name of its joint "
				 "does not tell",
			.GoesWith = "IsPart: true"});
	type.Field("Shape", &Values::Shape, {.GoesWith = "IsPart: true"});
	type.Field(
		"Radius", &Values::Radius, {.Unit = "m", .Min = 1e-3, .Max = 1e3, .GoesWith = "IsPart: true; Shape: Capsule"});
	type.Field("Height", &Values::Height,
		{.Note = "Including both rounded ends",
			.Unit = "m",
			.Min = 1e-3,
			.Max = 1e3,
			.GoesWith = "IsPart: true; Shape: Capsule"});
	type.Field("Size", &Values::Size, {.Unit = "m", .Min = 1e-3, .Max = 1e3, .GoesWith = "IsPart: true; Shape: Box"});
	type.Field("Position", &Values::Position,
		{.Note = "The position of its center, relative to its joint",
			.Unit = "m",
			.Min = -1e3,
			.Max = 1e3,
			.GoesWith = "IsPart: true"});
	type.Field("Rotation", &Values::Rotation,
		{.Note = "The rotation of its shape, relative to its joint. The length of a capsule is along its Y",
			.GoesWith = "IsPart: true"});
	type.Field("Share", &Values::Share,
		{.Note = "Its share of the total Mass. The other parts divide the rest",
			.Unit = "%",
			.Min = 0.1,
			.Max = 100,
			.GoesWith = "IsPart: true"});
	type.Field("Towards", &Values::Towards,
		{.Note = "The center of the range of its joint, relative to the joint of its parent part. X is where its bone "
				 "points then, or the axis that a knee rotates around; Z is the side of the Swing",
			.GoesWith = "IsPart: true"});
	type.Field("Swing", &Values::Swing,
		{.Note = "How far its bone can move from there to that side, and to the opposite one",
			.Unit = "degrees",
			.Min = 0,
			.Max = 180,
			.GoesWith = "IsPart: true"});
	type.Field("Aside", &Values::Aside,
		{.Note = "The same at a right angle to it",
			.Unit = "degrees",
			.Min = 0,
			.Max = 180,
			.GoesWith = "IsPart: true"});
	type.Field("Twist", &Values::Twist,
		{.Note = "How far it rotates around its bone in each direction. For a knee or an elbow: how far it bends",
			.Unit = "degrees",
			.Min = 0,
			.Max = 180,
			.GoesWith = "IsPart: true"});
}

} // namespace Engine
