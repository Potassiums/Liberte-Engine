#include "Editor/View/SunHandle.h"

#include "Engine/Animation/AnimationPlayer.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Render/Components.h"
#include "Engine/Sky/Heavens.h"
#include "Engine/World/Transform.h"
#include "Engine/World/World.h"

#include <algorithm>

namespace Engine::Editor
{

namespace
{

constexpr vec3 s_WithoutPlace(0, 3, 0);

Json PlaceOf(const Atmosphere& sky)
{
	return Json::MakeObject({{"Time", sky.Time}, {"North", sky.North}, {"Latitude", sky.Latitude}});
}

} // namespace

bool HasPlaceInView(const World& world, Entity entity)
{
	return world.Has<Transform>(entity) || world.Has<Atmosphere>(entity);
}

Placement PlaceInView(const World& world, Entity entity, AnimationPlayer& animations)
{
	Placement place = FromMatrix(WorldMatrix(world, entity, animations));
	if (const Atmosphere* sky = world.TryGet<Atmosphere>(entity))
	{
		if (!world.Has<Transform>(entity))
			place.Position += s_WithoutPlace;
		place.Rotation = LookRotation(-HeavensOf(*sky).ToSun);
		place.Scale = vec3(1);
	}
	return place;
}

std::optional<SunSetting> SunSetting::Of(const World& world, Entity entity, bool hasRays)
{
	if (const Atmosphere* sky = world.TryGet<Atmosphere>(entity))
	{
		SunSetting setting{.Component = "Atmosphere", .Before = PlaceOf(*sky), .Size = "SunSize", .Sky = *sky};
		setting.Before.Set("SunSize", sky->SunSize);
		return setting;
	}
	if (const DirectionalLight* light = world.TryGet<DirectionalLight>(entity))
	{
		const char* size = hasRays ? "Size" : "ShadowSoftness";
		return SunSetting{.Component = "DirectionalLight",
			.Before = Json::MakeObject({{size, hasRays ? light->Size : light->ShadowSoftness}}),
			.Size = size,
			.Sky = {}};
	}
	return {};
}

Json SunSetting::Turned(const quat& rotation) const
{
	return PlaceOf(WithSunAt(*Sky, rotation * vec3(0, 0, 1)));
}

// The larger a sun, the softer the shadows at their edges.
Json SunSetting::Scaled(float times) const
{
	const std::string_view size = Size;
	// How small something that is nothing begins, and between what it stays.
	const vec3 limits = size == "SunSize" ? vec3(0.1f, 0.1f, 50)
						: size == "Size"  ? vec3(0.05f, 0, 90)
										  : vec3(0.005f, 0, 10);
	const float before = static_cast<float>(Before.Find(size)->AsReal());
	return Json::MakeObject({{Size, std::clamp(std::max(before, limits.x) * times, limits.y, limits.z)}});
}

} // namespace Engine::Editor
