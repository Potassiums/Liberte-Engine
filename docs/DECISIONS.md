# Decisions

What was chosen, why, and what was rejected. Newest questions are at the end; an entry that is overturned stays and says
by which one.

## How the brief is read

**1. Where the brief contradicts itself, its three proof tests decide** (`SPEC.md`, section 1).

- *"Prefer fewer features that work completely" against section 10's six large features.* All six are in version 1, each in
  the smallest form that is complete: imported, editable, saved, scriptable, in the automation interface, tested,
  exported. Entry 12 says what that is for each. None may delay the proof tests, except skeletal animation.
- *Milestone 0 asks for CI on Windows, section 7 for three systems.* Milestone 0 needs Windows. The workflow describes all
  three from the start. Linux and macOS are postponed: the user said on 22 December 2026 that Linux is not needed for now, and
  macOS lacks a shader compiler. Their jobs are only started by hand. The code stays free of Windows outside of the few
  places that need it, so that the way back stays short; what that is worth is only known once it runs there.
- *"Finish each milestone before the next" against work that only waits for an answer.* A milestone that lacks nothing but an
  outside step (a repository, a payment) is called "done but for ..." in `STATUS.md`, and work goes on.

**2. The name** is Liberté Engine, chosen by the user on 22 December 2026, and `liberte-engine` wherever an accent would cause
trouble. It is written in one file, `cmake/Product.cmake`. The C++ namespace is `Engine` and stays so whatever the product is
called, because renaming a namespace through all code and all plugins gains nothing.

## Foundations

**3. Libraries are fetched by CMake at configure time**, each by commit and SHA-256, archives kept in `.deps/`. Rejected:
submodules (a clone without `--recursive` fails late and oddly), a package manager (another tool to install), copies in the
repository (200 MB of history). Cost: the first configure needs the network.

**4. Own code instead of a library** for what the brief's 200-line rule covers: PNG and its compression
(`Core/Deflate`, `Core/Image`), and JSON (milestone 1), where our own reader can also name line and column in every error.
JPEG, which glTF files contain, is beyond that rule: entry 22.

**5. Vulkan is called directly only to open the device and to present** (`VulkanFunctions.h`, about 40 functions found at
run time). Everything drawn goes through NVRHI. A machine without Vulkan gets a message instead of a program that won't
start. Rejected: linking the loader (needs the SDK), vk-bootstrap (not in the table, 200 lines).

**6. The adapter is chosen, not taken**: usable (Vulkan 1.3 and the listed features), then discrete before integrated before
software, then by memory. `GraphicsDeviceDesc::Adapter` or the environment variable `ENGINE_ADAPTER` picks one by part of
its name. A refusal lists every adapter found and why it won't do.

**7. Space: right-handed, +Y up, metres, forward is -Z; column vectors; reversed infinite depth.** glTF, Jolt and glm all
fit that without a conversion. The code this project takes over is left-handed with row vectors and is converted while it
is ported. A plugin for left-handed data mirrors it when reading. Rejected: left-handed throughout, which would turn every
imported glTF scene, animation and normal map around for the sake of one plugin.

**8. Validation is part of the tests.** Rendering tests open the device with Vulkan's validation layers (with
synchronization checks) and NVRHI's own, count their errors and demand zero; one test makes mistakes on purpose to show
that they are counted. Machines without the Vulkan SDK can build the layers from Khronos' sources into `.deps/` with
`tools/BuildValidationLayers.cmake`: nothing is installed. `ENGINE_REQUIRE_VALIDATION` makes their absence a failure.

**9. Visual Studio's generator on Windows, Ninja elsewhere**, both with several configurations in one build folder. It needs
no special command prompt, so the README's commands work anywhere. Rejected: Ninja on Windows, faster but only inside a
developer prompt.

**10. References for pictures are accepted by hand.** A test writes its picture to `tests/Output` and compares; nothing
copies it to `tests/References`. Whoever changes a reference looks at it first.

## Plugins

**11. Plugins are native modules in two parts, behind an interface**, declared by a manifest, loaded per project.
The design, with what was rejected, is `PLUGIN.md`. The brief has no plugin section; these follow from its rules:

- one registration of a component drives serialization, inspector, Lua and automation, for plugins as for the engine;
- a command is registered once and gets menu entry, automation method and undo together, so there is no private path;
- an exported game takes the runtime part only;
- data of a plugin that is missing is kept and written back unchanged, never dropped.

The interface was made at the beginning of milestone 4. More about it in 56 to 58.

## Section 10: features without a milestone

**12. Where they come, and what finished means.** For each also: components registered, saved, in the inspector, in Lua and
automation, in the feature test project, exported.

| When | Feature | Finished when |
|---|---|---|
| **3A**, right after the renderer | Skeletal animation | A skinned glTF character plays, loops, cross-fades and blends clips by a parameter; events fire at their time; clips are assets with keys that can be edited (the Animation page needs that); a hundred characters of 60 joints cost under 2 ms of processor time; reference pictures at fixed times. It comes this early because the editor's Animation page and the first plugin wait for it |
| **3B**, after 3A | Atmosphere | A sky from a place, a date and a time: sun, moon with its phase, stars, clouds high up and haze, which light the scene as a picture of a sky does now, change while running without a jump, and dim what is far away. Reference pictures at fixed times of a day; under 1 ms on the development machine (43) |
| **4A**, beside the editor | 2D, a wish of the user's (59) | Sprites from pictures and sheets, animated ones, tile maps and several layers are drawn in the right order, sharp to the pixel if wanted, and edited in a flat view: placing, cutting sheets, painting tiles. A new project can be a flat one. 100,000 sprites in under 2 ms on the development machine (63 says how far that was met). On the user's word it was begun before the editor's window; the tools in that window come with it. What moves and collides in it comes with gameplay (5), the proof is Tetris and a small platformer (7) |
| **5A**, after gameplay | Particles | Emitters simulated on the graphics card: bursts, rates, curves over life, forces, sprite sheets, collision with depth, soft edges. The same seed gives the same picture. 100,000 particles in under 2 ms on the development machine |
| 6, 7 | *Export and proof as in the brief* | From here on both proof games are rebuilt and replayed as tests, so nothing later can break them unnoticed |
| **8** | Terrain | A height field up to 4096 x 4096 with levels of detail without cracks, four painted layers, collision through Jolt; sculpting and painting are commands |
| **9** | Global illumination | Diffuse light that bounces, from probes updated while running by ray queries where the card has them, and baked into an asset for cards that don't. A test room with coloured walls agrees with a path-traced reference; no light leaks through a wall 20 cm thick; a moving light is followed within half a second |
| **10** | Ray tracing | Ray-traced shadows and reflections as a setting, with shadow maps and image-based light as before where it is off or missing. Needs 9's scene structures. Tested on the development machine, and on lavapipe if its ray queries hold up |
| **11** | Networking | One server decides, clients see: marked components are replicated, Lua calls across, movement is interpolated, over UDP with its own reliable channel. The physics game from the proof runs in two processes with 100 ms delay and 5 % loss made on purpose, and both agree |
| **12** | Finish | The brief's section 11 |

Global illumination and ray tracing after the proof, not with the renderer: the proof tests don't need them, and they are the
parts most likely to differ between three systems. The renderer of milestone 3 already asks for ray queries where present, so
the device needs no change then.

## The editor

**13. The gizmo and snapping of the existing editor are ported; ImGuizmo is not fetched.** ImGuizmo is in the brief's table,
but it lacks things the user approved one by one: the 3D cursor as a pivot, eight orientations (it has two), five pivots,
snapping to vertices, edges, faces and volumes, constraint to several objects each along its own axes, right-angle snapping
to edges, and the look. The user struck it from the table on 22 December 2026.

**60. What is selected and the view belong to the session, but are no steps of the history.** An agent and the user look at
the same scene, so an agent has to be able to ask what the user means by "this one", and to show them something. Each step
remembers what was selected before it, and undoing it selects that again. Rejected: selecting as a step of its own, which
would put a dozen clicks between two changes one wants to take back.

**61. Commands never act on the selection.** They are told which entities they are for. The window fills that in. So a script or an
agent does the same thing whatever the user clicks on meanwhile.

## The core

**14. A type is described by one function beside it** (`Reflect/Type.h`): names, limits, units, notes, version. JSON, checks,
paths such as `Keys[2].Time`, storage in a world, and later inspector, Lua and automation all walk that description.
Commands and the input map use the same, so there is one way to describe data. Rejected: macros around the struct, a code
generator (another tool in the build), EnTT's own reflection (its types would show everywhere, and in every plugin).

**15. Components are stored by their description, in one kind of pool.** EnTT gives out the entity handles and keeps the sparse
sets; the components lie beside them in pages. EnTT's typed storage would need each type at compile time, and a plugin's types
are not known then: there would be two kinds of storage and two paths through everything.

**16. A component is read as a whole or kept as a whole.** One of an unknown type, of a newer version or with a field that makes no
sense stays on its entity as the JSON it was, does nothing, is reported with file and line, and is saved again unchanged.
Rejected: filling in defaults for what cannot be read, which loses the user's data at the next save.

**17. Scene files are a flat list** in the outliner's order, each entity with its parent's id; components sorted by name; every
field written, also those that have their default value, so that a changed default changes no old scene; the versions of the
component types once at the top. Ids are 64 random bits. Rotations are quaternions in files, because only that is exact;
wherever one is read, three numbers in degrees are accepted as well, for people and agents.

**18. Undo is data, not code.** A command changes the scene only through `EditContext`, which notes each change with the state before
and after as JSON. So no command has an undo function that could be wrong, one that fails halfway is taken back by the same
means, and history survives a plugin being unloaded. Its price, a component's JSON for every change, is measured in
microseconds. Rejected: command objects with `Do` and `Undo` (twice the code, and the bugs are in the second half), copies of
the whole scene (too large for a level).

**19. All of the editor but its `main` is a library**, `editor_core`, so that tests and the headless mode run the same code as the
windows. The brief asks for an executable that links `engine`; it is that, with a name for its inside.

**20. Input is a stream of events, and whoever steps has a reader of its own.** Fixed steps and frames do not come in time with each
other. With one shared "was pressed" flag a press is seen twice or not at all; with a reader each it is seen exactly once by
both. Tests and automation push the same events as the window does.

## Tests

**21. No test can open a window, whatever goes wrong.** AddressSanitizer's DLL was missing once, and Windows put an error window on
the user's screen for every test. Now each program gets that DLL beside itself when it is built, from the folder of the
compiler that built it; a compiler without it is an error while configuring. On Windows `TestStarter` starts every test: it
turns off the windows for missing DLLs and crashes, which the programs it starts inherit, and it takes a program that hangs
down with it when `ctest` stops it after five minutes. Inside the programs `SendFailuresToStderr` does the same for assertions
and `abort`. Rejected: changing the system's PATH or its error reporting, which are the user's.

## Files from outside

**22. `stb_image` reads JPEG, and only JPEG** (allowed by the user on 22 December 2026). The brief names no library for it, glTF files
usually contain JPEG pictures, and a reader of our own would be about 700 lines. All its other formats are compiled out: PNG has
our reader, which checks the file's checksums, and what is not there cannot be attacked by a damaged file. Only
`ImageJpeg.cpp` includes it. JPEG has no checksum, so a damaged picture may come out wrong instead of as an error; the tests
make sure under AddressSanitizer that it does no harm.

## Automation

**23. One registry is the only door.** What the editor can do is an edit, an action or, new with milestone 2, a query, each
registered once. The JSON-RPC methods and the MCP tools are made from that list, so none can be missing; the parity test asks
for them through a real connection all the same. Arguments, components and project settings are told as JSON Schema (draft
2020-12), made from the described types, because that is what MCP wants and agents know. A test runs values through both the
schema and the reader and demands that they agree.

**24. JSON-RPC 2.0 in HTTP POST requests, on 127.0.0.1 only.** Any language can send those, `curl` too. The server is our own,
about 200 lines: messages with a Content-Length on connections that stay open, and nothing else of HTTP. The token has 128 random
bits, is new for every run, and is handed over in the program's output and in a file only the user can read. Requests that carry
an `Origin` or a foreign `Host` are refused even with the token: a page in a browser can reach 127.0.0.1 as well. Rejected: a
library (none is in the brief's table), WebSockets (nothing here needs to be told unasked), named pipes (different on every
system, and awkward from scripts).

**25. The server runs on the main thread**, asked once per turn of the main loop, and waits there when nothing else is to do. A
command from outside is thus the same as one from a menu, and nothing needs a lock. Its price: a long command holds up the
others, as it would hold up the window.

**26. The MCP server is a client of the JSON-RPC interface** and can do nothing that is not in there. `editor --mcp` is both in one
process: the MCP half has a thread of its own and asks through the same connection as any other program. With `--attach`
it asks an editor that is running already. Both kinds of the protocol are spoken: 2026-07-28, which has no handshake, and the
versions before it, since clients of both kinds are about. Tool names have `_` for `.`, because clients allow no dots.

