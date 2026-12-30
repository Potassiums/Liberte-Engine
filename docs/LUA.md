# Scripts

What happens in a game is written in scripts in Lua 5.4. This page explains how they work; [LUA_API.md](LUA_API.md) lists all that
they can call and is made from the bindings. Lua and sol2 stay inside `Engine/Script`, and nothing of them is in its headers.

```lua
-- Scripts/Coin.lua
local Coin = {}
Coin.Values = {
	{"Points", 1, Min = 0, Whole = true, Note = "What it is worth"},
	{"Taken", Kind = "Sound"},
}

function Coin:Update(seconds)
	local transform = self.Entity.Transform
	transform.Rotation = Rotation.Degrees(0, 90 * seconds, 0) * transform.Rotation
end

function Coin:OnTouch(touch)
	if touch.Other and touch.Other.Name == "Player" then
		Shared.Score = (Shared.Score or 0) + self.Points
		if self.Taken then Sound.PlayAt(self.Taken, self.Entity.WorldPosition) end
		self.Entity:Destroy()
	end
end

return Coin
```

`tests/Projects/Lanterns` is a small game that is made of nothing else, `tests/Projects/Features` uses everything there is.

## Parts

| | Where | |
|---|---|---|
| `Scripts`, `Script` | `Script/Script.h` | The component: which scripts an entity has and the values they were given. The asset: a `.lua` file |
| `ScriptWorld` | `Script/ScriptWorld.h` | All scripts of one game. The simulation knows only this |
| `ScriptGame` | `Script/ScriptGame.h` | What is behind it: which entity has which script, callbacks, timers, reloading, other scenes |
| `ScriptState` | `Script/ScriptState.h` | One Lua state: its limits, its errors with their places, `require` |
| `ScriptClass`, `ScriptForm` | `Script/` | Which values a script's table asks for, and these as a described type, for Details |
| `ScriptApi`, `ScriptBind` | `Script/` | What scripts can call. A function is bound and described in one place, `ApiOf….cpp` |
| `ScriptBook` | `Script/ScriptBook.h` | Reads scripts without a game: their values, callbacks and errors |
| `ApiText` | `Editor/Script/ApiText.h` | The reference, and the annotations for text editors, made from the bindings |

**To add something scripts can call**: one `api.Function` in the `ApiOf….cpp` it belongs to, with a note that says what cannot
be guessed. Types and checks are read off the C++ function. Then use it in `tests/Projects/Features` (a test names what is
missing) and copy the new `LUA_API.md` from `tests/Output`. **A component needs nothing**: scripts read and change all fields
of its description, also when it comes from a plugin.

## Writing one

- **A file returns a table**, and what is in that every entity with the script can do. `self` is the table of one entity: what
  the script remembers goes in there. `self.Entity` is the entity.
- **`Values`** are what can be set for each entity: in Details, by `Script.SetValues`, or as the second argument of
  `AddScript`. Each is there as `self.Name` before `Create` runs. The start value says what it is: a number, true or false, a
  text, a vector, a color, a rotation or an asset. `Whole = true` makes a number a whole one, `Choices` a text one of a few,
  and `Kind = "Entity"` or a kind of asset names what has no start value and may be `nil`. Numbers without `Whole` are always
  floating, so `5` prints as `5.0`. A scene keeps only what differs from the script, so a new start value in the script
  applies to all that did not set their own.
- **What the engine calls** is in the table `Script` of the reference. A name that is nearly one of them gets a hint.
- **Components** are there by their names and are the real ones, no copies: `self.Entity.RigidBody.Velocity = Vec3(0, 5, 0)`. Fields
  that only fit together are changed together: `joint:Change{ Min = 10, Max = 20 }`.
- **Vectors, colors and rotations are like numbers**: never changed, only replaced. So `transform.Position.y = 3` is an
  error that says how it is done: `transform.Position = transform.Position:With{ y = 3 }`. Angles are in degrees.
- **Assets** may be named by their path wherever one is wanted. A script that keeps a path no longer finds the file when it is
  renamed; a value of the script holds the asset's id and still does.
- **Time**: `self:After(2, self.Explode)`, `self:Every(0.5, self.Shoot)`, or a function that waits partway through:

  ```lua
  self:Run(function()
  	self.Entity.Joint.Target = 90
  	WaitUntil(function() return self.Entity.Joint.Travel > 85 end)
  	Wait(3)
  	self.Entity.Joint.Target = 0
  end)
  ```

  They end with their entity, so nothing has to be stopped by hand.
