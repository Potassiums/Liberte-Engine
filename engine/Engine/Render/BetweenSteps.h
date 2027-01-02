#pragma once
// Pictures between two steps of a game. A game moves in steps, mostly of 1/60 s, and hardly any screen shows its
// pictures just then: on a faster one things would stand still and then jump. So a picture shows everything on its way
// from where it was a step ago to where it is now, which is a step late but smooth. Only the picture knows of it.
#include "Engine/Render/RenderScene.h"

#include <optional>

namespace Engine
{

struct RenderView;

class BetweenSteps
{
public:
	struct Moment
	{
		uint64_t World = 0; // World::Number: another one has nothing to do with what was seen before.
		uint64_t Step = 0;
		double StepSeconds = 1.0 / 60;
		double Share = 1;          // How much of the time until the next step is over. 1: everything is where it is.
		Entity Eye = Entity::None; // Whose the view's is. None: nobody's, so it stays where it is.
	};
	// Moves what is in the scene and the view's Eye, Clock and WindWay. It is called for each picture, before that is
	// drawn. For a camera with MotionBlur it also says where everything was one step before that. The scene holds on to
	// what is in here, so it is only good until the next call.
	void Place(RenderScene& scene, RenderView& view, const Moment& moment);

private:
	struct Seen
	{
		Entity Of = Entity::None;
		mat4 Place{1.0f};
		std::optional<vec3> Way; // Of its last step. None: that is not known, because it was not there before.
	};
	struct Places // In the order in which they are drawn, and found by their entity.
	{
		std::vector<Seen> All;
		std::vector<uint32_t> Slots; // By the entity's slot in its world, one more than the index in All. 0: none.

		// Forgets all there were and makes room for others: Set has to be called for each, also by several threads.
		void Begin(size_t count, Entity last);
		void Set(size_t index, const Seen& seen);
		const Seen* Find(Entity entity) const;
	};
	struct Time
	{
		double Seconds = 0;
		uint32_t Round = 0; // As ParticleSource.
	};
	struct Pose
	{
		const Skeleton* Joints = nullptr;
		std::vector<mat4> Places;
	};
	struct Form // Of a thing whose vertices somebody sets.
	{
		Entity Source = Entity::None;
		AssetId Mesh;
		MeshShape Shape;
		Bounds Box;
		vec3 Middle{0.0f}; // Of its vertices, in the world.
	};
	struct State // After one step.
	{
		uint64_t World = 0;
		uint64_t Step = 0;
		bool IsValid = false;
		Places Things, Flats, Terrains, Decals, Clouds, Bounces, Volumes, Particles, Characters;
		Places Lights;           // Also those of volumes, behind all others.
		std::vector<Pose> Poses; // Of the Characters.
		Places Middles;          // Of the things with a Shape: where that is as a whole.
		std::vector<Form> Forms; // Of the Middles.
		std::vector<Time> Times; // Of the Particles.
		Entity Eye = Entity::None;
		RenderCamera Camera;
		std::optional<vec3> EyeWay;
		double Clock = 0;
		std::optional<double> WindWay;
	};

	// To this place, in so many steps. Not if it was put there.
	static bool HasMoved(const Seen& seen, const mat4& place, float steps);
	void Remember(const RenderScene& scene, const RenderView& view, const Moment& moment);
	void LookBack(RenderScene& scene, const RenderView& view, double seconds) const;

	void PlaceShapes(RenderScene& scene, float share, float steps);

	State m_Before, m_Now;
	std::vector<MeshShape> m_Shapes; // That the picture shows, for each of m_Before.Forms.
};

} // namespace Engine
