#pragma once
// Characters whose bones physics moves. PhysicsWorld goes through it in every step: before the bodies are looked at,
// so that who falls is let go of what steered it, and after Jolt has moved them.
//
// Each part of a character is a limb: one of Jolt's bodies, whose place is that of its joint. Between them are joints
// of Jolt's own kind for bodies, which swing and twist only as far as RagdollShape says.
#include "Engine/Animation/AnimationPlayer.h"
#include "Engine/Physics/JoltTypes.h"
#include "Engine/Physics/RagdollShape.h"

#include <Jolt/Physics/Constraints/TwoBodyConstraint.h>
#include <Jolt/Physics/PhysicsSystem.h>

#include <memory>
#include <unordered_set>
#include <vector>

namespace Engine
{

class PhysicsRagdolls
{
public:
	class Host // Who has the bodies.
	{
	public:
		struct Limb
		{
			Entity Owner = Entity::None; // Who stands still meanwhile, or the one with the Ragdoll.
			Entity At = Entity::None;    // With the Ragdoll.
			const std::string* Joint = nullptr;
			Collider Solid;   // With the Friction and the Layer.
			mat4 Place{1.0f}; // From that to the limb.
			float Mass = 1;
			float Damping = 0;
			vec3 Position{0.0f};
			quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
			vec3 Velocity{0.0f}; // Of its joint.
			vec3 Turning{0.0f};  // In radians per second.
		};
		virtual JPH::Body* AddLimb(const Limb& limb) = 0; // Null: there is none, and it has been told why.
		// Its Owner, Solid and Damping, but not the shape of it.
		virtual void ChangeLimb(JPH::Body& body, const Limb& limb) = 0;
		virtual void RemoveLimb(JPH::Body& body) = 0;
		virtual JPH::PhysicsSystem& SystemOfLimbs() = 0;
		// The nearest one with a Character, a RigidBody or a Collider, from there upwards. None: nothing of it is
		// solid.
		virtual Entity SolidAbove(Entity entity) const = 0;
		virtual bool HasLayer(std::string_view name) const = 0;
		virtual mat4 PlaceOf(Entity entity) = 0;
		virtual void Say(Entity entity, std::string_view what) = 0; // Once.

	protected:
		~Host() = default;
	};

	PhysicsRagdolls(World& world, AssetView& assets, Host& host)
		: m_World(world),
		  m_Assets(assets),
		  m_Host(host),
		  m_Player(assets)
	{
	}
	PhysicsRagdolls(const PhysicsRagdolls&) = delete;
	PhysicsRagdolls& operator=(const PhysicsRagdolls&) = delete;

	void Gather(); // Something was added, taken away or put below something else.
	void Clear();  // Before the bodies go.
	void Refresh(bool isFlat, float seconds);
	void WriteBack();

	bool Rests(Entity thing) const { return m_Resting.contains(thing); } // Because of one that falls.
	Entity OwnerOf(Entity entity) const;                                 // Of its limbs. None: it does not fall.
	// Calls run(entity) for each with a Ragdoll that does not fall, in the order in which the world has them.
	template <class Run>
	void EachStanding(Run&& run) const
	{
		for (const std::unique_ptr<Figure>& figure : m_Figures)
			if (figure->Limbs.empty() && m_World.IsAlive(figure->At))
				run(figure->At);
	}
	uint32_t CountLimbs() const;
	uint32_t CountAwake() const;

private:
	struct Figure
	{
		Entity At = Entity::None;
		struct
		{
			float Mass = Ragdoll().Mass, Friction = Ragdoll().Friction, Damping = Ragdoll().Damping,
				  Stiffness = Ragdoll().Stiffness;
			std::string Layer;
		} Used;               // As it was taken in last.
		bool IsReady = false; // Its meshes have been looked at, so that it can fall without a delay.
		bool HasFailed =
			false; // It cannot fall, and this has been told. Until it is switched off, or something changes.
		mat4 Places[2]{mat4(1.0f), mat4(1.0f)}; // Of its entity, two steps before and one.
		int PlaceCount = 0;

		// --- while it falls ---
		Entity Owner = Entity::None;
		std::shared_ptr<const RagdollShape> Shape;
		float Scale = 1;
		std::vector<JPH::Body*> Limbs; // Of each part.
		std::vector<float> Masses;
		std::vector<JPH::Ref<JPH::TwoBodyConstraint>> Joints; // Of each part but the first.
		std::vector<float> Weights;                           // What each of those has to carry at most, in N m.
		std::vector<mat4> LimbFromJoint; // For each joint of the skeleton. They stay like that while it falls.
	};

	void Mend(Figure& figure, Ragdoll& ragdoll);
	void CheckParts(const Figure& figure, const Ragdoll& ragdoll);
	static void TakeIn(Figure& figure, const Ragdoll& ragdoll);
	Host::Limb LimbOf(const Figure& figure, size_t part) const;
	Result<void> Begin(Figure& figure, const Ragdoll& ragdoll, const mat4& place, float seconds);
	static mat4 WhereItCameFrom(const Figure& figure, const mat4& place, float seconds);
	void Join(Figure& figure, const Ragdoll& ragdoll);
	void End(Figure& figure);
	void Push(Figure& figure, Ragdoll& ragdoll);
	bool IsAwake(const Figure& figure) const;

	World& m_World;
	AssetView& m_Assets;
	Host& m_Host;
	AnimationPlayer m_Player;
	std::vector<std::unique_ptr<Figure>> m_Figures; // In the order in which the world has them.
	std::unordered_set<Entity> m_Resting;
	std::unordered_set<std::string> m_Names; // Of joints. They stay, because touches name them after a figure has gone.
	uint64_t m_AssetRevision = 0;
	uint32_t m_Groups = 0; // Each fall has one of its own, whose limbs know whom of each other they meet.
};

} // namespace Engine
