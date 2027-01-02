#include "Editor/View/SceneLook.h"

#include "Engine/Render/Components.h"
#include "Engine/Render/Fog.h"
#include "Engine/Render/Volume.h"
#include "Engine/Sky/Atmosphere.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <format>
#include <iterator>
#include <vector>

namespace Engine::Editor
{

namespace
{

// What a volume replaces.
constexpr std::string_view s_Replaced[] = {"PostProcessing", "Fog", "DirectionalLight"};

bool IsReplaced(const ComponentType& type)
{
	return std::ranges::find(s_Replaced, type.Name) != std::end(s_Replaced);
}

std::string Quoted(const World& world, Entity entity)
{
	return std::format("\"{}\"", world.NameOf(entity));
}

bool IsAround(const World& world, Entity volume, vec3 eye)
{
	return ShareAt(*world.TryGet<Volume>(volume), WorldMatrix(world, volume), eye) > 0;
}

// The first in the outliner, for what volumes replace outside of all of them.
Entity FirstOfScene(const World& world, const ComponentType& type)
{
	for (const World::OutlineEntry& entry : world.Outline())
		if (world.TryGet(entry.At, type) && (!IsReplaced(type) || VolumeAround(world, entry.At) == Entity::None))
			return entry.At;
	return Entity::None;
}

} // namespace

Entity VolumeAround(const World& world, Entity entity)
{
	for (; entity != Entity::None; entity = world.ParentOf(entity))
		if (world.Has<Volume>(entity))
			return entity;
	return Entity::None;
}

Entity SeenFrom(const World& world, const ComponentType& type, vec3 eye)
{
	Entity seen = Entity::None;
	int priority = 0;
	if (IsReplaced(type))
		for (const World::OutlineEntry& entry : world.Outline())
		{
			const Entity volume = world.TryGet(entry.At, type) ? VolumeAround(world, entry.At) : Entity::None;
			if (volume == Entity::None)
				continue;
			const int own = world.TryGet<Volume>(volume)->Priority;
			if ((seen == Entity::None || own >= priority) && IsAround(world, volume, eye))
			{
				seen = entry.At;
				priority = own;
			}
		}
	return seen != Entity::None ? seen : FirstOfScene(world, type);
}

std::string WhyUnseen(const World& world, Entity entity, const ComponentType& type, vec3 eye)
{
	if (type.Name == TypeOf<Volume>().Name)
	{
		std::vector<std::pair<const ComponentType*, Entity>> inside;
		for (const std::string_view name : s_Replaced)
			if (const ComponentType* other = world.Registry().Find(name))
				for (const World::OutlineEntry& entry : world.Outline())
					if (world.TryGet(entry.At, *other) && VolumeAround(world, entry.At) == entity)
						inside.emplace_back(other, entry.At);
		if (inside.empty())
			return "This volume changes nothing yet. Add Post Processing, Fog or a Directional Light to it";
		if (!IsAround(world, entity, eye))
			return "The view is outside this volume, so its effect is not visible now. Move the view into the box, or "
				   "turn on Everywhere";
		for (const auto& [other, at] : inside)
			if (std::string why = WhyUnseen(world, at, *other, eye); !why.empty())
				return why;
		return {};
	}
	const bool isSun = type.Name == TypeOf<DirectionalLight>().Name;
	if (isSun)
		if (const ComponentType* air = world.Registry().Find(TypeOf<Atmosphere>().Name))
			if (const Entity first = FirstOfScene(world, *air); first != Entity::None)
				return std::format("Not visible: {} has an Atmosphere, which has its own sun", Quoted(world, first));
	if (!IsReplaced(type) && type.Name != TypeOf<Atmosphere>().Name)
		return {};
	const auto volumeOf = [&](Entity at) { return IsReplaced(type) ? VolumeAround(world, at) : Entity::None; };
	const Entity volume = volumeOf(entity);
	if (volume != Entity::None && !IsAround(world, volume, eye))
		return std::format("Only applies inside the volume {}, and the view is outside it", Quoted(world, volume));
	const Entity seen = SeenFrom(world, type, eye);
	if (seen == entity)
		return {};
	const Entity other = volumeOf(seen);
	if (other != Entity::None && other != volume)
		return std::format("The volume {} replaces this where the view is now", Quoted(world, other)) +
			   (volume != Entity::None ? ". Give this volume a higher Priority to see it" : "");
	if (isSun && volume == Entity::None) // There may be several outside of volumes.
		return {};
	return std::format("Not used: {} already has one, and only the {} one in the Outliner applies", Quoted(world, seen),
			   other != Entity::None ? "last" : "first") +
		   (IsReplaced(type) ? ". To use both, put this one in a Volume" : "");
}

} // namespace Engine::Editor
