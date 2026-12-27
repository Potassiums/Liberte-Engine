#include "Engine/Terrain/GameTerrains.h"

#include "Engine/World/Transform.h"

#include <cmath>
#include <format>
#include <stdexcept>

namespace Engine
{

std::optional<GameTerrains::Found> GameTerrains::Place(Entity entity, const Terrain& terrain) const
{
	std::optional<PlacedGround> placed = PlaceGround(terrain, m_Assets, WorldMatrix(m_World, entity));
	return placed ? std::optional(Found{entity, std::move(*placed)}) : std::nullopt;
}

std::optional<GameTerrains::Found> GameTerrains::Find(const vec3& place, Entity terrain) const
{
	if (terrain != Entity::None)
	{
		// Of a plugin: its guard catches it. Scripts cannot get here with one.
		if (!m_World.IsAlive(terrain))
			throw std::logic_error("it used an entity that does not exist, or no longer exists");
		const Terrain* component = m_World.TryGet<Terrain>(terrain);
		return component ? Place(terrain, *component) : std::nullopt;
	}
	std::optional<Found> nearest;
	float least = std::numeric_limits<float>::infinity();
	m_World.Each<Terrain>(
		[&](Entity entity, const Terrain& component)
		{
			if (m_IsGoing && m_IsGoing(entity))
				return;
			std::optional<Found> found = Place(entity, component);
			const std::optional<vec3> ground = found ? found->Placed.PlaceAt(place) : std::nullopt;
			if (!ground || !(std::abs(ground->y - place.y) < least))
				return;
			least = std::abs(ground->y - place.y);
			nearest = std::move(found);
		});
	return nearest;
}

std::optional<GameTerrains::Found> GameTerrains::FindFirst() const
{
	for (const World::OutlineEntry& entry : m_World.Outline())
		if (const Terrain* component = m_World.TryGet<Terrain>(entry.At);
			component && !(m_IsGoing && m_IsGoing(entry.At)))
			if (std::optional<Found> found = Place(entry.At, *component))
				return found;
	return {};
}

bool GameTerrains::Put(const Found& found, Ground ground)
{
	// Whoever has made something of the ground, like what is solid, sees by its address whether that is still good.
	if (ground.HasSameBlocks(*found.Placed.Cells))
		return false;
	m_World.TryGet<Terrain>(found.At)->Dug = std::make_shared<const Ground>(std::move(ground));
	return true;
}

std::optional<vec3> GameTerrains::PlaceAt(const vec3& place, Entity terrain) const
{
	const std::optional<Found> found = Find(place, terrain);
	return found ? found->Placed.PlaceAt(place) : std::nullopt;
}

std::optional<vec3> GameTerrains::NormalAt(const vec3& place, Entity terrain) const
{
	const std::optional<Found> found = Find(place, terrain);
	return found ? found->Placed.NormalAt(place) : std::nullopt;
}

std::optional<LayerShares> GameTerrains::SharesAt(const vec3& place, Entity terrain) const
{
	const std::optional<Found> found = Find(place, terrain);
	return found ? found->Placed.SharesAt(place) : std::nullopt;
}

std::optional<GameTerrains::Found> GameTerrains::FindUnder(const BrushWay& way, Entity terrain) const
{
	return way.Points.empty() ? std::nullopt : Find(way.Points.front(), terrain);
}

bool GameTerrains::Sculpt(const SculptStroke& stroke, Entity terrain)
{
	const std::optional<Found> found = FindUnder(stroke.Way, terrain);
	return found && Put(*found, Engine::Sculpt(found->Placed, stroke));
}

bool GameTerrains::Paint(const PaintStroke& stroke, Entity terrain)
{
	if (stroke.Layer < 0 || stroke.Layer >= Ground::Layers)
		throw std::logic_error(
			std::format("a terrain has no layer {}: the layers are 0 to {}", stroke.Layer, Ground::Layers - 1));
	const std::optional<Found> found = FindUnder(stroke.Way, terrain);
	return found && Put(*found, Engine::Paint(found->Placed, stroke));
}

} // namespace Engine
