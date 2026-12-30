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
		known.empty() ? " There are none yet" : " The actions are " + JoinWords(known)));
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
			"\"{}\" cannot be used as the name of saved data. It becomes a file name, such as \"Settings\"", name));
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
			FailScript(std::format("{} has to be a finite number, not {}", where, lua_tonumber(L, index)));
		return;
	case LUA_TUSERDATA:
		if (ObjectAt<LuaVector>(L, index, ObjectKind::Vector) || ObjectAt<LuaRotation>(L, index, ObjectKind::Rotation))
			return;
		break;
	case LUA_TTABLE:
	{
		// World, or the self of a script. Those look empty, or are full of what is of no use later.
		if (luaL_getmetafield(L, index, "__metatable") != LUA_TNIL)
			FailScript(where + " belongs to the engine, or is a script. Only your own tables can be saved");
		const auto count = static_cast<lua_Integer>(lua_rawlen(L, index));
		lua_pushnil(L);
		while (lua_next(L, index))
		{
			const bool isName = lua_type(L, -2) == LUA_TSTRING;
			const lua_Integer number = lua_isinteger(L, -2) ? lua_tointeger(L, -2) : 0;
			if (count > 0 ? number < 1 || number > count : !isName)
				FailScript(where + " is a list with gaps or with named entries, or has keys that are not texts. A "
								   "saved table has to be a list or have only texts as keys");
			ExpectSaveable(L, -1, isName ? where + "." + lua_tostring(L, -2) : std::format("{}[{}]", where, number));
			lua_pop(L, 1);
		}
		return;
	}
	default:
		break;
	}
	FailScript(std::format(
		"{} is {}. Only numbers, texts, true and false, vectors, rotations, and tables of these can be saved", where,
		DescribeAt(L, index)));
}

} // namespace