**27. A project is a folder with a `Project.json`.** Its settings are a described type like any component, so commands, schema,
checks and versions come with it. Changing them is an edit like any other and can be undone, but they have a file of
their own and are saved by a command of their own. With a project open, files are named by their path in it, and a path that leads
out of it, also through a link, is refused.

**28. What is played is a copy of the scene.** Stopping throws the copy away, so nothing has to be put back and nothing can be
forgotten. Edits are refused meanwhile, with the reason, because they would seem to work and then be gone. Rejected: playing
in the scene and restoring it from a file, which loses what cannot be written.

**29. A game moves in fixed steps and never asks what time it is.** Whoever runs it says how much time has passed, or asks for so many
steps. The same input gives the same game, for tests and agents as for players. After a pause of more than a quarter of
a second the rest is let go instead of made up for.

## Assets

**30. Everything names an asset by its id, and the id lies beside the file**, in a small file of its own: `Crate.glb.asset`,
with the id, the file's size and hash, and how it is imported. Renaming or moving both changes nothing for the scenes; a file
moved without its label is found again by its content; a copy with a copied label gets an id of its own. When a picture or
`.bin` file changes that a model needs, the model is read again. Rejected: paths (every rename breaks scenes), one list for
the whole project (two people's changes collide in it, and it knows nothing of what is moved in the file manager).

**31. A model's parts are read from its file and never written out.** The id of a mesh, material or texture in a glTF file
follows from the file's id and the part's name, so it is the same on every computer and after every new export from the
modelling program. Its price: a part that is renamed there is another part here, and a material in a model can only be
changed in that model, or as a copy (`Asset.Create` with `From`). Rejected: unpacking a model into files, which are out of
date after the next export.

**32. The readers for glTF and `.hdr` are our own**, about 1,000 and 180 lines, because the brief's table has no library for
them. They take what the brief asks for (meshes, nodes, materials, textures) and lights, cameras, sparse and packed numbers,
`KHR_texture_transform`, `KHR_materials_emissive_strength` and `KHR_materials_unlit`. A file that needs another extension is
refused with what to change in the export. Damaged files are tried by the thousand under AddressSanitizer.

**33. A material places all its textures in the same way.** glTF allows each a place of its own, which would cost every
material five times the numbers. A file that uses that gets the first place for all, and a warning.

**34. Asset edits are written to the disk at once and can be undone.** A material has no window that could be closed without
saving, and other programs see the same file. Undo writes the state before; if another program has changed the file since, it
is left alone and the log says so. The scene does not count as changed by it. Files that are added, moved or imported are no
steps of the history: undoing would have to delete files. So whoever has undone a step that made a file and changed the
scene or another file, and then deletes that file, cannot do the step again and is told why. A step that only changed the
deleted file is passed over.

**35. A reference to something missing is refused when it is made and kept when it was there.** So a typing error is found at
once, and a scene whose texture was lost can still be edited and saved without losing the reference.

**36. Nothing is prepared on the disk yet.** Pictures are read, and their smaller versions made, whenever a project is opened
and something first needs them; textures are not compressed on the card. That is simple, and fast enough for scenes of
today's size. Compressed textures and packed assets come with export, milestone 6, which needs them anyway.

## The renderer

How it works is in `RENDERER.md`.

**37. Forward, with a depth pass before and lamps in cells.** One shader lights solid and transparent things alike, and any
material can have its own way of doing it. Rejected: deferred, which needs a second path for everything transparent and four
large pictures for every pixel, which hurts most on the small cards that the runtime should also run on.

**38. All textures are in one table** and materials in one buffer, so drawing never waits for something to be bound, and
equal meshes are drawn at once whatever their textures are. `GraphicsDevice` only takes cards that can do that.

**39. Light is counted in glTF's units** and never rescaled to look right: lux and candela, with an exposure to fit them to a
screen. Lamps end at a range, which nature does not know, because a lamp that reaches everywhere costs everywhere.

**40. FXAA smooths edges.** The brief leaves open how. It works on a single picture, so nothing smears when things move, and
tests see the same picture every time. A better one over time (TAA) can come later behind the same setting.

**41. References come from one graphics card, and others get more room.** Two cards draw the same triangles, but filter
textures at flat angles differently. Rejected: references for each card, which nobody could keep up.

**42. A screenshot is drawn for its own sake**, not copied from a window: any size, from any place, with the window hidden or
without one. An agent gets it as a picture in the answer, which it can look at, or as a file.

**43. The atmosphere is a part of the engine, not of a plugin** (the user, 23 December 2026). The user's earlier project has
one, their own code, with nothing of a game in its method (Hillaire 2020, light from tables). It is written again on NVRHI as
a component beside `Sky`. Settings that imitate one game's skies stay in that game's plugin. It gets a step of its own
because it changes the light of everything, and because global illumination (9) needs a sky that moves.

## Animation

How it works is in `ANIMATION.md`.

**44. Joints are not entities.** A crowd has thousands of them, and nearly always one only wants to see them. What is to
follow one says so with a `JointAttachment` and is an ordinary entity otherwise. Rejected: an entity for each joint, as glTF
has it, which would fill every scene file and every list with things nobody edits there.

**45. A clip has two forms.** It is edited as curves, one for each number, with keys and handles, because that is what the
Animation page shows and what an animator thinks in. It is played as plain values over time, because that is what is fast.
The file holds the curves. Rejected: playing the curves themselves (several times the work for each joint), and editing
quaternions, which no curve can show.

**46. Rotations in curves are counted from how the joint rests**, in degrees, in the order the engine uses everywhere. So 0
means "as it stands", and the three angles of most joints stay far from where such angles jump. `Turn` goes from key to key
the shortest way round, as glTF does, so an imported clip looks the same after it was made editable.

**47. What a character does is all in its Animator**: a list of motions and the name of the one that is playing. A script,
an agent and the inspector do the same thing, set `Playing`, and fading follows by itself. `Next` covers what follows by
itself. A graph of states with conditions was rejected at first and came later, as another way to fill the same component
(98).

**48. Vertices are moved once in a picture, by a compute shader**, and then drawn like any others by every pass: shadows,
depth, surfaces. Moving them in each vertex shader would do the same work up to a dozen times and need every shader twice.
The price is memory: 48 bytes for each vertex of each character that is seen.

**49. How characters stand is computed wherever it is asked**, by an `AnimationPlayer` of whoever asks, and stored nowhere.
The renderer, the editor and the game can then never disagree, a scene that is not played shows its characters in their
motion's first moment, and `Render.Screenshot` can look ahead. It is cheap enough:
4 microseconds for a character of 60 joints.

## The atmosphere

How it works is in `ATMOSPHERE.md`.

**50. An atmosphere is one component, and replaces a sun and a sky.** Everything in it depends on the same air and the same
clock, and two suns in a scene are a mistake nobody sees at once. Rejected: a sun, a moon, a sky and fog as components that
refer to each other, which would have to be set up in the right way, by a person as by an agent.

**51. A place is a latitude.** With the hour counted by the sun of the place, longitude and time zone change nothing one could
see, and are two more things to get wrong. The moon stands as it does for Greenwich at that hour, at most half a day's
way, not quite seven degrees, off.

**52. The eye's adaptation is part of the light**, not of the exposure, and can be turned off. The light of a moonlit night
and that of a day are 400,000 times apart. With one `Exposure` for both, one of them would be black or white; with
`AutoExposure` alone, a lamp at night would look as it does by day and the night itself like grey daylight. Rejected: real
units throughout, which is right for a camera and wrong for a game that is to be set up in a minute. `Adaptation` 0 is that.

**53. The colours of air and ozone are fitted to the whole spectrum** instead of taken for three wavelengths, as everybody
does. That was found because dusk came out violet, and it costs nothing: they are nine numbers.

**54. The sky is made anew whenever the sun has moved**, however little. Waiting until it has moved far enough to be seen
would save 0.13 ms and need a rule for what can be seen. The card's tables are small enough to do without it.

**55. Haze ends at mist.** The method adds up light that was scattered many times as if it came from all sides, which is wrong
in fog, where it sinks down from above: the horizon gets darker than the ground. `Distance` makes fog out of mist by
bringing it closer. Rejected for now: a component for fog in hollows and rooms. The brief does not ask for one.

## Plugins, as they were built

**56. A plugin links the part of the engine that has no state** (`engine_base`), and gets the rest as interfaces. The first plan
was headers only. The first plugin showed what that costs: it needs the engine's PNG and JPEG readers, its JSON and its
described types, all of which would have become virtual functions that only pass things on.

**57. Whether a module fits is decided by a checksum over the headers** a plugin may use, besides the compiler. A version number
is a promise that somebody has to keep by hand, and one that is broken shows as a crash somewhere else. The price: a plugin
has to be built again after every change to one of these headers.

**58. What fails in a plugin is not switched off after a number of times**, as was planned, but by what it is. A system stops at its
first mistake, for that game. A command or a file is asked for by somebody, who gets the message and may try again: three
damaged files are no reason to stop reading the good ones.

## 2D

**59. Full 2D games are a goal**, added to the brief by the user on 23 December 2026. The brief has Tetris as a proof and says no
more about it. It becomes step 4A (12).

2D is not a mode of the engine. A sprite is an entity with a `Transform` in the same space, drawn flat, so that everything there
is works for it too: scenes, prefabs, commands, scripts, particles, a 3D object among sprites and a sprite in a 3D scene. What is
new is a camera without perspective, an order for what is drawn that does not come from depth alone, and tools that work in a
plane.

- Physics in the plane (5) is Jolt's, with bodies that may neither leave the plane nor tilt out of it. Rejected: Box2D beside it,
  a second engine with a second set of components for the same things.
- Rejected: a scene of its own kind for 2D with places in pixels. Every component, tool and command would exist twice. A picture
  says how many of its pixels are a metre instead.

**62. How a picture is cut belongs to the picture**, to its import settings, not to a file of its own. A picture is cut in one way,
and whoever imports it once can use its frames everywhere. Rejected: an asset for each sheet, one more thing to make, name and
lose for every picture; and frames as assets of their own, thousands of ids for one map. The price: a frame is known by its
number, so putting a new one into the middle of a sheet moves the others. New ones go to the end.

**63. What covers what is one rule for everything flat** (`2D.md`): layer, then distance, then height where that is asked for, then
the outliner. Each step breaks the ties of the one before, so the order never depends on chance and does not flicker. The same
code sorts for the picture and for a click, and a test compares the two. Everything is drawn in one list from the back to
the front, whatever its texture, so many sheets need no more draw calls than one. The aim of 2 ms for 100,000 sprites is met
by the card (0.9 ms) and missed by the processor (5.5 ms), which does it on one thread. More threads come when the engine
gets them, at the latest with the finish (12). They came with 367.

**64. The history keeps the cells of a map that changed, not the map.** A component is otherwise kept as a whole, before and after.
For a map of a million tiles each touch of the brush would then cost megabytes and be slow. A stroke is one step.

**65. One set of components for physics in space and in the plane, and flat is a property of the scene** (`PhysicsRules.IsFlat`).
What a script or an agent has learned for one kind of game is right for the other. In a flat scene Z does not count for what
collides, so layers of pictures at different distances still meet. Rejected: `Collider2D` and `Body2D` beside the others, twice the
components, commands and pages of the inspector; a switch on each body, because a flat one and one in space have no sensible way
to touch.

**66. A figure that is steered is no body.** `Character` is moved by Jolt's `CharacterVirtual`, which looks for its way through
what is there, with a body inside of it so that others notice it. It walks before everything else moves and is put back onto its
ground afterwards, so it stands still on lifts in both directions. Rejected: a body that may not tilt and is pushed along. It
slides on slopes, sticks to walls and hops over seams, and every game would work against that with rules of its own. The price:
a figure is not thrown by what hits it, unless a script does that.

**67. The same game is the same to the last bit.** Jolt is built with its option for that, asks for nothing newer than SSE 4.2, and
runs on one thread; everything the engine does around it goes in the order of the scene, never in that of an address or a hash.
Tests, recorded input and later the network (11) can rely on it. It was compared between two runs on one machine; between
machines and compilers it is Jolt's promise and not tried here. More threads can come without losing it, because Jolt keeps its
order, but the code that listens to contacts would have to be ready for them.

**68. Solid tiles are put together, and what is solid of a tile belongs to the sheet.** Full squares beside each other become few
large boxes, all of one map one shape, made anew when a tile changes. That costs little for large maps and leaves no seams to
catch on. `SpriteSheet.TileShapes` says which frames have another outline, because a slope is one wherever it is placed.
Rejected: a body for each tile; shapes set for each cell of a map.

**69. What is solid is measured in one place** (`SolidShape`), for Jolt and for the lines that show it. Otherwise the picture and the
game would sooner or later disagree about scale, thickness or a tilted box, and nobody could see why a figure is stuck. For the
same reason the queries of the editor, when nothing is played, make the bodies from a copy of the scene and ask those, instead
of having rules of their own.

## The editor's window

**70. The window is Dear ImGui, drawn by a renderer of our own** (the user agreed on 23 December 2026). The brief names the library;
its Vulkan backend would be a second user of Vulkan beside NVRHI, against the rule that only two classes call it. Ours is 230
lines. The library makes the look of nothing: buttons, fields, menus and icons are drawn by `Widgets`, after the editor that the
user already had and liked.

**71. The interface knows neither window nor card.** It reads a mouse and keys that may be made up, and leaves a list of
triangles. So nearly all of it is tested by clicking, on machines without a card too, and nothing appears on anybody's screen.
`ItemBook` finds things by the name that is on them, through the hooks that the library has for its own test engine. Rejected:
that engine itself, whose licence asks larger companies for money.

**72. Only what works is shown.** There was no button for the Animation page, wireframe or a game in a window of its own until
there was something behind it. A button that does nothing teaches people not to trust the others.

**73. It draws when there may be something new**, not as often as the screen can (`WINDOW.md`). An editor stands open all day beside
other programs, on laptops too.

**74. Deleting means the Recycle Bin.** The history is for scenes; bringing back a deleted model of 200 MB is not its work. Where a
file cannot go there, it is not deleted at all. Moving and renaming are no steps of the history either, but nothing breaks by
them, because assets are known by their ids.

**75. While a game is played the pointer is held only if the game asks how far the mouse moves** (an action bound to `MouseX` or
`MouseY`). Such a game turns the view with it, and the pointer would run into the edge of the screen; all others need to see it. A
switch for it in the game itself can come with Lua (5).

**76. Without an option the program opens the window**, and there it answers other programs as well. `--mcp` and `--headless` go on
without one. `--hidden` is for tests.

## Modelling

**77. What is modelled lies in the scene, as a component** (`EditableMesh`), not in a file of its own. A wall that was just pulled
up belongs to the place where it stands; one that had to be named and saved first would not be built. Copying the entity copies
the wall, and undo needs no files. The price: a scene with much of it is large, and the same shape twice is in it twice. Rejected: an
asset for each shape. One can still be made of it later.

**78. The points are double, and closed bodies stay closed.** Shapes are cut out of each other hundreds of times, and a gap of one
millionth of a metre lets light through and makes the next cut fail. What the graphics card gets is float. Where a combination
cannot be worked out exactly, it is refused and nothing changes: a wrong mesh that looks right is worse.

**79. A large value is shared, not copied** (`Shared<T>`). The history, the copy of the scene that is played, the preview and the
renderer all hold the same mesh. Nobody can change it in place, so nobody has to ask whether it is still the same: the address
says so.

**80. A tool shows and does not touch the scene until it is accepted.** Then it runs the commands an agent would, as one step. So
half a shape is never saved, never in the history and never in a game that is played. Its own steps are undone with the same
Ctrl+Z, and everything goes in the order in which it was done: a cancelled shape comes back once whatever was done after it is
undone. Rejected: a separate undo for the tool, which would have two answers to the same keys.

**81. While a shape is made, its gizmo moves and turns at once,** whichever tool of the viewport is chosen. The keys that choose
between them, E and R, belong to CubeGrid there, as in Unreal.

## The start

**82. The splash screen needs no graphics card.** Starting the card is most of what there is to wait for, more than a second, so the
picture is put together by the processor, on a thread of its own, in a window that GLFW knows nothing of. It moves on while the
rest of the program is held up. It exists on Windows only; elsewhere the editor starts without one.

**83. How far the wireframe has grown is a share of the time, not of the work.** Loading says nothing while the card starts and
then goes in jumps. Each step has a share by what was measured, within a step the lines creep towards its end, and they never go
back. The steps and the counts below them are the real ones. Whoever has motion turned off in Windows sees it change only when
something has been done.

They grow as fast as the editor loads, with no time added so that somebody sees more of them. When all is ready the splash
screen stays for half a second, in which the last lines are drawn and the eye lights up, and then falls apart in small squares
from the right to the left, in another half (the user, 24 December 2026). The window behind it is there and working all that time.

It is seen once, when the program starts (the user, the same day). A project that is chosen in the projects menu is opened behind
the menu, which says how far that is; from the editor's own window it takes less time than a splash screen would.

**84. The projects menu is a window of its own until there is a project, and lies in front of the editor after that.** An empty
editor behind a question helps nobody. Both are the same code. Other programs can use the editor while the menu is open; when one
of them opens a project or begins a scene, the menu makes room.

**85. The program's pictures and starters are files beside it, in `Resources`,** not inside the program: a starter is copied into
the user's project as it is, and can be opened and changed like any other project. Without them the editor still starts, with plain
grounds in place of pictures.

**86. The logo and the artwork are the engine's own** (the user, 23 December 2026: they may be in the public repository). The licence
that is still open is about the code; `editor/Resources/README.md` says whose the pictures are.

## Shaders made of nodes

**87. A shader made of nodes is an asset of its own, and a material names it.** The material keeps what says how it is drawn
(`Mode`, `CutoutLevel`, `IsTwoSided`, `IsUnlit`) and where its texture lies; the nodes say the rest. Several materials can
share a shader, and the node Material Values gives it what each of them says. A material without one goes through the same
code as before. Rejected: the nodes inside of the `.material`, which would have to be compiled and changed for each copy of
it.

**88. The editor compiles with the DXC that builds the engine, as a library, with the same sources and options.** The brief
has HLSL compiled at build time; that stays so for all of the engine's own. What a user makes while the editor runs cannot
be, and a second compiler would sooner or later understand something else. The library is part of the package that was pinned
already, takes 22 MB beside the editor and is loaded when the first shader needs it. Rejected: starting `dxc.exe` for each
pass, which needs files written for it and its messages caught, and does the same; an interpreter of the nodes on the card,
slow in every picture of a game for the comfort of the editor.

**89. The result is kept in the project, in `.Shaders`, and a game takes only that.** So neither a game nor `runtime`
contains a compiler or a line of the editor. The file has a key made of the written HLSL and of the engine's shader files, so
after an update of the engine it is stale and is made anew. All shaders of a project are compiled, used or not: a game may
ask for any of them by its id.

**90. Numbers, colours and textures are no part of the code.** They are read from a buffer. A slider that compiled at each
movement could not be used, and materials that differ only in numbers share their pipelines. The price is a few reads for
each pixel.

**91. While something is wrong, the last shader that worked stays.** Nobody wants to see magenta between two wires. Magenta
comes when there never was one, and the page always says what is wrong and at which node. For that the writer notes for each
line whose it is.

**92. The nodes write into the structure that the engine's own shader fills** (`Surface.hlsli`), and everything after it,
light, shadows, haze, is one code for both. Material kinds of plugins fit in there as well (`PLUGIN.md`). It has what glTF's
materials have. The user's old editor had more in its Output (a second gloss, light through skin, rims) for one game's
materials; a general one can come when the renderer has them.

**93. One gesture is one step.** The page changes a copy of the nodes and then finds out what is different; the same commands
an agent uses do that to the asset, as a group. So the page has no way of its own to change anything, and a node that is
deleted with five wires comes back with one Ctrl+Z.

**94. The place below the viewport has pages**, all in one dock with one height. At first each had its own, half of the window for
the nodes and a third for the Content Browser; the user found that the viewport changed its size with every change of the page.
Panels that somebody has put elsewhere are left alone, because then they want to see both.

**95. The preview has a renderer of its own**, for the light of a sky is worked out once in each: with one for both, the
scene's and the preview's would be made anew in every picture. It loads only what the preview shows. It is lit by a room made
of numbers, so that no picture has to be shipped and the same material always looks the same there, whatever the scene is.

## The page Animation

**96. The Timeline works on a copy and sends whole curves.** While keys are dragged only its copy changes, and the character
beside it stands as the copy says. When the mouse is let go, the curves that became others are sent by one command,
`Animation.SetCurves`. The file is written once for each step, and an agent can do the same. Rejected: `SetKeys` and
`RemoveKeys` for each key, of which a box full of keys would need hundreds, and which cannot say that handles moved.

**97. The Timeline shows its own picture of the character**, not the one in the viewport. The scene stays as it is while a clip
is looked at, a character can be shown that stands in no scene, and a game can go on beside it.

**98. A character with a graph is still an Animator.** `Graph` names an asset, and with it `Motions`, `Playing` and
`FadeSeconds` do not count. So everything that asks an Animator how a character stands, the renderer, what hangs on joints,
the Timeline, asks as before, and one component more could not contradict the other. An Animator without a graph takes the
path it always took: one question is asked more, and nothing it does or costs is different. "New from this character" makes
a graph that does what the motions did, so nobody has to begin from nothing.

**99. A game speaks to a graph by its parameters only**: numbers, switches and triggers, kept with the Animator by name.
Whoever plays does not have to know which states there are, and the states can be changed without the game's code. A trigger
goes off by itself after one step, whether something waited for it or not. Remembering it until it is used, as Unity does,
leaves jumps behind that happen seconds later.

**100. Conditions are formulas of a small language of their own**, not Lua and not C++. A formula can be checked while it is
typed, with the place of a mistake; it has no state and always ends; and it is quick enough to be asked in each step of each
character. It is written as Lua writes it, so that nobody has to learn a second way when scripts come.

**101. A graph is flat**: all nodes, states and transitions lie in one list each, with Ids that are used once in the whole
graph, and each names what it belongs to. A command, a wire or a message names anything by one number, however deep it is.
Nested files would have needed paths for that.

**102. A state that is entered while it still fades out stands still in what fades.** Its clips can only be at one place, and
that belongs to the state as it is now. Playing it twice would need two of everything in it, for a fifth of a second that
nobody looks at closely. Nothing jumps, and that is what one sees.

**103. The Animation Graph and the State Machine share one open graph and one character.** Whoever looks at a state in one
sees its nodes in the other, both show the same moment, and a parameter that is tried out moves both. Two that can be set
apart would need two characters, and one would always wonder which of them is meant.

**104. What is tried out is no step of the history.** The values in the box Parameters belong to the character of the panels
alone, which stands in no scene; "Make This the Start Value" is the step. While a game is played the panels show the
character of the game, a value there goes to the game, and the graph cannot be edited, as nothing can then.

**105. Priorities are asked from the lowest number up**, as Unreal does and as lists are read: 0 comes before 1. Of the same
number the state's own transitions come before those from any state.

**106. States are made and joined by the mouse alone.** An arrow comes out of a state's edge, its middle moves it. Let go in the
open it makes the state it leads to, both in one step, for that is what one wanted. The head of an arrow can be led elsewhere,
and Entry's arrow says where the machine begins, so that no setting has to be looked for.

**107. A clip that is let go on a state is what the state plays**, if there is one clip in it or none. Where a graph has been
built inside, a clip would destroy something nobody sees from there: then it becomes a state of its own beside it. The
outline under the pointer says which of the two it will be.

**108. A node that leads nowhere is no mistake.** It has no effect, and the panels do not count it among what does not work: it
is how somebody puts a thing aside while they try another.

**109. The canvas is one for all**: `Canvas` for what lies on paper, `NodeCanvas` for nodes with sockets and wires. The Shader
Editor and both panels stand on them, so picking, dragging, copying and the keys are the same everywhere. A panel says what
lies there and what becomes of it. Rejected: a library for node editors, which would have been one more to keep, and whose
looks and keys are its own.

**110. The panel that was seen last is in front again** when its page comes back. The three of the page Animation lie in one
place, and Dear ImGui by itself would show the first of them each time.

**111. There are no nodes for layers and for clips that are added on top.** The brief asks for neither. They need a mask of
joints and clips that are kept as differences, which is a step of its own (`ANIMATION.md`, "Limits").

## Sound

**112. The mixer is our own; miniaudio reads files and opens the device.** The brief names miniaudio, and it can also mix and
place sounds. But its engine runs by the device's clock and tells nothing about what it does. Here a game has to sound the
same twice, an agent has to know what a scene sounds like without a device, and tests look at every sample. That needs a
mixer that is moved on by the steps of the game. It is 600 lines, with resampling and a limiter. Rejected: miniaudio's engine
with a device that is only pretended, whose timing is its own; its node graph moved on by hand, which keeps most of the code
that was to be saved and would still need the levels, the choice among too many and fades that do not click.

**113. What a game knows about its sounds comes from its steps, never from the speakers.** `IsPlaying` turns false in the
same step whether somebody listens or not. The price: when a computer is too slow for the game's steps, what is heard and
what the game says drift apart until the sound is over. A game whose rules depended on the sound card could not be tested or
played back.

**114. Without a window that is seen, the editor is silent**, and `--sound` is how one asks for sound in words. The editor is
started by agents and tests all day, at a computer where somebody works. `ENGINE_NO_SOUND`, which the tests set, stands above
that and is handed on to every program they start. Not a preference: it would be one for all editors of a user, and the one
with the window and the one of an agent want different things.

**115. What may be heard at once is limited by importance, then by loudness**, and what is left out goes on unheard.
Rejected: ending the oldest, as many engines do; a loop that was ended because of a few shots would never come back.

**116. A sound file has no volume of its own.** A source has one, and so has a group. A third place would only be one more to
look for why something is soft. `Asset.Read` says how loud a file is.

**117. A scene that is seen flat is heard flat**, also without `PhysicsRules`: a flat scene's camera stands 10 m before it,
and with that counted as distance everything in it would be soft for no reason that can be seen.

**118. Volume and place are the source's, not the file's or a shared "attenuation" asset's.** Unreal has assets for that.
They pay off with hundreds of sounds, and prefabs will do the same here (5) without one more kind of thing to know.

**119. A sound is not told to the history.** Listening in the editor changes nothing in the project, and a group's volume in
a running game is gone with the game, like everything in it.

## Colliders from meshes, and joints

**120. A collider takes the meshes of its entity and of all below it**, not only its own. A model placed from a file is an entity
with its parts below it, and one collider on top has to make all of it solid. What below it has a collider or a body of its own is
left out, so a part that shall be a simple box, or move by itself, gets that and nothing is there twice. One mesh can be named
instead. Rejected: a list of meshes, which would have to be kept in step with the model by hand.

**121. Hulls and triangles are kept beside the assets, by all that they were made from.** They are made from the mesh without the
place, turn and even size of its entity; those come on top. So equal crates share one, and starting a game again costs nothing.
Uneven sizes of triangles are worked in, because which edges stick out depends on them. The key has the version of the asset and
the identity of a modelled mesh, which is never changed but replaced (79), so nothing has to be told that a mesh has changed.
Rejected: a file beside the import cache. Reading 100,000 triangles back would save about as much as it costs to look after it;
`PHYSICS.md` has the times.

**122. Triangles do not fall, and nothing pretends they do.** Jolt can only hold triangles still or move them along a way. The body
is refused with a message that says what is right, in the log when a game is played and from `Collider.Fit` before. Rejected:
silently taking the hull instead. A table that stands on an invisible block looks like a bug of the engine.

**123. A joint is a component on the entity whose body it holds, and an entity has one.** The tree gives what is held twice a place
for the second one, and it can sit exactly where it holds. Rejected: joints as entities that name two bodies. Every door would
need a third entity, and deleting the door would leave it behind.

**124. What stands is 0.** Limits, motors and lengths count from how the two stand when the game begins. The scene shows a door closed
and a bridge flat, so that is what whoever builds it means. Making a body anew in the middle of a game, when its mass or its shape
changes, keeps the old 0.

**125. What a joint has gone, holds and whether it is broken are fields of the component** that are not saved, like `Body.IsAsleep`.
Systems, plugins, the inspector, `Entity.Read` and later Lua read them without a word of their own. Only the moment of a break is
asked for like a touch (`PhysicsView::Breaks`), because a field cannot say when.

**126. A motor with a target is a motor with a speed that slows down on its way**, not Jolt's spring to a place. A spring needs a
stiffness that fits the weight, and lifts nothing exactly to where it shall be. `Strength` is then one number with one meaning:
what the motor can do at most.

**127. What joints hold together gets more rounds of the solver** (24 and 12 instead of 10 and 2). With the usual ones a door sprang
back from its limit. A chain of thirty links with a swinging weight fifty times as heavy as a link became 4.2 m longer than its 9 m;
with 24 and 6 rounds it was 1.7 m, with 24 and 12, like with 40 and 12, 0.8 m. 24 and 12 took 0.2 ms a step for a hundred links, 24
and 6 0.14, 10 and 2 0.08. The order in which the joints are gone through made no difference. Rejected: steps half as long, which hold a
heavy weight best (0.35 m), but would work out everything in the scene twice because of one chain. Whoever needs it exact puts a rope
beside the chain. Only bodies that hang together by joints take the rounds; a scene without joints runs as before.

**128. Fields say what they go with** (`FieldOptions::GoesWith`): the radius with a ball, the limits of a joint with `HasLimits`. One
place in the description serves Details, which leaves out what does not count, and the schema that an agent reads. The values stay
where they are, so going back to another shape finds them again. Rejected: a component for each kind of collider and joint. Changing
one into another would be a removal and an addition, and lose the rest.

**129. What hangs together by joints wakes together.** Jolt wakes only whom a joint holds directly, so waking went up a chain by one
link in each step, and a joint between two that still sleep holds nothing meanwhile: all below fell a little, and a chain that was
pushed while it slept tore open by a tenth of its length. Each step now looks at the joints once and wakes the whole group of whatever
is awake. Rejected: never letting them sleep, which would make every door in a level cost something for ever.

**130. What several joints hold has a least resistance to being turned**: that of a fifth of its mass, as far from its middle as it is
held. A chain of balls 10 cm wide, held 15 cm from their middles and let go from level, tore for good: 30 links of 8.7 m were 183 m
long after ten seconds, with 60 and 30 rounds a hundred still tore. Every correction only spun the balls. With a tenth a hundred links
still tore, from 0.15 on none did, also not 200 links, 50 kg at the end, or balls 2 cm wide. A rod held at its ends has a third, a ball
held at its surface two fifths, so what is built the usual way stays as it is. Jolt's ragdolls do something like it. Rejected: for all
that a joint holds, because a pendulum has only one and has to swing right; and refusing such joints, because they are easily made.

## Scripts

**131. A script is a file that returns a table, and an entity can have several.** The table is what all entities with the script share,
`self` is what one of them remembers. That is what Lua's own books teach and what a reader of Godot's or Unreal's scripts expects,
without a word of the engine's own. Several, because "can be damaged" and "opens like a door" are two things that a barrel and a gate
want in different mixtures; with one script each, a third would have to be written for every mixture. They run in the order of the
list. Rejected: functions with fixed names at the top of a file, as if there were one entity only: two things with the same script
would share what they remember, the first mistake everybody makes.

**132. sol2 reads what a script wants to be given, and nothing else.** The brief names it, so it is there. Everything else is bound by a
small binder of our own (`ScriptBind.h`) on Lua's own interface. What a function takes is read off its C++ type, and the same line
gives the reference, the text editors' hints, the check of each argument and a message that names the function and the argument.
With sol2 all of that would have to be said a second time beside each binding, and its messages would not name what was wrong. It also
keeps the time to compile small: sol2 is in one file. Rejected: leaving it out, as the brief decides; and using it everywhere.

**133. Components are bound once for all, by their description.** `entity.Body` is a way to the thing: the entity, the component's type and
the steps to a field. Every use goes there anew. So a component that a plugin brings while the program runs is there without a line
of code, a script can never hold on to memory that has gone, and changing a field is checked as in Details. It costs a search by name
for each access, which the measurements in `LUA.md` contain. Rejected: generated bindings, faster, but blind for plugins; copies,
with which `entity.Body.Mass = 5` would do nothing, silently.

**134. Vectors, colours and rotations are values that never change.** `transform.Position.y = 3` would change a copy in most engines, a
well-known trap. Here it is an error that says how it is done. Angles are in degrees everywhere, as in Details; no quaternion's
numbers are to be seen.

**135. `FixedUpdate` and `Update` are both called once in each step**, one before things are moved, one after (the table in `LUA.md`). If
`Update` ran with the pictures, a game that adds up time in it would depend on the screen, and no test could play it twice. What is
drawn between two steps is the renderer's matter. Rejected: only one of them, because steering and following belong to different
sides of the physics, and everybody knows these names.

**136. What is written into a scene is only what differs from the script.** Whoever changes the start value of `Speed` in the script means
everybody who did not say otherwise. Values are kept by name and with their id if they are entities or assets, so moving a file
breaks nothing. What a script does not know any more is left in the file, told, and taken out by the next change.

**137. Names that do not exist are errors, not `nil`.** Lua's usual way finds a misspelt name three lines later as "attempt to compare nil
with number". Globals cannot be made by accident either. `self`, `Shared` and a script's own tables stay as free as Lua has them.

**138. A script's mistake stops this script on this entity**, not the script everywhere and not the game. What a game does without one
coin can still be looked at. The same mistake of a thousand is told once with a count. A stopped script goes on after any file was
changed, because the mistake shows in one file and lies in another often enough. What cannot begin again, a function that waited or a
file that cannot be read, stays in the list of problems until its own file changes: a list that forgets is worse than none.

**139. Lua gets nothing from the machine.** The seed of its hashes, the order in which it visits tables, random numbers and new ids all
come from the seed of the game, and its memory from a place of its own, so that no address shows in an order. No clock, no date, no
files, no programs, no native modules, no compiled chunks, whose loader trusts them blindly. So scripts from others can be tried.
Lua ends the program when something fails outside of a protected call. So whatever the engine reads of a script's own tables, whose
metatables may answer with a mistake or without an end, runs inside of one, and what it puts into Lua between calls may use 64 MB that
scripts cannot. `__gc` is refused: Lua runs it with the counter switched off. Should one place have been overlooked, Lua's last call
before the end throws, all scripts are stopped, and the program goes on.

**140. Changed files are found by looking**, a few in each turn of the editor's loop, and count only once they are a tenth of a second old,
because text editors write a file in several goes. Rejected: the system's notices. They differ on every platform, come twice or not at
all on network drives, and for some hundred scripts looking costs a few microseconds.

**141. There is no text editor in the window.** Everybody who writes has one, with their keys. The engine writes what it needs to complete
and explain names, made from the bindings like the reference, and opens files at the line of a mistake.

**142. Another scene begins with nothing but what is in `Shared`.** Rejected: entities that survive a change of scene. They leave the scene
that is saved and appear twice when it is begun again, as everybody finds out who uses them elsewhere.

**143. The feature test project is played, and the calls are counted.** Each binding counts how often it was called; the test plays the
project and names every function whose count has not gone up, every callback that never came, and every component in none of its
scenes. Searching the scripts' texts for names would be content with a function that is never reached.

**144. What a plugin has for scripts takes one table with names and gives back one**, both described structs like the arguments of
commands. Checks, messages, `Script.Api` and the text editors' hints follow from that, and Lua itself is not in what plugins see, so
another version of it breaks none of them. `Plugins["example.wind"]` and not a name of its own, because ids have points and dashes
and two plugins must not collide. Rejected: handing out Lua's state. One wrong place on its stack would take the editor along.

**145. Steps are the limit, and the clock is a second one far behind it.** Steps are the same on every computer, so the same script is
stopped at the same place. But Lua counts only what it runs itself: `table.move` over a million million places, or a pattern that
tries everything, is one step to it, and each coroutine has a count of its own. `LuaSetup.h`, which Lua's own files include, makes
those count as well without a change in them. What the engine does for a script is counted roughly, so ten seconds of real time are
the last resort. Rejected: the time alone, with which a game would stop on a slow computer and not on a fast one; scripts in a
thread of their own that is ended from outside, which leaves everything it held as it was.

**146. The handle of an entity has 64 bits**, half for the slot and half for how often that was used. With 32 bits it was used up after
4095 times: a game that makes one bullet in each step, and a script that remembered its first target, would have found another
thing under the same handle after a minute. It costs four bytes wherever one is kept.

**147. The program waits for the screen before it asks for the mouse**, and lets as few pictures as possible lie ready (`ScreenPace`).
The user found flying slow. A picture takes 4 ms, so that was not it, but in a hidden window each was seen five pictures late.
Rejected: pictures without waiting for the screen (`MAILBOX`), which keeps the card busy with pictures nobody sees; two pictures in
the swapchain in place of three, which drivers do not promise and which halves the pictures of a scene that takes a little too long.

## Prefabs

**148. What is different about a copy is found by comparing, not by keeping a list of what somebody changed.** The entities
of a copy are ordinary ones, and only its root says of what it is a copy. So every tool, every plugin and every command that
changes an entity works on copies without knowing of them, and no list can be out of step with what is there. The price: a
value that somebody sets to just what the prefab says is not the copy's own, and changes with the prefab later. Only what was
different and is not now, because the prefab has changed, has to be remembered, or undoing that change would not bring it
back. Rejected: marks on each field that was touched, which every way of changing something would have to set.

**149. An entity of a copy has an id that follows from two others**: that in the prefab and that of the copy, joined by
exclusive or. It is the same on every computer without being in a file, so two people who add things to a prefab and a scene
do not clash, and references hold when the prefab changes. Exclusive or and not a hash, because it can be turned round and
does not care about order: what a prefab makes of a copy inside of it is what the scene would make of it alone. So entities
keep their ids when a prefab is made of them, when things are added to one, and when a copy is unpacked. `key` in the file is
for the few cases where the root got another id than the copy was made with.

**150. A scene has of a copy only the root and what is different.** Rejected: writing out all its entities as well, so that a
scene can be read without its prefabs. Then each change of a prefab changes every scene in version control, and the two can
contradict each other.

**151. What has no place is kept, not dropped.** Somebody forgets to share a prefab, or deletes a part and undoes it: neither
may cost what was made in ten scenes. So changes to what is not there are kept, told when the scene is opened, and saved
again; and what lay below a part that is gone lies below the root until the part is back. That is also why undoing a change
of a prefab brings back every copy as it was.

**152. A scene is made anew from its prefabs when it is opened and whenever one of them changes, and that is no step of the
history.** What a prefab does to its copies belongs to the prefab's file, as the shape of a mesh belongs to its own. The
scene is not modified by it. A step that lies further back takes back only the values it changed itself, not the whole
component as it was then, or undoing it would make copies different in what their prefab has changed since.

**153. Parts of a copy cannot be moved in the tree, but they can be deleted.** A part without its place would need the place
saved for it, and nobody could say where it belongs once the prefab moves its parent. Other engines came to the same.

**154. `Prefab.Apply` writes into the outermost prefab**, the one that was placed. What lies in a prefab inside of that one
is then different there and nowhere else. It is the one of all possible files of which the user can see what will change with
it. For the others there is opening them.

**155. A prefab is opened as a scene is.** The same commands, panels and history, and one rule more: there is one entity at
the top. Rejected: a mode of its own beside the scene, with a second history and a second selection that every command would
have to ask for.

**156. In a game nothing follows its prefab.** What `World.Spawn` makes are ordinary entities from the first moment, and a
scene that is played forgets its links. A game that runs is not changed by editing, except for scripts (140), whose whole
purpose that is.

**157. Plugins bring prefabs as assets, through the provider they have already.** A level in another program's format is then
a prefab like any other: what is changed on it is saved with the scene as with every copy, and nothing had to be added for it
but one header. The plugin gives the entities as they would stand in a file, because it knows the engine's components only by
name and version. Rejected: an interface that builds entities one by one, a second way of saying the same.

**158. Elements of a list are told apart by a key where the component says which field that is** (`KeyedBy`): scripts by their
script, their values and an Animator's parameters by name. Without that a lamp whose copy says another word would keep the whole
list of scripts for its own, and a script added to the prefab would never reach it. Lists of anything else are still compared by
place, or as one value when they are not of the same length: nobody can say which of five points is the new one. A key that is
there twice, or an order that is another one, also makes the whole list one value.

**159. What a Look At aims at is a place in the world, and it turns the pose that comes into it.** A game knows where things
are in the world, so a script hands over a `WorldPosition` and nothing has to be converted, also while the character walks
or rides on something. The turned pose is then mixed like any other, so that a state with a Look At fades in without a
jump. Rejected: turning the joint once at the end with all weights added up, which is wrong as soon as two states look at
different places; and a target seen from the character, which every script would have to work out. Characters without the
node are mixed as before, at the same cost.

**160. An emitter is a list of modules that one shader reads, not a shader of its own.** Niagara compiles one for each emitter,
which allows modules of the user's own and is faster for each particle. It also needs a compiler wherever effects are made, and
a wait after each change. Here an effect changes while a value is dragged, exported games need no more shaders, and 100,000
particles stay far below the 2 ms that were allowed (12). Modules of the user's own can still come later, as nodes.

**161. The game has a clock and no particles.** What the card moves cannot decide anything in a game without being read back,
which would be late and would differ from card to card. So a game is the same with and without a picture, a test without a card
can play it, and nothing is moved that nobody sees. The price: no script can ask where a particle is.

**162. Everything about a particle follows from its number, the seed and the time**, in steps of 1/60 s. That is how the same seed
gives the same picture, whatever the pace of the pictures, and how a screenshot, a preview and a viewport that is opened later
show the same fire. Rejected: a random state that goes on from picture to picture, and steps as long as a picture took. What
depends on where the camera or the source was cannot be made up later, and `PARTICLES.md` names it.

**163. The processor knows which slots are alive, so there are no draws whose number the card decides.** Particles lie in a ring by
their number, and the oldest one that can live follows from the longest life. Some slots in the ring are dead already and are
drawn as nothing. That costs little and saves counting, compacting and reading back.

**164. An effect is made on a page of its own, VFX.** At first it was in Details, because it is a list of modules with values and
not a net of nodes. The user wanted a workspace beside the others: an effect of three emitters is a list of forty rows, and
one looks at the picture, the time and the values together. Details says what an effect is made of and leads there, so there
is one place in which it is changed.

**165. A Two Bone IK is told its first joint only.** The user's list names a start bone and no others. The other two follow from the
skeleton: the limb goes on with the joint that has the longest chain below it, at the same length with the farther one. Taking the first
joint below would find twist joints. The node's side says what was found, and a joint with no two below it is told in the log.

**166. The target, its rotation and the pole of a Two Bone IK are in the world**, as the target of a Look At is: a script hands over what
it has, the `WorldPosition` and `WorldRotation` of something. Rejected: places in the model, which every script would have to work out.

**167. The weights of a Two Bone IK say how far its end goes, not how much each joint turns.** At half the Position Weight the foot is
halfway to the target, on a straight line. Mixing the turns of the joints would take it round a curve. The bones never change their
length: a target that is too far away stretches the limb out towards it.

**168. A rotation in a graph is called Quat, and is shown as degrees.** The user calls it that, and it stands beside Vec3. Nobody types x, y,
z and w, so the editor shows three angles, and the commands take either. Scripts give it a `Rotation`, the type that they have already.

**169. The project's settings have a window over the panels, not a panel.** The user chose one window for all of them. They are opened now and
then, and a panel would take room from the scene all the time. What is changed there is a step of the history like any other, and is
written with Ctrl+S or by the window's own button.

**170. A key that is pressed for a Vector points where it most likely belongs**: W, A, S, D, the arrows and the gamepad's cross where they
lie, others up, left, down and right in turn. Four presses make a walk. The row says which way it is, and changes it.

**171. An action or a layer with another name takes along what the project says about it, but not scripts and scenes.** Layers that
ignore it are changed with it. Scripts have the name as a text that may be put together, and scenes that are closed would be changed
unseen. The window says so for layers.

**172. The script editor is chosen in Project Settings, and stays the user's own.** The user wants all settings in one place. It is still
kept in `Editor.json` and not with the project, because others who work on it have other programs. The page says so.

## The interface inside a game

**173. What is seen on the screen is made of ordinary entities**: a `Screen`, `Box`es below it, and on them a `Picture`, a `Label`,
a `Button` or a `Stack`. So undo, prefabs, scripts, commands, the Details and plugins work on an interface without knowing of it,
a health bar is one more thing in the scene that can be placed twenty times, and nothing has to be connected to anything. Rejected:
a file format of its own with an editor of its own, as others have it: then each of those would be written a second time.

**174. A box says what it holds on to, not where it is.** Its `Anchor` is one of sixteen places at or along the box around it, and
from there its position is counted. So it is right on every screen without a rule for each. Others have two points from 0 to 1 for
that, which can say more than anybody needs and which nobody reads without a picture. The sixteen are the ones that those programs
offer as buttons.

**175. A `Screen` is as large as its author says, and always fits as a whole.** All sizes in it are in its own units; on a wider
or higher screen there is more room at the sides, and never less. Text is laid out in those units too, so a line breaks at the
same word on every screen. Rejected: a slider between "by width" and "by height", which is set once by trial and never understood.

**176. One function says where everything lies** (`LayOut`), and what draws, what is asked where the mouse is, the editor's
paper and the commands all use it. It keeps nothing, so none of them can be out of step with the scene.

**177. Text is drawn as exactly as the screen can show it.** Each letter is worked out from its outline at the very size in which it
is seen, and kept for as long as it is used. Rejected: one picture with the distance to the outline for all sizes, which is less
work and rounds off corners; small text is what an interface consists of. The reader for TrueType files is our own: the one that
lies ready (`stb_truetype`) says of itself that a damaged file can crash it, and a font is something people download. Outlines in the
PostScript form (most `.otf`) are refused with a sentence that says what to do.

**178. The colours of an interface are mixed as the screen has them, after everything else.** So half of white over black is the
grey that drawing programs show, and neither exposure nor glow changes a menu. It is not smoothed again either: its edges are
soft by themselves.

**179. Who clicks a button does not shoot.** What the mouse does on a button, or on a box that says so (`BlocksPointer`), does not
reach the game's actions. That is decided when it happens, with the picture the player saw, and told to scripts in the next step.
A `Screen` that `IsMenu` keeps the mouse and the keys that choose for itself while it is shown. All other keys go through, or
nobody could close it with Esc.

**180. There is one chosen button, whoever chose it.** The mouse chooses by being over it, the arrows, the D-pad and the stick by
going to the next one in that direction, which is found by where the buttons lie. Nobody has to join them by hand, and a game
that was made with a mouse can be played with a gamepad.

**181. The editor's paper shows what the engine draws**, not something like it, and what is done on it are the same commands that
agents have. The Interface page takes from Figma what everybody's hands know (frames on endless paper, tools on letters, handles,
lines where things are in line, `Shift` and `Alt` while dragging) and nothing of its files or code.