- **Other scripts**: `World.Find("Door"):Script("Door"):Open()` is the other one's `self`. What all scripts share goes into
  `Shared`, which is also kept when another scene starts. `require "Scripts/Tools"` gives what another file returns, or a
  script that a plugin provides.
- A misspelled name is an error and not `nil`: globals, fields of components and functions are all checked, and most messages
  say what was probably meant. Only `self`, `Shared` and tables of your own take any name.

Common tasks, and what to write for them:

| For | Write |
|---|---|
| A figure that walks and jumps | `Character.Velocity` in `FixedUpdate`; `tests/Projects/Lanterns/Scripts/Player.lua` |
| A shot or a kick | `body:Push(direction * speed * body.Mass)` |
| Footsteps | `OnEvent` with `event.Name == "Step"`, then `Sound.PlayAt` |
| How high the ground is, and what lies there | `Terrain.HeightAt(place)`, `Terrain.LayerAt(place)` |
| A crater, tracks in the snow, a place to build on | `Terrain.Raise(place, 4, -1.5)`, `Terrain.Paint`, `Terrain.Flatten` |
| A door that opens | `Joint.Target`, with the Joint's `Motor` set to `Target` |
| What a character plays | `Animator.Playing`, or with an Animation Graph `animator:Set("Speed", 3)` and `animator:Fire("Jump")` |
| The time of day | `World.With("Atmosphere")[1].Atmosphere.Time = 20` |
| Another instance of something | `World.Spawn(self.Shot, place, rotation)`, where `Shot` is a value of the kind `Prefab` (`PREFABS.md`) |
| Another level | `World.Load("Scenes/Level2.scene")` |
| Points and health on the screen | `self.Words.Text.Text = "3 of 5"`, `self.Bar.Image.FillAmount = 0.6` (`INTERFACE.md`) |
| A menu that comes with Esc | A Canvas with the `Purpose` `PauseMenu` (`INTERFACE.md`), and `OnClick` in a script on it |
| A chat, a name, a password | An `InputField`, and `OnSubmit` in a script on it or above it (`INTERFACE.md`, "Input fields") |
| A setting for ray-traced shadows or reflections | `Graphics.Set({ RayTracedShadows = true })`, until the game ends (`RAYTRACING.md`) |
| Clouds for slower computers | `Graphics.Set({ CloudQuality = "Low" })`, until the game ends (`ATMOSPHERE.md`) |
| Settings and scores that are kept for the next time | `Game.Save("Settings", { Volume = 0.5 })`, `Game.Load("Settings")` |
| Playing with others | `Network.Host`, `Network.Join`, `Network.Send`, `OnMessage` (`NETWORKING.md`) |
| Finding others by a code | `Lobbies.Open`, `Lobbies.Find`, `OnLobbies` (`NETWORKING.md`) |
| Friends on Steam, and inviting them | `Lobbies.Connect`, `Lobbies.Friends`, `Lobbies.Invite`, `OnInvited` (the same) |
| A name over somebody's head | `Interface.FromWorld`; `tests/Projects/Features/Scripts/Screens.lua` |

## The ground

The table `Terrain` reads a level's ground and changes it while the game runs.

- **Which one**: the one whose ground is nearest, straight below or above the place. With several terrains above each other, or
  for a brush that starts beside one, pass the entity as the last argument: `Terrain.HeightAt(place, self.Entity)`. A
  brush changes one terrain only, even where another one is right beside it.
- **Layers are counted from 1 to 4**, like the fields `Layer1` to `Layer4` of the component. Heights are those in the world,
  and lengths are meters there, however the entity is scaled.
- **What is dug belongs to the game**, never to the asset: the next line of the script already sees it, it stays with its
  entity, also with a copy of it, and is gone when the scene restarts or another one starts. It applies until then, even if
  `entity.Terrain.TerrainData` is set to something else meanwhile. What is to last longer has to be noted by the script, in
  `Shared`, and done again.
- What is solid follows when physics runs next: what `FixedUpdate` digs in the same step, what `Update` digs in the next one.
- Every change rebuilds the squares of 128 x 128 cells that it touches, and then what is drawn and what is solid of them. So
  one wide brush costs less than many small ones, and one that works in every step is better kept small.
- `Heights` and `SetHeights` are for whole landscapes: a small map, or hills that a script calculates. The numbers are spread
  over a rectangle and what lies between is smooth, so a few dozen of them are enough for a valley.

