# Exporting a game

**File > Export Game...** or `Project.Export` makes a folder that is played on a computer with neither the editor nor the
engine's source nor any tools: whoever gets the folder starts the program in it.

```
My Game/
  My Game.exe      the runtime: the engine without the editor, under the game's name and with its picture
  Game.pack        all scenes and assets of the project, in one file
  Plugins/         of each plugin that has a part for games: its manifest, that part, and what it names in GameFiles
  Licences.txt     of the libraries and the font that are in the program
  msvcp140.dll ... Microsoft's C++ library, which Windows does not have by itself
```

A game is exported for the system that the editor runs on. The program finds the pack beside itself whatever it is called, so it
can be renamed.

## What it takes

What lies in the project's folder, so everything has to be saved; the window does that first. Exported are all scenes and all
assets, whether a scene uses them or not, because scripts can name any of them by its path. A file that is neither, such as a
note or the picture's own project of a painting program, stays behind.

The first thing that is looked at is the folder the game is to go to: it has to be empty or that of an earlier export, and may
neither lie in the project or beside the editor nor be a whole disk. Then these keep a project from being exported, and all of
them are said at once:

- there is no start scene, or it is not there;
- a script that Lua cannot read, a shader that cannot be compiled, or a scene that cannot be opened;
- an asset whose label is damaged, or whose file is found to be none of its kind before it is opened as a whole;
- a plugin that is used but does not work, or is not built for this system.

What is wrong but keeps nobody from playing comes back as `Problems`: something that a scene names and that is not there, an
asset that nothing reads because its plugin is not used any more, a picture or a sound that is damaged, or assets of a plugin
that may not be given away. The exported program finds most of that itself: before the folder is put into its place, it opens
every scene and every asset of the pack once (`--check`).

The folder is there as a whole or not at all. It is made beside its place and moved there at the end. If a game was exported
to the same folder before, the new one takes its place, and what somebody else put there stays: the pack has a list of the
files that are the export's own, and knows its program under another name too. What cannot be moved over keeps the old folder where it is, under another name, and
`Problems` says which.

A Debug build of the editor exports as well, for trying it out. Those games need the debug libraries of Visual Studio, which may
not be given away, and `Problems` says so.

## The pack

`Engine/Assets/Pack.h`. A list of files with their paths, and the files one behind the other, each compressed where that is
worth it and with a checksum. Not in it are the labels of assets (`Crate.glb.asset`): what they say stands in the list, so that
nothing has to be opened or searched to know which assets there are.

- **Scripts** are there as what Lua made of them, with the names of variables and the numbers of lines, so a mistake that shows
  only when somebody plays can still be found. Lua believes what is in such a file; it is only ever taken from a pack.
- **Shaders** made of nodes are there as the editor compiled them.
- **Sounds** are never compressed again, so that music is read little by little. The same goes for the files of plugins.
- Everything else is as it is in the project. Pictures are neither made smaller nor put into a form for graphics cards.

Whatever reads files of a project takes a `FileSource`: null is the disk, and a pack is one too. **A plugin that reads its own
kinds of files has to do that through `AssetSource::Files`**, or it finds nothing in an exported game (`PLUGIN.md`).

## The program

`runtime/Main.cpp` with `Engine/Player`: `PackedGame` is the game without a window, `GamePicture` draws it, `GameWindow` is the
window with that picture in it and gives the game what is pressed, and `Player` has all of them, the graphics card and the
speakers. All of it is in `engine`, so tests can use it. The editor has a `GameWindow` too, for a game that is played in a new
window (`WINDOW.md`).

- The window comes when the first picture is ready. Its size, full screen and the picture for the program are **Project Settings >
  Window**. Alt and Enter change to the whole screen and back.
- A game whose window is put away waits, unless others play in it or may ask it in (`NETWORKING.md`). One that only lost the focus goes
  on, with all keys let go.
- Plugins that connect it to other players do so before the graphics card is opened: Steam's overlay needs that order.
- What belongs to the player lies in their own folder, `%LOCALAPPDATA%/My Game`: `Log.txt` (and that of the time before),
  `Input.json` with the keys they chose, and in `Saves` what scripts keep with `Game.Save`.
- If it cannot be played it says why in a message box.

```
"My Game.exe" --check            opens everything once: {"Problems": [...]}
"My Game.exe" --replay <file>    plays what the file says was pressed, unseen, unheard, as fast as it can
"My Game.exe" --hidden --rounds 60   the real window and its pictures, but not shown
--with-others     with one of the last two: the game reaches others as it does for a player, and a recording is played in real time
```

Those three open no window, print their answer as one line of JSON, and end with 1 if it cannot be played at all. Whatever plugins
print goes to the error output, so that the answer stays alone. They know no player: the keys are the project's own, plugins get an
empty folder that is removed at the end, nothing is written into anybody's, and without `--with-others` there is no network: nobody's friends
are to see a test play. An option that does not exist is an error; anything
else, such as a file that was dropped onto the program, is noted in the log and given to the services that know other players: Steam says so
where an invitation leads. A recording:

```json
{
  "Seed": 1, "Steps": 240, "Width": 1280, "Height": 720,
  "Input": [
    { "Step": 30, "Control": "Space", "Value": 1 },
    { "Step": 34, "Control": "Space", "Value": 0 },
    { "Step": 60, "Pointer": [640, 360] },
    { "Step": 90, "Click": "00000000000000a4" }
  ],
  "Pictures": [{ "Step": 120, "File": "After two seconds.png" }]
}
```

`Step` counts from 1, and nothing can come after the last of `Steps`. `Control` is named as in `Play.Press`, `Click` is the
entity of a button as in `Play.Click`. The answer has the `Steps` that were played, whether the game ended itself, its
`Scene`, what scripts `Said` and all `Problems`. The same recording gives the same game each time, and the same as the
editor with that seed: `tests/Editor/TestExport.cpp` relies on it. With others in it that cannot be: they come when they come.

## Three games to prove it

`tests/Proof` has three games that were made with nothing but the tools of the automation interface: falling blocks (`Blocks`),
a figure in 3D that pushes, climbs and jumps its way over islands (`Islands`), and a flat game with a fox (`Acorns`). Of each
there are the calls that make it (`Build.json`, `Scripts`), what was pressed to play it from its title to its end and out of it
(`Play.json`), and what its scripts said meanwhile (`Said.txt`). `UnitTests.ProofBlocks`, `ProofIslands` and `ProofAcorns` make
them, export them, play them and compare every line. A project gets other ids each time it is made, so these recordings name
buttons as `Build.json` does: `$TitlePlay` is what the step that keeps `TitlePlay` has made. The suites of the same names in
`RenderTests` compare a picture of each, and leave the games in `tests/Output/<build>/Games`, where one can play them. Those of
a Release build are the fast ones.

What made them is in `tools/ProofGames`: for each game one script that writes down its calls, and one that plays it by looking
where things are. **After a change to physics, to the order in which things happen or to random numbers they have to be played
again**; `ProofGame.py` says how.

## What a build of the editor needs for it

The folder `Player` beside `editor`, with all that goes along with every game. `runtime/CMakeLists.txt` fills it. A library that
is added to the engine and asks for its licence to go along gets a line there.
