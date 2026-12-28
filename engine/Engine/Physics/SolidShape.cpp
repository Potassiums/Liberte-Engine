#include "Engine/Physics/SolidShape.h"

#include <algorithm>
#include <format>
#include <limits>

namespace Engine
{

namespace
{

// With the entity in its middle no place is farther away than 16 km. Beyond that they are told to 2 mm, which is too
// coarse for nothing to catch where blocks meet.
constexpr float s_WidestGround = 32768;

Result<void> Check(const SolidShape& shape, float smallest)
{
	if (!IsSound(shape.Position) || !IsSound(shape.Half) || !IsSound(vec3(shape.Radius, shape.Straight, 0)) ||
		!std::ranges::all_of(shape.Points, [](vec2 point) { return IsSound(vec3(point, 0)); }))
		return Error{"the size or position of its Collider is not valid"};
	if (smallest >= s_SmallestSolid)
		return {};
	return Error{std::format("its Collider is too small to be solid: {:.4g} m", smallest)};
}

Result<SolidShape> MeasureMeshes(const Collider& collider, const mat4& place, bool isFlat, const ShownMeshes& meshes)
{
	Result<std::vector<PlacedMesh>> made =
		meshes.Kept.Make({collider.Shape, meshes.IsLight, place, isFlat, meshes.Stand}, meshes.Sources);
	if (!made)
		return made.GetError();
	const Placement placement = FromMatrix(place);
	SolidShape out;
	out.Shape = collider.Shape;
	out.Position = placement.Position;
	out.Rotation = placement.Rotation;
	out.Meshes = made.Take();
	float smallest = 0;
	if (isFlat)
	{
		out.Position = out.Meshes[0].Position;
		out.Rotation = out.Meshes[0].Rotation;
		out.Half = out.Meshes[0].Solid->Box.HalfSize();
		out.Half.z = std::max(out.Half.x, out.Half.y);
		smallest = std::min(out.Half.x, out.Half.y);
		if (collider.Shape == ColliderShape::Convex)
		{
			out.Shape = ColliderShape::Polygon;
			out.Points = out.Meshes[0].Solid->Outline;
			out.Meshes.clear();
		}
		else
			smallest = std::max(out.Half.x, out.Half.y); // One can stand on a line.
	}
	else
	{
		const mat4 toMiddle = glm::inverse(ToMatrix({.Position = out.Position, .Rotation = out.Rotation}));
		Bounds box;
		for (const PlacedMesh& mesh : out.Meshes)
			box.Add(Transformed(mesh.Solid->Box, toMiddle * ToMatrix({mesh.Position, mesh.Rotation, mesh.Scale})));
		out.Half = glm::max(glm::abs(box.Min), glm::abs(box.Max));
		smallest = collider.Shape == ColliderShape::Convex ? out.Meshes[0].Solid->Thickness(out.Meshes[0].Scale) / 2
														   : std::max({out.Half.x, out.Half.y, out.Half.z});
	}
	if (const Result<void> good = Check(out, smallest); !good)
		return good.GetError();
	return out;
}

} // namespace

Result<SolidShape> Measure(const Collider& collider, const mat4& place, bool isFlat, const ShownMeshes* meshes)
{
	const Placement placement = FromMatrix(place);
	const vec3 scale = placement.Scale, size = glm::abs(scale);
	SolidShape out;
	out.Shape = collider.Shape;
	out.Position = placement.Position + placement.Rotation * (scale * collider.Center);
	out.Rotation = placement.Rotation;
	if (isFlat)
		out.Position.z = 0;
	// Two boxes push each other apart along the way that is the shortest. In a flat scene that must never be out of the
	// plane, so everything is at least as deep as it is wide.
	const auto depthOf = [&](vec2 half) { return isFlat ? std::max(half.x, half.y) : collider.Size.z * size.z / 2; };

	float smallest = 0;
	switch (collider.Shape)
	{
	case ColliderShape::Box:
		out.Half = collider.Size * size / 2.0f;
		out.Half.z = depthOf(vec2(out.Half));
		smallest = std::min({out.Half.x, out.Half.y, out.Half.z});
		break;
	case ColliderShape::Sphere:
	case ColliderShape::Capsule:
	{
		const bool isSphere = collider.Shape == ColliderShape::Sphere;
		const float across = isFlat ? size.x : std::max(size.x, size.z);
		out.Radius = collider.Radius * (isSphere ? std::max(across, size.y) : across);
		out.Straight = isSphere ? 0 : collider.Height * size.y / 2 - out.Radius;
		if (!(out.Straight >= s_SmallestSolid))
		{
			out.Shape = ColliderShape::Sphere;
			out.Straight = 0;
		}
		smallest = out.Radius;
		break;
	}
	case ColliderShape::Polygon:
	{
		vec2 low(std::numeric_limits<float>::max()), high(std::numeric_limits<float>::lowest());
		for (const vec2& point : collider.Points)
		{
			out.Points.push_back(point * vec2(scale));
			low = glm::min(low, out.Points.back());
			high = glm::max(high, out.Points.back());
		}
		const vec2 half = (high - low) / 2.0f;
		out.Half = vec3(half, depthOf(half));
		smallest = std::min({out.Half.x, out.Half.y, out.Half.z});
		break;
	}
	case ColliderShape::Convex:
	case ColliderShape::Mesh:
		if (!meshes)
			return Error{std::format("its Collider is a {}, which cannot be used here",
				collider.Shape == ColliderShape::Convex ? "Convex" : "Mesh")};
		return MeasureMeshes(collider, place, isFlat, *meshes);
	case ColliderShape::Tiles:
		return Error{"Tiles are only for a Collider on an entity with a TileMap"};
	case ColliderShape::Terrain:
		return Error{"the shape Terrain is only for a Collider on an entity with a Terrain"};
	}
	if (const Result<void> good = Check(out, smallest); !good)
		return good.GetError();
	return out;
}

Result<Placement> MeasureGround(const Ground& ground, float spacing, const mat4& place, bool isFlat)
{
	if (isFlat)
		return Error{"its Collider is a Terrain, which cannot be used in a flat scene. Use Tiles or a Polygon"};
	const Split split = SplitPlace(place);
	if (split.IsNothing)
		return Error{"its Collider has a scale of 0"};
	if (split.IsSkewed)
		return Error{
			"its Terrain is skewed, because it is rotated below an entity whose Scale is different along X, Y and Z, "
			"so it cannot have a collider. Give that entity a uniform Scale, or move the Terrain out of it"};
	if (!(spacing >= s_SmallestSolid))
		return Error{"the Spacing of its Terrain is not valid"};
	const vec2 scale = glm::max(glm::abs(vec2(split.At.Scale.x, split.At.Scale.z)), 1.0f);
	const vec2 size = vec2(ground.Cells()) * spacing * scale;
	if (!(std::max(size.x, size.y) <= s_WidestGround))
		return Error{std::format("its Terrain is {:.6g} m wide, but a collider can be at most {:.6g} m wide. Use a "
								 "smaller Spacing, or fewer cells with Terrain.Resize",
			std::max(size.x, size.y), s_WidestGround)};
	return split.At;
}

} // namespace Engine
