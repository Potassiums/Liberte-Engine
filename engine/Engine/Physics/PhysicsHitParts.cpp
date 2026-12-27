#include "Engine/Physics/PhysicsHitParts.h"

#include "Engine/Physics/PhysicsShapes.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <cmath>

namespace Engine
{

bool PhysicsHitParts::Stance::IsNear(const vec3& from, const vec3& way, float radius) const
{
	const float length = glm::dot(way, way);
	const float share = length > 0 ? std::clamp(glm::dot(Middle - from, way) / length, 0.0f, 1.0f) : 0;
	return glm::distance(Middle, from + way * share) <= Radius + radius;
}

const PhysicsHitParts::Stance* PhysicsHitParts::Get(Entity figure)
{
	Kept& kept = m_Kept[figure];
	const mat4 place = WorldMatrix(m_World, figure);
	if (!kept.IsPlaced || kept.Place != place) // The pellets of one shot all ask for the same.
	{
		kept.IsPlaced = true;
		kept.Place = place;
		kept.Now = {};
		Put(figure, kept);
	}
	return kept.Now.Parts.empty() ? nullptr : &kept.Now;
}

void PhysicsHitParts::Put(Entity figure, Kept& kept)
{
	const Animator* animator = m_World.TryGet<Animator>(figure);
	const Result<float> scale = RagdollScale(kept.Place);
	if (!animator || !scale)
		return;
	std::vector<mat4> joints;
	m_Player.PlaceJoints(*animator, joints, kept.Place);
	const Result<std::shared_ptr<const RagdollShape>> shape = FindHitParts(m_World, m_Assets, figure, joints);
	m_Assets.CloseFiles();
	if (!shape || joints.size() != (*shape)->Bones->Joints.size())
		return;
	// The scale of what turns is never twice quite the same.
	if (kept.Shape != *shape || std::abs(kept.Scale - *scale) > 1e-3f * *scale)
	{
		kept.Shape = *shape;
		kept.Scale = *scale;
		kept.Solids.clear();
		for (const RagdollPart& part : kept.Shape->Parts)
		{
			const mat4 inside = glm::scale(mat4(1), vec3(kept.Scale)) * ToMatrix(part.At);
			const Result<PlacedShape> made = MakeShape(part.Solid, {.Place = inside});
			kept.Solids.push_back(made ? Join(std::span(&*made, 1)) : nullptr);
		}
	}

	std::vector<vec3> middles;
	std::vector<float> radii;
	for (size_t i = 0; i < kept.Solids.size(); i++)
	{
		const JPH::Shape* solid = kept.Solids[i];
		const auto joint = static_cast<size_t>(kept.Shape->Parts[i].Joint);
		const Placement at = FromMatrix(kept.Place * joints[joint]);
		const quat rotation = glm::normalize(at.Rotation);
		if (!solid || !IsSound(at.Position) || !(std::abs(glm::dot(rotation, rotation) - 1) < 0.01f))
			continue;
		const vec3 middle = at.Position + rotation * FromJolt(solid->GetCenterOfMass());
		kept.Now.Parts.push_back({&kept.Shape->Bones->Joints[joint].Name,
			JPH::TransformedShape(ToJolt(middle), ToJolt(rotation), solid, JPH::BodyID())});
		middles.push_back(middle);
		radii.push_back(solid->GetLocalBounds().GetExtent().Length());
		kept.Now.Middle += middle;
	}
	if (middles.empty())
		return;
	kept.Now.Middle /= static_cast<float>(middles.size());
	for (size_t i = 0; i < middles.size(); i++)
		kept.Now.Radius = std::max(kept.Now.Radius, glm::distance(middles[i], kept.Now.Middle) + radii[i]);
}

void PhysicsHitParts::Forget()
{
	std::erase_if(m_Kept, [&](const auto& each) { return !m_World.IsAlive(each.first); });
	for (auto& [figure, kept] : m_Kept)
		kept.IsPlaced = false;
}

} // namespace Engine
