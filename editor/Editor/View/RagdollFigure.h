#pragma once
// A character with the parts that it falls as, where they are now. What the viewport draws of them, what a click meets
// and what Ragdoll.Read tells comes from here.
#include "Engine/Animation/AnimationPlayer.h"
#include "Engine/Math/TriangleTree.h"
#include "Engine/Physics/RagdollShape.h"

namespace Engine::Editor
{

struct RagdollFigure
{
	std::shared_ptr<const RagdollShape> Shape;
	std::vector<Placement> Stands; // Of the joint of each part, with the scale of the whole.

	const std::string& NameOf(size_t part) const;
	Placement PlaceOf(size_t part) const; // Of what is solid of it.
};
// `parts`: in place of those that its Ragdoll has. The message says why it cannot fall: "it has no Animator".
Result<RagdollFigure> FindRagdollFigure(const World& world, AssetView& assets, AnimationPlayer& animations,
	Entity entity, const std::vector<RagdollChange>* parts = nullptr);

struct PartHit
{
	size_t Part = 0;
	float Distance = 0; // In lengths of the ray's Direction.
};
// The first one that the ray enters.
std::optional<PartHit> PartAt(const RagdollFigure& figure, const Ray& ray);

} // namespace Engine::Editor
