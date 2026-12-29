#pragma once
// The scripts of a game that runs, for a plugin that decides when something in them happens: a quest that goes on, a
// place that somebody has come to.
#include "Engine/World/Entity.h"

#include <cstdint>
#include <functional>
#include <string_view>

namespace Engine
{

// What a script waits for. It is asked in every step until it gives true.
using ScriptWait = std::function<bool()>;

class ScriptAccess
{
public:
	virtual ~ScriptAccess() = default;

	// Whether a script of the entity has this function.
	virtual bool Has(Entity entity, std::string_view function) const = 0;
	// Calls it with the script, as self:Run(function) does, so it may wait: the first of the entity's scripts that has
	// it. A mistake in it stops that script and is told to its author. 0: none has it, or that one was stopped before.
	virtual uint64_t Run(Entity entity, std::string_view function) = 0;
	// Until it has come to its end, was stopped, or its entity is gone.
	virtual bool IsRunning(uint64_t run) const = 0;
	// It does not go on from where it waits. One that has called the plugin just now goes on until it waits.
	virtual void Stop(uint64_t run) = 0;
};

} // namespace Engine
