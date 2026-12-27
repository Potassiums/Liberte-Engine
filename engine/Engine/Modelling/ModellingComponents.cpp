#include "Engine/Modelling/ModellingComponents.h"

#include "Engine/World/ComponentRegistry.h"

#include <algorithm>
#include <format>

namespace Engine
{

void Describe(StructBuilder<dvec2>& type)
{
	type.Name("FlatPoint").Row();
	type.Field("X", &dvec2::x, {.Unit = "m", .IsRequired = true});
	type.Field("Y", &dvec2::y, {.Unit = "m", .IsRequired = true});
}

void Describe(StructBuilder<dvec3>& type)
{
	type.Name("Point").Row();
	type.Field("X", &dvec3::x, {.Unit = "m", .IsRequired = true});
	type.Field("Y", &dvec3::y, {.Unit = "m", .IsRequired = true});
	type.Field("Z", &dvec3::z, {.Unit = "m", .IsRequired = true});
}

void Describe(StructBuilder<EditTriangle>& type)
{
	type.Name("EditTriangle").Row();
	type.Field("A", &EditTriangle::At, 0,
		{.Note = "The indices of its corners in Points, from 0, counter-clockwise seen from outside",
			.IsRequired = true});
	type.Field("B", &EditTriangle::At, 1, {.IsRequired = true});
	type.Field("C", &EditTriangle::At, 2, {.IsRequired = true});
	type.Field("UvA", &EditTriangle::Uv, 0, {.Note = "The texture coordinates. 0, 0 is the top left corner"});
	type.Field("UvB", &EditTriangle::Uv, 1);
	type.Field("UvC", &EditTriangle::Uv, 2);
	type.Field(
		"Group", &EditTriangle::Group, {.Note = "Triangles with the same number belong to one face", .Max = 0xffffff});
	type.Field("Smooth", &EditTriangle::Smooth,
		{.Note = "The smoothing group. 0: flat. Neighbouring triangles with the same number are shaded as one smooth "
				 "surface",
			.Max = 0xffffff});
	type.Field("Material", &EditTriangle::Material,
		{.Note = "The index in the Materials of the MeshRenderer, from 0", .Max = EditMesh::MostMaterials - 1});
}

void Describe(StructBuilder<EditMesh>& type)
{
	type.Name("EditMesh");
	type.Field("Points", &EditMesh::Points);
	type.Field("Triangles", &EditMesh::Triangles);
	type.Check(
		[](const EditMesh& mesh) -> Result<void>
		{
			for (size_t i = 0; i < mesh.Triangles.size(); i++)
				for (const uint32_t point : mesh.Triangles[i].At)
					if (point >= mesh.Points.size())
						return Error{
							std::format("Triangles[{}] uses the point {}, but there are only {}, numbered from 0", i,
								point, mesh.Points.size())};
			return {};
		});
}

void Describe(StructBuilder<SplineKnot>& type)
{
	type.Name("SplineKnot");
	type.Field("At", &SplineKnot::At, {.IsRequired = true});
	type.Field("In", &SplineKnot::In,
		{.Note = "The handle towards the previous knot, relative to the knot. 0, 0, 0: the line is straight there"});
	type.Field("Out", &SplineKnot::Out, {.Note = "The handle towards the next knot, relative to the knot"});
	type.Field("Corner", &SplineKnot::Corner,
		{.Note = "The line can have a corner here, even when the handles are recalculated to smooth it"});
}

void Describe(StructBuilder<Spline>& type)
{
	type.Name("Spline");
	type.Field("Knots", &Spline::Knots);
	type.Field("IsClosed", &Spline::IsClosed, {.Note = "Connects the last knot to the first"});
}

void Describe(StructBuilder<EditableMesh>& type)
{
	type.Name("EditableMesh")
		.Note("A mesh that was made in the editor's Modelling Mode. It is drawn by a MeshRenderer without a Mesh on "
			  "the same entity");
	type.Field(
		"Content", &EditableMesh::Content, {.Note = "Can only be changed as a whole, preferably by the Mesh commands"});
}

void Describe(StructBuilder<Splines>& type)
{
	type.Name("Splines").Note(
		"Lines through knots, only visible in the editor. Meshes can be made from them, and a game can follow them");
	type.Field("Lines", &Splines::Lines, {.IsWhole = true});
}

void AddModellingComponents(ComponentRegistry& components)
{
	const auto add = [&]<class T>()
	{
		[[maybe_unused]] const bool isAdded = components.Add<T>().IsOk();
		assert(isAdded);
	};
	add.operator()<EditableMesh>();
	add.operator()<Splines>();
}

} // namespace Engine