**182. The Interface is a page of its own** beside General, the Shader Editor and Animation, not a mode of the viewport. What is
seen on the screen has no place in the world, so a viewport that shows both shows each of them badly. All Screens of a scene lie
side by side on one paper, because a menu is judged beside what it covers. Behind each of them one can have what the
game's camera sees: whether a text can be read depends on that. The viewport itself shows the interface only while a game is played.

**183. Where a Screen lies on the paper is not stored** (no longer so: 190). They stand in the order of the Outliner, a row at a time. To lay them out
by hand would need a place that means nothing in the game, in every scene file.

**184. What is drawn belongs to what it is drawn on, and holds on to the edges it is near.** Both can be seen at once and changed
with one more click. Whoever draws a health bar at the lower left has one that stays there on every display, without having heard of
anchors. A change of the anchor leaves a thing where it is, since that is mostly what is meant; `Shift` puts it there.

**185. What covers the whole Screen does not catch what is dropped or drawn**, unless one has gone into it: a dark veil behind a menu
would otherwise swallow all that is moved over it. In a row or a column things only change their places while they are dragged,
and what comes from outside goes between two of them near their edges and into one in its middle.

**186. Each emitter is a card beside the others, not a node and not a section of a long list.** They do not depend on each other,
so there is nothing to join with wires. Side by side one compares them and drags a module from one to the next. The order of the
cards is the order in which they are drawn.

