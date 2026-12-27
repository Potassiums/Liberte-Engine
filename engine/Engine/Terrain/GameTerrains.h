#pragma once
// The terrains of a game that runs, for scripts and plugins that ask how the ground is there and dig in it.
//
// It keeps nothing, so whoever needs one makes it. What is dug is in Terrain::Dug.
#include "Engine/PluginApi/TerrainView.h"
#include "Engine/World/World.h"

#include <functional>

namespace Engine
{

class GameTerrains final : public TerrainAccess
{
public:
	// `isGoing`: which ones are about to be destroyed. They are only used if they are given.
	GameTerrains(World& world, AssetView& assets, std::function<bool(Entity)> isGoing = {})
		: m_World(world),
		  m_Assets(assets),
		  m_IsGoing(std::move(isGoing))
	{
	}

	struct Found
	{
		Entity At = Entity::None;
		PlacedGround Placed;
	};
	// The one that is given, wherever the place is, because a brush beside it may still reach it. Otherwise the nearest
	// one with ground straight below or above the place.
	std::optional<Found> Find(const vec3& place, Entity terrain) const;
	std::optional<Found> FindFirst() const; // In the order of the outliner.
	// From now on this is its ground for as long as the scene is played. False: it is what it has already.
	bool Put(const Found& found, Ground ground);

	std::optional<vec3> PlaceAt(const vec3& place, Entity terrain) const override;
	std::optional<vec3> NormalAt(const vec3& place, Entity terrain) const override;
	std::optional<LayerShares> SharesAt(const vec3& place, Entity terrain) const override;
	bool Sculpt(const SculptStroke& stroke, Entity terrain) override;
	bool Paint(const PaintStroke& stroke, Entity terrain) override;

private:
	std::optional<Found> Place(Entity entity, const Terrain& terrain) const;
	std::optional<Found> FindUnder(const BrushWay& way, Entity terrain) const;

	World& m_World;
	AssetView& m_Assets;
	std::function<bool(Entity)> m_IsGoing;
};

} // namespace Engine
