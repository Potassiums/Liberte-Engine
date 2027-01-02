# Working on this code

Read `docs/STATUS.md` first: it says where the work stands. `docs/SPEC.md` is the user's brief and decides; `docs/DECISIONS.md`
says how it is read where it is silent or contradicts itself.

## Commands

| | Windows | Linux |
|---|---|---|
| Configure | `cmake --preset windows` | `cmake --preset linux` |
| Build | `cmake --build --preset windows-debug` | `cmake --build --preset linux-debug` |
| Test | `ctest --preset windows-debug -j 6` | `ctest --preset linux-debug -j 6` |
| One suite | `ctest --preset windows-debug -R UnitTests.Core` | `ctest --preset linux-debug -R UnitTests.Core` |
| One case | in `build/windows/bin/Debug`: `TestStarter UnitTests --test-case="*undo*"` | `UnitTests --test-case="*undo*"` |
| Sanitizers | presets `windows-asan` (address) | `linux-sanitize` (address and undefined behaviour) |
| Format | `cmake -P tools/Format.cmake` (check only: `cmake -DCHECK=ON -P tools/Format.cmake`) | the same |
| Validation layers | `cmake -P tools/BuildValidationLayers.cmake`, once | package `vulkan-validationlayers` |

Fewer processes while other work runs: `cmake --build --preset windows-debug -- -m:6 -p:MultiProcMaxCount=6`.

To use the editor yourself: `editor --mcp` (`README.md`). For a quick look, pipe a few lines of MCP into it through `TestStarter`.

## Layout

- `engine/`: static library. `Engine/Core` (results, log, files, JSON, ids, pictures), `Engine/Math`, `Engine/Reflect`
  (described types and their values), `Engine/World` (entities, components, scene files, and prefabs: read
  `docs/PREFABS.md`), `Engine/Input`, `Engine/Platform` (window), `Engine/Assets` (the database, glTF, materials, textures),
  `Engine/Animation` (skeletons, clips and what plays them: read `docs/ANIMATION.md`), `Engine/Sky` (the atmosphere: read
  `docs/ATMOSPHERE.md`), `Engine/ShaderGraph` (materials made of nodes: read `docs/SHADERS.md`), `Engine/Render` (device,
  swapchain, and the renderer with its `Shaders`: read `docs/RENDERER.md`; light that bounces and the scene for rays: read
  `docs/GLOBAL_ILLUMINATION.md`; shadows and mirror images by rays: read `docs/RAYTRACING.md`; sprites and tile maps: read `docs/2D.md`),
  `Engine/Modelling` (meshes and lines that are made in the editor: read `docs/MODELLING.md`), `Engine/Physics` (what is
  solid, what moves and what holds together: read `docs/PHYSICS.md`, and for characters that fall `docs/RAGDOLLS.md`; Jolt is
  used nowhere else), `Engine/Particles` (effects that the graphics card moves: read `docs/PARTICLES.md`), `Engine/Terrain`
  (ground that can be shaped and painted: read `docs/TERRAIN.md`), `Engine/Audio` (sounds, where they are, and what comes
  out: read `docs/AUDIO.md`; miniaudio is used nowhere else), `Engine/Interface` (what a player sees on the screen, fonts and text: read `docs/INTERFACE.md`),
  `Engine/Network` (messages between games, who is in a session, lobbies, and the network of a game: read `docs/NETWORKING.md`;
  ENet is used nowhere else), `Engine/Script` (what scripts in Lua do in a game: read `docs/LUA.md`; Lua and sol2 are used
  nowhere else), `Engine/Game`
  (projects, and the simulation that plays them), `Engine/Player` (what plays an exported game: read `docs/EXPORT.md`),
  `Engine/PluginApi` (what plugins see of all this) and `Engine/Plugin` (what loads them: read `docs/PLUGIN.md`). `Core`
  without log, `Math` and `Reflect` are `engine_base`, a library that plugins link too, so it must keep no state