## A step

A game runs in steps of the same length, 1/60 s unless the project says otherwise, and nothing asks a clock. So `FixedUpdate` and
`Update` both come once in each step; the difference is what happens between them.

| Order | What happens | What scripts see |
|---|---|---|
| 1 | Clock. What other players sent is taken in | |
| 2 | Changed files are loaded; new scripts get `Create`, in the order of the outliner. `OnSessionStart`, `OnPeerJoined`, `OnMessage`, `OnPeerLeft`, `OnSessionEnd`, `OnLobbies`, `OnInvited`. `FixedUpdate` | Input of this step. Everything stands as the last step left it |
| 3 | Animation, sprites, physics | What `FixedUpdate` has set moves now: a push, a character's velocity, a joint's motor |
| 4 | `OnJointBreak`, `OnTouch`, `OnTouchEnd`, `OnEvent`, `OnTextChanged`, `OnSubmit`, `OnClick` | Of this very step. What was clicked or typed since the last one: `Button:WasClicked` and `InputField:WasSubmitted` say it from 2 on |
| 5 | Timers and what waits, then `Update` | Where everything has come to |
| 6 | What was destroyed gets `Destroy` and goes. If another scene was asked for, it begins | |
| 7 | Sound. What was sent to other players leaves | What was played in 2 to 6 begins now. It is heard from where the camera is by now |

- **`FixedUpdate` is for control, `Update` for what follows from it**: a camera that follows, or a score. What `Update` moves is
  seen by the physics in the next step. The two names are kept because everybody knows them; if `Update` ran more often than
  the game's steps, a game would depend on the screen, and two runs would differ (67).
- **`Create` runs when all values and all scripts of the scene are there**, so one can find another. What a script makes
  while the game runs gets its `Create` at once, and its first `FixedUpdate` or `Update` the next time one of them runs.
- **Destroying** takes effect once the current `FixedUpdate` or `Update` has run for all: until then the entity is there for all others, but `IsAlive` says false.
- Systems of plugins come where they say (`After = "FixedUpdate"`).
- **While a Pause Menu is open** clicks and what other players do reach all scripts, and everything else, timers as well,
  only those on the menu that is shown. For the others no time passes: `Game.Seconds` and `Game.Step` stand still, a timer has as
  long left afterward as before, and a key that was released meanwhile is reported then. The clock and row 3 are left out, and
  so are the systems of plugins. `Game.IsPaused()` says whether a game is paused.

## When something is wrong

- **An error stops that one script** of that one entity; everything else keeps running. The log says file, line and call
  stack; `Script.Problems` lists it for agents, and a double click on the line in the Output Log opens the file there. A
  thousand entities with the same error give one message with a count.
- **A call that does not end is stopped** after 100 million steps of Lua in one call, about half a second. What happens inside Lua's
  own functions counts as well (`table.move`, a pattern, a coroutine), and so do calls into the engine. If all of that is slow,
  the limit is 10 seconds.
- **Everything has a maximum**: all scripts of a game together may hold 512 MB, 250,000 entities and a million waiting
  functions. A text given to the engine has at most 1 MB, and a value or an answer with all that is in it 64 MB. Of what scripts
  write into the log, the first 16 KB of a line are kept.
- For what the engine puts into Lua itself there are 64 MB more, so a script that uses up everything is stopped and does not end
  the program. Should Lua ever fail as a whole, no script runs any more, the log says so, and the program continues.
- **Metatables are free to use, except for `__gc`**: nothing could stop what runs while memory is being cleaned up. `Destroy` is
  called when an entity goes. `getmetatable(self)` is only the script's name.
- **Scripts run in a sandbox**: no files, programs, system or native modules, no loading of compiled Lua, which could crash the
  program. A project's scripts can be tried without trusting them; its plugins cannot (`PLUGIN.md`).

## Changing scripts while the game runs

A saved file is reloaded in the next step, also when a text editor or an agent has written it. The script's functions are
replaced, `self` stays, new values get their start value, and `OnReload` is called. What `Create` did is not done again.
Files that `require` it get the new one as well. A file with an error in it changes nothing: the last good one stays in use, and
the log says where the error is, also if it is only in the `Values`. A script that was stopped resumes after any change, because
the error may have been in another file; only a function that was waiting does not, and its error stays in the list until its
script changes.

## The same game twice

`INPUT.md` describes local players, controller assignment and profiles. For deterministic input tests use an isolated
preferences path and inject the same devices and controls in order. For a replay of gameplay record the resolved actions.