**187. What is clicked is shown on the page VFX, but what plays no effect leaves it alone.** Whoever clicks a lamp to see it beside the
fire wants to go on with the fire. The pin is for those who place one effect while they change another.

**188. Whoever gives something in a row a length wants that length.** A Box that takes what is left of a row (`Grow`) shows a size
that is not its `Size`. When somebody pulls it or types a number, that is written and `Grow` is switched off, but only for the
direction that changed: the other one stays as it was.

**189. What was a Screen is a Canvas** (the user, 25 December 2026). A component can say what it was called before
(`FormerName`): scenes, prefabs, their copies and scripts that have the old name go on working, and are saved with the new one. That
is not an `Upgrade`, because it is found before anybody knows which component it is.

**190. A Canvas keeps its place on the paper, in the scene** (the user, 25 December 2026). Whoever lays menus out side by side wants to
find them there tomorrow, and so does whoever else works on that scene. The game does not read it. Those that nobody placed, as in
older scenes, stand in a row beside the others, and all of them get their places in the step in which one of them is moved: otherwise
the rest would move up.

**191. A folder is an entity with a colour, and nothing more.** Canvases that belong together are its children, so the outliner, undo,
prefabs and commands know it already. A group that holds nothing but Canvases counts as one, because that is how they were kept
together until now. In the game a folder has no effect: a Canvas in it is as large as the picture and is shown when it says so.

