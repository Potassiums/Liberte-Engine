#include "Engine/Physics/PhysicsRagdolls.h"

#include "Engine/Physics/SolidShape.h"

#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/CollisionDispatch.h>
#include <Jolt/Physics/Collision/GroupFilterTable.h>
#include <Jolt/Physics/Constraints/SwingTwistConstraint.h>

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine
{

namespace
{

constexpr float s_FastestPlace = 100;    // m/s. An entity that went faster was put elsewhere.
constexpr float s_FastestLimb = 15;      // m/s. No animation throws a hand any faster, except by a jump of its clips.
constexpr float s_FastestTurn = 25;      // The same in radians per second.
constexpr float s_MostKick = 8;          // m/s. A push gives a single part at most this, and the rest to all of them.
constexpr float s_SunkInAtFirst = 0.01f; // In m. What is farther inside each other when it begins passes through.
constexpr float s_Widening = 1.02f;
constexpr float s_Gravity = 9.81f; // For how much a joint has to carry.
constexpr uint32_t s_SpeedRounds = 24;
constexpr uint32_t s_PlaceRounds = 8;

struct Stand // Of a joint in the world.
{
	vec3 Position{0.0f};
	quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
};
Stand StandOf(const mat4& place)
{
	const Placement split = FromMatrix(place);
	return {split.Position, glm::normalize(split.Rotation)};
}
mat4 MatrixOf(const Stand& stand)
{
	return ToMatrix({.Position = stand.Position, .Rotation = stand.Rotation});
}

vec3 TurnBetween(const quat& from, const quat& to) // Its length is the angle.
{
	quat turn = to * glm::inverse(from);
	if (turn.w < 0)
		turn = -turn;
	const vec3 axis(turn.x, turn.y, turn.z);
	const float length = glm::length(axis);
	return length > 1e-7f ? axis * (2 * std::atan2(length, turn.w) / length) : vec3(0);
}
vec3 AtMost(const vec3& vector, float most)
{
	const float length = glm::length(vector);
	return length > most ? vector * (most / length) : vector;
}

float DistanceTo(const Collider& solid, const vec3& point) // Seen from the middle of the solid.
{
	if (solid.Shape == ColliderShape::Box)
		return glm::length(glm::max(glm::abs(point) - solid.Size / 2.0f, 0.0f));
	const float straight = solid.Height / 2 - solid.Radius;
	const vec3 nearest(0, std::clamp(point.y, -straight, straight), 0);
	return std::max(glm::distance(point, nearest) - solid.Radius, 0.0f);
}

bool AreInEachOther(const JPH::Body& a, const JPH::Body& b)
{
	JPH::CollideShapeSettings settings;
	JPH::ClosestHitCollisionCollector<JPH::CollideShapeCollector> deepest;
	JPH::CollisionDispatch::sCollideShapeVsShape(a.GetShape(), b.GetShape(), JPH::Vec3::sOne(), JPH::Vec3::sOne(),
		a.GetCenterOfMassTransform().ToMat44(), b.GetCenterOfMassTransform().ToMat44(), {}, {}, settings, deepest);
	return deepest.HadHit() && deepest.mHit.mPenetrationDepth > s_SunkInAtFirst;
}

} // namespace

void PhysicsRagdolls::Gather()
{
	std::vector<Entity> now;
	std::as_const(m_World).Each<Ragdoll>([&](Entity entity, const Ragdoll&) { now.push_back(entity); });
	std::ranges::reverse(now); // A world goes through its components from the newest to the oldest.
	std::vector<std::unique_ptr<Figure>> before = std::exchange(m_Figures, {});
	for (const Entity entity : now)
	{
		const auto old = std::ranges::find_if(
			before, [&](const std::unique_ptr<Figure>& figure) { return figure && figure->At == entity; });
		std::unique_ptr<Figure> figure = old != before.end() ? std::move(*old) : std::make_unique<Figure>();
		figure->At = entity;
		figure->HasFailed = false;
		m_Figures.push_back(std::move(figure));
	}
	for (const std::unique_ptr<Figure>& gone : before)
		if (gone)
			End(*gone);
}

void PhysicsRagdolls::Clear()
{
	for (const std::unique_ptr<Figure>& figure : m_Figures)
		End(*figure);
	m_Figures.clear();
}

Entity PhysicsRagdolls::OwnerOf(Entity entity) const
{
	for (const std::unique_ptr<Figure>& figure : m_Figures)
		if (figure->At == entity && !figure->Limbs.empty())
			return figure->Owner;
	return Entity::None;
}

uint32_t PhysicsRagdolls::CountLimbs() const
{
	size_t count = 0;
	for (const std::unique_ptr<Figure>& figure : m_Figures)
		count += figure->Limbs.size();
	return static_cast<uint32_t>(count);
}

uint32_t PhysicsRagdolls::CountAwake() const
{
	size_t count = 0;
	for (const std::unique_ptr<Figure>& figure : m_Figures)
		count += IsAwake(*figure) ? figure->Limbs.size() : 0;
	return static_cast<uint32_t>(count);
}

bool PhysicsRagdolls::IsAwake(const Figure& figure) const
{
	return std::ranges::any_of(figure.Limbs, [](const JPH::Body* limb) { return limb->IsActive(); });
}

void PhysicsRagdolls::Mend(Figure& figure, Ragdoll& ragdoll)
{
	const auto mend = [&](const char* name, float& value, float good, float least, float most)
	{
		if (value >= least && value <= most)
			return;
		m_Host.Say(
			figure.At, std::format("its {} was set to something that it cannot be, and has been put back", name));
		value = good;
	};
	mend("Mass", ragdoll.Mass, figure.Used.Mass, 1e-3f, s_Farthest);
	mend("Friction", ragdoll.Friction, figure.Used.Friction, 0, s_Farthest);
	mend("Damping", ragdoll.Damping, figure.Used.Damping, 0, s_Farthest);
	mend("Stiffness", ragdoll.Stiffness, figure.Used.Stiffness, 0, s_Farthest);
}

void PhysicsRagdolls::TakeIn(Figure& figure, const Ragdoll& ragdoll)
{
	figure.Used.Mass = ragdoll.Mass;
	figure.Used.Friction = ragdoll.Friction;
	figure.Used.Damping = ragdoll.Damping;
	figure.Used.Stiffness = ragdoll.Stiffness;
	figure.Used.Layer = ragdoll.Layer;
}

// What was changed for another skeleton does nothing, and nobody would know why.
void PhysicsRagdolls::CheckParts(const Figure& figure, const Ragdoll& ragdoll)
{
	const Animator* animator = m_World.TryGet<Animator>(figure.At);
	if (ragdoll.Parts.empty() || !animator || !animator->Skeleton)
		return;
	if (const auto skeleton = m_Assets.Load<Skeleton>(animator->Skeleton))
		for (const RagdollChange& change : ragdoll.Parts)
			if ((*skeleton)->Find(change.Joint) < 0)
				m_Host.Say(figure.At,
					std::format("its Ragdoll changes the part \"{}\", but its skeleton has no joint of that name",
						change.Joint));
}

void PhysicsRagdolls::Refresh(bool isFlat, float seconds)
{
	m_Resting.clear();
	if (m_Figures.empty() || !(seconds > 0)) // Before the first step only what stands there is asked for.
		return;
	if (m_AssetRevision != m_Assets.Revision())
	{
		m_AssetRevision = m_Assets.Revision();
		for (const std::unique_ptr<Figure>& figure : m_Figures)
			figure->IsReady = figure->HasFailed = false;
	}
	for (const std::unique_ptr<Figure>& each : m_Figures)
	{
		Figure& figure = *each;
		Ragdoll& ragdoll = *m_World.TryGet<Ragdoll>(figure.At);
		Mend(figure, ragdoll);
		const mat4 place = m_Host.PlaceOf(figure.At);
		if (!figure.IsReady && figure.Limbs.empty())
		{
			// To read a mesh takes long. Now nobody waits for it, but they would in the middle of a fight.
			if (const auto shape = FindRagdoll(m_World, m_Assets, figure.At); !shape)
				m_Host.Say(figure.At, "its Ragdoll cannot fall: " + shape.GetError().Message);
			if (!ragdoll.HitLayer.empty())
				(void)FindHitParts(m_World, m_Assets, figure.At); // The same for the first shot at it.
			CheckParts(figure, ragdoll);
			figure.IsReady = true;
		}
		if (!ragdoll.HitLayer.empty() && !m_Host.HasLayer(ragdoll.HitLayer))
			m_Host.Say(
				figure.At, std::format("the project has no CollisionLayer named \"{}\", so nothing meets its parts",
							   ragdoll.HitLayer));
		if (!ragdoll.IsOn)
		{
			End(figure);
			figure.HasFailed = false;
			ragdoll.Pushes.clear();
		}
		else if (!figure.Limbs.empty() && !m_World.Has<Animator>(figure.At))
			End(figure); // Nobody would see it.
		else if (figure.Limbs.empty() && !figure.HasFailed)
		{
			const Result<void> begun = isFlat ? Error{"nobody falls out of the plane of a flat scene"}
											  : Begin(figure, ragdoll, place, seconds);
			if (!begun)
			{
				m_Host.Say(figure.At, "its Ragdoll cannot fall: " + begun.GetError().Message);
				figure.HasFailed = true;
			}
		}
		if (!figure.Limbs.empty())
		{
			const Entity above = m_Host.SolidAbove(figure.At), owner = above == Entity::None ? figure.At : above;
			const bool hasChanged = owner != figure.Owner || ragdoll.Friction != figure.Used.Friction ||
									ragdoll.Damping != figure.Used.Damping || ragdoll.Layer != figure.Used.Layer;
			figure.Owner = owner;
			if (above != Entity::None)
				m_Resting.insert(above);
			if (ragdoll.Stiffness != figure.Used.Stiffness)
				for (size_t i = 0; i < figure.Joints.size(); i++)
					static_cast<JPH::SwingTwistConstraint&>(*figure.Joints[i])
						.SetMaxFrictionTorque(ragdoll.Stiffness * figure.Weights[i]);
			TakeIn(figure, ragdoll);
			if (hasChanged)
				for (size_t i = 0; i < figure.Limbs.size(); i++)
					m_Host.ChangeLimb(*figure.Limbs[i], LimbOf(figure, i));
			Push(figure, ragdoll);
		}
		TakeIn(figure, ragdoll);
		ragdoll.Pushes.clear();
		figure.Places[0] = figure.PlaceCount > 0 ? figure.Places[1] : place;
		figure.Places[1] = place;
		figure.PlaceCount++;
	}
}

// Where the entity would have been a step before, to be as fast as it is.
mat4 PhysicsRagdolls::WhereItCameFrom(const Figure& figure, const mat4& place, float seconds)
{
	if (figure.PlaceCount == 0)
		return place;
	// A script that moved it stops in the step in which it dies. The step before that tells how fast it was.
	const bool hasStopped = place == figure.Places[1];
	const Placement from = FromMatrix(hasStopped ? figure.Places[0] : figure.Places[1]);
	Placement now = FromMatrix(place);
	if (glm::distance(from.Position, now.Position) >= s_FastestPlace * seconds)
		return place; // It was put there.
	now.Position = from.Position;
	now.Rotation = from.Rotation;
	return ToMatrix(now); // Its size does not count: one that was hidden by its scale has not come from its own middle.
}

PhysicsRagdolls::Host::Limb PhysicsRagdolls::LimbOf(const Figure& figure, size_t part) const
{
	const RagdollPart& from = figure.Shape->Parts[part];
	Host::Limb limb{.Owner = figure.Owner, .At = figure.At, .Solid = from.Solid};
	limb.Joint = &*m_Names.find(figure.Shape->Bones->Joints[static_cast<size_t>(from.Joint)].Name);
	limb.Solid.Friction = figure.Used.Friction;
	limb.Solid.Layer = figure.Used.Layer;
	limb.Damping = figure.Used.Damping;
	limb.Mass = figure.Used.Mass * from.Share;
	limb.Place = glm::scale(mat4(1), vec3(figure.Scale)) * ToMatrix(from.At);
	return limb;
}

Result<void> PhysicsRagdolls::Begin(Figure& figure, const Ragdoll& ragdoll, const mat4& place, float seconds)
{
	const Result<float> scale = RagdollScale(place);
	if (!scale)
		return scale.GetError();
	Animator* animator = m_World.TryGet<Animator>(figure.At);
	if (!animator)
		return Error{"it has no Animator beside it, whose joints it could move"};
	// As it stands now, and as it would stand a step later: how fast each hand and foot is follows from that.
	animator->Held.clear();
	std::vector<mat4> now, next;
	m_Player.PlaceJoints(*animator, now, place);
	Result<std::shared_ptr<const RagdollShape>> shape = FindRagdoll(m_World, m_Assets, figure.At, now);
	if (!shape)
		return shape.GetError();
	Animator later = *animator;
	m_Player.Advance(later, seconds, 0);
	m_Player.PlaceJoints(later, next, place);
	m_Assets.CloseFiles();
	const mat4 before = WhereItCameFrom(figure, place, seconds);

	figure.Shape = shape.Take();
	figure.Scale = *scale;
	TakeIn(figure, ragdoll);
	figure.Owner = figure.At; // Until it is known that it falls, and who has to stand still for it.
	for (const SkeletonJoint& joint : figure.Shape->Bones->Joints)
		m_Names.insert(joint.Name);
	std::vector<mat4> partFromWorld;
	for (size_t i = 0; i < figure.Shape->Parts.size(); i++)
	{
		const auto joint = static_cast<size_t>(figure.Shape->Parts[i].Joint);
		const Stand here = StandOf(place * now[joint]);
		const Stand there = StandOf(place * next[joint]), was = StandOf(before * now[joint]);
		Host::Limb limb = LimbOf(figure, i);
		limb.Position = here.Position;
		limb.Rotation = here.Rotation;
		limb.Velocity = (here.Position - was.Position) / seconds +
						AtMost((there.Position - here.Position) / seconds, s_FastestLimb);
		limb.Turning =
			AtMost((TurnBetween(was.Rotation, here.Rotation) + TurnBetween(here.Rotation, there.Rotation)) / seconds,
				s_FastestTurn);
		JPH::Body* body = IsSound(limb.Position) && IsSound(limb.Velocity) ? m_Host.AddLimb(limb) : nullptr;
		if (!body)
		{
			End(figure);
			return Error{"there is no room for its parts, or they are nowhere where anything can be"};
		}
		figure.Limbs.push_back(body);
		figure.Masses.push_back(limb.Mass);
		partFromWorld.push_back(glm::inverse(MatrixOf(here)));
	}
	for (size_t i = 0; i < now.size(); i++)
		figure.LimbFromJoint.push_back(partFromWorld[static_cast<size_t>(figure.Shape->PartOf[i])] * place * now[i]);
	Join(figure, ragdoll);
	return {};
}

void PhysicsRagdolls::Join(Figure& figure, const Ragdoll& ragdoll)
{
	const std::vector<RagdollPart>& parts = figure.Shape->Parts;
	const auto count = static_cast<JPH::uint>(parts.size());
	JPH::Ref<JPH::GroupFilterTable> meets = new JPH::GroupFilterTable(count);
	m_Groups++;
	for (JPH::uint i = 0; i < count; i++)
	{
		figure.Limbs[i]->SetCollisionGroup(JPH::CollisionGroup(meets, m_Groups, i));
		for (JPH::uint k = 0; k < i; k++)
			if (parts[i].Parent == static_cast<int>(k) || AreInEachOther(*figure.Limbs[i], *figure.Limbs[k]))
				meets->DisableCollision(i, k);
	}

	// What hangs on each joint, and how far from it. The parts below one come after it.
	std::vector<float> weights(count, 0.0f);
	for (size_t i = count; i-- > 1;)
		for (size_t at = i; at > 0; at = static_cast<size_t>(parts[at].Parent))
			weights[at] += s_Gravity * figure.Masses[i] *
						   (figure.Limbs[i]->GetCenterOfMassPosition() - figure.Limbs[at]->GetPosition()).Length();

	JPH::PhysicsSystem& system = m_Host.SystemOfLimbs();
	for (size_t i = 1; i < count; i++)
	{
		const RagdollPart& part = parts[i];
		JPH::Body& own = *figure.Limbs[i];
		JPH::Body& parent = *figure.Limbs[static_cast<size_t>(part.Parent)];
		const quat ownTurn = FromJolt(own.GetRotation()), parentTurn = FromJolt(parent.GetRotation());

		// An animation bends limbs farther than anybody could, for a moment or because it was made that way. Such a
		// joint may be there, or it would snap back and throw the whole figure about.
		quat bent = glm::inverse(parentTurn * TurnOf(part.OfParent)) * ownTurn * TurnOf(part.Own);
		if (bent.w < 0)
			bent = -bent;
		const float twist = 2 * std::atan2(bent.x, bent.w);
		const quat swing = bent * glm::inverse(glm::angleAxis(twist, vec3(1, 0, 0)));
		float side = std::sin(part.Swing / 2), aside = std::sin(part.Aside / 2);
		if (std::hypot(swing.y / side, swing.z / aside) > 1)
		{
			const float room = std::sqrt(2.0f) * s_Widening;
			side = std::min(std::max(side, std::abs(swing.y) * room), 1.0f);
			aside = std::min(std::max(aside, std::abs(swing.z) * room), 1.0f);
		}

		JPH::SwingTwistConstraintSettings settings;
		settings.mPosition1 = settings.mPosition2 = own.GetPosition();
		settings.mTwistAxis1 = ToJolt(parentTurn * part.OfParent.Axis);
		settings.mPlaneAxis1 = ToJolt(parentTurn * part.OfParent.Side);
		settings.mTwistAxis2 = ToJolt(ownTurn * part.Own.Axis);
		settings.mPlaneAxis2 = ToJolt(ownTurn * part.Own.Side);
		settings.mPlaneHalfConeAngle = 2 * std::asin(side);
		settings.mNormalHalfConeAngle = 2 * std::asin(aside);
		settings.mTwistMinAngle = std::min(-part.Twist, twist * s_Widening);
		settings.mTwistMaxAngle = std::max(part.Twist, twist * s_Widening);
		settings.mMaxFrictionTorque = ragdoll.Stiffness * weights[i];
		settings.mNumVelocityStepsOverride = s_SpeedRounds;
		settings.mNumPositionStepsOverride = s_PlaceRounds;
		// What carries the most is put right last, so that it holds best.
		settings.mConstraintPriority = static_cast<uint32_t>(count - i);
		figure.Joints.push_back(settings.Create(parent, own));
		figure.Weights.push_back(weights[i]);
		system.AddConstraint(figure.Joints.back());
	}
}

void PhysicsRagdolls::End(Figure& figure)
{
	if (figure.Limbs.empty())
		return;
	JPH::PhysicsSystem& system = m_Host.SystemOfLimbs();
	for (const JPH::Ref<JPH::TwoBodyConstraint>& joint : figure.Joints)
		system.RemoveConstraint(joint);
	figure.Joints.clear();
	figure.Weights.clear();
	for (JPH::Body* limb : figure.Limbs)
		m_Host.RemoveLimb(*limb);
	figure.Limbs.clear();
	figure.Masses.clear();
	figure.LimbFromJoint.clear();
	figure.Owner = Entity::None;
	if (!m_World.IsAlive(figure.At))
		return;
	if (Animator* animator = m_World.TryGet<Animator>(figure.At))
		animator->Held.clear();
	if (Ragdoll* ragdoll = m_World.TryGet<Ragdoll>(figure.At))
		ragdoll->IsAsleep = false;
}

void PhysicsRagdolls::Push(Figure& figure, Ragdoll& ragdoll)
{
	JPH::BodyInterface& bodies = m_Host.SystemOfLimbs().GetBodyInterfaceNoLock();
	float mass = 0;
	for (const float each : figure.Masses)
		mass += each;
	const auto pushAll = [&](const vec3& impulse)
	{
		for (const JPH::Body* limb : figure.Limbs)
			bodies.AddLinearVelocity(limb->GetID(), ToJolt(impulse / mass));
	};
	for (const BodyPush& push : ragdoll.Pushes)
	{
		if (!IsSound(push.Amount / mass) || !IsSound(push.Point))
		{
			m_Host.Say(figure.At, "a push on it was none that anything can give, so it had no effect");
			continue;
		}
		if (!push.HasPoint)
		{
			pushAll(push.Amount);
			continue;
		}
		size_t nearest = 0;
		float least = std::numeric_limits<float>::infinity();
		for (size_t i = 0; i < figure.Limbs.size(); i++)
		{
			const RagdollPart& part = figure.Shape->Parts[i];
			const vec3 seen = glm::inverse(FromJolt(figure.Limbs[i]->GetRotation())) *
							  (push.Point - FromJolt(figure.Limbs[i]->GetPosition())) / figure.Scale;
			const float distance = DistanceTo(part.Solid, glm::inverse(part.At.Rotation) * (seen - part.At.Position));
			if (distance < least)
			{
				least = distance;
				nearest = i;
			}
		}
		// A hand that got all of what throws a man back would fly off with ten times the speed of anything around it.
		const float size = glm::length(push.Amount);
		const float share = size > 0 ? std::min(s_MostKick * figure.Masses[nearest] / size, 1.0f) : 0;
		bodies.AddImpulse(figure.Limbs[nearest]->GetID(), ToJolt(push.Amount * share), ToJolt(push.Point));
		pushAll(push.Amount * (1 - share));
	}
}

void PhysicsRagdolls::WriteBack()
{
	bool hasMoved = false;
	for (const std::unique_ptr<Figure>& each : m_Figures)
	{
		const Figure& figure = *each;
		if (figure.Limbs.empty())
			continue;
		Ragdoll& ragdoll = *m_World.TryGet<Ragdoll>(figure.At);
		Animator* animator = m_World.TryGet<Animator>(figure.At);
		const bool isAwake = IsAwake(figure);
		if (!animator || (!isAwake && ragdoll.IsAsleep && !animator->Held.empty()))
			continue;
		ragdoll.IsAsleep = !isAwake;
		hasMoved = true;
		std::vector<mat4> limbs;
		for (const JPH::Body* limb : figure.Limbs)
			limbs.push_back(MatrixOf({FromJolt(limb->GetPosition()), FromJolt(limb->GetRotation())}));
		animator->Held.resize(figure.LimbFromJoint.size());
		for (size_t i = 0; i < animator->Held.size(); i++)
			animator->Held[i] =
				MultiplyPlaces(limbs[static_cast<size_t>(figure.Shape->PartOf[i])], figure.LimbFromJoint[i]);
	}
	if (hasMoved)
		m_Player.PlaceAttachedToHeld(m_World);
}

} // namespace Engine
