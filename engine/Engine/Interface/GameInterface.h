#pragma once
// The interface of a game that runs, for scripts and plugins that ask what lies where on the screen.
//
// It keeps nothing, so whoever needs one makes it.
#include "Engine/Interface/InterfacePlay.h"
#include "Engine/PluginApi/InterfaceView.h"

namespace Engine
{

class GameInterface final : public InterfaceAccess
{
public:
	GameInterface(const World& world, InterfacePlay& play)
		: m_World(world),
		  m_Play(play)
	{
	}

	// From the units of a Canvas or of a Box to pixels. A Canvas that is not shown has a place as well.
	std::optional<FlatPlace> PlaceOf(Entity entity) const;

	vec2 Pixels() const override { return m_Play.Pixels(); }
	std::optional<vec2> SizeOf(Entity entity) const override;
	std::optional<vec2> FromPixels(vec2 pixels, Entity entity) const override;
	std::optional<vec2> FromWorld(const vec3& place, Entity entity) const override;
	bool WasClicked(Entity button) const override { return m_Play.WasClicked(button); }
	bool IsHeld(Entity button) const override { return button != Entity::None && m_Play.Held() == button; }
	Entity Chosen() const override;
	bool Choose(Entity button) override { return m_Play.Choose(button); }
	bool IsMenuOpen() const override { return m_Play.IsMenuOpen(); }

private:
	const World& m_World;
	InterfacePlay& m_Play;
};

} // namespace Engine