void AddGameApi(ApiBuilder& api)
{
	api.Table("Input", "Local players from 1, default 1. Changes that return text give an empty string on success and "
					   "an explanation on failure");
	api.Function("IsDown", {"action", "player"}, "Whether it is held down.",
		[](ScriptCall& call, const std::string& action, std::optional<int> player)
		{ return ActionNamed(call, action, player).IsDown; });
	api.Function("WasPressed", {"action", "player"}, "Whether it was pressed since the last step.",
		[](ScriptCall& call, const std::string& action, std::optional<int> player)
		{ return ActionNamed(call, action, player).WasPressed; });
	api.Function("WasReleased", {"action", "player"}, "Whether it was released since the last step.",
		[](ScriptCall& call, const std::string& action, std::optional<int> player)
		{ return ActionNamed(call, action, player).WasReleased; });
	api.Function("Value", {"action", "player"}, "The value of an action of type Axis: from -1 to 1.",
		[](ScriptCall& call, const std::string& action, std::optional<int> player)
		{ return ActionNamed(call, action, player).Value.x; });
	api.Function("Vector", {"action", "player"},
		"The value of an action of type Vector: x to the right and y up, with a length of at most 1.",
		[](ScriptCall& call, const std::string& action, std::optional<int> player)
		{ return ActionNamed(call, action, player).Value; });
	api.Function("Control", {"control", "player"},
		"The value of a key, button or stick, regardless of the actions: Input.Control(\"Space\") is 1 while it is "
		"held down.",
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
			Reader(call, player); // Refuses a player that there is not.
			return call.Game().Input().HeldNow(static_cast<InputControl>(found->Value), player.value_or(1));
		});
	api.Function("Pointer", {}, "The position of the mouse pointer, in pixels from the top left corner of the screen.",
		[](ScriptCall& call) { return call.Game().Input().Pointer(); });
	api.Function("Devices", {},
		"The connected devices with Id, Name, Guid, Type and Player. Player 0 means the shared keyboard or an "
		"unassigned gamepad.",
		[](ScriptCall& call) { return call.Game().Input().Devices(); });
	api.Function("AssignDevice", {"device", "player"}, "Assigns a connected gamepad to a player. 0 unassigns it.",
		[](ScriptCall& call, int device, int player) { return Problem(call.Game().Input().Assign(device, player)); });
	api.Function("ControlDisplayName", {"control", "device"},
		"The button label for a recognized gamepad, otherwise the control name.",
		[](ScriptCall& call, const std::string& control, int device)
		{
			auto key = FromJson<InputControl>(Json(control), "control");
			return key ? call.Game().Input().DisplayName(*key, device) : control;
		});
	api.Function("CanRebind", {"action", "player"}, "Whether the player can change the bindings of the action.",
		[](ScriptCall& call, const std::string& action, std::optional<int> player)
		{
			const auto& actions = Reader(call, player).Map().Actions;
			auto found = std::ranges::find(actions, action, &InputAction::Name);
			return found != actions.end() && found->Rules.CanRebind;
		});
	api.Function("DeadZone", {"action", "player"}, "The dead zone of the stick for this action, as of this step.",
		[](ScriptCall& call, const std::string& action, std::optional<int> player)
		{
			const auto& actions = Reader(call, player).Map().Actions;
			auto found = std::ranges::find(actions, action, &InputAction::Name);
			if (found == actions.end())
				FailScript("choose an existing action");
			return found->DeadZone;
		});
	api.Function("SetDeadZone", {"action", "zone", "player"},
		"Sets the dead zone from 0 to 0.9 in the current profile.",
		[](ScriptCall& call, const std::string& action, float zone, std::optional<int> player)
		{ return Problem(call.Game().Input().SetDeadZone(player.value_or(1), action, zone)); });
	api.Function("Bindings", {"action", "player"},
		"The binding slots of the selected profile. Use Id to change one. Disabled slots can be assigned again.",
		[](ScriptCall& call, const std::string& action, std::optional<int> player)
		{ return call.Game().Input().Bindings(player.value_or(1), action); });
	api.Function("BeginRebind", {"options"},
		"Waits for the player to press the new control, before menus and gameplay receive it. Set Action, Binding "
		"(slot Id), and optionally Player, Device and Timeout in seconds (default: no timeout).",
		[](ScriptCall& call, RebindOptions options) { return Problem(call.Game().Input().Begin(options)); });
	api.Function("RebindState", {},
		"The Status: Idle, Listening, InvalidInput (Message explains why; still listening), Conflict, Completed, "
		"Canceled, TimedOut, Rejected or DeviceDisconnected.",
		[](ScriptCall& call) { return call.Game().Input().State(); });
	api.Function("CancelRebind", {}, "Keeps the previous binding and stops listening.",
		[](ScriptCall& call) { call.Game().Input().Cancel(); });
	api.Function("ResolveConflict", {"choice"},
		"Resolves a conflict: Swap or Replace the OtherBinding of OtherAction. CancelRebind keeps both unchanged.",
		[](ScriptCall& call, const std::string& choice)
		{
			auto policy = FromJson<BindingConflict>(Json(choice), "choice");
			return policy ? Problem(call.Game().Input().Resolve(*policy)) : policy.GetError().Describe();
		});
	api.Function("Bind", {"options", "control", "direction"},
		"Binds a control directly. The rules of BeginRebind apply; check RebindState for a Conflict. Direction: Both, "
		"Positive or Negative.",
		[](ScriptCall& call, RebindOptions options, const std::string& control, std::optional<std::string> direction)
		{
			auto key = FromJson<InputControl>(Json(control), "control");
			auto side = FromJson<AxisDirection>(Json(direction.value_or("Both")), "direction");
			if (!key || !side)
				return (!key ? key.GetError() : side.GetError()).Describe();
			return Problem(call.Game().Input().Bind(options, *key, *side));
		});
	api.Function("ClearBinding", {"options"}, "Disables a binding slot if this is allowed.",
		[](ScriptCall& call, RebindOptions options) { return Problem(call.Game().Input().Clear(options)); });
	api.Function("ResetBindings", {"player", "action"},
		"Restores the project's defaults for one action or the whole selected profile.",
		[](ScriptCall& call, int player, std::optional<std::string> action)
		{ return Problem(call.Game().Input().Reset(player, action.value_or(""))); });
	api.Function("Profiles", {"player"}, "The names of this player's control profiles.",
		[](ScriptCall& call, int player) { return call.Game().Input().Profiles(player); });
	api.Function("Profile", {"player"}, "The name of the selected profile.",
		[](ScriptCall& call, int player) { return call.Game().Input().Profile(player); });
	api.Function("SelectProfile", {"player", "name"},
		"Selects a profile. A new one is created from the project's defaults.",
		[](ScriptCall& call, int player, const std::string& name)
		{ return Problem(call.Game().Input().Select(player, name)); });
	api.Function("SaveBindings", {},
		"Saves the profiles and selections for the next run. The project's defaults are not changed.",
		[](ScriptCall& call) { return Problem(call.Game().Input().Save()); });

	api.Table("Game", "The game as a whole");
	api.Function("Seconds", {}, "The time since the start, in game time.",
		[](ScriptCall& call) { return static_cast<double>(call.Game().StepNumber()) * call.Game().SecondsPerStep(); });
	api.Function("Step", {}, "The number of the current step, from 1.",
		[](ScriptCall& call) { return call.Game().StepNumber(); });
	api.Function("StepSeconds", {}, "The duration of a step. It is always the same.",
		[](ScriptCall& call) { return call.Game().SecondsPerStep(); });
	api.Function("IsPaused", {},
		"Whether the game is paused because a Canvas with the Purpose PauseMenu is open. Until it is closed, only the "
		"scripts on the open menu are updated, and all others only receive clicks.",
		[](ScriptCall& call) { return call.Game().Interface().IsPaused(); });
	api.Function("Save", {"name", "values"},
		"Saves a table for the next time this game is played on this computer: Game.Save(\"Settings\", { Speed = 2 }). "
		"It can contain numbers, texts, true and false, lists and tables with text keys; a vector becomes a list of "
		"its numbers. It replaces the data with the same name and writes a file, so do not call it in every step. "
		"Returns an empty text, or the reason why it failed.",
		[](ScriptCall& call, const std::string& name, LuaTable values)
		{
			const std::filesystem::path place = PlaceOfSave(call, name);
			// This first: it ends when a table contains itself.
			const Json json = ToJson(call.L, values.Index, nullptr, nullptr, {"values"});
			ExpectSaveable(call.L, values.Index, "values");
			if (call.Game().Saves().empty())
				return std::string("nothing can be saved while the game is only being tested");
			return Problem(WriteJsonFile(place, json));
		});
	api.Function("Load", {"name"},
		   "Returns the table that Game.Save has saved under this name, or nil. Players can change the file, so check "
		   "its contents before using them.",
		   [](ScriptCall& call, const std::string& name)
		   {
			   const std::filesystem::path place = PlaceOfSave(call, name);
			   std::error_code code;
			   if (call.Game().Saves().empty() || !std::filesystem::exists(place, code))
				   return Results{0};
			   const Result<Json> json = ReadJsonFile(place);
			   if (!json || !(json->IsObject() || json->IsArray()))
			   {
				   Log::Warning("Script", "The saved data \"{}\" cannot be used: {}", name,
					   json ? "it is not a table" : json.GetError().Describe());
				   return Results{0};
			   }
			   PushJson(call.L, *json);
			   return Results{1};
		   })
		.Returns = "table|nil";
	api.Function("Quit", {}, "Ends the game after this step.", [](ScriptCall& call) { call.Game().Quit(); });

	api.Table("Log", "Writes to the Output Log, like print(...)");
	api.Function("Info", {"what"}, "Any value; the contents of tables are not shown.",
		[](ScriptCall& call, LuaAnything what) { WriteLog(call, LogLevel::Info, what); });
	api.Function("Warning", {"what"}, "The same as a warning.",
		[](ScriptCall& call, LuaAnything what) { WriteLog(call, LogLevel::Warning, what); });
	api.Function("Error", {"what"}, "Only writes a line. To stop the script, use error(\"...\").",
		[](ScriptCall& call, LuaAnything what) { WriteLog(call, LogLevel::Error, what); });

	api.Table("Plugins",
		"The functions that the project's plugins provide for scripts, by plugin id: Plugins[\"example.wind\"].Blow{ "
		"Strength = 3 }. Each function takes one table with named arguments, all of them optional, and returns one "
		"table or nothing. The available functions are listed by the plugins, by Script.Api and by code completion.");
	api.Open("Shared", "A table for data that all scripts share: Shared.Score = 3. It is kept when another scene is "
					   "loaded, and is cleared when the game ends");

	api.Object(
		"Asset", "A mesh, a sound, a texture or another asset. Wherever an asset is expected, its path works as well");
	api.Field("Path", "The path of its file, relative to the project's folder.",
		[](ScriptCall& call, AssetId self)
		{
			const AssetEntry* entry = call.State().Assets().Find(self);
			return entry ? entry->Path : std::string();
		});
	api.Field("Name", "The name of its file without the extension, or of the part in it.",
		[](ScriptCall& call, AssetId self)
		{
			const AssetEntry* entry = call.State().Assets().Find(self);
			return entry ? entry->Name : std::string();
		});
	api.Field("Kind", "The type: \"Mesh\", \"Sound\", ...",
		[](ScriptCall& call, AssetId self)
		{
			const AssetEntry* entry = call.State().Assets().Find(self);
			return entry ? entry->Kind : std::string();
		});
	api.Field("Id", "Its id, as 16 digits. It stays the same when the file is moved.",
		[](AssetId self) { return self.ToText(); });

	api.Table("Assets", "The assets of the project");
	api.Function("Get", {"path", "kind"},
		"Returns the asset with this path, \"Models/Crate.glb\", or a part of a file, \"Models/Crate.glb/Lid\". With a "
		"type, such as \"Mesh\", also the only one of that type in a file. Built-in assets are found by name: "
		"\"Cube\".",
		[](ScriptCall& call, const std::string& path, const std::optional<std::string>& kind)
		{ return FindAsset(call.State().Assets(), path, kind.value_or("")); });
	api.Function("All", {"kind"}, "Returns a list of all assets, or of all assets of one type.",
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
	api.Script("Script", "What a script receives as self. The script file returns a table whose functions are shared "
						 "by every entity with the script. self belongs to a single entity: store its data there");
	api.Constant("Entity", "Entity", "The entity that the script is attached to.");
	api.Constant("Values", "table",
		"In the script's table: the values that can be set for each entity, as { {\"Speed\", 4, Min = 0, Unit = "
		"\"m/s\"} }. Each is available as self.Speed. A default value can be a number, true or false, a text, a "
		"vector, a Rotation, a Color or an asset. Besides Min, Max, Unit and Note there are Whole = true for whole "
		"numbers, Choices = {\"Easy\", \"Hard\"} for texts, and Kind = \"Entity\" or an asset type for values without "
		"a default.");
	api.Function("After", {"seconds", "run"}, "Calls run(self) once, after this time.",
		[](ScriptCall& call, LuaTable self, double seconds, LuaFunction run)
		{ return call.Game().AddTimer(call.L, self.Index, seconds, run.Index, false); });
	api.Function("Every", {"seconds", "run"}, "Calls run(self) repeatedly, for the first time after this time.",
		[](ScriptCall& call, LuaTable self, double seconds, LuaFunction run)
		{ return call.Game().AddTimer(call.L, self.Index, seconds, run.Index, true); });
	api.Function("Run", {"run"},
		"Starts run(self) as a coroutine, in which Wait(seconds) and WaitUntil(function) pause the function while the "
		"game continues.",
		[](ScriptCall& call, LuaTable self, LuaFunction run) { call.Game().RunThread(call.L, self.Index, run.Index); });

	api.Callback(ScriptCallback::Create, {}, "Called once, when the game starts or the script is added to its entity.");
	const ApiParameter seconds{"seconds", "number"};
	api.Callback(ScriptCallback::FixedUpdate, {seconds},
		"Called in every step, before physics: move bodies and characters here. seconds: the duration of a step.");
	api.Callback(ScriptCallback::Update, {seconds}, "Called in every step, after physics and all other callbacks.");
	const ApiParameter touch{"touch", "Touch", false, &TypeOf<ScriptTouch>()};
	api.Callback(ScriptCallback::OnTouch, {touch},
		"Called when its entity, or the body it belongs to, starts to touch something.");
	api.Callback(ScriptCallback::OnTouchEnd, {touch}, "Called when it no longer touches it.");
	api.Callback(ScriptCallback::OnJointBreak, {{"how", "JointBreak", false, &TypeOf<ScriptBreak>()}},
		"Called when the Joint of its entity breaks because the force was too great.");
	api.Callback(ScriptCallback::OnEvent, {{"event", "AnimationEvent", false, &TypeOf<ScriptEvent>()}},
		"Called by an event in an animation clip, for example when a foot touches the ground. The event comes from the "
		"Animator or SpriteAnimator of its entity, or from one below it.");
	api.Callback(ScriptCallback::OnClick, {{"button", "Entity"}},
		"Called when a Button is clicked, on its entity or anywhere below it: a script on the top entity of a menu "
		"receives the clicks of all its buttons, and button.Name is the name of the button.");
	const ApiParameter peer{"peer", "integer"}, reason{"reason", "string"}, text{"text", "string"};
	api.Callback(ScriptCallback::OnTextChanged, {{"field", "Entity"}, text},
		"Called when the player has changed the text of an InputField, on its entity or anywhere below it. It is not "
		"called when a script changes the text.");
	api.Callback(ScriptCallback::OnSubmit, {{"field", "Entity"}, text},
		"Called when the player presses Enter in an InputField, on its entity or anywhere below it: Ctrl+Enter if it "
		"IsMultiline. Never for one that IsReadOnly. Typing ends then; call field.InputField:Focus() to continue, for "
		"example in a chat.");
	api.Callback(ScriptCallback::OnSessionStart, {},
		"Called when this player has joined a session, as host or as client. OnPeerJoined follows for the players who "
		"were already there.");
	api.Callback(ScriptCallback::OnSessionEnd, {reason, text},
		"Called when the session has ended, or could not be joined. reason: \"Left\" (by this player), \"HostLeft\", "
		"\"Removed\", \"Full\", \"OtherGame\", \"OtherVersion\", \"OtherContent\", \"Unreachable\", \"Lost\" or "
		"\"Broken\". text is a longer explanation for the player, or empty.");
	api.Callback(ScriptCallback::OnPeerJoined, {peer}, "Called when another player has joined the session.");
	api.Callback(ScriptCallback::OnPeerLeft, {peer, reason, text},
		"Called when another player has left: \"Left\", \"Removed\", \"Lost\" or \"Broken\".");
	api.Callback(ScriptCallback::OnMessage, {peer, {"name", "string"}, {"values", "table"}},
		"Called when a script of this peer has called Network.Send. It is called before FixedUpdate, and also while a "
		"PauseMenu is open. A manipulated game can send anything, so check important values before using them.");
	api.Callback(ScriptCallback::OnLobbies,
		{{"lobbies", "list of Lobby", false, &TypeOf<ScriptLobby>()}, {"problem", "string"}},
		"The result of Lobbies.Find: all lobbies that were found, which can be none. problem is empty, or the reason "
		"why the search failed.");
	api.Callback(ScriptCallback::OnInvited, {{"lobby", "Lobby", false, &TypeOf<ScriptLobby>()}},
		"Called when the player has accepted a friend's invitation, in Steam and not in the game. To join, call "
		"Network.Join(lobby.Address), after Network.Leave() if they are already in a session. Only works after "
		"Lobbies.Connect.");
	api.Callback(ScriptCallback::OnReload, {},
		"Called when the script's file was changed while the game is running. self keeps its data.");
	api.Callback(ScriptCallback::Destroy, {},
		"Called before the entity or the script is removed. Everything is still available. Not called when the game "
		"ends.");

	api.Object("Timer", "The result of After and Every");
	api.Function("Stop", {}, "Stops the timer.", [](ScriptCall& call, LuaTimer self) { call.Game().StopTimer(self); });
	api.Function("IsWaiting", {}, "Whether the timer will still be called.",
		[](ScriptCall& call, LuaTimer self) { return call.Game().IsWaiting(self); });

	api.Globals();
	api.Function("Wait", {"seconds"}, "In a function started with self:Run: continues after this time.",
		[](ScriptCall& call, std::optional<double> seconds) -> Results
		{
			call.Game().Wait(call.L, seconds.value_or(0), 0);
			lua_yield(call.L, 0); // Does not come back.
			return {};
		});
	api.Function("WaitUntil", {"isTrue"}, "In a function started with self:Run: continues when isTrue() returns true.",
		[](ScriptCall& call, LuaFunction isTrue) -> Results
		{
			call.Game().Wait(call.L, 0, isTrue.Index);
			lua_yield(call.L, 0);
			return {};
		});
}

} // namespace Engine