**192. The interface has an outliner of its own, and the other one leaves it out** (the user, 25 December 2026). The world and what lies on
the screen are worked on at different times. What a search or an agent selects is shown in whichever of the two it belongs to. The
Outliner says at its end how many Canvases there are, so nobody looks for them in vain.

**193. Fill, stroke and effects are the fields of `Picture` and `Label`, not lists of their own.** Figma has lists of fills and effects; a
game draws hundreds of Boxes in one call, and each kind once is enough for nearly all of them. The Details add and remove them as if
they were things, because that is how one thinks of them, and makes the `Picture` that they need.

**194. The bar of tools floats over the paper instead of being a header.** It is near the hand, leaves the width to the paper, and takes
its form from FigCraft, which the user showed as an example. That program was studied by running it without a window and by its
pictures; none of its code is in here.

**195. The design of what lies on the screen is in Details, and the page has no side of its own** (the user, 25 December 2026). Both
showed the same values in two ways, next to each other. The one that is made for designing took the place of the rows, the paper got
the room, and only what the design does not have is still listed below it. Searching shows all values as rows, because then somebody
knows a name, perhaps from a script. When a number is finished the keys go back to the page, as if the fields were still on it.

**196. An empty page is ready to be worked on** (the user, 26 December 2026). Nobody has to press a button first to be allowed to
begin: the Interface page is empty paper with a menu under the right mouse button, and the Shader Editor shows the nodes of any
material that is clicked. A material whose nodes nobody has touched has none in its file: they are made from its values each time
it is looked at, and only the first change writes them, in the step of that change. So looking at a material never changes it.

