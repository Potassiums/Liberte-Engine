#pragma once
// The parts of characters that stand, for what is sent through the HitLayer of their Ragdoll: a shot meets a head or an
// arm there, and not the one capsule that walks.
//
// They are none of Jolt's bodies. Nothing but a question ever meets them, so they are placed only when somebody asks,
// where the Animator has the joints then. In a game in which nobody shoots they cost nothing.
#include "Engine/Animation/AnimationPlayer.h"
#include "Engine/Physics/JoltTypes.h"
#include "Engine/Physics/RagdollShape.h"

#include <Jolt/Physics/Collision/TransformedShape.h>

#include <memory>
#include <unordered_map>
#include <vector>

namespace Engine
{

class PhysicsHitParts
{
public:
	struct Part
	{
		const std::string* Joint = nullptr;
		JPH::TransformedShape Solid; // In the world.
	};
	struct Stance // How a character stands.
	{
		std::vector<Part> Parts;
		vec3 Middle{0.0f}; // Of a ball around all of them.
		float Radius = 0;

		// Whether something that has this radius itself could meet it on the way.
		bool IsNear(const vec3& from, const vec3& way, float radius) const;
	};

	PhysicsHitParts(const World& world, AssetView& assets)
		: m_World(world),
		  m_Assets(assets),
		  m_Player(assets)
	{
	}
	PhysicsHitParts(const PhysicsHitParts&) = delete;
	PhysicsHitParts& operator=(const PhysicsHitParts&) = delete;

	// Of the entity with the Ragdoll. Null: it has no parts that could be met. Good until the next question or step.
	const Stance* Get(Entity figure);
	void Forget(); // Something may have moved the joints: a step is over.

private:
	struct Kept
	{
		// What the shapes were made for. They stay while a character only moves.
		std::shared_ptr<const RagdollShape> Shape;
		float Scale = 0;
		std::vector<JPH::RefConst<JPH::Shape>> Solids; // Of each part. Null: there is none.

		bool IsPlaced = false; // Since the last step, and for this place of the entity.
		mat4 Place{1.0f};
		Stance Now;
	};
	void Put(Entity figure, Kept& kept);

	const World& m_World;
	AssetView& m_Assets;
	AnimationPlayer m_Player;
	std::unordered_map<Entity, Kept> m_Kept;
};

} // namespace Engine
