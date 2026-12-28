#include "Editor/Commands/PlayCommands.h"

#include "Editor/Commands/Answers.h"
#include "Editor/Session.h"

#include <format>

namespace Engine::Editor
{

namespace
{

struct StartArguments
{
	bool Paused = false;
	uint64_t Seed = 1;
};
void Describe(StructBuilder<StartArguments>& type)
{
	type.Name("StartArguments");
	type.Field("Paused", &StartArguments::Paused,
		{.Note = "True: the game waits for Play.Step or Play.Resume, so that every run is the same"});
	type.Field("Seed", &StartArguments::Seed,
		{.Note = "The seed for all random numbers in scripts: the same seed and the same input give the same game. 0: "
				 "a different one each time"});
}

struct StepArguments
{
	int Frames = 1;
};
void Describe(StructBuilder<StepArguments>& type)
{
	type.Name("StepArguments");
	type.Field("Frames", &StepArguments::Frames, {.Min = 1, .Max = 1'000'000});
}

struct ControlValue
{
	InputControl Control = InputControl::Space;
	float Value = 1;
	int Device = 0;
};
void Describe(StructBuilder<ControlValue>& type)
{
	type.Name("ControlValue");
	type.Field("Control", &ControlValue::Control, {.IsRequired = true});
	type.Field("Device", &ControlValue::Device,
		{.Note = "0: chosen automatically: keyboard, mouse or the first gamepad. Gamepads start at 3", .Min = 0});
	type.Field("Value", &ControlValue::Value,
		{.Note = "Keys and buttons: 1 pressed, 0 released. Sticks: -1 to 1, triggers: 0 to 1. MouseX, MouseY, WheelX "
				 "and WheelY: the distance moved"});
	type.Check(
		[](const ControlValue& input) -> Result<void>
		{
			if (input.Device && std::min(input.Device, FirstGamepadId) != DefaultDevice(input.Control))
				return Error{"use device 1 for the keyboard, 2 for the mouse, or 3 and up for gamepads"};
			return {};
		});
}

struct PressArguments
{
	std::vector<ControlValue> Controls;
};
void Describe(StructBuilder<PressArguments>& type)
{
	type.Name("PressArguments");
	type.Field(
		"Controls", &PressArguments::Controls, {.Note = "In the order in which they happen", .IsRequired = true});
}

struct PointerArguments
{
	vec2 Position{0.0f};
};
void Describe(StructBuilder<PointerArguments>& type)
{
	type.Name("PointerArguments");
	type.Field("Position", &PointerArguments::Position,
		{.Note = "From the top left corner of the game's view, whose size Play.Read returns",
			.Unit = "pixels",
			.IsRequired = true});
}

struct TypeArguments
{
	std::string Text;
	EntityId Entity;
};
void Describe(StructBuilder<TypeArguments>& type)
{
	type.Name("TypeArguments");
	type.Field("Text", &TypeArguments::Text, {.IsRequired = true});
	type.Field("Entity", &TypeArguments::Entity,
		{.Note = "The InputField to type into. Null: the one that is being typed into already"});
}

struct ClickArguments
{
	EntityId Entity;
};
void Describe(StructBuilder<ClickArguments>& type)
{
	type.Name("ClickArguments");
	type.Field(
		"Entity", &ClickArguments::Entity, {.Note = "An entity with a Button or an InputField", .IsRequired = true});
}

struct ParameterArguments
{
	EntityId Entity;
	std::string Name;
	Json Value;
};
void Describe(StructBuilder<ParameterArguments>& type)
{
	type.Name("ParameterArguments");
	type.Field("Entity", &ParameterArguments::Entity, {.IsRequired = true});
	type.Field("Name", &ParameterArguments::Name, {.Note = "The name of a parameter of its graph", .IsRequired = true});
	type.Field("Value", &ParameterArguments::Value,
		{.Note = "A number, or true and false. A trigger that is set to true stays on for one step. For a Vec3 three "
				 "numbers, as in [0, 1.6, 2]. For a Quat the degrees around X, Y and Z, as in [0, 90, 0], or x, y, z "
				 "and w",
			.IsRequired = true});
}

Result<Json> ReadGame(const Session& session)
{
	const Simulation* game = session.Game();
	Json out = Json::MakeObject({{"State", !game ? "Stopped" : session.IsPaused() ? "Paused" : "Playing"}});
	if (!game)
		return out;
	Json players = Json::MakeArray();
	for (int i = 1; i <= game->Input().Count(); ++i)
	{
		const auto& reader = *game->Input().ForPlayer(i);
		Json actions = Json::MakeObject();
		for (const InputAction& action : reader.Map().Actions)
		{
			const ActionState& state = *reader.Find(action.Name);
			actions.Set(action.Name,
				Json::MakeObject({{"Value",
									  action.Kind == ActionKind::Vector ? ToJson(state.Value) : Json(state.Value.x)},
					{"IsDown", state.IsDown}, {"WasPressed", state.WasPressed}, {"WasReleased", state.WasReleased}}));
		}
		if (i == 1)
			out.Set("Actions", actions);
		players.Append(
			Json::MakeObject({{"Player", i}, {"Profile", game->Input().Profile(i)}, {"Actions", std::move(actions)}}));
	}
	out.Set("Step", game->StepCount());
	out.Set("Seconds", game->Seconds());
	out.Set("Picture", ToJson(game->Interface().Pixels()));
	out.Set("Pointer", ToJson(game->Input().Pointer()));
	out.Set("Players", std::move(players));
	out.Set("Devices", ToJson(game->Input().Devices()));
	out.Set("Rebinding", ToJson(game->Input().State()));
	out.Set("Scene", TextOrNull(game->Scripts().Scene()));
	const ScriptCounts scripts = game->Scripts().Counts();
	out.Set("Scripts", Json::MakeObject({{"Running", scripts.Running}, {"Stopped", scripts.Stopped}}));
	out.Set("HasEnded", game->WantsToQuit());
	return out;
}

} // namespace

void AddPlayCommands(CommandRegistry& commands, Session& session)
{
	commands.AddAction<StartArguments>({"Play.Start", "Play",
										   "Plays a copy of the open scene as it is now: Play.Stop leaves the scene "
										   "exactly as it was. The scene cannot be edited while the game is running."},
		[&](const StartArguments& arguments) { return EmptyOr(session.StartGame(arguments.Paused, arguments.Seed)); });
	commands.AddAction<NoArguments>({"Play.Stop", "Stop", "Stops the game. The scene is as it was before Play.Start."},
		[&](const NoArguments&) { return EmptyOr(session.StopGame()); });
	commands.AddAction<NoArguments>({"Play.Pause", "Pause", "Pauses the game."},
		[&](const NoArguments&) { return EmptyOr(session.PauseGame(true)); });
	commands.AddAction<NoArguments>({"Play.Resume", "Resume", "Resumes a paused game."},
		[&](const NoArguments&) { return EmptyOr(session.PauseGame(false)); });
	commands.AddAction<StepArguments>(
		{"Play.Step", "Step",
			"Pauses the game and advances it by an exact number of frames, each one step of the simulation (the "
			"project's StepsPerSecond, 60 by default). Returns the number of steps since the start, how many scripts "
			"were stopped by an error (Script.Problems lists them), and whether the game has ended itself."},
		[&](const StepArguments& arguments) -> Result<Json>
		{
			if (const Result<void> good = session.StepGame(arguments.Frames); !good)
				return good.GetError();
			const Simulation& game = *session.Game();
			return Json::MakeObject({{"Step", game.StepCount()}, {"StoppedScripts", game.Scripts().Counts().Stopped},
				{"HasEnded", game.WantsToQuit()}});
		});
	commands.AddAction<PressArguments>(
		{"Play.Press", "Press keys",
			"Presses and releases keys and buttons, tilts sticks and moves the mouse, as a player would. This takes "
			"effect in the next step. A pressed key stays pressed until it is released. Letters are typed with "
			"Play.Type: while an InputField has the focus (Interface.Read: IsFocused) the game gets no keys except F1 "
			"to F12."},
		[&](const PressArguments& arguments)
		{
			std::vector<InputEvent> events;
			for (const ControlValue& control : arguments.Controls)
				events.push_back({control.Control, control.Value, {}, control.Device});
			return EmptyOr(session.SendInput(events));
		});
	commands.AddAction<PointerArguments>({"Play.MovePointer", "Move pointer", "Moves the mouse pointer to a position."},
		[&](const PointerArguments& arguments) { return EmptyOr(session.MovePointer(arguments.Position)); });
	commands.AddAction<ClickArguments>(
		{"Play.Click", "Click button",
			"Clicks a Button of the game's interface, as the mouse or Enter would, wherever it is on the screen. This "
			"takes effect in the next step. An InputField gets the focus, with all of its text selected. Returns an "
			"error with the reason if a player could not click it now. Interface.Read lists both."},
		[&](const ClickArguments& arguments) { return EmptyOr(session.ClickInGame(arguments.Entity)); });
	commands.AddAction<TypeArguments>(
		{"Play.Type", "Type text",
			"Types into an InputField of the game's interface, in place of the text that is selected in it: all of it, "
			"if the field was not being typed into before. Returns the Text that is in it then, without the characters "
			"that it does not accept. Press Enter with Play.Press to submit it (Ctrl+Enter if it IsMultiline), or "
			"Escape to cancel. Until then, or "
			"until something else is clicked, the field keeps the keyboard from the game."},
		[&](const TypeArguments& arguments) -> Result<Json>
		{
			const Result<std::string> text = session.TypeInGame(arguments.Text, arguments.Entity);
			if (!text)
				return text.GetError();
			return Json::MakeObject({{"Text", *text}});
		});
	commands.AddAction<ParameterArguments>(
		{"Play.SetParameter", "Set animation parameter",
			"Sets a parameter of the animation graph of a character in the game, as the game's own code would. This "
			"takes effect in the next step. Animator.Read shows the result."},
		[&](const ParameterArguments& arguments)
		{ return EmptyOr(session.SetGameParameter(arguments.Entity, arguments.Name, arguments.Value)); });
	commands.AddQuery<NoArguments>(
		{"Play.Read", "Game state",
			"Returns whether the game is running or paused, the number of steps so far, and the values of the "
			"project's input actions in the last step. Picture is the size of the player's view in pixels. Scene is "
			"the current scene: scripts can load another one. Entity.Read returns the game's entities."},
		[&](const NoArguments&) { return ReadGame(session); });
}

} // namespace Engine::Editor
