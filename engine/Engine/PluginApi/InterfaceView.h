#pragma once
// The interface of a game that runs: where its parts lie on the screen, where something of the world is seen there, and
// what was clicked. What is on the screen are entities like all others: Engine/Interface/InterfaceComponents.h.
#include "Engine/Math/Math.h"
#include "Engine/World/Entity.h"

#include <optional>

namespace Engine
{

// Lengths and places on a Canvas or in a Box are in its units, from its upper left corner.
class InterfaceAccess
{
public:
	virtual ~InterfaceAccess() = default;

	virtual vec2 Pixels() const = 0; // How large the picture is that the player sees.
	// Of a Box, or of what is seen of a Canvas: its Size, or more in one direction. None: it is not on the screen.
	virtual std::optional<vec2> SizeOf(Entity entity) const = 0;
	// Where a place of the screen is on a Canvas or in a Box. None: that one is not on the screen.
	virtual std::optional<vec2> FromPixels(vec2 pixels, Entity entity) const = 0;
	// Where a place of the world is seen, for a name over somebody's head: the Position of a Box that is anchored
	// TopLeft in `entity`. None: it is behind the camera, there is no camera, or `entity` is not on the screen.
	virtual std::optional<vec2> FromWorld(const vec3& place, Entity entity) const = 0;

	virtual bool WasClicked(Entity button) const = 0; // Since the last step, with the mouse, keys or a gamepad.
	virtual bool IsHeld(Entity button) const = 0;
	virtual Entity Chosen() const = 0;      // The button or the field that would be pressed. None: there is none.
	virtual bool Choose(Entity button) = 0; // None: none. False: that is no button that can be seen.
	virtual bool IsMenuOpen() const = 0;    // The mouse and the keys that move about in it are for that.
};

} // namespace Engine
