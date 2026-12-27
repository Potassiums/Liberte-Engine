#pragma once
// The ground of a game that runs: how high it is somewhere, what is painted there, and how it is dug.
//
// What is changed here lasts for as long as the scene is played and never comes into the ground's file. What a Terrain
// looks like is in its component: Engine/Terrain/Terrain.h.
#include "Engine/Terrain/Brush.h"
#include "Engine/World/Entity.h"

#include <optional>

namespace Engine
{

// Each of these takes the terrain that it is given, or without one that whose ground is nearest, straight below or
// above the place. Places, lengths and heights are in the world.
class TerrainAccess
{
public:
	virtual ~TerrainAccess() = default;

	// The place on the ground straight below or above another one. None: there is no ground.
	virtual std::optional<vec3> PlaceAt(const vec3& place, Entity terrain = Entity::None) const = 0;
	// Which way is up from the ground there, of length 1.
	virtual std::optional<vec3> NormalAt(const vec3& place, Entity terrain = Entity::None) const = 0;
	// How much of each layer is painted there, all four together 255.
	virtual std::optional<LayerShares> SharesAt(const vec3& place, Entity terrain = Entity::None) const = 0;

	// Without a terrain it is the one at the first point of the way. They answer whether the ground is another one now;
	// whoever asks next sees it as it is then, and what is solid of it follows with the next step of the physics.
	virtual bool Sculpt(const SculptStroke& stroke, Entity terrain = Entity::None) = 0;
	virtual bool Paint(const PaintStroke& stroke, Entity terrain = Entity::None) = 0;
};

} // namespace Engine