**197. A Canvas says itself where its buttons lead** (`Canvas::Links`: what is clicked, what opens, and whether in its place or on
top). The arrows on the paper are those links and nothing beside them, so games, agents and copies have what is seen there. A link
names the button instead of the button naming the Canvas, because arrows are looked for from Canvas to Canvas, and an arrow is
drawn before anybody knows what is clicked for it. `Esc` closes only what a link has opened and what is a menu; whatever else is
the script's.

**198. What a Canvas is for is asked, how it behaves follows** (the user, 26 December 2026). *Shown at the beginning*, *a menu*
and *layer* had to be right together, and what they mean one only knows afterwards. The menu *Used For* sets all three; whoever
wants to do so by hand says *Custom*. It is a command that sets them, not the game that guesses them while it runs, so what is in
the scene is what happens. One thing the game does by itself: a **Pause Menu** opens with `Esc` or the gamepad's menu button and
the game stands still behind it, because every game would otherwise need the same script for it.

**199. While a game is paused its own time stands still**, instead of being told that no time passes: physics, characters,
particles, timers, the systems of plugins and all scripts wait, except for the scripts on the menu that is shown. So a game that
was paused is the same afterwards, to the last bit, as one that was not. Sounds that are heard already play on, music above all.

**200. The moon's shadow and its place are two values.** The brief wants a moon with its phase, and in the sky the two are one: a
full moon is opposite the sun. Whoever makes a night for a game wants the full moon where it looks good (the user, 26 December
2026). So `MoonPhase` is how much of it is lit and `MoonBehind` how far behind the sun it goes; *Follow the Date* sets both, as
before.

**201. The simple lighting shows other rows, not other values.** *Simple* has what one turns for the look of a scene, each row the
same field as in *Advanced*. Which of the two is open belongs to the user, not to the scene.

**202. The sun is taken hold of at its icon, and the icon is not the sun** (the user, 26 December 2026). It stands somewhere in
the scene, wherever it is handy, and moving it does nothing to the light. Turning it turns the sun: up and down is the time of
day, round is the north. Scaling it makes the sun in the sky larger, and the icon stays as it is. No value was added for that: the
entity's own place is where the icon stands.

**203. What moves in the window moves only while somebody looks.** The brightness that goes round the outline of what is selected
would keep a computer busy that is doing nothing else. So it is drawn thirty times a second at most, and not at all while the
window is in the background or covered.

**204. Animations are open for changes, and a lock closes them** (the user, 26 December 2026). Nobody has to ask first to be allowed
to begin. A model's file still never changes: with the first change its clip becomes a file of its own, in the step of that
change, as the nodes of a material do. Changes are written at once and can be undone (34), so a clip needs no button to save it.

**205. The menu of the graph editor has Blender's entries, and none of its code** (the user, 26 December 2026). Who animates knows
the names, their order and their keys by heart. Blender is under the GPL, and a copied line of it would put the engine and every
game made with it under the same licence. So only what its menus say was taken; the easing follows from the formulas everybody
uses, and what the entries do was written here. A way to the next key that is eased is worked out when a clip is baked, so games
know nothing of it.

**206. A dragged key stops at other keys before it stops at whole frames.** Clips from files have their keys between two frames,
and there one wants to be exactly over them. A line from the one to the other says at which it stopped. On its own curve a key
never stops at another one: that one would be lost under it.

