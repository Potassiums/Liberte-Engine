#pragma once
// Puts one pose over another on a part of the body: legs that run while the arms hold something.
#include "Engine/Animation/Skeleton.h"

namespace Engine
{

struct MaskJoint // The joint and all below it, down to those that are named themselves.
{
	int Joint = -1; // -1: it counts for nothing.
	float Weight = 1;
};
// For each joint how much of the other pose it takes. Joints that are below none of those named take nothing of it.
std::vector<float> WeightsOf(const Skeleton& skeleton, std::span<const MaskJoint> mask);

enum class MaskTurn : uint8_t
{
	WithTheBody,  // Each joint is turned against the one above it as in the other pose.
	AsInTheOther, // It points where it does in the other pose, however the joints that carry it are turned.
};
// Changes `pose`, each joint relative to its parent as in `over`.
void LayPoseOver(const Skeleton& skeleton, std::span<Placement> pose, std::span<const Placement> over,
	std::span<const float> weights, MaskTurn turn);

} // namespace Engine
