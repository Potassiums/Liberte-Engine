#include "Engine/Interface/GameInterface.h"

#include "Engine/Render/RenderScene.h"
#include "Engine/World/Transform.h"

namespace Engine
{

std::optional<FlatPlace> GameInterface::PlaceOf(Entity entity) const
{
	if (entity == Entity::None || !m_World.IsAlive(entity))
		return {};
	if (const Canvas* canvas = m_World.TryGet<Canvas>(entity)) // Always in the upper left corner.
	{
		const float unit = UnitOf(*canvas, Pixels());
		return FlatPlace{vec2(unit, 0), vec2(0, unit), vec2(0)};
	}
	const InterfaceLayout layout = m_Play.LayOutFor(Pixels()); // As it is now: something may have moved in this step.
	const BoxPlace* const box = layout.Find(entity);
	return box ? std::optional(box->Place) : std::nullopt;
}

std::optional<vec2> GameInterface::SizeOf(Entity entity) const
{
	if (entity == Entity::None || !m_World.IsAlive(entity))
		return {};
	if (const Canvas* canvas = m_World.TryGet<Canvas>(entity))
		return Pixels() / UnitOf(*canvas, Pixels());
	const InterfaceLayout layout = m_Play.LayOutFor(Pixels());
	const BoxPlace* const box = layout.Find(entity);
	return box ? std::optional(box->Size) : std::nullopt;
}

std::optional<vec2> GameInterface::FromPixels(vec2 pixels, Entity entity) const
{
	const std::optional<FlatPlace> place = PlaceOf(entity);
	if (!place)
		return {};
	const std::optional<FlatPlace> back = place->Inverse();
	return back ? (*back)(pixels) : vec2(0);
}

std::optional<vec2> GameInterface::FromWorld(const vec3& place, Entity entity) const
{
	const vec2 pixels = Pixels();
	const Entity camera = FindCamera(m_World);
	if (camera == Entity::None)
		return {};
	const Placement stand = FromMatrix(WorldMatrix(m_World, camera));
	const RenderCamera eye =
		AlignToPixels({stand.Position, stand.Rotation, *m_World.TryGet<Camera>(camera)}, uvec2(pixels));
	const vec4 seen = ProjectionMatrix(eye.Lens, pixels.x / pixels.y, 1000) * ViewMatrix(eye) * vec4(place, 1);
	if (seen.w <= 0)
		return {};
	return FromPixels(vec2(seen.x / seen.w * 0.5f + 0.5f, 0.5f - seen.y / seen.w * 0.5f) * pixels, entity);
}

Entity GameInterface::Chosen() const
{
	const Entity chosen = m_Play.Chosen();
	return chosen != Entity::None && m_World.IsAlive(chosen) ? chosen : Entity::None;
}

} // namespace Engine