- `editor/`: `editor_core`, a library with everything (`Editor/Session.h`, `Editor/Commands`, `Editor/View` (the camera,
  picking and the gizmo's logic), `Editor/Modelling` (the geometry behind modelling), `Editor/Animation` (what is done to
  clips and graphs while they are edited), `Editor/ShaderGraph` (compiles shaders and keeps them), `Editor/Textures`
  (resizes and compresses pictures for the card on Windows: `docs/RENDERER.md`), `Editor/Light` (bakes light
  beside the work), `Editor/Audio` (what is
  heard of the editor, and what a scene would sound like), `Editor/GameInterface` (where things on a game's screen lie, and
  what a drag makes of that), `Editor/Tiles` (brushes and strokes on a map of tiles), `Editor/Terrain` (writes the ground's
  files, reads pictures of heights), `Editor/Script` (what scripts can call, in words), `Editor/Export` (makes a game's
  folder), `Editor/Window` (all that the user sees: read `docs/WINDOW.md`), `Editor/Automation`, `Editor/PluginApi`,
  `Editor/Plugin`), `editor`, the program, and `Resources`: the pictures and starters that lie beside it
- `runtime/`: the program of an exported game: links `engine`, contains no editor code, and lies with all that goes along with a
  game in `Player` beside the editor
- `tests/`: `Unit` and `Editor` (no graphics card), `Programs` (starts the real editor; Windows only), `Render` (needs a
  card), `Plugins` (built for the tests), `Projects` (a small game, and one that uses everything there is), `Proof` (games
  that are made and played anew by each run: `docs/EXPORT.md`), `Assets` (what they draw), `References` (accepted pictures),
  `Output` (not in git)
- `plugins/Steam`: a plugin that comes with the engine. Built with `-DSTEAMWORKS_SDK=<folder>` only (`docs/NETWORKING.md`)
- `cmake/`, `tools/` (among them the scripts that make the models in `tests/Assets` and the sounds and pictures in
  `tests/Projects`, and what makes and plays the games in `tests/Proof`)

## How to add

- **A component**: a struct with a `Describe(StructBuilder<T>&)` beside it (`Engine/World/Transform.h` is the pattern),
  and one `registry.Add<T>()`. When a later change makes old files unreadable: raise `Version` and add an `Upgrade`. One
  that gets another name says with `FormerName` what it was called, and so does a field or a value of an enum. A field
  that counts only while another is set to something says so with `GoesWith`, and a list whose elements have a name with
  `KeyedBy`.
- **A command**: a struct of arguments with its `Describe`, a function that works through `EditContext`, one `AddEdit`,
  `AddAction` or, if it changes nothing, `AddQuery` (`Editor/Commands/EntityCommands.cpp`). Undo, menu, JSON-RPC method and MCP
  tool follow from that. Its notes are all an agent gets to read: say there what it cannot guess.
- **A kind of asset**: a type with `s_AssetKind`, an `AssetImporter` and one `AddImporter` in `AssetDatabase`
  (`Engine/Assets/Material.h` is the pattern for one that the editor makes). A component names it by an `AssetId` whose field has
  an `AssetKind`; checks and messages follow. It also needs a line in `s_OwnKinds` (`Editor/Plugin/WindowRegistry.cpp`), which says
  what plugins may add to it.
- **Something that is drawn**: the last part of `docs/RENDERER.md`.
- **Something scripts can call**: one `api.Function` in an `ApiOf….cpp` of `Engine/Script`, a use of it in
  `tests/Projects/Features`, whose test names what is missing, and the new `LUA_API.md` from `tests/Output`. A component needs
  nothing to be reached by scripts, but that project has each of them too.
- **A project setting**: a field of `ProjectSettings` (`Engine/Game/Project.h`). `Project.Set` and its schema follow; the row in the
  window does not (`docs/WINDOW.md`).
