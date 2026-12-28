// The player's input, the game's time, the log, assets, and what every script has.
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Core/Text.h"
#include "Engine/Interface/InterfacePlay.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Script/ScriptBind.h"
#include "Engine/Script/ScriptEvents.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine
{

namespace
{

const InputReader& Reader(ScriptCall& call, std::optional<int> player)
{
	const auto& input = call.Game().Input();
	if (auto* reader = input.ForPlayer(player.value_or(1)))
		return *reader;
	FailScript(std::format("choose a local player from 1 to {}", input.Count()));
}

std::string Problem(Result<void> result)
{
	return result ? "" : result.GetError().Describe();
}

const ActionState& ActionNamed(ScriptCall& call, const std::string& name, std::optional<int> player)
{
	const InputReader& input = Reader(call, player);
	if (const ActionState* action = input.Find(name))
		return *action;
	std::vector<std::string> known;
	for (const InputAction& action : input.Map().Actions)
		known.push_back(action.Name);
	FailScript(std::format("there is no action \"{}\" in the project's Input.{}{}", name, Suggest(name, known),
		known.empty() ? " There are none yet" : " There are " + JoinWords(known)));
}

void WriteLog(ScriptCall& call, LogLevel level, LuaAnything what)
{
	size_t length = 0;
	const char* text = luaL_tolstring(call.L, what.Index, &length);
	Log::Write(level, "Script", ShownText({text, length}));
}

std::filesystem::path PlaceOfSave(ScriptCall& call, const std::string& name)
{
	// It is the name of a file, on every system that the game is made for.
	if (name.empty() || FileNameFrom(name, "") != name)
		FailScript(std::format(
			"\"{}\" cannot be the name of what is saved. It becomes the name of a file: \"Settings\"", name));
	return call.Game().Saves() / PathFromUtf8(name + ".json");
}

// Whether all of it comes back as what it was: of anything else only a text about it would be kept.
void ExpectSaveable(lua_State* L, int index, const std::string& where)
{
	index = lua_absindex(L, index);
	luaL_checkstack(L, 8, nullptr);
	switch (lua_type(L, index))
	{
	case LUA_TBOOLEAN:
	case LUA_TSTRING:
		return;
	case LUA_TNUMBER:
		if (!std::isfinite(lua_tonumber(L, index)))
			FailScript(
				std::format("{} has to be a number that can be written down, not {}", where, lua_tonumber(L, index)));
		return;
	case LUA_TUSERDATA:
		if (ObjectAt<LuaVector>(L, index, ObjectKind::Vector) || ObjectAt<LuaRotation>(L, index, ObjectKind::Rotation))
			return;
		break;
	case LUA_TTABLE:
	{
		// World, or the self of a script. Those look empty, or are full of what is of no use later.
		if (luaL_getmetafield(L, index, "__metatable") != LUA_TNIL)
			FailScript(where + " belongs to the engine, or is a script. What can be saved are tables of your own");
		const auto count = static_cast<lua_Integer>(lua_rawlen(L, index));
		lua_pushnil(L);
		while (lua_next(L, index))
		{
			const bool isName = lua_type(L, -2) == LUA_TSTRING;
			const lua_Integer number = lua_isinteger(L, -2) ? lua_tointeger(L, -2) : 0;
			if (count > 0 ? number < 1 || number > count : !isName)
				FailScript(where + " is a list with gaps or with names in it, or has other names than texts. A table "
								   "that is saved is either a list or has texts for names");
			ExpectSaveable(L, -1, isName ? where + "." + lua_tostring(L, -2) : std::format("{}[{}]", where, number));
			lua_pop(L, 1);
		}
		return;
	}
	default:
		break;
	}
	FailScript(std::format("{} is {}. What can be saved are numbers, texts, true and false, vectors, rotations, and "
						   "tables of these",
		where, DescribeAt(L, index)));
}

} // namespace

void AddGameApi(ApiBuilder& api)
{
	api.Table("Input", "Local players from 1, default 1. Changes that return text give an empty string on success and "
					   "an explanation on failure");
	api.Function("IsDown", {"action", "player"}, "Whether it is held.",
		[](ScriptCall& call, const std::string& action, std::optional<int> player)
		{ return ActionNamed(call, action, player).IsDown; });
	api.Function("WasPressed", {"action", "player"}, "Whether it was pressed since the last step.",
		[](ScriptCall& call, const std::string& action, std::optional<int> player)
		{ return ActionNamed(call, action, player).WasPressed; });
	api.Function("WasReleased", {"action", "player"}, "Whether it was let go since the last step.",
		[](ScriptCall& call, const std::string& action, std::optional<int> player)
		{ return ActionNamed(call, action, player).WasReleased; });
	api.Function("Value", {"action", "player"}, "Of an action of the kind Axis: from -1 to 1.",
		[](ScriptCall& call, const std::string& action, std::optional<int> player)
		{ return ActionNamed(call, action, player).Value.x; });
	api.Function("Vector", {"action", "player"},
		"Of an action of the kind Vector: x to the right and y up, no longer than 1.",
		[](ScriptCall& call, const std::string& action, std::optional<int> player)
		{ return ActionNamed(call, action, player).Value; });
	api.Function("Control", {"control", "player"},
		"A key, button or stick itself, whatever the actions say: Input.Control(\"Space\") is 1 while it is held.",
		[](ScriptCall& call, const std::string& control, std::optional<int> player)
		{
			const Type& type = TypeOf<InputControl>();
			const auto found = std::ranges::find(type.Values, control, &EnumValue::Name);
			if (found == type.Values.end())
			{
				std::vector<std::string> known;
				for (const EnumValue& value : type.Values)
					known.push_back(value.Name);
				FailScript(std::format("there is no control \"{}\".{}", control, Suggest(control, known)));
			}
			return Reader(call, player).ValueOf(static_cast<InputControl>(found->Value));
		});
	api.Function("Pointer", {}, "Where the mouse pointer is, in pixels from the upper left corner of the picture.",
		[](ScriptCall& call) { return call.Game().Input().Pointer(); });
	api.Function("Devices", {},
		"Connected devices with Id, Name, Guid, Type and Player. Zero means shared keyboard or unassigned gamepad.",
		[](ScriptCall& call) { return call.Game().Input().Devices(); });
	api.Function("AssignDevice", {"device", "player"}, "Give a connected gamepad to a player, or zero to unassign.",
		[](ScriptCall& call, int device, int player) { return Problem(call.Game().Input().Assign(device, player)); });
	api.Function("ControlDisplayName", {"control", "device"},
		"Button label for a recognized gamepad, otherwise the control name.",
		[](ScriptCall& call, const std::string& control, int device)
		{
			auto key = FromJson<InputControl>(Json(control), "control");
			return key ? call.Game().Input().DisplayName(*key, device) : control;
		});
	api.Function("CanRebind", {"action", "player"}, "Whether the action allows binding changes.",
		[](ScriptCall& call, const std::string& action, std::optional<int> player)
		{
			const auto& actions = Reader(call, player).Map().Actions;
			auto found = std::ranges::find(actions, action, &InputAction::Name);
			return found != actions.end() && found->Rules.CanRebind;
		});
	api.Function("DeadZone", {"action", "player"}, "Stick dead zone of the action as of this step.",
		[](ScriptCall& call, const std::string& action, std::optional<int> player)
		{
			const auto& actions = Reader(call, player).Map().Actions;
			auto found = std::ranges::find(actions, action, &InputAction::Name);
			if (found == actions.end())
				FailScript("choose an existing action");
			return found->DeadZone;
		});
	api.Function("SetDeadZone", {"action", "zone", "player"}, "Set the dead zone from 0 to 0.9 in the current profile.",
		[](ScriptCall& call, const std::string& action, float zone, std::optional<int> player)
		{ return Problem(call.Game().Input().SetDeadZone(player.value_or(1), action, zone)); });
	api.Function("Bindings", {"action", "player"},
		"Slots of the selected profile. Use Id to change one. Disabled slots can be filled again.",
		[](ScriptCall& call, const std::string& action, std::optional<int> player)
		{ return call.Game().Input().Bindings(player.value_or(1), action); });
	api.Function("BeginRebind", {"options"},
		"Listen before menus and gameplay. Give Action, Binding (slot Id), optionally Player, Device and Timeout in "
		"seconds (default: no timeout).",
		[](ScriptCall& call, RebindOptions options) { return Problem(call.Game().Input().Begin(options)); });
	api.Function("RebindState", {},
		"Status: Idle, Listening, InvalidInput (Message explains, still listening), Conflict, Completed, Cancelled, "
		"TimedOut, Rejected or DeviceDisconnected.",
		[](ScriptCall& call) { return call.Game().Input().State(); });
	api.Function("CancelRebind", {}, "Keep the previous binding and stop listening.",
		[](ScriptCall& call) { call.Game().Input().Cancel(); });
	api.Function("ResolveConflict", {"choice"},
		"Swap or Replace the OtherBinding of OtherAction; use CancelRebind to keep both unchanged.",
		[](ScriptCall& call, const std::string& choice)
		{
			auto policy = FromJson<BindingConflict>(Json(choice), "choice");
			return policy ? Problem(call.Game().Input().Resolve(*policy)) : policy.GetError().Describe();
		});
	api.Function("Bind", {"options", "control", "direction"},
		"Choose a control directly. Same rules as BeginRebind; check RebindState for Conflict. Direction: Both, "
		"Positive or Negative.",
		[](ScriptCall& call, RebindOptions options, const std::string& control, std::optional<std::string> direction)
		{
			auto key = FromJson<InputControl>(Json(control), "control");
			auto side = FromJson<AxisDirection>(Json(direction.value_or("Both")), "direction");
			if (!key || !side)
				return (!key ? key.GetError() : side.GetError()).Describe();
			return Problem(call.Game().Input().Bind(options, *key, *side));
		});
	api.Function("ClearBinding", {"options"}, "Disable one slot if allowed.",
		[](ScriptCall& call, RebindOptions options) { return Problem(call.Game().Input().Clear(options)); });
	api.Function("ResetBindings", {"player", "action"},
		"Restore the project's defaults for one action or the entire selected profile.",
		[](ScriptCall& call, int player, std::optional<std::string> action)
		{ return Problem(call.Game().Input().Reset(player, action.value_or(""))); });
	api.Function("Profiles", {"player"}, "Names of this player's control profiles.",
		[](ScriptCall& call, int player) { return call.Game().Input().Profiles(player); });
	api.Function("Profile", {"player"}, "Name of the selected profile.",
		[](ScriptCall& call, int player) { return call.Game().Input().Profile(player); });
	api.Function("SelectProfile", {"player", "name"}, "Select a profile, creating it from project defaults if new.",
		[](ScriptCall& call, int player, const std::string& name)
		{ return Problem(call.Game().Input().Select(player, name)); });
	api.Function("SaveBindings", {},
		"Save profiles and selections for the next run. The project defaults are unchanged.",
		[](ScriptCall& call) { return Problem(call.Game().Input().Save()); });

	api.Table("Game", "The game as a whole");
	api.Function("Seconds", {}, "How long it has been played, in its own time.",
		[](ScriptCall& call) { return static_cast<double>(call.Game().StepNumber()) * call.Game().SecondsPerStep(); });
	api.Function("Step", {}, "Which step this is, from 1.", [](ScriptCall& call) { return call.Game().StepNumber(); });
	api.Function("StepSeconds", {}, "How long a step is. It is always the same.",
		[](ScriptCall& call) { return call.Game().SecondsPerStep(); });
	api.Function("IsPaused", {},
		"Whether it stands still because a Canvas with the Purpose PauseMenu is open. Until that is closed only the "
		"scripts on the open menu go on, and all others hear of nothing but clicks.",
		[](ScriptCall& call) { return call.Game().Interface().IsPaused(); });
	api.Function("Save", {"name", "values"},
		"Keeps a table for the next time this game is played on this computer: Game.Save(\"Settings\", { Speed = 2 }). "
		"It may have numbers, texts, true and false, lists and tables with names; a vector becomes a list of its "
		"numbers. It takes the place of what had this name, and writes a file, so not in every step. An empty text, or "
		"why it was not possible.",
		[](ScriptCall& call, const std::string& name, LuaTable values)
		{
			const std::filesystem::path place = PlaceOfSave(call, name);
			// This first: it ends when a table contains itself.
			const Json json = ToJson(call.L, values.Index, nullptr, nullptr, {"values"});
			ExpectSaveable(call.L, values.Index, "values");
			if (call.Game().Saves().empty())
				return std::string("nothing is kept while the game is only tried out");
			return Problem(WriteJsonFile(place, json));
		});
	api.Function("Load", {"name"},
		   "What Game.Save has kept under this name, or nil. A player can change the file, so look at what is in it "
		   "before it is used.",
		   [](ScriptCall& call, const std::string& name)
		   {
			   const std::filesystem::path place = PlaceOfSave(call, name);
			   std::error_code code;
			   if (call.Game().Saves().empty() || !std::filesystem::exists(place, code))
				   return Results{0};
			   const Result<Json> json = ReadJsonFile(place);
			   if (!json || !(json->IsObject() || json->IsArray()))
			   {
				   Log::Warning("Script", "What was saved as \"{}\" cannot be used: {}", name,
					   json ? "it is no table" : json.GetError().Describe());
				   return Results{0};
			   }
			   PushJson(call.L, *json);
			   return Results{1};
		   })
		.Returns = "table|nil";
	api.Function("Quit", {}, "Ends the game after this step.", [](ScriptCall& call) { call.Game().Quit(); });

	api.Table("Log", "Lines for the Output Log. print(...) writes there too");
	api.Function("Info", {"what"}, "Any value; a table is not looked into.",
		[](ScriptCall& call, LuaAnything what) { WriteLog(call, LogLevel::Info, what); });
	api.Function("Warning", {"what"}, "The same as a warning.",
		[](ScriptCall& call, LuaAnything what) { WriteLog(call, LogLevel::Warning, what); });
	api.Function("Error", {"what"}, "Only a line. error(\"...\") is what stops the script.",
		[](ScriptCall& call, LuaAnything what) { WriteLog(call, LogLevel::Error, what); });

	api.Table("Plugins",
		"What the plugins of the project have for scripts, by their ids: "
		"Plugins[\"example.wind\"].Blow{ Strength = 3 }. Each function takes one table with names, of which any may be "
		"left out, and gives back one or nothing. Which there are is told by the plugins, by Script.Api and by the "
		"text editor.");
	api.Open("Shared",
		"A table for what all scripts know together: Shared.Score = 3. It stays when another scene begins, "
		"and goes when the game ends");

	api.Object("Asset", "A mesh, a sound, a texture or another asset. Wherever one is wanted its path does as well");
	api.Field("Path", "Of its file, from the project's folder.",
		[](ScriptCall& call, AssetId self)
		{
			const AssetEntry* entry = call.State().Assets().Find(self);
			return entry ? entry->Path : std::string();
		});
	api.Field("Name", "Of its file without the ending, or of the part in it.",
		[](ScriptCall& call, AssetId self)
		{
			const AssetEntry* entry = call.State().Assets().Find(self);
			return entry ? entry->Name : std::string();
		});
	api.Field("Kind", "\"Mesh\", \"Sound\", ...",
		[](ScriptCall& call, AssetId self)
		{
			const AssetEntry* entry = call.State().Assets().Find(self);
			return entry ? entry->Kind : std::string();
		});
	api.Field("Id", "Stays the same when its file is moved, as 16 digits.", [](AssetId self) { return self.ToText(); });

	api.Table("Assets", "What the project has");
	api.Function("Get", {"path", "kind"},
		"The asset with this path, \"Models/Crate.glb\", or a part of a file, \"Models/Crate.glb/Lid\". With a kind, "
		"\"Mesh\", also the only one of that kind in a file. The engine's own have a name: \"Cube\".",
		[](ScriptCall& call, const std::string& path, const std::optional<std::string>& kind)
		{ return FindAsset(call.State().Assets(), path, kind.value_or("")); });
	api.Function("All", {"kind"}, "A list of all assets, or of those of one kind.",
		[](ScriptCall& call, const std::optional<std::string>& kind)
		{
			std::vector<AssetId> found;
			for (const AssetEntry* entry : call.State().Assets().All())
				if (!kind || entry->Kind == *kind)
					found.push_back(entry->Id);
			return found;
		});
}

void AddScriptApi(ApiBuilder& api)
{
	api.Script("Script",
		"What a script has as self. Its file returns a table, and what is in that every entity with the script can do. "
		"self is that of one entity: what the script remembers goes in there");
	api.Constant("Entity", "Entity", "The entity it is on.");
	api.Constant("Values", "table",
		"In the script's table: what can be set for each entity, as { {\"Speed\", 4, Min = 0, Unit = \"m/s\"} }. Each "
		"is there as self.Speed. A start value may be a number, true or false, a text, a vector, a Rotation, a Color "
		"or "
		"an asset. Besides Min, Max, Unit and Note there are Whole = true for whole numbers, Choices = {\"Easy\", "
		"\"Hard\"} for texts, and Kind = \"Entity\" or a kind of asset for what has no start value.");
	api.Function("After", {"seconds", "run"}, "Calls run(self) once, after this time.",
		[](ScriptCall& call, LuaTable self, double seconds, LuaFunction run)
		{ return call.Game().AddTimer(call.L, self.Index, seconds, run.Index, false); });
	api.Function("Every", {"seconds", "run"}, "Calls run(self) again and again, for the first time after this time.",
		[](ScriptCall& call, LuaTable self, double seconds, LuaFunction run)
		{ return call.Game().AddTimer(call.L, self.Index, seconds, run.Index, true); });
	api.Function("Run", {"run"},
		"Begins run(self) as something that takes time: in it Wait(seconds) and WaitUntil(function) let the game go "
		"on.",
		[](ScriptCall& call, LuaTable self, LuaFunction run) { call.Game().RunThread(call.L, self.Index, run.Index); });

	api.Callback(ScriptCallback::Create, {}, "Once, when the game begins or the script comes to its entity.");
	const ApiParameter seconds{"seconds", "number"};
	api.Callback(ScriptCallback::FixedUpdate, {seconds},
		"In every step, before anything is moved: where bodies and characters are steered. seconds: how long a step "
		"is.");
	api.Callback(
		ScriptCallback::Update, {seconds}, "In every step, after everything has moved and all callbacks were called.");
	const ApiParameter touch{"touch", "Touch", false, &TypeOf<ScriptTouch>()};
	api.Callback(ScriptCallback::OnTouch, {touch}, "Its entity, or the body it belongs to, begins to touch something.");
	api.Callback(ScriptCallback::OnTouchEnd, {touch}, "It does not touch that any more.");
	api.Callback(ScriptCallback::OnJointBreak, {{"how", "JointBreak", false, &TypeOf<ScriptBreak>()}},
		"The Joint of its entity had to hold too much.");
	api.Callback(ScriptCallback::OnEvent, {{"event", "AnimationEvent", false, &TypeOf<ScriptEvent>()}},
		"A clip told something: that a foot touches the ground. It comes from its entity's Animator or SpriteAnimator, "
		"or from one below it.");
	api.Callback(ScriptCallback::OnClick, {{"button", "Entity"}},
		"A Button was clicked, on its entity or on one anywhere below it: a script at the top of a menu gets those of "
		"all its buttons, and button.Name says which it is.");
	const ApiParameter peer{"peer", "integer"}, reason{"reason", "string"}, text{"text", "string"};
	api.Callback(ScriptCallback::OnSessionStart, {},
		"This player is in a session, as its host or as a guest. Those who were there already follow with "
		"OnPeerJoined.");
	api.Callback(ScriptCallback::OnSessionEnd, {reason, text},
		"The session is over, or nobody could be joined. reason: \"Left\" (this player did), \"HostLeft\", "
		"\"Removed\", \"Full\", \"OtherGame\", \"OtherVersion\", \"OtherContent\", \"Unreachable\", "
		"\"Lost\" or \"Broken\". text says more, for the player to read, or is empty.");
	api.Callback(ScriptCallback::OnPeerJoined, {peer}, "Somebody else is in the session.");
	api.Callback(ScriptCallback::OnPeerLeft, {peer, reason, text},
		"Somebody else is gone: \"Left\", \"Removed\", \"Lost\" or \"Broken\".");
	api.Callback(ScriptCallback::OnMessage, {peer, {"name", "string"}, {"values", "table"}},
		"A script of this peer called Network.Send. Before FixedUpdate, and also while a PauseMenu is open. Somebody "
		"may send what no script of the game does, so what matters has to be looked at before it is used.");
	api.Callback(ScriptCallback::OnLobbies,
		{{"lobbies", "list of Lobby", false, &TypeOf<ScriptLobby>()}, {"problem", "string"}},
		"The answer to Lobbies.Find: all that were found, which may be none. problem is empty, or says why nobody "
		"could be asked.");
	api.Callback(ScriptCallback::OnInvited, {{"lobby", "Lobby", false, &TypeOf<ScriptLobby>()}},
		"The player has said yes to a friend who asked them in, in Steam and not in the game. "
		"Network.Join(lobby.Address) "
		"goes there, after Network.Leave() if they are in a session already. It comes only after Lobbies.Connect.");
	api.Callback(
		ScriptCallback::OnReload, {}, "The script's file was changed while the game is played. self is as it was.");
	api.Callback(ScriptCallback::Destroy, {},
		"The entity or the script goes away. Everything is still there. Not when the game ends.");

	api.Object("Timer", "What After and Every give back");
	api.Function(
		"Stop", {}, "It is not called any more.", [](ScriptCall& call, LuaTimer self) { call.Game().StopTimer(self); });
	api.Function("IsWaiting", {}, "Whether it will be called.",
		[](ScriptCall& call, LuaTimer self) { return call.Game().IsWaiting(self); });

	api.Globals();
	api.Function("Wait", {"seconds"}, "In a function begun with self:Run: goes on after this time.",
		[](ScriptCall& call, std::optional<double> seconds) -> Results
		{
			call.Game().Wait(call.L, seconds.value_or(0), 0);
			lua_yield(call.L, 0); // Does not come back.
			return {};
		});
	api.Function("WaitUntil", {"isTrue"}, "In a function begun with self:Run: goes on when isTrue() is true.",
		[](ScriptCall& call, LuaFunction isTrue) -> Results
		{
			call.Game().Wait(call.L, 0, isTrue.Index);
			lua_yield(call.L, 0);
			return {};
		});
}

} // namespace Engine
