#include "Editor/View/RagdollFigure.h"

#include <cmath>

namespace Engine::Editor
{

namespace
{

// Where the ray enters each of these, around the origin. Not where it only leaves them: it began inside.
std::optional<float> EnterBox(const Ray& ray, const vec3& half)
{
	float from = 0, to = std::numeric_limits<float>::infinity();
	bool isOutside = false;
	for (int axis = 0; axis < 3; axis++)
	{
		const float at = ray.From[axis], way = ray.Direction[axis];
		if (std::abs(way) < 1e-9f)
		{
			if (std::abs(at) > half[axis])
				return {};
			continue;
		}
		const float one = (-half[axis] - at) / way, other = (half[axis] - at) / way;
		isOutside |= std::min(one, other) > 0;
		from = std::max(from, std::min(one, other));
		to = std::min(to, std::max(one, other));
	}
	return isOutside && from <= to ? std::optional(from) : std::nullopt;
}

// The lesser of the two places where a t² + 2 b t + c is 0.
std::optional<float> EnterRound(float a, float b, float c)
{
	const float inside = b * b - a * c;
	if (a < 1e-12f || inside < 0)
		return {};
	const float at = (-b - std::sqrt(inside)) / a;
	return at >= 0 ? std::optional(at) : std::nullopt;
}

std::optional<float> EnterCapsule(const Ray& ray, float radius, float height)
{
	const float straight = std::max(height / 2 - radius, 0.0f);
	const vec3 &from = ray.From, &way = ray.Direction;
	std::optional<float> out = EnterRound(way.x * way.x + way.z * way.z, from.x * way.x + from.z * way.z,
		from.x * from.x + from.z * from.z - radius * radius);
	if (out && std::abs(from.y + way.y * *out) > straight)
		out.reset();
	for (const float end : {-straight, straight})
	{
		const vec3 seen = from - vec3(0, end, 0);
		const std::optional<float> at =
			EnterRound(glm::dot(way, way), glm::dot(seen, way), glm::dot(seen, seen) - radius * radius);
		if (at && (from.y + way.y * *at - end) * end >= 0 &&
			(!out || *at < *out)) // Not where it is inside the straight.
			out = at;
	}
	return out;
}

} // namespace

const std::string& RagdollFigure::NameOf(size_t part) const
{
	return Shape->Bones->Joints[static_cast<size_t>(Shape->Parts[part].Joint)].Name;
}

Placement RagdollFigure::PlaceOf(size_t part) const
{
	const Placement &stand = Stands[part], &at = Shape->Parts[part].At;
	return {.Position = stand.Position + stand.Rotation * (at.Position * stand.Scale),
		.Rotation = glm::normalize(stand.Rotation * at.Rotation),
		.Scale = stand.Scale};
}

Result<RagdollFigure> FindRagdollFigure(const World& world, AssetView& assets, AnimationPlayer& animations,
	Entity entity, const std::vector<RagdollChange>* parts)
{
	const mat4 whole = WorldMatrix(world, entity, animations);
	std::vector<mat4> places;
	if (const Animator* animator = world.TryGet<Animator>(entity))
		animations.PlaceJoints(*animator, places, whole);
	const auto shape = FindRagdoll(world, assets, entity, places, parts);
	if (!shape)
		return shape.GetError();
	const Result<float> scale = RagdollScale(whole);
	if (!scale)
		return scale.GetError();
	RagdollFigure out{.Shape = *shape};
	for (const RagdollPart& part : out.Shape->Parts)
	{
		out.Stands.push_back(FromMatrix(whole * places[static_cast<size_t>(part.Joint)]));
		out.Stands.back().Scale = vec3(*scale);
	}
	return out;
}

std::optional<PartHit> PartAt(const RagdollFigure& figure, const Ray& ray)
{
	std::optional<PartHit> out;
	for (size_t i = 0; i < figure.Shape->Parts.size(); i++)
	{
		const Collider& solid = figure.Shape->Parts[i].Solid;
		const Ray seen = Transformed(ray, glm::inverse(ToMatrix(figure.PlaceOf(i))));
		const std::optional<float> at = solid.Shape == ColliderShape::Box
											? EnterBox(seen, solid.Size / 2.0f)
											: EnterCapsule(seen, solid.Radius, solid.Height);
		if (at && (!out || *at < out->Distance))
			out = {i, *at};
	}
	return out;
}

} // namespace Engine::Editor
