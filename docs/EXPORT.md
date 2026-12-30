# Exporting a game

**File > Export Game...** or `Project.Export` makes a folder that can be played on a computer without the editor, the
engine's source or any tools: whoever gets the folder starts the program in it.

```
My Game/
  My Game.exe      the runtime: the engine without the editor, under the game's name and with its picture
  Game.pack        all scenes and assets of the project, in one file
  Plugins/         of each plugin that has a part for games: its manifest, that part, and what it names in GameFiles
  Licenses.txt     of the engine, and of the libraries, the font and the emojis that are in the program
  msvcp140.dll ... Microsoft's C++ library, which Windows does not have by itself
```

A game is exported for the system that the editor runs on. The program finds the pack beside itself whatever it is called, so it
can be renamed.

## What it takes

The export takes what is in the project's folder, so everything has to be saved; the window does that first. All scenes and
all assets are exported, whether a scene uses them or not, because scripts can name any of them by its path. A file that is neither,
such as a note or the project file of a painting program, is left out.

The target folder is checked first: it has to be empty or that of an earlier export, and must not be in the project, beside the
editor, or a whole disk. Then the following keep a project from being exported, and all of them are reported at once:

- no start scene is set, or it is missing;
- a script that Lua cannot read, a shader that cannot be compiled, or a scene that cannot be opened;
- an asset whose label is damaged, or whose file is at first glance not one of its kind;
- a plugin that is used but does not work, or is not built for this system.

What is wrong but keeps nobody from playing comes back as `Problems`: something that a scene names but that is missing, an
asset that nothing reads because its plugin is no longer used, a picture or a sound that is damaged, a plugin's assets
that may not be redistributed, or files of the project that were copied from such assets (`Asset.MakeEditable`). The exported
program finds most of that itself: before the folder is moved into place, it opens every scene and every asset of the pack once
(`--check`).

A plugin's asset that the user has replaced is in the pack by its id only, together with what replaces it. The game therefore
does not need the plugin's library for it, which the player may not have. If the replacement is missing as well, `Problems` says so.

The folder is there as a whole or not at all: it is made beside its final place and moved there at the end. If a game was
exported to the same folder before, the new one replaces it, and what somebody else put there stays: the pack has a list of the
files that are the export's own, and recognizes its program even if it was renamed. If something cannot be moved over, the old
folder is kept, under another name, and `Problems` says which.

A Debug build of the editor exports as well, for trying it out. Those games need the debug libraries of Visual Studio, which may
not be redistributed, and `Problems` says so.

## The pack

`Engine/Assets/Pack.h`. A list of files with their paths, and the files one behind the other, each compressed where that is
worth it and with a checksum. The labels of assets (`Crate.glb.asset`) are not in it: what they say is in the list, so that
nothing has to be opened or searched to know which assets there are.

- **Scripts** are there as Lua bytecode, with the names of variables and the line numbers, so an error that shows
  only when somebody plays can still be found. Lua trusts what is in such a file, so bytecode is only ever loaded from a pack.
- **Shaders** made of nodes are there as the editor compiled them.
- **Sounds** are never compressed again, so that music can be streamed. The same goes for the files of plugins.
- **Textures on Windows** include the copies described in `RENDERER.md`. Export prepares them even for assets the editor
  never drew. It checks materials (also those in models), shader graphs, scenes, prefabs and particles. A picture with no
  known use is prepared as a sprite for scripts. A picture can have several copies for different uses.
- The original files stay in the pack. This keeps pixels available to plugins, sheet readers and uses chosen by scripts
  that could not be predicted. `KeptTextures` looks up the exact use and falls back to the source if needed. The game
  needs no encoder. A smaller footprint on the card can therefore mean a larger pack.

Whatever reads files of a project takes a `FileSource`: null is the disk, and a pack is one too. **A plugin that reads its own
kinds of files has to do that through `AssetSource::Files`**, or it finds nothing in an exported game (`PLUGIN.md`).

## The program

