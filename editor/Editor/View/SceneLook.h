#pragma once
// Of several fogs and effects in a scene only some count, and which ones depends on where somebody looks from: see
// GatherScene and LookFrom. Here the panels find out which one is seen, and say why another one is not.
#include "Engine/Math/Math.h"
#include "Engine/World/World.h"

#include <string>

namespace Engine::Editor
{

// The entity with the Volume that this one lies in, which can be itself. None: it is for the whole scene.
Entity VolumeAround(const World& world, Entity entity);
// Whose component of this type is seen from there. None: the scene has none that counts there.
Entity SeenFrom(const World& world, const ComponentType& type, vec3 eye);
// Why nothing of this component of an entity is seen from there, in a sentence. Empty: it is, or it is none of those
// that take turns.
std::string WhyUnseen(const World& world, Entity entity, const ComponentType& type, vec3 eye);

} // namespace Engine::Editor