The same scene, seed and keys give the same game to the last bit (67), and scripts must not break that. `math.random` starts
from the game's seed, and so does the hashing in Lua's tables: the order of `pairs` is always the same. Ids of new entities
come from the same seed. What other players send is input like the keys (`NETWORKING.md`). There is no clock and no date;
`Game.Seconds` is the game's own time. A game played in the window gets
a seed of its own each time, which the log names; `Play.Start` uses 1 unless told otherwise.

## In the editor

- **New › Script** in the Content Browser asks for a name, and only then makes the file, from a short template in which its
  table has that name; Escape makes none. The first line, `---@class Door: Script`, tells text editors what `self` is. A file
  that is renamed later keeps its text. A script is dropped onto an entity or
  onto Details, or found there by its name with **Add**. In Details its values are rows like any others.
- A double click opens it in the program that was chosen under **Edit › Project Settings › Script Editor** or with **Open With** in
  Details: Visual Studio Code, Visual Studio, Rider or any other. Without a choice it is the one with which this computer
  opens `.lua`, else one for code or for texts. The choice belongs to the user, not to the project (`ScriptEditor` in
  `Preferences`). The first time, `.lua-api/engine.lua` and `.luarc.json` are written into the project: with the Lua
  extension of Visual Studio Code, or any other editor with the Lua language server, names are completed and explained. They
  can be left out of version control.
- Agents have `Script.Create`, `Read`, `Write`, `Replace` and `Check` for the files, `Attach`, `SetValues`, `Detach`, `Switch`
  and `Reorder` for entities, `Problems` and `Run` for a running game, and `Api` for the reference.

## From plugins

What a plugin registers with `AddFunction` (`PLUGIN.md`) is there under its id:

```lua
local lifted = Plugins["example.buoys"].Raise{ Which = self.Entity, Height = 2 }
print(lifted.Position)
```

It takes one table with names, checked like the fields of a component, and any may be left out; it gives back one or nothing.
Some wait until something is over: they work like `WaitUntil`, only in a function that was started with `self:Run`. A plugin can
also call the functions of a script itself, and those may wait.
An error in the plugin counts as an error of the script that called it. The components of a plugin are there without any of this:
`self.Entity["example.buoys/Buoy"].Height = 1`, in brackets, because their names have a slash.

## Limits

On 24 December 2026, Release, Ryzen 7 7800X3D, nothing else running; `UnitTests --test-case="What scripts cost" --no-skip`:

| 1000 entities, a step | |
|---|---|
| Without scripts, all systems of the engine | 0.003 ms |
| With an `Update` that does nothing | 0.05 ms |
| Each moves on a circle: two sines, a vector, `Transform.Position` | 0.6 ms |
| Each follows another one and turns toward it | 0.9 ms |
| Each has a timer of a tenth of a second | 0.01 ms, at most 0.2 |
| To start them all | 1.5 to 6 ms |
| Their memory | 0.3 MB |
| One script that adds up a million numbers | 11 ms |

- A single call of one of Lua's functions on a text of a hundred MB cannot be interrupted: the limits are checked before and
  after it. Some seconds can pass until such a script is stopped.
- Memory that the engine holds for what scripts made, entities and their components, is not in the 512 MB.
- One Lua state serves the whole game, on one thread. Heavy arithmetic over many objects belongs in a system of a plugin, not in
  a script.
- `Content` of an `EditableMesh` can be read and replaced as a whole only.
- A script pauses a game only by showing a Pause Menu, and what it wants to do meanwhile belongs in a script on that menu.
- `Game.Quit` ends a game in the editor, and closes an exported one. There scripts are compiled Lua and not text (`EXPORT.md`), so
  nothing is reloaded.

## Tests

- *Unit*: `Scripts` (callbacks, errors, timers, reloading, seeds), `ScriptApi` (each function, and what is said about
  errors), `TerrainScripts` (reading the ground and digging in it, also from plugins), `ScriptBook` (scripts without a game,
  values), `ScriptLimits` and `ScriptEnds` (malicious scripts).
- *Editor*: `ScriptCommands`, `ScriptPanels`, and `Games`: the small game played, lost and restarted, twice the same; the
  project that uses every component and every function, which fails and names what is missing; an agent that makes a game
  through MCP, plays it and fixes it while it runs.
- *Render*: `Projects`, a picture of each of the two; `Interface`, the script's values in the window.