- **Something in the editor's window** (an action, a panel, a page): `docs/WINDOW.md`. Every page begins empty and ready to
  be worked on, without a button that has to be pressed first. **A tool of the Modelling Mode**: `docs/MODELLING.md`. **A
  node of the Shader Editor**: `docs/SHADERS.md`. **One of an Animation Graph**: `docs/ANIMATION.md`. **A tool of the
  Interface page**: a `Tool` and what it makes in `Interface.Create` (`docs/INTERFACE.md`). **A tool of the Terrain Mode**: a
  `TerrainTool`, what it does in `Sculpt` (`Engine/Terrain/Brush.cpp`), and its row in `TerrainTools`. **A module of a
  particle emitter**: `docs/PARTICLES.md`.
- **Something that happens in a game**: a `System` in `MakeEngineSystems`. It gets the length of the step and never asks the clock.
- **Something plugins can use**: a header in the list of `cmake/PluginApi.cmake`, or a function of an interface in
  `Engine/PluginApi` or `Editor/PluginApi`, and a use of it in `tests/Plugins/Example`. Raise the numbers in `PluginStamp.h`
  once somebody else builds plugins. Whatever calls into a plugin goes through its `PluginGuard`, and what a plugin gives out
  holds its module.
- **A transport**: a `Transport` that keeps to the promises in its header, and a line that gives it to `CheckContract` in
  its test (`tests/Unit/TransportContract.h`; `docs/NETWORKING.md`). A plugin adds one with `AddTransport`, and a place where games find each
  other, a `LobbyService`, with `AddLobbyService`. Bytes from the network are read with a `PacketReader`, never otherwise.
- **A program**: `Engine::SendFailuresToStderr()` is the first line of its `main`, and `ApplyProjectOptions` its last in CMake.
- **A test suite**: `TEST_SUITE_BEGIN("Name")` and a line in `tests/CMakeLists.txt`; a test fails when the line is missing.

## Rules

- No test opens a window or plays a sound: somebody is working on this computer. On Windows start test programs through `ctest` or
  `TestStarter`, never directly, because a missing DLL opens a window before `main` can prevent it. Windows of tests are made
  with `Visible = false`, and `editor` is started with `--headless`, `--mcp`, `--hidden` or `--compile-shaders`: without an
  option it opens its window. `--sound` is for people only. What something sounds like is read off its samples (`docs/AUDIO.md`).
- No test is heard outside this computer: the test programs set `ENGINE_ONLY_THIS_COMPUTER`, and whatever opens a socket has to keep to it
  (`IsOnlyThisComputer` in `Engine/Network/OnlyThisComputer.h`). None starts the real Steam either: `tests/Plugins/LocalSteam` stands in for it.
- `engine` knows nothing of `editor`. Neither includes anything a plugin brings. Nothing here names a particular game.
- Every edit goes through the command layer, from the GUI, the automation interface and plugins alike.
- A component is registered once; serialization, inspector, Lua and automation follow from that.
- What a user can get wrong returns `Result<T>` with a message that says what is wrong and what would be valid, with file and
  line where there are any. `assert` is for mistakes in this code only.
- The product's name is written in `cmake/Product.cmake` and nowhere else in the code. `ProductFileName`, without the accent, is
  for files, folders and command lines.
- Space is right-handed, +Y up, metres, forward -Z, column vectors, reversed depth (`Engine/Math/Math.h`).
- Drawing goes through NVRHI. Only `GraphicsDevice` and `Swapchain` call Vulkan.
- A new library goes into `cmake/Dependencies.cmake` with commit and checksum, and into `THIRD_PARTY.md`. One that the brief does
  not name needs the user's yes first.

## Style

The brief's section 8, kept by `.clang-format`. `PascalCase` for types, functions, namespaces, files and public fields;
`camelCase` for locals and parameters; `m_PascalCase` private members; `s_PascalCase` statics; tabs; braces on their own line.
Comments explain why. No commented-out code; no TODO without an entry in `docs/STATUS.md`.

## Before a commit

1. Format, build with no warnings, run the tests.
2. Read the whole diff: correctness, style, missing tests, leftovers.
3. A new or changed reference picture: look at it yourself.
4. A bug fix begins with a test that fails without it.
5. `git config user.email` must be the GitHub noreply address, never a private one.

Say what was run and what was only compiled. Never weaken a test to make it pass.
