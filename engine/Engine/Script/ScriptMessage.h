#pragma once
// What one script sends to those of another player: a name, and a table of values that mean the same on every
// computer.
#include "Engine/Core/Result.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

struct lua_State;

namespace Engine
{

struct ScriptMessage
{
	std::string Name;
	uint32_t Number = 0;           // Of one of which only the newest counts, from 1.
	std::vector<std::byte> Values; // Were looked through already, so that they can be made without a mistake.
};

// `values` is the place of a table on the stack, or 0 for none. A script that sends something else fails, and is told
// what in the table it was.
std::vector<std::byte> WriteScriptMessage(lua_State* L, const std::string& name, uint32_t number, int values);
// It comes from somebody else, who may want to do harm.
Result<ScriptMessage> ReadScriptMessage(std::span<const std::byte> bytes);
void PushMessageValues(lua_State* L, const ScriptMessage& message); // A new table.

} // namespace Engine