`runtime/Main.cpp` with `Engine/Player`: `PackedGame` is the game without a window, `GamePicture` draws it, `GameWindow` is the
window with that picture in it and gives the game what is pressed, and `Player` has all of them, the graphics card and the
speakers. All of it is in `engine`, so tests can use it. The editor has a `GameWindow` too, for a game that is played in a new
window (`WINDOW.md`).

- The window opens when the first frame is ready. Its size, full screen and the program's icon are set in **Project Settings >
  Window**. Alt+Enter switches to full screen and back.
- A game whose window is minimized pauses, unless others play in it or may invite it (`NETWORKING.md`). One that only lost
  the focus keeps running, with all keys released.
- Plugins that connect it to other players do so before the graphics card is opened: Steam's overlay needs that order.
- What belongs to the player is in their own folder, `%LOCALAPPDATA%/My Game`: `Log.txt` (and the previous one),
  `Input.json` with the keys they chose, and in `Saves` what scripts save with `Game.Save`.
- If the game cannot be played, a message box says why.

```
"My Game.exe" --check            opens everything once: {"Problems": [...]}
"My Game.exe" --replay <file>    plays what the file says was pressed, unseen, unheard, as fast as it can
"My Game.exe" --hidden --rounds 60   the real window and its pictures, but not shown
--with-others     with one of the last two: the game reaches others as it does for a player, and a recording is played in real time
```

Those three open no window, print their answer as one line of JSON, and exit with 1 if the game cannot be played at all. Whatever
plugins print goes to the error output, so that the answer stands alone. They use no player's data: the keys are the
project's own, plugins get an empty folder that is removed at the end, nothing is written into a player's folder, and without
`--with-others` there is no network, so that nobody's friends see a test run. An option that does not exist is an error; anything
else, such as a file that was dropped onto the program, is noted in the log and passed to the services that connect players:
this is how Steam says where an invitation leads. A recording:

```json
{
  "Seed": 1, "Steps": 240, "Width": 1280, "Height": 720,
  "Input": [
    { "Step": 30, "Control": "Space", "Value": 1 },
    { "Step": 34, "Control": "Space", "Value": 0 },
    { "Step": 60, "Pointer": [640, 360] },
    { "Step": 90, "Click": "00000000000000a4" },
    { "Step": 100, "Click": "00000000000000a7", "Text": "Ada" }
  ],
  "Pictures": [{ "Step": 120, "File": "After two seconds.png" }]
}
```

`Step` counts from 1, and nothing can come after the last of `Steps`. `Control` is named as in `Play.Press`, `Click` is the
entity of a button or an input field as in `Play.Click`, and `Text` is typed into the field that was clicked last. The answer has the `Steps` that were played, whether the game ended itself, its
`Scene`, what scripts `Said` and all `Problems`. The same recording gives the same game each time, and the same as the
editor with that seed: `tests/Editor/TestExport.cpp` relies on it. With other players in it that is impossible, because their
timing varies.

## Three games to prove it

`tests/Proof` has three games that were made with nothing but the tools of the automation interface: falling blocks (`Blocks`),
a 3D character that pushes, climbs and jumps its way over islands (`Islands`), and a 2D game with a fox (`Acorns`). For each
there are the calls that make it (`Build.json`, `Scripts`), what was pressed to play it from its title to its end and to quit it
(`Play.json`), and what its scripts said meanwhile (`Said.txt`). `UnitTests.ProofBlocks`, `ProofIslands` and `ProofAcorns` make
them, export them, play them and compare every line. A project gets new ids each time it is made, so these recordings name
buttons as `Build.json` does: `$TitlePlay` is what the step that keeps `TitlePlay` has made. The suites of the same names in
`RenderTests` compare a picture of each, and leave the games in `tests/Output/<build>/Games`, where one can play them. Those of
a Release build are the fast ones.

What made them is in `tools/ProofGames`: for each game one script that writes down its calls, and one that plays it by looking
where things are. **After a change to physics, to the order in which things happen or to random numbers they have to be played
again**; `ProofGame.py` says how.

## What a build of the editor needs for it

The folder `Player` beside `editor`, with everything that is shipped with every game. `runtime/CMakeLists.txt` fills it. A
library that is added to the engine and requires its license to be included gets a line there.
