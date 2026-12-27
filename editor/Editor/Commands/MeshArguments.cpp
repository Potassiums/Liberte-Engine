#include "Editor/Commands/MeshArguments.h"

#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/Reflect/Value.h"

#include <format>

namespace Engine::Editor
{

namespace Modelling
{

void Describe(EnumBuilder<Form>& type)
{
	type.Name("Form").Value("Box", Form::Box).Value("Sphere", Form::Sphere).Value("Cylinder", Form::Cylinder);
	type.Value("Capsule", Form::Capsule).Value("Cone", Form::Cone).Value("Torus", Form::Torus);
	type.Value("Arrow", Form::Arrow).Value("Rectangle", Form::Rectangle).Value("Disc", Form::Disc);
	type.Value("Stairs", Form::Stairs);
}
void Describe(EnumBuilder<FaceKind>& type)
{
	type.Name("FaceKind").Value("Shape", FaceKind::Shape, "The whole mesh is one group");
	type.Value("Sides", FaceKind::Sides).Value("Quads", FaceKind::Quads);
}
void Describe(EnumBuilder<PivotKind>& type)
{
	type.Name("PivotKind").Value("Base", PivotKind::Base).Value("Middle", PivotKind::Middle);
	type.Value("Top", PivotKind::Top);
}
void Describe(EnumBuilder<PathSide>& type)
{
	type.Name("PathSide").Value("Middle", PathSide::Middle).Value("Left", PathSide::Left);
	type.Value("Right", PathSide::Right);
}
void Describe(EnumBuilder<PathCorners>& type)
{
	type.Name("PathCorners").Value("Sharp", PathCorners::Sharp).Value("Round", PathCorners::Round);
	type.Value("Cut", PathCorners::Cut);
}
void Describe(EnumBuilder<FillKind>& type)
{
	type.Name("FillKind").Value("Flat", FillKind::Flat, "Fills closed lines");
	type.Value("Tube", FillKind::Tube, "A tube around each line")
		.Value("Ribbon", FillKind::Ribbon, "A flat band along each line");
}
void Describe(EnumBuilder<Joining>& type)
{
	type.Name("Joining").Value("Unite", Joining::Unite);
	type.Value("Subtract", Joining::Subtract, "Removes the parts that are inside the other meshes");
	type.Value("Intersect", Joining::Intersect, "Keeps only the parts that are inside all meshes");
}

void Describe(StructBuilder<PathOptions>& type)
{
	type.Name("PathOptions");
	type.Field("Width", &PathOptions::Width, {.Unit = "m", .Min = 0.001, .Max = 1000});
	type.Field("Height", &PathOptions::Height, {.Note = "0: a flat ribbon", .Unit = "m", .Min = 0, .Max = 1000});
	type.Field("Side", &PathOptions::Side,
		{.Note = "The side of the drawn line that the wall is on, seen along its direction"});
	type.Field("Corners", &PathOptions::Corners);
	type.Field("Radius", &PathOptions::Radius, {.Note = "For Round and Cut corners", .Unit = "m", .Min = 0});
	type.Field("IsClosed", &PathOptions::IsClosed);
	type.Field("Rise", &PathOptions::Rise,
		{.Note = "How much higher the end is than the start: a ramp. Ignored if it is closed", .Unit = "m"});
}

void Describe(StructBuilder<RevolveOptions>& type)
{
	type.Name("RevolveOptions");
	type.Field("Degrees", &RevolveOptions::Degrees, {.Unit = "degrees", .Min = -36000, .Max = 36000});
	type.Field("Start", &RevolveOptions::Start, {.Unit = "degrees"});
	type.Field("Steps", &RevolveOptions::Steps, {.Note = "Number of segments", .Min = 1, .Max = 1000});
	type.Field(
		"Rise", &RevolveOptions::Rise, {.Note = "The rise along the axis for each full turn: a screw", .Unit = "m"});
	type.Field("Smooth", &RevolveOptions::Smooth, {.Note = "Smooth shading between the steps"});
	type.Field("Sharp", &RevolveOptions::Sharp,
		{.Note = "Corners of the outline that are sharper than this stay hard edges",
			.Unit = "degrees",
			.Min = 0,
			.Max = 180});
	type.Field("Caps", &RevolveOptions::Caps, {.Note = "Closes the ends if it is not a full turn"});
	type.Field("IsOpen", &RevolveOptions::IsOpen,
		{.Note = "Leaves the ends of an outline that does not reach the axis open, instead of connecting them to it"});
}

void Describe(StructBuilder<FillOptions>& type)
{
	type.Name("FillOptions").Field("Kind", &FillOptions::Kind);
	type.Field("Thickness", &FillOptions::Thickness, {.Note = "For Flat", .Unit = "m", .Min = 0});
	type.Field("Radius", &FillOptions::Radius,
		{.Note = "For Tube; for Ribbon it is half the width", .Unit = "m", .Min = 0.0001});
	type.Field("Sides", &FillOptions::Sides, {.Note = "For Tube", .Min = 3, .Max = 256});
	type.Field(
		"Within", &FillOptions::Within, {.Note = "How closely the mesh follows the line", .Unit = "m", .Min = 0.0001});
}

void Describe(StructBuilder<LineOptions>& type)
{
	type.Name("LineOptions");
	type.Field("Open", &LineOptions::Open, {.Note = "Edges with a face on only one side"});
	type.Field("Between", &LineOptions::Between, {.Note = "Edges between two faces"});
	type.Field("Kink", &LineOptions::Kink, {.Note = "Larger angles become corners", .Unit = "degrees", .Min = 0});
	type.Field("IsRound", &LineOptions::IsRound,
		{.Note = "True: a smooth curve through the points. False: straight segments"});
}

} // namespace Modelling

namespace MeshCommands
{

template <class T>

void DescribePlacing(StructBuilder<T>& type)
{
	type.Field("Name", static_cast<std::string T::*>(&Placing::Name), {.Note = "Empty: named after its shape"});
	type.Field("Parent", static_cast<EntityId T::*>(&Placing::Parent), {.Note = "Null: at the top level"});
	type.Field("Position", static_cast<vec3 T::*>(&Placing::Position), {.Note = "Relative to its parent", .Unit = "m"});
	type.Field("Rotation", static_cast<quat T::*>(&Placing::Rotation));
	type.Field("Material", static_cast<AssetId T::*>(&Placing::Material),
		{.Note = "Null: grey, with a grid that shows the scale", .AssetKind = "Material"});
	type.Field("Faces", static_cast<FaceKind T::*>(&Placing::Faces), {.Note = "How the faces are divided into groups"});
	type.Field("UvMetres", static_cast<float T::*>(&Placing::UvMetres),
		{.Note = "The size of the texture on the mesh", .Unit = "m", .Min = 0.001});
}

// "Box: Width 1, Depth 1 ...", for each form, so that nobody has to guess.
std::string DescribeMeasures()
{
	std::string out =
		"An object with the dimensions that differ from the default. Lengths are in metres, angles in degrees";
	const std::vector<EnumValue>& forms = TypeOf<Form>().Values;
	for (const EnumValue& form : forms)
	{
		out += std::format(". {}:", form.Name);
		std::string separator = " ";
		for (const Measure& measure : MeasuresOf(static_cast<Form>(form.Value)))
		{
			out += std::exchange(separator, ", ") + measure.Name;
			if (measure.Kind == MeasureKind::Choice)
				for (size_t i = 0; i < measure.Choices.size(); i++)
					out += std::format("{}\"{}\"", i == 0 ? " " : " or ", measure.Choices[i]);
			else if (measure.Kind == MeasureKind::Switch)
				out += measure.Standard != 0 ? " true" : " false";
			else
				out += std::format(" {}", measure.Standard);
		}
	}
	return out;
}

void Describe(StructBuilder<FormArguments>& type)
{
	static const std::string s_Measures = DescribeMeasures();
	type.Name("FormArguments");
	type.Field("Form", &FormArguments::Form, {.IsRequired = true});
	type.Field("Measures", &FormArguments::Measures, {.Note = s_Measures});
	type.Field("Pivot", &FormArguments::Pivot, {.Note = "The point of the mesh that is at its Position"});
	DescribePlacing(type);
}

constexpr const char* s_OnPlane = "Seen from above, X to the right and Y forwards, which is -Z";

void Describe(StructBuilder<ExtrudeArguments>& type)
{
	type.Name("ExtrudeArguments");
	type.Field("Points", &ExtrudeArguments::Points,
		{.Note = "The corners of an outline whose lines do not cross. " + std::string(s_OnPlane), .IsRequired = true});
	type.Field("Holes", &ExtrudeArguments::Holes, {.Note = "Outlines of holes inside it"});
	type.Field("Height", &ExtrudeArguments::Height,
		{.Note = "Negative: downwards. 0: only the surface", .Unit = "m", .Min = -1000, .Max = 1000});
	type.Field("RoundBelow", &ExtrudeArguments::RoundBelow,
		{.Note = "Corners with a smaller angle than this are shaded smoothly",
			.Unit = "degrees",
			.Min = 0,
			.Max = 180});
	DescribePlacing(type);
}

void Describe(StructBuilder<PathArguments>& type)
{
	type.Name("PathArguments");
	type.Field("Points", &PathArguments::Points, {.Note = s_OnPlane, .IsRequired = true});
	type.Field("Look", &PathArguments::Look);
	DescribePlacing(type);
}

void Describe(StructBuilder<RevolveArguments>& type)
{
	type.Name("RevolveArguments");
	type.Field("Points", &RevolveArguments::Points,
		{.Note = "The outline: X is the distance from the axis, Y the height. The axis is the entity's own Y axis"});
	type.Field("Spline", &RevolveArguments::Spline,
		{.Note = "Instead of Points: an entity with Splines, whose first line is used"});
	type.Field("IsClosed", &RevolveArguments::IsClosed, {.Note = "Connects the last point to the first"});
	type.Field("Turning", &RevolveArguments::Turning);
	DescribePlacing(type);
}

void Describe(StructBuilder<FillArguments>& type)
{
	type.Name("FillArguments");
	type.Field("Splines", &FillArguments::Splines, {.Note = "Entities with Splines", .IsRequired = true});
	type.Field("Look", &FillArguments::Look);
	DescribePlacing(type);
}

constexpr double s_FarthestCell = 100'000;

void Describe(StructBuilder<Cell>& type)
{
	type.Name("Cell").Row();
	type.Field("X", &Cell::X, {.Min = -s_FarthestCell, .Max = s_FarthestCell, .IsRequired = true});
	type.Field("Y", &Cell::Y, {.Min = -s_FarthestCell, .Max = s_FarthestCell, .IsRequired = true});
	type.Field("Z", &Cell::Z, {.Min = -s_FarthestCell, .Max = s_FarthestCell, .IsRequired = true});
}

void Describe(EnumBuilder<Towards>& type)
{
	type.Name("Towards").Value("PlusX", Towards::PlusX).Value("MinusX", Towards::MinusX);
	type.Value("PlusY", Towards::PlusY).Value("MinusY", Towards::MinusY);
	type.Value("PlusZ", Towards::PlusZ).Value("MinusZ", Towards::MinusZ);
}

void Describe(StructBuilder<Block>& type)
{
	type.Name("Block");
	type.Field("From", &Block::From, {.Note = "The cell with the lowest corner", .IsRequired = true});
	type.Field("To", &Block::To,
		{.Note = "The opposite corner, higher than From on each axis: [0, 0, 0] to [2, 1, 1] are two cells",
			.IsRequired = true});
	type.Field("IsTaken", &Block::IsTaken, {.Note = "True: removed from the mesh instead of added"});
	type.Field("Side", &Block::Side, {.Note = "The side that Corners applies to"});
	type.Field("Corners", &Block::Corners,
		{.Note = "For ramps, wedges and roofs: how many cells each corner of that Side is away from the opposite side. "
				 "The order is low low, high low, high high, low high of these two axes: Z and X for Y, X and Y for Z, "
				 "Y and Z for X. So [0, 0, 2, 2] with PlusY rises towards +X",
			.Min = 0});
}

void Describe(StructBuilder<CubesArguments>& type)
{
	type.Name("CubesArguments");
	type.Field("Entity", &CubesArguments::Entity,
		{.Note = "An entity with an EditableMesh, which is changed. Null: a new one is created, using the following "
				 "fields"});
	type.Field("Blocks", &CubesArguments::Blocks,
		{.Note = "Applied one after the other. Cells are counted from the entity's position along its own axes",
			.IsRequired = true});
	type.Field("CellSize", &CubesArguments::CellSize, {.Unit = "m", .Min = 0.001, .Max = 1000});
	DescribePlacing(type);
}

void Describe(StructBuilder<CombineArguments>& type)
{
	type.Name("CombineArguments");
	type.Field("Entity", &CombineArguments::Entity, {.Note = "The mesh that is changed", .IsRequired = true});
	type.Field("Others", &CombineArguments::Others, {.IsRequired = true});
	type.Field("How", &CombineArguments::How);
	type.Field("KeepOthers", &CombineArguments::KeepOthers, {.Note = "False: they are deleted"});
}

template <class T>

void DescribeFaces(StructBuilder<T>& type)
{
	type.Field("Entity", static_cast<EntityId T::*>(&FacesArguments::Entity), {.IsRequired = true});
	type.Field("Faces", static_cast<std::vector<uint32_t> T::*>(&FacesArguments::Faces),
		{.Note = "Their Group numbers, as returned by Mesh.Read. Empty: all"});
}

void Describe(StructBuilder<UvArguments>& type)
{
	type.Name("UvArguments");
	DescribeFaces(type);
	type.Field("UvMetres", &UvArguments::UvMetres, {.Unit = "m", .Min = 0.001, .IsRequired = true});
}

void Describe(StructBuilder<PaintArguments>& type)
{
	type.Name("PaintFacesArguments");
	DescribeFaces(type);
	type.Field("Material", &PaintArguments::Material,
		{.Note = "Null: grey, with a grid that shows the scale", .AssetKind = "Material"});
}

void Describe(StructBuilder<WriteArguments>& type)
{
	type.Name("WriteMeshArguments");
	type.Field("Entity", &WriteArguments::Entity,
		{.Note = "An entity with an EditableMesh, whose mesh and materials are replaced. Null: a new one is created"});
	type.Field("Name", &WriteArguments::Name, {.Note = "This and the next three fields are for a new entity"});
	type.Field("Parent", &WriteArguments::Parent);
	type.Field("Position", &WriteArguments::Position, {.Unit = "m"});
	type.Field("Rotation", &WriteArguments::Rotation);
	type.Field("Mesh", &WriteArguments::Mesh, {.IsRequired = true});
	type.Field("Materials", &WriteArguments::Materials,
		{.Note = "The materials that the numbers in the triangles refer to. Null: grey, with a grid that shows the "
				 "scale",
			.AssetKind = "Material"});
}

void Describe(StructBuilder<ReadArguments>& type)
{
	type.Name("ReadMeshArguments").Field("Entity", &ReadArguments::Entity, {.IsRequired = true});
}

void Describe(StructBuilder<DrawArguments>& type)
{
	type.Name("DrawSplineArguments");
	type.Field("Points", &DrawArguments::Points, {.Note = "Relative to Position"});
	type.Field("IsClosed", &DrawArguments::IsClosed);
	type.Field("IsRound", &DrawArguments::IsRound,
		{.Note = "True: a smooth curve through the points. False: straight segments"});
	type.Field("Name", &DrawArguments::Name);
	type.Field("Parent", &DrawArguments::Parent);
	type.Field("Position", &DrawArguments::Position, {.Unit = "m"});
	type.Field("Rotation", &DrawArguments::Rotation);
	type.Field(
		"Lines", &DrawArguments::Lines, {.Note = "Instead of Points: complete lines, with their curve settings"});
}

void Describe(StructBuilder<LinesArguments>& type)
{
	type.Name("LinesOfMeshArguments");
	DescribeFaces(type);
	type.Field("Look", &LinesArguments::Look);
}

} // namespace MeshCommands

} // namespace Engine::Editor
