#pragma once
// Which parts a character has when physics moves its bones, how large they are and how far they bend, without Jolt.
// Measured here for physics, for the lines that show it and for Ragdoll.Read, so that they cannot differ.
//
// All of it comes from the skeleton and from what the meshes show: a joint is a part of its own when enough of the
// character follows it. docs/RAGDOLLS.md tells how.
#include "Engine/Animation/Skeleton.h"
#include "Engine/Assets/Asset.h"
#include "Engine/Physics/PhysicsComponents.h"
#include "Engine/Physics/RagdollValues.h"
#include "Engine/World/World.h"

#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

namespace Engine
{

RagdollPlace PlaceByName(std::string_view joint);

struct RagdollPart
{
	int Joint = 0;   // In the skeleton.
	int Parent = -1; // In RagdollShape::Parts, where it comes before this one. Only the first has none.
	RagdollPlace Place = RagdollPlace::Other;
	Collider Solid;  // A Box or a Capsule, whose own Center is 0.
	Placement At;    // Of that, seen from the joint as it rests, turned like it but without its scale.
	float Share = 0; // Of the weight of the whole. All of them add up to 1.

	// How it bends around its joint. It twists around the Axis, and the Axis itself swings away from where the parent
	// has it: towards the Side by up to Swing, and at a right angle to that by up to Aside. In radians. A knee is one
	// that hardly swings: its Axis goes from side to side.
	struct Frame
	{
		vec3 Axis{0.0f, 1.0f, 0.0f};
		vec3 Side{1.0f, 0.0f, 0.0f};
	};
	Frame Own;      // Seen from its joint.
	Frame OfParent; // Seen from the parent's. In the middle of what it can do the two are the same.
	float Swing = 0;
	float Aside = 0;
	float Twist = 0; // To each side.
	bool IsHinge = false;

	vec3 Bone{0.0f, 1.0f, 0.0f};             // Where it points, seen from its joint.
	quat FromParent{1.0f, 0.0f, 0.0f, 0.0f}; // Its joint, seen from the parent's, when nothing moves the skeleton.
};
// How the axes of a joint are turned: X is what it twists around, Z the side.
quat TurnOf(const RagdollPart::Frame& frame);
RagdollPart::Frame FrameOf(const quat& turn);
RagdollPartValues ValuesOf(const RagdollPart& part);

struct RagdollShape
{
	std::shared_ptr<const Skeleton> Bones;
	std::vector<RagdollPart> Parts; // Never empty.
	std::vector<int> PartOf;        // Which part takes a joint of the skeleton along.

	std::vector<RagdollPartValues> Found; // Of each part: what it would be if only the others were changed.
	std::vector<bool> IsFound;            // Of each joint: whether it would be a part,
	std::vector<bool> CanBePart;          // and whether anything follows it, so that it could be one.

	int Find(std::string_view joint) const; // In Parts. -1: it is none.
};
// Of each joint, when nothing moves the skeleton.
std::vector<mat4> RestOf(const Skeleton& skeleton);

// Where the vertices of a mesh are when nothing moves the skeleton, by the joint that each follows the most. Of a joint
// with many there are only some.
using JointPoints = std::vector<std::vector<vec3>>;
JointPoints PointsOf(const Mesh& mesh, const Skeleton& skeleton);

// `isThere`: whether anything of a joint is to be seen. The message says what is wrong: "its meshes ...".
// What of `changes` has no meaning, like a joint that the skeleton does not have, does nothing.
Result<RagdollShape> MeasureRagdoll(std::shared_ptr<const Skeleton> skeleton,
	std::span<const std::shared_ptr<const JointPoints>> meshes, const std::vector<bool>& isThere,
	std::span<const RagdollChange> changes = {});

// Of the entity with the Ragdoll. `places`: of its joints now, seen from that entity: what hangs on one that is scaled
// to nothing, like a weapon that is put away, is no part of it. Without them all is there. `parts`: in place of those
// that its Ragdoll has.
Result<std::shared_ptr<const RagdollShape>> FindRagdoll(const World& world, AssetView& assets, Entity entity,
	std::span<const mat4> places = {}, const std::vector<RagdollChange>* parts = nullptr);

// The same for what is sent through its HitLayer: without the meshes of what it holds in its hands, which are those
// that only follow joints below a hand. Whoever shoots at a rifle does not hit the one who has it.
Result<std::shared_ptr<const RagdollShape>> FindHitParts(
	const World& world, AssetView& assets, Entity entity, std::span<const mat4> places = {});
bool IsOnlyHeld(const JointPoints& mesh, const Skeleton& skeleton);

// Whether a figure can fall that stands like this in the world, and how much larger it is there.
Result<float> RagdollScale(const mat4& worldFromModel);

// What was found out about figures, for as long as the assets stay as they are. A game has many of the same kind, and
// none of them may wait for this when it falls.
class RagdollShapes
{
public:
	static constexpr const char* s_KeptName = "RagdollShapes"; // AssetView::Kept
	using Found = Result<std::shared_ptr<const RagdollShape>>;

	explicit RagdollShapes(AssetView& assets)
		: m_Assets(assets)
	{
	}
	Found Get(AssetId skeleton, std::span<const AssetId> meshes, std::vector<bool> isThere, bool isEmptyHanded,
		std::span<const RagdollChange> changes);

private:
	std::shared_ptr<const JointPoints> PointsOf(AssetId mesh, AssetId skeleton); // Null: it follows no joints.

	AssetView& m_Assets;
	uint64_t m_Revision = 0;
	std::unordered_map<std::string, std::shared_ptr<const JointPoints>> m_Points;
	std::unordered_map<std::string, Found> m_Shapes;
};

} // namespace Engine
