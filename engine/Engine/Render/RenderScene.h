#pragma once
// What the renderer draws, taken out of a world: no entities, only things, lights and settings with their places. Can
// be looked at without a graphics card.
#include "Engine/Animation/AnimationPlayer.h"
#include "Engine/Math/Bounds.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/Render/Components.h"
#include "Engine/Render/GlobalIllumination.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/Render/SpriteStretches.h"
#include "Engine/Sky/Atmosphere.h"
#include "Engine/World/Entity.h"

#include <optional>
#include <vector>

namespace Engine
{

class World;
struct EditableMesh;
struct Terrain;
struct Texture;

struct RenderThing
{
	Entity Source = Entity::None;
	mat4 WorldFromLocal{1.0f};
	const MeshRenderer* Renderer = nullptr; // In the world, so good only until that changes.
	const EditableMesh* Edited = nullptr;   // The same. If there is one, it is drawn in place of the renderer's Mesh.
	int Character = -1;                     // The one it belongs to: it follows its joints if it is bound to any.
	uint32_t Order = 0;                     // In the outliner, counted together with what is flat.
};

struct RenderFlat // One of the two.
{
	Entity Source = Entity::None;
	mat4 WorldFromLocal{1.0f};
	const SpriteRenderer* Sprite = nullptr; // In the world, as above.
	const TileMap* Map = nullptr;
	uint32_t Order = 0;
};

struct RenderTerrain
{
	Entity Source = Entity::None;
	uint64_t World = 0; // Its number: the renderer keeps the ground by it and by the entity.
	mat4 WorldFromLocal{1.0f};
	const Terrain* Component = nullptr; // In the world, as above.
};

struct RenderDecal
{
	Entity Source = Entity::None;
	mat4 WorldFromLocal{1.0f};
	const Decal* Component = nullptr; // In the world, as above.
};

struct RenderParticles
{
	Entity Source = Entity::None;
	EntityId Id;        // The renderer keeps the particles from picture to picture by it,
	uint64_t World = 0; // and by the number of the world.
	mat4 WorldFromLocal{1.0f};
	const ParticleSource* Component = nullptr; // In the world, as above.
	double Seconds = -1;                       // Its own, or between those of two steps. Below 0: it has not begun.
	uint64_t Seed = 0;
	uint32_t Order = 0;
	std::optional<double> Shown; // Seconds after its beginning, whatever the component says: to look at it while no
								 // game is played.
	// Only good while the scene has Motion: where it was then, and how much of its own time has gone by since.
	struct Past
	{
		mat4 WorldFromLocal{1.0f};
		double Seconds = 0;
	} Before;
};

struct RenderCharacter
{
	Entity Source = Entity::None;
	mat4 WorldFromModel{1.0f};
	std::shared_ptr<const Skeleton> Joints;
	std::vector<mat4> Places; // Where the joints are, in the model.
};

struct RenderLight
{
	enum class LightKind : uint8_t
	{
		Sun,
		Point,
		Spot,
	};
	Entity Source = Entity::None;
	LightKind Kind = LightKind::Sun;
	vec3 Position{0.0f};
	vec3 Direction{0.0f, 0.0f, -1.0f}; // Along which it shines.
	vec3 Color{0.0f};                  // With the intensity.
	float Range = 0;
	float InnerAngle = 0; // Radians.
	float OuterAngle = 0;
	bool CastsShadows = false;
	float ShadowSoftness = 0;
	float ShadowDistance = 0;
	float Size = 0;   // Its width: of a sun the angle in radians, of a lamp metres.
	float Shafts = 0; // How clearly it is seen in the air.
};

struct RenderBounces // A box in which light bounces.
{
	Entity Source = Entity::None;
	EntityId Id;
	mat4 WorldFromLocal{1.0f};
	const GlobalIllumination* Component = nullptr; // In the world, as above.
};

struct RenderCamera
{
	vec3 Position{0.0f};
	quat Rotation{1.0f, 0.0f, 0.0f, 0.0f};
	Camera Lens;
};

// Where everything was a moment before the picture, for a camera that blurs what moves. In the order of the scene's
// lists.
struct RenderMotion
{
	double Seconds = 0; // So long before.
	RenderCamera Eye;
	std::vector<mat4> Things, Terrains, Characters;
	std::vector<std::vector<mat4>> Poses; // The joints of the characters.
};

struct RenderScene
{
	uint64_t World = 0; // Its number: what light has done there is kept from picture to picture.
	std::vector<RenderThing> Things;
	std::vector<RenderFlat> Flats;          // In their order in the outliner, as the things.
	std::vector<RenderParticles> Particles; // The same.
	std::vector<RenderTerrain> Terrains;
	std::vector<RenderDecal> Decals; // In their order in the outliner.
	std::vector<RenderCharacter> Characters;
	std::vector<RenderLight> Lights;
	std::vector<RenderBounces> Bounces;
	Sky Background;
	// In place of the background's Texture: one that is no asset, for a picture that belongs to no scene.
	std::shared_ptr<const Texture> Surroundings;
	std::optional<Atmosphere> Air; // In place of the background and of all suns.
	PostProcessing Effects;
	std::optional<RenderMotion> Motion; // None: nothing moves, or nobody wants to know.
	SpriteStretches Stretches;          // Of the world it was read from, for the next time.
};
// Null also if it is not of this scene, because something was taken out of that since.
const RenderMotion* MotionOf(const RenderScene& scene);

// The world must not change while the scene is used.
RenderScene GatherScene(const World& world, AnimationPlayer& player);
// The same into one that is used again for every picture: asking the system for megabytes takes longer than filling
// them.
void GatherScene(const World& world, AnimationPlayer& player, RenderScene& scene);

RenderCamera CameraOf(const World& world, Entity entity, AnimationPlayer& player); // It has to have a Camera.
// If it has a PixelsPerMeter: moved and widened by as little as it takes for that. `size` is that of the picture.
RenderCamera AlignToPixels(const RenderCamera& camera, uvec2 size);
// The one with the highest priority; of several, the first in the outliner.
Entity FindCamera(const World& world);
// The first one in the outliner. nullptr: there is none.
const Atmosphere* FindAtmosphere(const World& world);
// Everything in the picture, seen from above to the front right: for a scene that has no camera.
RenderCamera CameraAround(const Bounds& bounds, float aspect);
// The same for one in which everything is flat: straight from the front and without a perspective.
RenderCamera CameraBefore(const Bounds& bounds, float aspect);

mat4 ViewMatrix(const RenderCamera& camera);
// `farthest` is only used by an orthographic one: how far it sees.
mat4 ProjectionMatrix(const Camera& lens, float aspect, float farthest);

} // namespace Engine
