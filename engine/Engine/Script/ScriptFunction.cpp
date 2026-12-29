#include "Engine/Script/ScriptFunction.h"

#include "Engine/Reflect/Value.h"
#include "Engine/Script/ScriptConvert.h"
#include "Engine/Script/ScriptGame.h"
#include "Engine/Script/ScriptObjects.h"

#include <format>
#include <optional>

namespace Engine
{

std::string ScriptFunction::Describe() const
{
	return std::format("Plugins[\"{}\"].{}", Owner, Name);
}

constexpr int s_HasToWait = -1;

// Leaves the answer on the stack and returns how many values that is, or s_HasToWait.
static int RunFunction(lua_State* L, const ScriptFunction& function)
{
	const ScriptState::Calling calling(L);
	ScriptGame& game = ScriptState::Of(L).Game();
	if (function.Waits)
		game.ExpectToWait(L); // Before it does anything.
	std::optional<AnyValue> arguments, answer;
	const int count = lua_gettop(L);
	if (!function.Arguments && count > 0)
		FailScript("takes no arguments");
	if (function.Arguments)
	{
		arguments.emplace(*function.Arguments);
		if (count > 1 || (count == 1 && lua_type(L, 1) != LUA_TTABLE))
			FailScript(std::format("takes one table with named arguments, {}{{ {} = … }}, not {}", function.Name,
				function.Arguments->Fields.empty() ? "Name" : function.Arguments->Fields.front().Name,
				count > 1 ? std::format("{} values", count) : DescribeAt(L, 1)));
		if (count == 1)
			ReadValue(L, 1, *function.Arguments, arguments->Data(), nullptr, {function.Name});
	}
	if (function.Answer)
		answer.emplace(*function.Answer);
	ScriptWait wait;
	const Result<void> good = function.Run(game.Parts(), static_cast<float>(game.SecondsPerStep()), game.StepNumber(),
		arguments ? arguments->Data() : nullptr,
		function.Waits ? &wait
		: answer       ? answer->Data()
					   : nullptr);
	if (!good)
		FailScript(good.GetError().Message);
	if (wait && !wait())
	{
		game.Wait(L, std::move(wait));
		return s_HasToWait;
	}
	if (!answer)
		return 0;
	PushValue(L, *function.Answer, answer->Data());
	return 1;
}

static int CallFunction(lua_State* L) // Upvalue: the ScriptFunction.
{
	const auto& function = *static_cast<const ScriptFunction*>(lua_touserdata(L, lua_upvalueindex(1)));
	std::string problem;
	int count = 0;
	try
	{
		count = RunFunction(L, function);
	}
	catch (const ScriptFailure& failure)
	{
		problem = function.Describe() + ": " + failure.Message;
	}
	if (!problem.empty())
		return luaL_error(L, "%s", problem.c_str()); // Lua's own error must not leave from inside of a catch.
	return count == s_HasToWait ? lua_yield(L, 0) : count;
}

void OpenPluginFunctions(lua_State* L, const std::vector<ScriptFunction>& functions)
{
	const int globals = lua_gettop(L);
	lua_newtable(L);
	const int plugins = lua_gettop(L);
	for (const ScriptFunction& function : functions)
	{
		if (lua_getfield(L, plugins, function.Owner.c_str()) != LUA_TTABLE)
		{
			lua_pop(L, 1);
			lua_newtable(L);
			lua_pushvalue(L, -1);
			lua_setfield(L, plugins, function.Owner.c_str());
		}
		lua_pushlightuserdata(L, const_cast<ScriptFunction*>(&function));
		lua_pushcclosure(L, CallFunction, 1);
		lua_setfield(L, -2, function.Name.c_str());
		lua_pop(L, 1);
	}
	std::string last;
	for (const ScriptFunction& function : functions) // Those of one plugin lie together.
		if (std::exchange(last, function.Owner) != function.Owner)
			SealTable(L, plugins, function.Owner);
	lua_setfield(L, globals, "Plugins");
}

} // namespace Engine
