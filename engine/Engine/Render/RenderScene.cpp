#include "Engine/Render/RenderScene.h"

#include "Engine/Core/Parallel.h"
#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/Terrain/Terrain.h"
#include "Engine/World/Transform.h"
#include "Engine/World/World.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <tuple>

namespace Engine
{

static vec3 Ahead(const mat4& matrix)
{
	const vec3 direction = -vec3(matrix[2]);
	const float length = glm::length(direction);
	return length > 0 ? direction / length : vec3(0, 0, -1);
}

const RenderMotion* MotionOf(const RenderScene& scene)
{
	if (!scene.Motion || !(scene.Motion->Seconds > 0) || scene.Motion->Things.size() != scene.Things.size() ||
		scene.Motion->Terrains.size() != scene.Terrains.size() ||
		scene.Motion->Characters.size() != scene.Characters.size() ||
		scene.Motion->Poses.size() != scene.Characters.size())
		return nullptr;
	return &*scene.Motion;
}

// Empty if one of them is nowhere, or so far away that nobody can reckon with it.
static Bounds BoxAround(std::span<const vec3> places)
{
	Bounds box;
	bool isGood = true;
	for (const vec3 place : places)
	{
		box.Add(place);
		isGood &= std::abs(place.x) < 1e9f && std::abs(place.y) < 1e9f && std::abs(place.z) < 1e9f;
	}
	return isGood ? box : Bounds();
}

bool HasShape(const RenderThing& thing, size_t vertexCount)
{
	const auto fits = [&](const auto& list) { return list.empty() || list.size() == vertexCount; };
	return thing.Shape && thing.Shape->Positions.size() == vertexCount && fits(thing.Shape->Normals) &&
		   fits(thing.Shape->Tangents) && !thing.ShapeBox.IsEmpty();
}

namespace
{

// Where the entities above the present one are, so that each has only its own place to add. The first is the world.
struct Above
{
	mat4 Place{1.0f};
	int Character = -1;
	int Volume = -1; // In RenderScene::Volumes.
};

// Of an entity that hangs on nothing but its parent.
mat4 PlaceBelow(const mat4& parent, const Transform* transform, uint32_t depth)
{
	return !transform ? parent : depth == 0 ? LocalMatrix(*transform) : MultiplyPlaces(parent, LocalMatrix(*transform));
}

// All that a scene is made of besides places and sprites. What is looked up in here is also found among many sprites.
using Parts = std::tuple<World::Lookup<Animator>, World::Lookup<JointAttachment>, World::Lookup<MeshRenderer>,
	World::Lookup<EditableMesh>, World::Lookup<DirectionalLight>, World::Lookup<PointLight>, World::Lookup<SpotLight>,
	World::Lookup<TileMap>, World::Lookup<ParticleSource>, World::Lookup<Terrain>, World::Lookup<Decal>,
	World::Lookup<GlobalIllumination>, World::Lookup<Sky>, World::Lookup<Atmosphere>, World::Lookup<PostProcessing>,
	World::Lookup<Fog>, World::Lookup<Volume>, World::Lookup<Cloud>>;

template <class... Lookups>
std::tuple<Lookups...> LookInto(const World& world, const std::tuple<Lookups...>*)
{
	return {Lookups(world)...};
}

bool HasAny(const Parts& parts, Entity entity)
{
	return std::apply([&](const auto&... lookups) { return ((lookups.TryGet(entity) != nullptr) || ...); }, parts);
}

// Brings `path` to what is above this entity. Up to the depth `known` it is right already, and what is deeper hangs on
// nothing but its parent.
void PlaceAbove(const World& world, const World::Lookup<Transform>& transforms, const World::OutlineEntry& entry,
	uint32_t known, std::vector<Above>& path)
{
	std::vector<Entity> chain;
	Entity at = entry.At;
	for (uint32_t depth = entry.Depth; depth > known; depth--)
		chain.push_back(at = world.ParentOf(at));
	path.resize(entry.Depth + 1);
	for (uint32_t depth = known; depth < entry.Depth; depth++)
	{
		const Entity above = chain[entry.Depth - 1 - depth];
		path[depth + 1] = path[depth];
		path[depth + 1].Place = PlaceBelow(path[depth].Place, transforms.TryGet(above), depth);
	}
}

// Many sprites at once, to `flats`, by several threads. `path` leads to the first entity.
void GatherStretch(const World& world, const World::Lookup<Transform>& transforms, const SpriteStretches& stretches,
	const SpriteStretches::Stretch& stretch, const std::vector<Above>& path, uint32_t order, RenderFlat* flats)
{
	const std::vector<World::OutlineEntry>& outline = world.Outline();
	const auto gather = [&](size_t number)
	{
		const SpriteStretches::Batch& batch = stretches.Batches()[stretch.FirstBatch + number];
		const uint32_t known = std::min(batch.Lowest, outline[batch.First].Depth);
		std::vector<Above> here(path.begin(), path.begin() + known + 1);
		PlaceAbove(world, transforms, outline[batch.First], known, here);
		uint32_t sprite = batch.SpritesBefore;
		for (uint32_t i = batch.First; i < batch.End; i++)
		{
			const auto& [entity, depth] = outline[i];
			const SpriteStretches::Entry& entry = stretches.At(i);
			here.resize(depth + 2);
			here[depth + 1].Place = PlaceBelow(here[depth].Place, entry.Place, depth);
			if (!entry.Sprite)
				continue;
			flats[sprite] = {.Source = entity,
				.WorldFromLocal = here[depth + 1].Place,
				.Sprite = entry.Sprite,
				.Order = order + sprite};
			sprite++;
		}
	};
	ForEachInParallel(stretch.EndBatch - stretch.FirstBatch, gather);
}

} // namespace

RenderScene GatherScene(const World& world, AnimationPlayer& player)
{
	RenderScene scene;
	GatherScene(world, player, scene);
	return scene;
}

void GatherScene(const World& world, AnimationPlayer& player, RenderScene& scene)
{
	scene.Things.clear();
	scene.Particles.clear();
	scene.Terrains.clear();
	scene.Motion.reset();
	scene.Decals.clear();
	scene.Clouds.clear();
	scene.Characters.clear();
	scene.Lights.clear();
	scene.Bounces.clear();
	scene.Volumes.clear();
	scene.World = world.Number();
	scene.Background = {};
	scene.Air.reset();
	scene.Effects = {};
	scene.Mist.reset();
	std::vector<Above> path(1);
	const World::Lookup<Transform> transforms(world);
	const World::Lookup<SpriteRenderer> sprites(world);
	const Parts parts = LookInto(world, static_cast<const Parts*>(nullptr));
	const auto& [animators, attachments, renderers, editedMeshes, suns, points, spots, maps, particles, terrains,
		decals, bounces, skies, atmospheres, allEffects, fogs, volumes, clouds] = parts;
	const std::vector<World::OutlineEntry>& outline = world.Outline();
	scene.Stretches.Follow(world, [&](uint32_t entry) { return !HasAny(parts, outline[entry].At); });
	auto stretch = scene.Stretches.All().begin();
	// Written over those of the last time: making room for so many anew takes longer than filling it.
	size_t flats = 0;
	const auto addFlat = [&](const RenderFlat& flat)
	{
		if (flats == scene.Flats.size())
			scene.Flats.emplace_back();
		scene.Flats[flats++] = flat;
	};
	// By the order of the outliner, so that the same scene gives the same picture whatever was done to get there.
	bool hasSky = false, hasEffects = false;
	uint32_t order = 0;
	for (size_t i = 0; i < outline.size(); i++)
	{
		if (stretch != scene.Stretches.All().end() && stretch->First == i)
		{
			if (scene.Flats.size() < flats + stretch->Sprites)
				scene.Flats.resize(flats + stretch->Sprites);
			GatherStretch(world, transforms, scene.Stretches, *stretch, path, order, scene.Flats.data() + flats);
			flats += stretch->Sprites;
			order += stretch->Sprites;
			i = stretch->End;
			if (i == outline.size())
				break;
			PlaceAbove(world, transforms, outline[i], std::min(stretch->Lowest, outline[i].Depth), path);
			++stretch;
		}
		const auto& [entity, depth] = outline[i];
		path.resize(depth + 2);
		Above& here = path[depth + 1];
		here = path[depth];
		const RenderCharacter* above =
			here.Character < 0 ? nullptr : &scene.Characters[static_cast<size_t>(here.Character)];
		const JointAttachment* attached = attachments.TryGet(entity);
		const bool isPlain = attached && !attached->Target && !attached->SkipRotation;
		const int joint = above && isPlain ? player.JointOf(world, entity, *above->Joints) : -1;
		if (attached && !isPlain) // It can be on one that comes later here.
			here.Place = WorldMatrix(world, entity, player);
		else if (joint >= 0)
			here.Place = MultiplyPlaces(above->WorldFromModel, above->Places[static_cast<size_t>(joint)]);
		else
			here.Place = PlaceBelow(here.Place, transforms.TryGet(entity), depth);
		if (const Animator* animator = animators.TryGet(entity))
		{
			RenderCharacter character{.Source = entity, .WorldFromModel = here.Place};
			character.Joints = player.PlaceJoints(*animator, character.Places, here.Place);
			here.Character = character.Joints ? static_cast<int>(scene.Characters.size()) : -1;
			if (character.Joints)
				scene.Characters.push_back(std::move(character));
		}

		if (const auto* box = volumes.TryGet(entity))
		{
			here.Volume = static_cast<int>(scene.Volumes.size());
			scene.Volumes.push_back({.Source = entity, .WorldFromLocal = here.Place, .Box = *box});
		}
		// What is on it or below it counts only in there.
		RenderVolume* const volume = here.Volume < 0 ? nullptr : &scene.Volumes[static_cast<size_t>(here.Volume)];
		const auto* renderer = renderers.TryGet(entity);
		const auto* sun = suns.TryGet(entity);
		const auto* point = points.TryGet(entity);
		const auto* spot = spots.TryGet(entity);
		if (renderer || sun || point || spot)
		{
			const mat4& place = here.Place;
			// All lamps of an entity are where it is, also if it does not matter for one of them: pictures between two
			// steps look for them there.
			const RenderLight lamp{.Source = entity, .Position = vec3(place[3]), .Direction = Ahead(place)};
			const EditableMesh* edited = renderer && !renderer->Mesh ? editedMeshes.TryGet(entity) : nullptr;
			if (renderer && (renderer->Mesh || (edited && !edited->Content->IsEmpty())))
			{
				scene.Things.push_back({entity, place, renderer, edited, here.Character, order++});
				if (!renderer->Shape.Positions.empty())
				{
					scene.Things.back().Shape = &renderer->Shape;
					scene.Things.back().ShapeBox = BoxAround(renderer->Shape.Positions);
				}
			}
			if (sun)
			{
				RenderLight light = lamp;
				light.Color = sun->Color * sun->Intensity;
				light.CastsShadows = sun->CastsShadows;
				light.ShadowSoftness = sun->ShadowSoftness;
				light.ShadowDistance = sun->ShadowDistance;
				light.Size = glm::radians(sun->Size);
				light.Shafts = sun->LightShafts;
				if (volume)
					volume->Sun = light;
				else
					scene.Lights.push_back(light);
			}
			if (point)
			{
				RenderLight light = lamp;
				light.Kind = RenderLight::LightKind::Point;
				light.Color = point->Color * point->Intensity;
				light.Range = point->Range;
				light.CastsShadows = point->CastsShadows;
				light.ShadowSoftness = point->ShadowSoftness;
				light.Size = point->Size;
				light.Shafts = point->LightShafts;
				scene.Lights.push_back(light);
			}
			if (spot)
			{
				RenderLight light = lamp;
				light.Kind = RenderLight::LightKind::Spot;
				light.Color = spot->Color * spot->Intensity;
				light.Range = spot->Range;
				light.InnerAngle = glm::radians(spot->InnerAngle);
				light.OuterAngle = glm::radians(spot->OuterAngle);
				light.CastsShadows = spot->CastsShadows;
				light.ShadowSoftness = spot->ShadowSoftness;
				light.Size = spot->Size;
				light.Shafts = spot->LightShafts;
				scene.Lights.push_back(light);
			}
		}
		if (const auto* map = maps.TryGet(entity); map && map->IsVisible && !map->Chunks.empty())
			addFlat({.Source = entity, .WorldFromLocal = here.Place, .Map = map, .Order = order++});
		if (const auto* sprite = sprites.TryGet(entity))
			addFlat({.Source = entity, .WorldFromLocal = here.Place, .Sprite = sprite, .Order = order++});
		if (const auto* source = particles.TryGet(entity); source && source->Effect)
			scene.Particles.push_back({.Source = entity,
				.Id = world.IdOf(entity),
				.World = world.Number(),
				.WorldFromLocal = here.Place,
				.Component = source,
				.Seconds = source->Seconds,
				.Seed = source->Seed != 0 ? static_cast<uint64_t>(source->Seed) : world.IdOf(entity).Value,
				.Order = order++});
		if (const auto* terrain = terrains.TryGet(entity))
			scene.Terrains.push_back(
				{.Source = entity, .World = world.Number(), .WorldFromLocal = here.Place, .Component = terrain});
		if (const auto* decal = decals.TryGet(entity))
			scene.Decals.push_back({entity, here.Place, decal});
		if (const auto* cloud = clouds.TryGet(entity))
			scene.Clouds.push_back({entity, here.Place, cloud});
		if (const auto* bounce = bounces.TryGet(entity))
			scene.Bounces.push_back({entity, world.IdOf(entity), here.Place, bounce});
		if (const auto* sky = skies.TryGet(entity); sky && !hasSky)
		{
			scene.Background = *sky;
			hasSky = true;
		}
		if (const auto* atmosphere = atmospheres.TryGet(entity); atmosphere && !scene.Air)
			scene.Air = *atmosphere;
		const auto* fog = fogs.TryGet(entity);
		if (fog && volume)
			volume->Mist = *fog;
		else if (fog && !scene.Mist)
			scene.Mist = *fog;
		const auto* effects = allEffects.TryGet(entity);
		if (effects && volume)
			volume->Effects = *effects;
		else if (effects && !hasEffects)
		{
			scene.Effects = *effects;
			hasEffects = true;
		}
	}
	scene.Flats.resize(flats);
	std::erase_if(scene.Lights, [](const RenderLight& light) { return light.Color == vec3(0); });
}

RenderCamera CameraOf(const World& world, Entity entity, AnimationPlayer& player)
{
	const Placement place = FromMatrix(WorldMatrix(world, entity, player));
	return {place.Position, place.Rotation, *world.TryGet<Camera>(entity)};
}

RenderCamera AlignToPixels(const RenderCamera& camera, uvec2 size)
{
	RenderCamera out = camera;
	if (camera.Lens.Kind != Projection::Orthographic || camera.Lens.PixelsPerMeter <= 0 || size.x == 0 || size.y == 0)
		return out;
	const float whole = static_cast<float>(size.y) / (camera.Lens.Height * camera.Lens.PixelsPerMeter);
	const float step = 1 / (std::max(std::round(whole), 1.0f) * camera.Lens.PixelsPerMeter); // Metres to a pixel.
	out.Lens.Height = static_cast<float>(size.y) * step;
	// An odd number of pixels has the middle of one in its middle, an even one the edge between two.
	const auto align = [&](vec3 axis, uint32_t pixels)
	{
		const float at = glm::dot(camera.Position, axis), odd = pixels % 2 == 1 ? 0.5f : 0.0f;
		out.Position += axis * ((std::round(at / step - odd) + odd) * step - at);
	};
	align(camera.Rotation * vec3(1, 0, 0), size.x);
	align(camera.Rotation * vec3(0, 1, 0), size.y);
	return out;
}

Entity FindCamera(const World& world)
{
	Entity best = Entity::None;
	int priority = 0;
	const World::Lookup<Camera> cameras(world);
	for (const auto& [entity, _] : world.Outline())
	{
		const Camera* camera = cameras.TryGet(entity);
		if (!camera || (best != Entity::None && camera->Priority <= priority))
			continue;
		best = entity;
		priority = camera->Priority;
	}
	return best;
}

const Atmosphere* FindAtmosphere(const World& world)
{
	const Atmosphere* only = nullptr;
	int count = 0;
	world.Each<Atmosphere>(
		[&](Entity, const Atmosphere& atmosphere)
		{
			only = &atmosphere;
			count++;
		});
	if (count < 2) // As in nearly every scene, and this is asked in each step of a game.
		return only;
	const World::Lookup<Atmosphere> atmospheres(world);
	for (const auto& [entity, _] : world.Outline())
		if (const Atmosphere* atmosphere = atmospheres.TryGet(entity))
			return atmosphere;
	return only;
}

RenderCamera CameraAround(const Bounds& bounds, float aspect)
{
	RenderCamera camera;
	camera.Rotation = FromEulerDegrees({-25, 35, 0});
	const float radius = bounds.IsEmpty() ? 1.0f : std::max(glm::length(bounds.HalfSize()), 0.01f);
	const float half = glm::radians(camera.Lens.FieldOfView) * 0.5f;
	const float narrow = std::atan(std::tan(half) * std::min(aspect, 1.0f));
	const float distance = radius / std::sin(narrow);
	camera.Position = (bounds.IsEmpty() ? vec3(0) : bounds.Center()) + camera.Rotation * vec3(0, 0, distance);
	camera.Lens.Near = std::clamp((distance - radius) * 0.5f, 0.001f, 0.1f);
	return camera;
}

RenderCamera CameraBefore(const Bounds& bounds, float aspect)
{
	RenderCamera camera;
	camera.Lens.Kind = Projection::Orthographic;
	if (bounds.IsEmpty())
		return camera;
	const vec3 size = bounds.HalfSize() * 2.0f;
	camera.Lens.Height = std::max({size.y, size.x / aspect, 0.01f}) * 1.05f;
	camera.Position = vec3(vec2(bounds.Center()), bounds.Max.z + 1);
	return camera;
}

mat4 ViewMatrix(const RenderCamera& camera)
{
	return glm::mat4_cast(glm::conjugate(camera.Rotation)) * glm::translate(mat4(1.0f), -camera.Position);
}

mat4 ProjectionMatrix(const Camera& lens, float aspect, float farthest)
{
	if (lens.Kind == Projection::Perspective)
		return PerspectiveReversed(glm::radians(lens.FieldOfView), aspect, lens.Near);
	mat4 matrix(1.0f);
	matrix[0][0] = 2 / (lens.Height * aspect);
	matrix[1][1] = 2 / lens.Height;
	matrix[2][2] = 1 / (farthest - lens.Near);
	matrix[3][2] = farthest / (farthest - lens.Near);
	return matrix;
}

} // namespace Engine
