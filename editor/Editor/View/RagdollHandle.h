#pragma once
// The handles of a part of a Ragdoll in the viewport: where they stand, and what the part becomes when they are pulled.
#include "Editor/View/Gizmo.h"
#include "Editor/View/RagdollFigure.h"

namespace Engine::Editor
{

struct RagdollHandle
{
	EntityId Figure;
	std::string Joint;
	bool IsBend = false; // They turn the middle of what its joint can do. Else they move, turn and scale its shape.
	RagdollPartValues Before;
	Placement Stand; // Of its joint, and if IsBend that of the part above, seen from which it bends.
	vec3 At{0.0f};   // Where they stand.

	// None: the joint is no part, or it is the first one, which bends nowhere.
	static std::optional<RagdollHandle> Of(const World& world, AssetView& assets, AnimationPlayer& animations,
		EntityId figure, const std::string& joint, bool isBend);

	GizmoThing Thing() const; // To be pulled.
	// For Ragdoll.SetPart. `place` and `change`: what the tool made of the Thing.
	Json Pulled(GizmoTool tool, const Placement& place, const GizmoChange& change) const;
};

} // namespace Engine::Editor
