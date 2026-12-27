#include "Engine/Animation/JointMask.h"

namespace Engine
{

std::vector<float> WeightsOf(const Skeleton& skeleton, std::span<const MaskJoint> mask)
{
	std::vector<float> weights(skeleton.Joints.size(), 0.0f);
	for (size_t i = 0; i < weights.size(); i++)
	{
		if (const int parent = skeleton.Joints[i].Parent; parent >= 0) // It comes before.
			weights[i] = weights[static_cast<size_t>(parent)];
		for (const MaskJoint& each : mask)
			if (each.Joint == static_cast<int>(i))
				weights[i] = each.Weight;
	}
	return weights;
}

void LayPoseOver(const Skeleton& skeleton, std::span<Placement> pose, std::span<const Placement> over,
	std::span<const float> weights, MaskTurn turn)
{
	struct Turned // In the model.
	{
		quat Below, Over, Made;
	};
	const bool isFree = turn == MaskTurn::AsInTheOther;
	std::vector<Turned> turned(isFree ? pose.size() : 0);
	for (size_t i = 0; i < pose.size(); i++)
	{
		Placement& own = pose[i];
		const float weight = weights[i];
		const quat before = own.Rotation;
		if (weight > 0)
		{
			own.Position = glm::mix(own.Position, over[i].Position, weight);
			own.Scale = glm::mix(own.Scale, over[i].Scale, weight);
			if (!isFree)
				own.Rotation = glm::normalize(MixRotations(before, over[i].Rotation, weight));
		}
		if (!isFree)
			continue;
		constexpr Turned none{quat(1, 0, 0, 0), quat(1, 0, 0, 0), quat(1, 0, 0, 0)};
		const int parent = skeleton.Joints[i].Parent;
		const Turned& above = parent < 0 ? none : turned[static_cast<size_t>(parent)];
		Turned& now = turned[i];
		now.Below = above.Below * before;
		now.Over = above.Over * over[i].Rotation;
		if (weight > 0)
			own.Rotation = glm::normalize(glm::inverse(above.Made) * MixRotations(now.Below, now.Over, weight));
		now.Made = above.Made * own.Rotation;
	}
}

} // namespace Engine