**207. Every page begins empty and ready, also those that are still to come** (the user, 26 December 2026, after 196: "From now
on any future workspace we add will follow that rule"). A page never makes anybody press a button first. What it works on is
there from the start without a file: a graph with its Output, a state machine with Entry and Any state, a clip without keys, an
effect without emitters. The first thing that is done to it makes the file, in the same step of the history, and gives it to the
character or the source that is selected and has none, or only names what is gone; so does the first thing after that step was
undone. What cannot be done, because a game is played or something that it names is missing, leaves no file behind. Looking at a
page, and moving what lies there by itself, makes nothing. A character that has something is shown with it, never with an empty
page, and one that has nothing never with what was made for another: its keys would go into that. A source that plays an effect
is shown with it as well. A note in place of the page may only say what the page cannot make: that no character is selected, or
why a file cannot be read. An empty graph is no mistake either, so nothing warns of it. `TestBlankPages.cpp` has a test for each
page.

**208. The small picture of what a camera sees begins in 16:9 and can be pulled to any shape** (the user, 26 December 2026, who
chose this size and shape from a picture: 28 % of the viewport's width, but not more than 40 % of its height). It had the shape
of the viewport, which is long and low above an open page and says nothing about the screen of a player. A camera has no shape
of its own: it says how much is seen from top to bottom, and the screen on which the game is played says how wide that is. So
the small picture is where one tries that out, for a phone as well, and the lines of all cameras in the scene have that shape,
also while the picture is switched off. It changes neither the camera nor the game, and is kept with what the user set for
themself.

**209. What hangs on a joint can name the Animator, and leave out the rotation** (the user, 26 December 2026). `Target` is an entity
and not a path or a name, so it is still right when something is renamed, and copies and prefabs take it along. Left out it means the
nearest Animator above, as before, so no scene changes. With `SkipRotation` the scale is not the joint's either: what does not turn
with a joint would be stretched askew by it. Its rotation stays the one of its Transform below its parent. Rejected: holding it as it
stands in the world, which would need a rotation of its own beside the Transform. That two lead each other in a circle is looked up
each time and not refused when it is set, because a change of parents can close a circle too. A field for an entity can say which
component it needs (`FieldOptions::Having`): Details then offers only those, and the schema that an agent reads says it.

## Exporting

**210. An exported game is one program, one pack and its plugins** (`EXPORT.md`), made by an action beside the project and moved to
its place when it is whole and has been opened once by itself. The program is the same for every game: `runtime`, built with the
editor and lying in `Player` beside it, gets the game's name and picture and finds `Game.pack` beside itself. So no compiler is
needed, and a game cannot contain any of the editor, because nothing links it. Rejected: the pack at the end of the program's
own file, which virus scanners distrust and which would have to be signed again for each game; the project's files as they are,
which would show everyone the scripts and need each folder searched at the start.

**211. All scenes and assets of the project go along**, not only what the start scene leads to. Scripts name scenes, prefabs and sounds by
texts that are put together while they run, so nobody can say what a game needs; what is left out wrongly shows only when
somebody plays that far. What is not wanted is taken out of the project. Assets of plugins that lie outside of it are not
copied: the plugin goes along and brings them there as it does here. If it says that they may not be given away, the export
names those that the game uses.

**212. The pack is our own small format** instead of a ZIP: a list and the files, compressed with what `Core/Deflate` has already.
A ZIP would be opened by every tool, which nobody needs, and its reader has cases that the engine would never write. Compressed
pictures of a graphics card's kind (decision 36) can be put into it later without a change of the format.

**213. A recording is part of the runtime**, not a tool of the tests. `--replay` feeds a game what was pressed at which step and says
what became of it, so that an agent can prove that what it has exported can be won, on any computer, without a window. The
simulation gives the same for the same steps, which is why no picture has to be compared for that.

**214. An agent can make its own pictures and sounds**, small ones: `Sheet.Draw` turns rows of letters into pixels, `Sound.Create` adds
up tones. The brief wants whole games built through the automation interface alone, and that has no way to bring a file along that
does not lie on the disk already. Both write ordinary PNG and WAV files, so nothing else knows of them. Rejected: taking whole files
as base64, which costs an agent far more to write than it can hold in view, and shapes that are drawn by a script while the game
runs, which nobody could open and change.

**215. The proof games are kept as the calls that make them**, not as projects. A finished project would only show that it can be
opened. Made anew by every test run, they show that an agent can still do all of it with today's tools, and any change that breaks
a call breaks a test. What they said while they were played is compared line by line; that finds more than a picture and needs no
graphics card.

**216. Between two steps a game is drawn where things would be then**, a step behind what is computed, instead of being drawn only as
often as it is computed, or being computed as often as it is drawn. The first jerks on every fast screen, and the second gives another
game on each computer. What it costs is a step of delay, 17 thousandths of a second. A thing that jumps farther than it can have moved
is not drawn on the way.

**217. Tiles are painted in a mode of the viewport**, beside the Modelling Mode, and not on a page of their own. A level is painted
among the figures and lamps that stand in it, and everything the viewport can do is needed for it. A map is not asked for first: the
first stroke makes one. How a picture is cut belongs to the picture, so it is in its Details and not in the mode; a sprite that never
becomes a tile needs it as well.

**218. A game in a window of its own is still the editor's game**, drawn by the editor's renderer. Rejected: starting the exported
program beside the editor. That would be closest to what a player gets, but the panels, pause and single steps could not reach
it, and the project would have to be packed first. Only the window that the user works in waits for the screen; the other one
shows what is ready. Changing over makes the pictures of both windows anew, which takes a moment and happens only when the user
goes from one to the other. A game that an agent begins opens no window: somebody is working on that computer.

**219. The window never waits for a small picture of an asset** (`WINDOW.md`). A folder of large textures would hold it up for
seconds if they were read where they are shown. So other threads read them, and the renderer of these pictures sees only what
has arrived. Its textures are shrunk before that, and its meshes thinned, because whole ones of all that a folder shows would
fill the card, and sending a large one there takes the window's time. A picture is a texture of its own and not a part of a
large one: 256 of them are few enough, and each can go when it likes. Rejected: keeping them on the disk, where they would
have to be watched for being old, for a second saved at the start; and making all other loading work beside the window as
well, which would touch every part that uses an asset.

## Networking

**220. The bottom of networking comes now, before the export** (the user, 26 December 2026). They want to bring a fighting game with
rollback to the engine, and it has to reach other players before anything else about it is worth doing. Connections, messages,
sessions, lobbies and Steam are that bottom. One server that decides, and what is replicated, stay milestone 11, which stands on it.
`NETWORKING.md` has the steps, N1 to N5. The bottom knows no kind of game: not how many play, not what they send, not who is right.

**221. ENet carries UDP** (the user, 26 December 2026), instead of a reliable channel of our own as milestone 11 has it. It is small, plain
C, under the MIT licence, and solves what is hard about it. It encrypts nothing: right for a local network, while over the internet
Steam does that. Rejected: GameNetworkingSockets, Valve's own, which encrypts and has nearly the calls of Steam, but brings protobuf and
a library for encryption into every build. It is fetched with N4, which is the first to need it.

**222. Steam is a plugin in this repository, and its SDK is not in it.** Valve's agreement allows to copy the SDK "locally" and to pass on
only `redistributable_bin`, with a game. This repository is public. So `plugins/Steam` is built only where `STEAMWORKS_SDK` names
the folder.

**223. A session has a host, and guests speak through it.** So one place says who is there, in which order they came and who said what,
and nobody can speak for somebody else. It costs a guest one more way to another guest. For two players there is none. Whoever sends
what makes no sense has to go at once instead of being ignored: after a packet that cannot be read nobody knows what else is wrong. The
session measures the ping and leaves out what is old itself, not the transports, so both are the same on each of them.

**224. Only one file of the Steam plugin knows Valve's functions**, and it does as little as can be. Everything that can go wrong lies above it
and is always built, also without the SDK, so it is tested on every computer and on GitHub against a stand-in. Rejected: Valve's flat C
functions loaded by name, which would make the plugin itself buildable without the SDK, but would have us copy their declarations. No test
starts the real Steam, even where it runs: friends of whoever works there would see it. `SteamTalk` is for people.

**225. A plugin is updated by the program, not by a game.** Steam has news in the menu too, and while a game stands still. It goes before each
picture and not on a clock of its own, because the program has none. What belongs to a game stays in a system, which a recorded game can
repeat. A plugin that throws there is left alone from then on, as a system is.

**226. The network belongs to the simulation, and a game sees it as it was at the beginning of the step.** A session that belonged to a scene would
end with `World.Load`, and one that belonged to the editor would outlive its game. What comes in between two steps, also an agent's
`Network.Leave`, waits for the next. So a step depends on nothing but what it was given, and can be recorded and taken again (67), which
rollback needs anyway. Rejected: callbacks at the moment when something arrives.

**227. That a session cannot begin is no mistake of the script.** `Network.Host` and `Join` give a text for the player, empty when all is well: Steam
may not be running. `Send` and `Remove` say false for somebody who has just gone, because nobody can know that before. What a script
can know, what may be in a message, stops it like any other mistake.

**228. All messages of scripts share one channel**, and plugins have the other seven. A script says a name, not a channel: so one thing less can be
wrong, and reliable messages of different names keep their order. The price is that a long reliable one holds up those behind it. "Newest"
counts for each name, or a position would push out another one's.

**229. Without Steam there is no way to another program until N4** (there is since 231), and the page has no port, because it would do nothing yet (nothing has a button
until it works). `memory:` is there in the editor all the same: scripts can be tried up to the point where somebody joins, and plugins
can test themselves.

**230. A bad network is a setting of the user.** It is about trying things out, so it must not travel to others with the project, or be in a game
that is exported.

**231. ENet is taken from its main branch, not from its last release.** What came after 1.3.18 checks better what strangers send: pieces of a
message, and how much may wait. It is pinned to the commit of 23 June 2026. Two files know of it, `UdpTransport.cpp` and `UdpSocket.cpp`.

**232. All UDP of a program goes through one place, which keeps a socket while an old session says goodbye.** Otherwise a rematch would find its
own port taken for as long as that lasts. Rejected: letting two sockets share a port, which on Windows lets any other program take the packets.

**233. No test is heard outside this computer.** `ENGINE_ONLY_THIS_COMPUTER`, which the test programs set and hand on (as `ENGINE_NO_SOUND`, 114), leaves
only 127.0.0.1. Otherwise Windows would ask about the firewall in the middle of somebody's work, and every run would call into their network.

**234. A lobby is a notice of a session, not a second group of members.** The first plan gave it members and an owner, as Steam does. Then two
places would say who is there, and they can disagree. So only a host has one, and it is gone with the session. What it costs: nobody can wait
in a lobby before there is a session. A session does that just as well.

**235. In the local network who looks asks, and who has a lobby answers.** Rejected: hosts that call out all the time, which would send packets into
the network of whoever only waits, and would find nothing in the first moment either. One second is a compromise between a player who waits and an
answer that comes late.

**236. What lobbies answer is input**, like messages (226): it comes at the beginning of a step and is recorded. So is `Lobbies.MakeCode`, the only thing a
script can call that does not come from the seed: two games with the same seed must not have the same code.

**237. A Masked Blend names its joints in the node, not in an asset of its own.** The user asked for a skeleton mask in a node. A mask is a few names
as a rule, because each counts for all that is below it, and is needed in one place of a graph. As a file it would have to be made, named and found
first. If several graphs come to share one, an asset can still be added beside the list.

**238. A Masked Blend can keep the direction of the pose it lays over.** A weapon is aimed in the clip with the hips it was made with. On hips that
turn towards the way somebody runs, and lean, it would point elsewhere with every step. The standard is nevertheless `OfBody`: a wave of the hand
belongs to the body that waves.

**239. A service that knows people says so by what it answers, not by being of another kind.** `Connect`, `MyName`, `Friends` and `Invite` are there for
each lobby service, and one without friends has none. So a game's menu is the same for Steam and for the local network. What they answer
comes from outside in the middle of a step, as a code does (236), and is recorded where it was asked.

**240. Steam is connected when a game says so.** Not when the project opens, nor when Play is pressed: from then on all friends of whoever works
there see them play. The price is that a game nobody has told to connect hears of no invitation.

**241. Guests never enter the lobby on Steam.** They read what it says and join the session (234). Rejected: entering it, as most games with Steam do.
Then Steam would count members of its own, choose a new owner when the host leaves, and need to be asked who is there.

**242. The editor looks for plugins beside itself.** The Steam plugin comes with the engine, so nobody should have to say where it is. What is given with
`--plugins` counts before it, so tests can put another in its place.

**243. The tests have a Steam of their own.** `tests/Plugins/LocalSteam` is the plugin with another file in place of the one that calls Valve. Two real
editors can then invite each other, on every computer and on GitHub. It also stands in for the second account while a game is made. What
it cannot show is whether Valve does what its documents say.

**244. An exported game is on Steam from its start, and the editor is not** (240). Whoever opens a project does not play; whoever starts a game does. Only
so can it be asked in while its menu is shown, and only so is Steam there before the graphics device, which its overlay needs. The plugin
says of itself that it wants this. Rejected: a setting of the project, which every game with Steam would have to find and set.

**245. A game that others play in goes on while its window is put away.** One that waits is right for a single player (`EXPORT.md`), but a host who looks at
something else would stop the match for all, and be taken for lost after some seconds. A game that never asked for the network waits as before.

**246. Whoever only tries an exported game has no network.** `--check` runs with every export, and agents replay recordings: friends would see that
as being played, and a recording would depend on who else is there. Its scripts hear the same kind of answer as without Steam, so nothing in them
has to know of it. `--with-others` says that others are wanted, and takes the steps in real time, because the others do as well.

## Global illumination

How it works is in `GLOBAL_ILLUMINATION.md`.

**250. Light that bounces comes from probes that stand in a grid in a box**, and the box is a component that is placed like
any other thing. Each pixel mixes the probes around it, whether it belongs to a wall, a pane of glass or a particle, and the
same probes can be written to a file for cards without ray queries, which the milestone asks for. Rejected: rays from each
pixel, whose noise has to be averaged over many pictures by where each pixel was before, which nothing here knows, and which
leave nothing to bake; probes that go along with the camera, for which the same holds, and with which a room looks different
depending on where one came from; pictures of light on the surfaces of meshes, which need texture coordinates that most meshes
have not, and cannot light what moves. A probe stands in the middle of each cell of the box and not at its corners: there the
box of a whole scene has the ground and the backs of the outer walls, where a probe is of no use, and the test room was a
quarter too bright because its walls had to ask probes farther inside.

**251. A probe knows exactly which places around it it can see.** The usual way (Majercik et al. 2019) keeps how far away
things are in each direction, with their spread, and guesses from that whether a place is hidden. The guess is never quite
zero, so a dark room beside a sunny street is not dark, and an exposure that follows the scene shows it. Here a probe traces a
short ray to each of 12 x 12 x 12 places as far as the next probes, and keeps how deep the place lies behind the first surface
on the way. A place in between is then read from a small solid texture, and nothing comes from a probe for which it lies
deeper than about 12 cm, at the usual metre between probes. So behind a wall of 20 cm the light is exactly nothing, which a
test holds to. It costs less to read than distances, and the rays are only traced where something has moved. First only yes or
no was kept. That is an eighth of the size in a file, but it leaked in the corners of rooms that stand at a slant to the
probes: what lies between places that are 18 cm apart reaches 31 cm across them there. Depths can be mixed between places and
stay right for an even wall, however it stands.

**252. The rays of a probe are always the same 512**, spread evenly and turned for each probe, 64 in each round of eight. What is
shown is the average of the last eight rounds. So nothing flickers in a scene that stands still, not even a little; a change is
taken in completely after eight rounds, an eighth of a second, and what bounces again follows behind; and the same scene gives the
same picture every time, which the tests need. Rejected: other rays for each picture with a running average, which either
flickers or takes a second. Once nothing changes any more, no ray is traced at all.

**253. In a box the probes take the place of the sky's light, they are not added to it.** Their rays that hit nothing see the
sky, so the light of the sky is in them already, with the parts of it that walls hide. A mirror image of the sky is dimmed by
how much of it the probes see, and what they get from walls instead is added. At the sides of a box both pass into each other.
Without a box not one number is computed in another way than before.

**254. The scene for rays is a part of its own (`RayScene`) that knows nothing of probes.** It is handed shapes, whatever they
belong to, and where they stand, builds what the card needs and tells whether anything has changed and where. Ray-traced shadows
and reflections (milestone 10) and terrain use the same one. Characters are not in it yet: their shapes would have to be built
anew for every picture, and between probes a metre apart a character's own light and shade would not be seen. They, sprites
and particles receive the light and give none back, and glass lets it through.

**255. Baking is the same thing with more rays**, on a card that has ray queries, into an asset that holds what the probes would
hold. So there is one way to compute the light and one to show it, and no second one to keep in agreement. What the box is set
to decides: `Live` takes the asset only where the card cannot do it itself, `Baked` always. Rejected: a baker on the processor,
which would need all materials, textures and nodes a second time; and light that is baked without its sky, so that this could
change: it looks wrong as soon as the sun moves, which is most of what bounces.

**256. A material made of nodes throws back what it looks like as a flat square.** Its nodes cannot be run where a ray hits,
because each such material is a program of its own. So each is drawn once into small pictures of its colour, its metalness and
roughness, and its glow, and rays meet a plain material with these pictures. What depends on the place in the world is not at
its place then, but its average is right.

**257. The box is made to fit by itself, and is found where the other light is.** "Add Global Illumination" in the Lighting panel
puts one around everything that has a mesh, and that is all it takes: it is live at once. The simple settings are whether it is
live or baked, how bright it is and how close the probes stand, with one button to fit it anew and one to bake. Its size is set
in Details like that of anything else. Rejected: a box that always is as large as the scene by itself, because one distant
mountain would then pull all probes apart.

**258. What ends where the box ends and looks out of it belongs to the outside.** A box that just fits has the outer sides of
its walls on its own sides, no probe stands before them, and they were black. Now they have the light of the sky, as they do
without a box.

**259. For rays a terrain has triangles of its own, which follow the boxes and not the eye.** Those that are drawn change with
every step, and the light would never come to rest. Those for rays depend on where the boxes are and how close their probes
stand, so a scene at rest costs nothing, and all views of it have the same light. Rejected: every cell of the ground, which
with 4096 x 4096 of them would take more memory than most cards have; and the heights as they lie on the card for drawing, with
a shader that looks for the place where a ray hits, which the units for rays do many times faster with triangles.

**260. "Fit to Scene" takes of a terrain what lies around the things that stand on it**, below them, however far, and beside
each of them as far as it is high itself, because that is about how far it lights the ground. All of it would pull the probes
so far apart that nobody would see any light bounce at the houses, and so would the height of the whole scene beside every
stone. Where nothing but terrain is there, all of it is meant. Ground that begins higher above all things than they are high
is left out: an island in the sky lights nothing down here, but the roof of a cave does. However the box is tilted, below and
beside are those of the world.

**261. A box may fade towards its sides (`Fade`), and does not unless it is told to.** Houses have walls where a box ends, and
what is outside would shine through them. On open ground there is nothing to hide the edge, so "Fit to Scene" sets it there:
as wide as the ground that it took beside the things, so that these have all of the light. Rejected: to do it always, at a
width that follows from the probes, which lets the sky into every room; and light that goes on beyond the box, which nobody
measured there.

## Terrain

**280. A terrain's ground is never changed, only replaced** (`TERRAIN.md`). It is cut into blocks of 128 x 128 cells that are
shared by pointer, and whoever digs gets another ground that shares all the others. So undo, the graphics card, physics, the
file and a script in a game each find out by comparing pointers what is new to them, and none has to be told by the others or
can be told wrongly. Rejected: one large picture of heights with a list of rectangles that were touched. It needs a copy for
every step back, a lock for each thread that reads, and everyone who watches has to have heard each change.

**281. The ground is an asset and not a part of the scene file.** One of 4096 x 4096 cells takes 54 MB when it is packed, which
no text file should carry, and two scenes can stand on the same. What a script digs is not written into it: a game does not
change its own files. The four layers belong to the component, so the same ground can be snow in one scene and grass in
another.

**282. Levels of detail are squares that are divided near the eye, and their corners slide**, instead of rings around the eye
or a mesh that is thinned for each place. Between two levels every corner moves onto the coarser one before it is used, so
there are neither cracks nor jumps and nothing has to be sewn together. The cost depends on the picture and not on the terrain.
Rejected: making the triangles on the card with tessellation or mesh shaders, which not every card has that the engine runs on.

**283. Four layers, painted cell by cell, and no more.** The brief asks for four. Their shares fit into one number of 32 bits,
a pixel reads one texture for them, and no place can have more than its shares allow. A fifth would have to be paid for
everywhere.

**284. What is solid is what is drawn.** Jolt gets a field of heights for each block, cut along the same diagonal as the
triangles that are seen near the eye. At the edges between two blocks a fast body would catch, since each block has its own
edges for Jolt; such touches are left out when the ground goes on beside them (`PHYSICS.md`). Rejected: one field for the whole
terrain, which would have to be made anew for each hole that is dug, and a mesh, which takes several times the memory and the
time to make.

**285. A stroke goes through the command layer in each picture**, as every other edit does, and is one step of the history. The
file is written when it has been quiet for a second and before anything that reads it. Writing in each picture would hold up
the brush on a large terrain; writing only when the scene is saved would let a game or an export start with old ground.

**286. Terrain is shaped in a mode of the viewport**, like tiles (217), and the first stroke makes one, since every place to
work begins empty and ready. The brush measures the pointer's place against the ground as it was when the stroke began: against
the new one it would climb onto what it piles up. Raising goes by time and not by pictures, and by the brush's size, so that a
large brush makes hills as quickly as a small one makes mounds.

**287. Hills are made of our own noise, and it is the same on every computer.** It uses only additions, multiplications and
square roots, no function that a library may round in its own way. So a seed that somebody writes down gives their landscape
again anywhere.

**288. The ground says where its entity stands on it.** It could always be the middle, but then a terrain that gets larger at
one side would have to move its entity, and everything below it back: one change in two files, of which either can be saved
without the other, and other scenes with the same ground would find their land beside their houses. With the origin in the
ground, `Terrain.Resize` changes that and nothing else.

## What plugins add to the window

How they do it is in `PLUGIN.md`.

**320. Plugins show things in the viewport through a small set of parts: lines, faces, texts, icons and handles.** They are given in
metres and in the world, and the window draws them, so they look and work like the engine's own icons and arrows: a click selects,
a drag snaps, Esc takes it back. Esc does not leave it to the part to calculate its old value from the old place, which would not
give the same number: the step of that drag is undone and forgotten. Rejected: giving plugins Dear ImGui's drawing list or the
graphics card, which would tie every plugin to one version of them. `PLUGIN.md` rules both out for panels, too.

**321. While a viewport part or a Details part draws, its plugin can only read.** The world that it draws is being used by the
window at that moment. What it wants to change waits until the picture is finished (`ViewportView::Run`, `PanelView::Run`), and
`EditorHost::Run` refuses everything but queries until then. Panels keep the freedom they had, because they are drawn when nothing
else is.

**322. A plugin's page is remembered beside the engine's page and not in its place.** So General comes to the front when the plugin
is taken out, and the plugin's page returns with it, also after a restart. A page opens only kinds of assets that plugins bring: two
editors for one material would leave open which of them a double click means. When two plugins name the same kind, the first one keeps the
double click and the log says so: that is no reason to refuse the second one with all that it has. Thumbnails and icons follow
the same rule.

**323. A plugin paints its thumbnails on the window's thread**, because its code can be called nowhere else, and gets the asset as it was
read for that, by the same rules as for all others. One is painted at a time between two pictures of the window, as for prefabs.
Kinds that the engine draws are refused, so a plugin cannot change how a texture looks in somebody's project.

## Ragdolls

How they work is in `RAGDOLLS.md`.

**290. A ragdoll is a component that finds its parts by itself, not an asset that somebody has to make.** Most characters need nothing but the
component. Its parts are no entities either: each figure would put 17 of them into the outliner. The price: a script cannot put a
component on a forearm; what is to hang there uses `JointAttachment`. An asset can be added later without breaking anything.

**291. While a ragdoll falls, its entity stays and whoever steered it stands still.** If physics moved the entity too, it and the scripts would both
do so. A `Character` that went on would push others about where nobody is seen any more.

**292. How far a joint bends is told by its name.** The geometry alone cannot tell a knee from an elbow. Names that say nothing get a joint of medium
width instead of a message, because a spider should fall as well. Rejected: a list in which one says what is what, before anything falls.

**293. Limbs of a ragdoll are four times as hard to turn as they should be.** A foot of 1 kg with a body of 70 kg on it is bent out of its joint
otherwise. Jolt's own help for that makes neighbours equally heavy, and then a hand hits as hard as a chest.

**294. The limbs of who stands are no bodies; rays meet them all the same.** 17 bodies for each character would have to be moved in every step, and be
kept from touching anything, for the few steps in which somebody shoots. Placed when they are asked for, they are also exactly where the
animation is seen, and not a step behind. The price: triggers and touches never notice a single limb of somebody who stands.

**295. What is held in a hand is told by the mesh, not by its name.** Weapons that are skinned to the character's own skeleton would otherwise be limbs of
a metre's length. A mesh counts as held when all of it follows joints below a hand.

**296. A Ragdoll keeps only what of its parts is other than found.** A list of all parts, written once and then edited, would be simpler to read, but it would
stay as it was when the model gets longer arms or the finding gets better. What is a change is told by comparing with what was found, so a value
that is typed back to what it was is none. The price: whoever finds parts differently in a later version changes characters that nobody touched.

**297. Towards is one rotation, not the two directions behind it.** The axis and the side have to be at a right angle, and rings turn both at once. A hinge
keeps its axis at a right angle to the bone whatever is set, or a knee would turn its shin around instead of bending it.

## The grid of the play area

**316. The grid is calculated, by a node that anybody can use.** It was a picture of 512 x 512 pixels on UVs that a script
had laid out. Such a picture is blurred from close by, and needs UVs in metres on everything that it is to lie on. The node
`Grid Texture` works out how much of a pixel lines cover, and lies on all sides of a thing without any UVs. Rejected: a
special material of the engine's own, which could not be opened, changed or joined with anything in the Shader Editor; and
planes that are blended where they meet, which show two grids on every ramp.

**317. Lines belong to the thing, unless they are told to follow the world.** A block that moves carries its lines along, one
that is turned keeps them along its edges, and both have whole squares from their middle on. For ground and walls that are
built of many blocks the other way is better, because their lines go on from one to the next; so both are there (`Follows`).
Either way a square is a metre on every side, however the thing and its parents are scaled.

**318. The build compiles the shaders of the starters.** A compiled shader fits one version of the engine's own shader files,
so in the repository it would be stale after nearly every change to the renderer. Without it a new project would show plain
colours for a moment, until the editor has compiled it. So the editor has an option for that, `--compile-shaders`, which the
build uses, and which checks the shaders of any project without opening it. It asks for a project's folder, because opening
one lays a label beside every file that is an asset. The build also takes files out of the copied resources that are gone
from the source: in old build folders the picture of the grid would have been copied into every new project for good.

**319. The seven materials of the play area share one shader**, and each brings its colour and roughness along. One place
says how the lines look, and one shader is compiled instead of seven. So that somebody who opens it in the Shader Editor
finds the colour, the list beside the canvas shows what the nodes get out of the material itself. A change to the lines
changes all seven; who wants others for one of them copies the shader.

## Ray tracing

Read on 26 and 27 December 2026. `RAYTRACING.md` says how it works.

**330. Shadows and reflections by rays are two settings of the project, both off to begin with.** The brief wants them "as a setting". They
belong to the game and not to a scene: a player who turns them off means everywhere. `Graphics.Set` lets a game's own menu do that,
for as long as it is played; what a player chose is kept as every other choice is, with `Game.Save`. The editor's viewport shows
what the project says, so that nobody lights a scene for shadows that the game does not have. There is no third setting for
quality: few plain ones were asked for, and what they cost is known (`RAYTRACING.md`, "Speed").

**331. Each view has its own scene for rays, and shapes are shared between all of them.** The ground is cut fine around one eye,
characters are only in where they matter to one picture, and the probes' scene must not hear of characters at all, or no light would
ever come to rest. What takes memory and time is the structure of each mesh, and of that there is one. Rejected: one scene for each
world, which would have to be right for every eye that looks at it.

**332. No picture is made out of the ones before it.** Engines that trace rays mostly gather them over many pictures, and pay for it
with shadows that drag behind and light that swims where something was hidden. That takes the motion of every pixel, which nothing here
knows yet, and a picture for a file would need many of them. Here neighbours help each other instead: pixels side by side ask for different
places of a light, and what belongs to the same surface is averaged. A picture is right at once and the same every time, so tests can compare
it. The price is that reflections in rough surfaces stay a little uneven.

**333. Shadows are found before the surfaces are drawn, and kept as numbers beside the picture.** Then the surfaces' shaders, those out of nodes
too, stay what they are and only read another number. There is room for eight lights at one place; lamps that cannot shine on the same place
share a number. What goes beyond that keeps its shadow map, as do glass, sprites and particles, which are nowhere in that picture.

**334. A light says how large it is, beside how soft its shadow maps are.** `ShadowSoftness` is a width in metres, everywhere the same, and has no
meaning for rays; a sun of half a degree has none for shadow maps. One number for both would change every scene that there is as soon
as the setting is turned on or off. The simple lighting shows the one that counts now, under the same name.

**335. Rays that begin on ground begin on top of the rays' own ground.** The ground that is drawn slides from one level of detail into the next in
every picture, and its triangles cannot be those of the rays. A place that lies a little under theirs would stand in its own shadow. A field of
heights has no caves, so ground close above a place that is seen is always a mistake and never a shadow. Close is a metre and a sixteenth
of the way to the eye, more than the two ever differ: what lies deeper is a cellar, and dark. Rejected: moving the start of the
rays far away from the surface, which lets light creep under everything that stands on it.

**336. Surfaces up to a roughness of 0.4 mirror by rays, from 0.6 on none do.** What is rougher blurs its surroundings so much that the sky and the probes
say as much, and rays would only bring unrest. In a mirror image a mirror shows the sky and the probes and no further image.

## 2D extras

**360. Tiles that find their edges are called auto tiles, and their rules lie with the sheet.** Unity says Rule Tile and Godot Terrain; Terrain
is the ground of three dimensions here, and the tiles themselves are called auto tiles nearly everywhere. A map holds plain numbers of tiles
as before. Rejected: the auto tile's name in each cell of the map. It would make two truths about one cell, every reader of maps would have
to know the rules, and a map painted by hand could never join in. The price: a frame can be in one auto tile only.

**361. One description for all layouts, and the closest tile where none fits.** Godot asks for a mode (sides, corners, or both) and Unity for a
rule for each neighbor with three states. Here each tile says which of the eight cells around it are its own, and what is missing is
filled in by likeness. A block of 3 x 3, 13, 16 and 47 tiles all work without being named, and a set can grow tile by tile. Rejected:
finding tiles that fit by turning others, which looks wrong with light from one side; it can be added as a switch.

**362. Which tile is which is read off the pixels.** Marking 47 tiles by hand is what people like least about the others. The marks can be
corrected over the sheet, but mostly nobody has to. Rejected: templates to choose from, because sheets put their tiles in dozens of orders.

**363. A tile that is put by its number changes nothing beside it.** Whoever takes a single tile wants just that one, and an agent that writes
a level by numbers must get what it wrote. Erasing does change what is beside it, because a hole without edges is never what is wanted;
it does so only beside auto tiles.

**364. Clips of a sheet are made in Details of the picture, not on the page Animation.** They are part of the sheet, and that is cut over
the same picture in the same place; whoever has just cut it continues with a drag. The page Animation is about bones, curves and files of
their own, of which a list of frames has nothing. Rejected: a panel for clips alone, because it would show the same picture a second time.

**365. A drag is a clip, without a question before it.** Its name, speed and loop are right for most as they are, and are changed while it
runs. A drag that was a mistake is one step to undo.

**366. Clips of sheets tell events, and scripts hear them as those of other clips.** A step that sounds or a blow that hits is as common in
flat games as in others. `OnEvent` was there already, so only the list of frames was missing.

**367. Work is shared among threads that are kept, behind the function that was there.** `ForEachInParallel` started threads for
each call, which costs more than the sprites do. Now they sleep in between and whoever calls works along, so that a call within
a call cannot wait for itself. A thread begins with the same share each time and then helps the others, because what it had
before is still in its cache; that saves up to a tenth. Rejected: a system of jobs that depend on each other; nothing here needs
one, and it can be put behind the same function.

**368. Nothing depends on which thread does what.** Every batch has a fixed size and a fixed place for what it makes, whatever
the number of threads. A test with thousands of sprites, maps and glass among each other looks at every pixel, and a game runs
the same everywhere.

**369. What is kept between two pictures is where the sprites are in the world, not what they look like.** Scripts change values
without telling anybody, so values are read again each time. An entity that comes or goes raises the world's `Revision`, and
only then is it looked through again.

**370. A layer is a tile map of its own, and the panel shows them as a list.** Scenes, colliders, scripts and undo already work
with entities, so a layer can be solid, move on its own or be found by a script without anything new. Unity and Godot do the
same today; Godot gave up its layers inside one map for it. What was missing is seeing and ordering them together, which the
list `Layers` does, in place of a menu of maps. Rejected: layers inside the component `TileMap`, because each of its commands
and Lua functions would need one more argument.

**371. A hidden layer is still solid.** `TileMap.IsVisible` is about the picture alone, as that of a `MeshRenderer`. So a layer
that only says where the walls are, which many games have, needs no transparent tiles. The brushes refuse to paint on a hidden
layer and say so.
