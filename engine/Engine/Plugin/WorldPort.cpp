#include "Engine/Plugin/WorldPort.h"

#include "Engine/Core/Hash.h"
#include "Engine/Core/Log.h"
#include "Engine/World/Transform.h"

#include <format>
#include <stdexcept>

namespace Engine
{

Entity WorldPort::Checked(Entity entity) const
{
	if (!m_World.IsAlive(entity))
		throw std::logic_error("it used an entity that does not exist, or no longer exists");
	return entity;
}

mat4 WorldPort::PlaceOf(Entity entity) const
{
	return WorldMatrix(m_World, Checked(entity));
}

Result<Entity> WorldPort::Spawn(AssetId prefab, const Transform& place, Entity parent)
{
	if (!m_Prefabs)
		return Error{"prefabs can only be added to a running game"};
	const Result<std::shared_ptr<const PrefabContent>> content = m_Prefabs->Get(prefab);
	if (!content)
		return content.GetError();
	for (const Error& problem : (*content)->Problems)
		Log::Warning("Plugin", "{}", problem.Describe());
	// The same in every run, so that the same input gives the same game.
	uint64_t seed = HashText(std::format("{} {} {}", prefab.ToText(), m_Step, m_World.Count()));
	const Entity made = m_World.CopyFrom(*(*content)->Entities, (*content)->Root, CheckedOrNone(parent),
		[&](EntityId original)
		{
			EntityId id;
			do
				id.Value = seed = HashText(original.ToText(), seed);
			while (!id || m_World.Find(id) != Entity::None);
			return id;
		});
	Transform* transform = m_World.TryGet<Transform>(made);
	(transform ? *transform : m_World.Add<Transform>(made)) = place;
	return made;
}

const void* WorldPort::TryGetComponent(Entity entity, uint64_t key) const
{
	const ComponentType* type = m_World.Registry().FindKey(key);
	return type ? m_World.TryGet(Checked(entity), *type) : nullptr;
}

void WorldPort::EachComponent(
	std::span<const uint64_t> keys, const std::function<void(Entity, std::span<void* const>)>& run) const
{
	std::vector<const ComponentType*> types;
	for (const uint64_t key : keys)
		if (const ComponentType* type = m_World.Registry().FindKey(key))
			types.push_back(type);
		else
			return;
	std::vector<void*> components(types.size());
	m_World.EachOfType(*types.front(),
		[&](Entity entity, void* first)
		{
			components[0] = first;
			for (size_t i = 1; i < types.size(); i++)
				if (components[i] = m_World.TryGet(entity, *types[i]); !components[i])
					return;
			run(entity, components);
		});
}

void* WorldPort::AddComponent(Entity entity, uint64_t key)
{
	const ComponentType* type = m_World.Registry().FindKey(key);
	if (!type)
		return nullptr;
	void* component = m_World.TryGet(Checked(entity), *type);
	return component ? component : m_World.Add(entity, *type);
}

void WorldPort::RemoveComponent(Entity entity, uint64_t key)
{
	if (const ComponentType* type = m_World.Registry().FindKey(key); type && m_World.TryGet(Checked(entity), *type))
		m_World.Remove(entity, *type);
}

} // namespace Engine
