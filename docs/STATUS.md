# Status

**Milestones 0 (Foundations), 1 (Core), 2 (Automation), 3 (Renderer), 3A (skeletal animation), 3B (the atmosphere), 4 (Editor)
and 4A (2D) are done on Windows.** Linux and macOS are postponed. The editor has the viewport, Outliner, Details, Lighting,
Content Browser, log, history, playing in it, the Modeling Mode, the Shader Editor, the pages Animation, Interface and VFX, the
project's settings, and an interface for plugins, which can add pages and parts of their own to the window.
Milestone 5, gameplay, is done: physics, sound, scripts in Lua, prefabs, the interface inside a game, and 5A, particles.
Milestones 6 (exporting) and 7 (the two games that prove it) are done on Windows, with a third game for 2D. Milestones 8
(terrain), 9 (global illumination) and 10 (ray tracing) are done on Windows.
Of networking (milestone 11) these are done: the lowest layer, its use in games, UDP with lobbies in the local network, and Steam
with lobbies, friends and invitations, which has not been tried with Steam itself (N1 to N5 of `NETWORKING.md`).

## What works

The milestones were run on the development machine (Windows 11, Ryzen 7 7800X3D, GeForce RTX 5070 and the processor's Radeon).
The library, the two programs and the tests build without warnings in debug, in release and with
AddressSanitizer, and all tests pass in all three. A fresh clone builds and
passes with the README's commands, and so it does on GitHub's Windows machine once a week, where the suites that draw are left
out because it has no graphics card.

**Foundations**
- A lit triangle is drawn through NVRHI on Vulkan 1.3, into a texture without a window, and into the swapchain of a window
  that is never shown. Both match the accepted reference. Vulkan's validation layers and NVRHI's find nothing wrong.
- The best adapter is chosen automatically; one can be picked by name.
- No test can open a window: not for a missing DLL, not for a crash or a failed assertion. One that hangs is stopped.
- Results with file and line, log with numbered lines, whole-file reading and writing, PNG reading and writing, JPEG
  reading.

**Core**
- JSON whose errors name line and column, and which writes every float so that it reads back as the same one (all 2^32 were
  tried).
- Types described once (fields, limits, units, versions with upgrades). Wrong values are refused, and the message says what
  would be valid.
- Worlds: entities in a tree, components of any described type, including types that are known only at run time.
- Scene files that save and reload identically. Components that cannot be read are kept and written back byte for byte.
- Sixteen commands for entities, components, history and scenes. Undo, redo, groups, merging of drags, a warning before unsaved
  work is lost. 400 random edits are undone and redone twice, compared as text after each step.
- Named actions, multiple gamepads, local profiles and runtime rebinding (`INPUT.md`). Keys and mouse were tested through
  a hidden window's message queue. Controller states and simultaneous presses were simulated.

**Automation**
- The editor runs without a window: `--headless` for JSON-RPC, `--mcp` as an MCP server, `--mcp --attach` to use one that is
  running (`README.md` says how).
- 196 commands: projects and their settings, plugins, scenes, entities, components, assets, files, sheets, tile maps,
  terrains, particles, colliders, ragdolls, meshes, animations, shaders, scripts, prefabs, a game's interface, the atmosphere,
  global illumination, history, playing, physics, sounds, network, screenshots, log. Each describes its arguments as a JSON
  Schema. The parity test looks up every one of them through the automation interface.
- A game is played in a copy of the scene, in real time or by an exact number of steps, with keys, sticks and pointer injected.
  Its entities and input actions can be read at any moment. Characters play their clips in it, objects fall and collide, and
  scripts run.
- A test starts the real editor as an agent does and builds, saves, plays and inspects a scene through MCP; a second editor, with
  the other version of the protocol, opens and reads it. The messages were checked against both official schemas once, by
  hand. **No session of Claude itself has been connected yet.**

Measured in release: 50,000 entities are saved in 0.3 s and loaded in 0.6 s; one edit costs 3 microseconds.

**Renderer** (`RENDERER.md` says how it works, what its limits are and how fast it is)
- On Windows the editor prepares textures for the card in the background and exports the copies with the sources.
  **Max Size** (2K by default) and **Compression** in Details leave the original files alone. **Preview** switches
  between the result for each use and the original (`RENDERER.md`, `EXPORT.md`).
  Tested in Windows Release on a GeForce RTX 2080 SUPER. At original resolution BC7 saved 65.6% of the allocation
  for the splash picture and 75.0% for the logo.
- Any asset can be replaced by another one everywhere, and what comes from outside the project can be copied into it as a file to edit:
  materials, clips, graphs, shaders, scripts and effects as the editor's own files, textures as `.png` or `.hdr`, models and meshes
  as `.glb`. What is written as `.glb` comes back the same, with its skeleton, skin and materials. Each material of a model file
  can be exchanged for one of the project.
- glTF 2.0 files with meshes, nodes, materials, textures, lights and cameras, as text or binary; PNG, JPEG and `.hdr`
  pictures; materials made in the editor. Assets keep their ids when files are renamed or moved. Damaged files give a
  message.
- Metallic-roughness materials, opaque, cut out and transparent, with normal, occlusion and emission textures. Suns, point
  and spot lights. Soft shadows from all of them, stable while the camera moves. Light and reflections from an image of
  the sky.
- A material can have a second layer of texture over its color, mixed as image editors do it. The strength of a normal texture can
  be above 1.
- Ambient occlusion, bloom, manual or automatic exposure, two tone curves, contrast, shadows, highlights and saturation,
  anti-aliasing. Volumes with other effects, fog or sun, for a box or everywhere.
- Decals: dirt, blood, posters and road markings of any material on walls, ground and moving objects, lit like the surface they are on. They
  are made with Create, framed and hidden like everything else, and can be turned off for a character.
- Depth of field: a camera is sharp at a distance, over a depth, and blurs the rest as strongly as its maker likes. Near objects blur
  over what is behind them, and what is sharp stays exactly as it was.
- Motion blur: objects, characters, particles that are meshes, terrain and the camera leave streaks while the game is running, as long on
  a slow computer as on a fast one. What is teleported leaves none, and single images stay sharp.
- Light shafts: suns, spot lights, point lights and the atmosphere have one number for how clearly their light is seen in the air, as beams
  through windows, between trees, under lamps and between thick clouds. They take 0.3 to 0.6 ms on the RTX 5070 at 1920 x 1080.
- Fog that thins out above a height, and volumes: boxes in which fog, sun and post processing are different. Tested against
  calculations by hand and without a window. **Nobody has used them with a real mouse yet.**
- A test scene with each of these is drawn and compared, on the GeForce RTX 5070 and on the processor's Radeon. All ten new
  reference pictures were looked at before they were accepted; what can be computed is checked without a picture.
- A frame of 1920 x 1080 with 1,100 parts, 3.6 million triangles and 314 lights takes 1.6 ms, one with 11,400 parts 7.7 ms.
- Nine commands for assets and models (import, make, change, move, place) and one for screenshots from any place, which an
  agent gets as a picture. 361 screenshots in a row do not raise the editor's memory use.

**Skeletal animation** (`ANIMATION.md` says how it works, what its limits are and how fast it is)
- glTF skeletons, skins and clips. A placed character plays at once, casts shadows and is drawn with every kind of material.
- Clips loop, crossfade, follow each other, and are blended by a number (walking to running). They send events
  at set times. Lights, cameras and other models can be attached to joints,
  also to those of a character that is not their parent, with or without the joint's rotation.
- Clips are assets. One from a model can be made into a file of its own, whose keys can be read, set and removed, by an agent
  as well as in the Timeline, which makes the file with the first change. A clip can be locked.
- The Timeline, the first panel of the page Animation: playing, keys, curves with handles, auto key, moving a joint by its
  numbers, copying to other joints, thinning out keys, and the character in that pose beside it. Everything is a step of the
  history, and a whole drag is one step.
- Its curves have the menu one knows from Blender's Graph Editor: handle types, ten easings to the next key, from
  Sinusoidal to Elastic, mirroring, snapping, and pasting flipped to the other side of the body. A selected key has handles to
  drag wherever a curve or a straight line enters or leaves it, and a key that is dragged snaps exactly above or below another
  one, with a line between them.
- 26 tests click and type through the Timeline, 24 more try what it does to keys without a window, and its reference pictures
  were looked at before they were accepted. **The user has begun to use it with a real mouse**; what they found has been fixed.
- Animation Graphs: an asset with nodes, blends by one number or two, and states with transitions and conditions, that any
  number of characters play in a game and in the viewport. A game sets its parameters. Characters without one work as before.
- The Animation Graph and the State Machine, the other two panels of the page, on the same canvas as the Shader Editor: the
  graph is built with the mouse while a character plays it at the side, with parameters to try it out, and what is playing is
  shown on nodes, states and arrows. 26 tests build graphs and machines in them; three new reference pictures were looked at
  before they were accepted. **Nobody has used them with a real mouse yet.**
- A parameter can be a Vec3, and the node Look At turns a joint toward one: a head that follows somebody. Covered by tests, and
  one new reference picture was looked at. **Nobody has used it with a real mouse yet.**
- A parameter can be a rotation as well, a Quat, and the node Two Bone IK bends a leg or an arm until its end is at a place in
  the world, with the rotation it is given: a foot on a step, a hand on a railing. Covered by tests, and one new reference
  picture was looked at. **Nobody has used it with a real mouse yet.**
- Details lists the parameters of an Animator's graph. Each character can start with other values, and be reset to the graph's.
- An agent makes the same graphs with ten commands, and gets a list of what does not work yet.
- `Render.Screenshot` shows a character as it will be at any later moment, without playing.
- A hundred characters of 60 joints take 0.7 ms of processor time, for a frame and a step of the game together.
- Three new reference pictures were looked at before they were accepted. A mesh that is moved by a joint looks exactly like
  one that is moved by its entity.

**The atmosphere** (`ATMOSPHERE.md` says how it works, what its limits are and how fast it is)
- One component gives a scene a sky by place, date and time: sun, moon with its phase, stars, thin clouds, haze. All light
  on the scene follows from it, by day and by night.
- The clock runs in a game, through sunset, night and midnight. Tests go through whole days in small steps and find no jump.
- Sun and moon are where the almanac says, also during three eclipses.
- A sky that changes in every frame costs 0.16 ms on the GeForce RTX 5070.
- An agent asks where everything is and places the sun by its height. Tried through MCP with the real editor.
- Seven new reference pictures, from noon to stars, were looked at before they were accepted.
- Thick clouds in two layers, with eleven types after the cloud atlas of the WMO, one choice for each layer in the Lighting panel. The sun and
  the moon light them, they cast shadows, drift with the wind, and are visible in reflections; the camera can be below, inside or above
  them, and the layers can reach into each other. They take 1.3 to 3.4 ms on the RTX 5070 at 1920 x 1080, and 0.4 to 1.3 ms with the
  project's setting `CloudQuality` at `Low`. The processor's own graphics take 48 to 129 ms and 13 to 36 ms. Eleven reference pictures were
  looked at. **Nobody has seen them in a real game yet.**
- Clouds placed by hand: Create puts one where one points, as large as fits into the view, and it is moved, rotated and scaled like
  everything else. Five types and a seed give any number of different ones. One can fly through and between them; they stand in front of,
  behind and inside each other and the clouds of the sky, cast shadows, and hide glass, sprites, particles and light shafts behind them.
  They take 0.4 ms (one) to 1.3 ms (a hundred) on the RTX 5070 at 1920 x 1080, and up to 2.7 ms together with those of the sky.
  Tests fly through one in steps of 5 cm, and look at wires, sprites, haze and mirrors around them. Four new reference pictures were
  looked at. **Nobody has used them with a real mouse yet.**

**Global illumination** (`GLOBAL_ILLUMINATION.md` says how it works, what its limits are and how fast it is; milestone 9)
- Light bounces off walls and floors in a box that one click puts around the scene. It follows a moving lamp, an opening door
  and the setting sun within half a second. Everything that is drawn receives it; characters, sprites and particles do not
  reflect any.
- On graphics cards that trace rays, the light is computed while the game runs. For others it is baked into a file, in the
  background, with a button or a command.
- A room with colored walls matches a path tracer that shares no code with it to within 8 % on average, and a glowing one
  matches a calculation by hand to within 3 %. **Nothing leaks through a wall of 20 cm**: every pixel behind one is exactly
  black, in twelve arrangements. Corners are up to a third too bright where the probes stand a meter apart.
- Measured at 1920 x 1080 on the GeForce: 0.4 ms more for a still frame, another 0.1 to 0.2 ms while objects move, and 3 ms
  with the maximum number of probes in a box. The feature project takes 1.7 ms on the card.
- Terrain blocks light and reflects it in the colors of its layers, also while a game digs in it. For light, a ground of
  4096 x 4096 cells gets coarser the farther it is from a box, and the box that one click puts around a house fades into the open
  ground.
- Scenes without it look exactly as before: of the reference pictures of scenes only the feature project's has changed,
  because it now has such a box itself.
- Four commands. An agent put a box around a scene, baked it and drew it through MCP with the real editor.
- Drawn on both cards here, and on the GeForce as if it could not trace rays. No card that really cannot was tried. **Nobody
  has used it with a real mouse yet.**

**Plugins** (`PLUGIN.md` says how they work and how to make one)
- A plugin adds component types, systems, importers, assets from outside the project, network transports, settings, and, in the
  editor, commands and queries, which are also automation methods and MCP tools.
- It can have panels in the editor's window, made of the window's own parts. They dock like all others, keep
  their place, and run commands like everything else. One that throws shows the error in its place, and the rest keeps working.
- A plugin can also have pages of its own in the bottom bar, which open its types of assets; lines, icons, texts and draggable handles
  in the viewport; rows in Details; and thumbnails and icons for its components and assets. The example plugin uses all of
  them. **Nobody has used them with a real mouse yet.**
- Its systems can set where each vertex of a mesh is, in every step, as cloth and hair need it (`RENDERER.md`, "Vertices set by
  plugins"). Such a mesh casts shadows, can be hit by rays and selected with the mouse, and moves smoothly between steps.
- Its systems can add prefab instances to a running game, and it can add input actions with default keys, which the project can change.
- It can provide light for global illumination that it has from elsewhere, so that nobody has to bake it.
- Plugins are loaded and unloaded with the project, and can be rebuilt and reloaded while it is open. Nothing is lost without
  them.
- One that does not fit is refused with the reason. One that throws, wherever it does, leaves the editor and the scene as they
  were.
- A plugin can be built in a repository of its own. A test does that.

**The editor's window**
- `editor` without an option opens it. It asks for a project or makes one, and other programs can use it at the same time.
- The viewport: flying, orbiting, panning, looking through cameras; selecting by a click; the gizmo to move, rotate and scale,
  with snapping; a gizmo that rotates the view, a compass, icons for lights and cameras, lines that show their range. The mouse
  is read as late as possible, so that the view does not lag behind it (`RENDERER.md`, "How old a picture is"). It shows
  the finished picture, or only the occlusion, the normals or the wireframe (Alt+1 to Alt+4).
- The selection has an outline in the blue of the Z axis. A brighter blue travels around it with a faint glow, as long as the
  window is in use. A small preview shows what the selected camera sees; dragging its edges gives it any size and shape.
- Every page opens empty and ready to be worked on, and the first change there creates the file.
- The sun has an icon in the scene that can be put anywhere. Rotating it rotates the sun, scaling it makes the sun in the sky
  larger.
- The Outliner with a search, an eye for each row, dragging, and blue dots for what is not saved. Details for every described
  type, several entities at once, and materials. Lighting for the sun and the sky, *Simple* with the settings one mostly
  uses, among them the phase of the moon, and *Advanced* with everything.
- The Content Browser makes, renames, moves, copies and deletes files and folders, which go to the Recycle Bin; folders can have
  an icon and a color. Textures, fonts, materials, shaders, meshes, models and prefabs have thumbnails, there
  and wherever one is chosen; other threads read what those need, so the window never waits (`WINDOW.md`). Output Log with
  counts and a search. History, where a click goes back to a step.
- Playing in the viewport, simulating, pause, single steps. Esc releases the keys and the mouse, and a second Esc stops the game.
- Playing in a new window, as large as the project's settings say, while one flies around in the viewport. 13 tests play in one
  that is never shown. Not tried yet: one that is shown, with a real mouse, on two screens, and the frame rate of both
  windows.
- Every change goes through the commands an agent uses, so it can be undone. Unsaved work is asked about before it would be lost.
- Project Settings (menu Edit) has all that belongs to the project: name, start scene, steps, input actions, collision layers,
  audio and plugins. A key, a button or a stick is bound by pressing it, or chosen from a list. 9 tests click through it; one new
  reference picture was looked at. **It was tried with simulated events only, not with a real gamepad.**
- The user's preferences, and where the panels and the window were, are kept in `Editor.json` in their own folder.
- 39 tests click and type their way through it without a window or a card; 8 more make the real one, never shown. Three new
  reference pictures were looked at before they were accepted.
- By hand, on a desktop that is not shown: maximized, it leaves the taskbar free; it comes back where it was, answers other
  programs while it is minimized, and takes about 1 % of one core when idle. **Nobody has used it with a real mouse yet.**

**The start** (`WINDOW.md`, "The start", says how it works)
- A splash screen appears at once. Its wireframe grows out of the eye as loading progresses, with the real steps and
  counts below it, and the eye lights up when all is ready. Half a second later it falls apart into small squares, from
  right to left. It is shown only when the program starts. While a project opens, the projects menu shows the progress
  itself.
- The projects menu, in a window of its own or in front of the editor: recent projects, each with a picture of how it
  looked last, when that was, version, start scene, plugins and size. It works with the mouse and with the keyboard.
- A new project starts as a 2D scene or as a play area with stairs, ramps, boxes, gaps, a tunnel, a doorway, balls and three
  figures, all of it solid. Strong lines show a meter and thinner ones a quarter of one, on every side. They are drawn by a
  shader (`Materials/Grid.shader`) that everybody can open, change and use on what they build. It is already compiled when the
  project is created.
- Other programs can use the editor while the menu is open.
- 29 tests, most of them with a simulated mouse; 7 more draw both screens with the card and start the real program, never shown.
  Four new reference pictures were looked at before they were accepted. **Nobody has seen either on a real desktop yet.**

**The Modeling Mode** (`MODELLING.md` says how it works and what its limits are)
- All 18 tools: ten shapes made from their dimensions, CubeGrid, outlines and paths that are extruded, outlines and lines
  that are revolved around an axis, lines that are drawn, taken from meshes and filled.
- CubeGrid as in Unreal: E and Q, Ctrl+E and Ctrl+Q, Z for corners, T, R, Shift and drag to select. It continues a mesh that
  was made here, and builds on whatever is there.
- Until a tool is accepted, everything it did can be undone step by step, also after it was canceled. Once accepted, it is one
  step of the history.
- An agent does the same with 13 commands, and can also unite and cut bodies, and give single faces a material.
- Bodies that were closed stay closed. That was tried with many thousands of random cuts, combinations and pulled corners.
- 37 tests click and type their way through every tool. Two new reference pictures were looked at before they were accepted.
  **Nobody has used it with a real mouse yet.**

**Shaders made of nodes** (`SHADERS.md` says how they work, how the page is used, what the limits are and how fast it is)
- Nodes can define how a material looks: 38 kinds besides the Output, among them textures, noises, ramps, math, bumps, the time,
  and a piece of custom HLSL. The result is drawn everywhere, in the viewport, in screenshots and in a running game, opaque,
  cut out and transparent.
- They are compiled in the editor, in the background, and kept in the project. The renderer without the editor draws them from
  there.
- Changed numbers, colors and textures show at once. An error is shown at its node; until it is fixed, the last shader that
  worked stays.
- One shader can serve many materials: its nodes can show the textures of the material that uses it.
- The nodes of a material are shown as soon as anything that has one is clicked; the first change writes them into its file.
- The page: canvas with search, wires, copy and paste, muting, collapsing, cutting, minimap; previews of nodes; the material on
  a ball, a cube, a plane or its own mesh, imported or modeled; the parameters as a list; the HLSL. All of it can be
  undone, and works while an agent does the same.
- Nine commands, tried through MCP with the real editor: a shader was made, broken, reported, fixed, drawn and played.
- The nodes made from the showcase's materials give the same picture as the materials. Every node is compiled by the tests
  with every option it has. 34 tests click and type through the page; four new reference pictures were looked
  at before they were accepted. **Nobody has used it with a real mouse yet.**

**What the editor's window is built on** (none of it needs the window)
- The selection and the user's view of the scene belong to the session. An agent reads and sets both, brings
  entities into view, asks what is at a pixel, and takes a screenshot of what the user sees.
- Undo and redo also restore the selection.
- What is under the pointer is found by the triangles of the meshes, for characters in their current pose.
- The gizmo's logic: which handle is under the pointer, what dragging it does, six kinds of axes, five pivots, snapping.
- The renderer draws an outline around the selection, fainter where something hides it, and a grid on the ground.

**2D** (`2D.md` says how it works, what its limits are and how fast it is)
- Sprites from pictures and sheets, with pivots, flips, sliced borders that keep their size, light on them or from them.
  Sheets are cut evenly, by hand, or by the gaps between the figures.
- Clips of a sheet are played in a game, loop and follow each other. Water and torches in a map are animated by themselves. A
  drag over the frames of a picture, in its Details, is a clip that plays at once; its frames are moved, duplicated and removed in
  a row below, and any of them can send an event to scripts, such as a step or a blow.
- Tile maps without edges, written and read by an agent as rows of letters, painted, filled and flooded. A stroke is one step of
  the history.
- Auto tiles choose the edges and corners automatically, for what is painted and for its neighbors: the sheet says once what
  belongs beside which tile. The usual layouts are recognized from the pixels, several can share a sheet and meet, and a center
  can have variants. Brush, rectangle, fill, eraser, commands and scripts all use them.
- The Tile Mode paints them in the viewport: brush, rectangle, fill, eraser and picker, with tiles that are chosen from the
  picture, flipped and rotated. The first stroke makes the map. Several maps are layers in a list, with an order and an eye each.
  Pictures are cut into frames by hand in Details, on the picture itself.
- One rule decides what covers what, for sprites, tiles and transparent meshes. A click selects what is seen there.
- Pixel art stays sharp, without seams or colors bleeding in from neighbors; a camera can snap to whole pixels.
- A new project or scene can start in 2D. Tried through MCP with the real editor: a board of blocks, from the picture file to the
  saved scene.
- One new reference picture was looked at before it was accepted.
- A map of 1000 x 1000 tiles costs 0.1 ms. 100,000 single sprites take 0.9 ms on the card and 1.5 ms on the processor, which shares them
  among its threads (2.1 ms sorted by height); the aim was 2 ms for each.

**Physics** (`PHYSICS.md` says how it works, what its limits are and how fast it is)
- Boxes, balls, capsules, polygons and tile maps are solid. Bodies fall, bounce, slide, roll and come to rest; elevators carry what
  stands on them; triggers report what is in them; layers can be set to pass through each other.
- A controlled character walks, climbs steps and slopes, slides along walls, jumps through platforms from below, rides on elevators
  and pushes crates.
- The same components serve 3D and 2D games. Everything moves over the tiles of a map as over one floor.
- Systems, plugins and agents can query rays, shapes and contacts, also in a scene that is not being played.
- One command fits a collider to what is drawn; a screenshot shows the outlines of all that is solid.
- Meshes are solid as the hull around them or as their triangles: a whole model at once or part by part, imported or modeled.
  Balls and characters move over the edges between triangles without catching on them.
- Joints hold bodies together: fixed ones, hinges, sliders, balls, and distances for rods, ropes and springs, with limits, motors,
  springs and a force at which they break. An agent built a door, a chain, a bridge, an elevator and a car with four wheels through
  MCP commands alone and played them; that is a test.
- On this machine the same game gives the same result to the last bit.
- Tried through MCP with the real editor: a small level with slopes, crates, a ball and a figure, from the pictures to the played
  game. Two new reference pictures were looked at before they were accepted.
- Characters fall down as ragdolls: the engine finds their parts and how far they bend, scripts push them, and a hit tells which
  joint it struck, even while they stand (`RAGDOLLS.md`). A part that was not found well can be corrected in Details or with the
  gizmo, optionally on both sides of the body at once.
- 1000 bodies in a heap take 3.3 ms a step, 1.9 in a flat scene; 10,000 bodies at rest take 0.9 ms.
- An invalid value that a game calculates, like a speed divided by zero, is put back to what it was, and the log says so.

**Sound** (`AUDIO.md` says how it works, what its limits are and how fast it is)
- WAV, FLAC and MP3 files are assets. Short ones are held in memory, long ones are streamed.
- A source has volume, pitch, repeats and fades, and is heard from its place, near and far, or everywhere. This is the same
  in flat scenes. The game is heard from its listener or its camera.
- Volume groups (Music, Effects, Voices, and what a project adds), which a game changes while it runs, with fades.
- Systems and plugins play a sound once, at a place or without one, move it, stop it, and ask whether it is over.
- Pausing, stopping and removing entities make no clicks. Loops have no gap. If there are too many sounds, the least important
  are left out and come back later; if they are too loud together, they are turned down before they distort.
- Without speakers the same game gives the same samples to the last bit. With them, what the game is told about its
  sounds stays the same.
- In the editor: listening from the Content Browser and Details, icons and distances in the viewport, a switch for the sound
  of games.
- Six commands. An agent learns what a scene would sound like without a device: levels over time, what starts and ends, what
  is probably a mistake.
- All of it is checked by its samples. **Nobody has listened to it yet, and it has never opened real speakers**: that is only
  compiled, and tried with a simulated device.

**Scripts** (`LUA.md` says how they work, what their limits are and how fast they are; `LUA_API.md` lists what they can call)
- Lua 5.4. A file defines how one type of entity behaves, and which values can be set for each of them. Those values are rows in
  Details, with limits, notes and choices, and part of the history like any other.
- They reach every component, also those of plugins, as well as input, physics, sound, assets, timers and other scenes. A plugin
  can add functions for them.
- A saved file is reloaded while the game runs, without a restart. An error stops one script of one entity and is reported
  with file, line and call stack, mostly with what was probably meant. An endless loop is stopped.
- The same scene, seed and keys give the same game to the last bit, including random numbers.
- A script is opened in the user's own text editor, which they can choose (Visual Studio Code, Visual Studio, Rider or
  another), at the line of the error if there is one, and the project gets a file that lets editors complete and explain
  names. **Only the arguments were tried: no text editor has been opened by it yet.**
- Fourteen commands. An agent made a small game, was told of its error, fixed it while the game ran and played it to the end;
  that is a test.
- `tests/Projects/Lanterns`, a small game made with scripts alone, is played, lost and restarted. `tests/Projects/Features`
  uses every component and every function; its test names whatever is not reached.
- What a script saves is there the next time the game is played, such as settings or how far a player has come. When a game
  is only being tried out, nothing is written.
- 1000 entities that a script moves take 0.5 ms a step. A game without scripts has no cost.
- 96 tests; four new reference pictures were looked at before they were accepted. 15 of them play harmful scripts:
  endless loops inside Lua's own functions, all memory taken, tables that refuse to be read. The program keeps running after each
  of them. **Nobody has written one by hand in the window yet.**

**Particles** (`PARTICLES.md` says how they work, what their limits are and how fast they are; milestone 5A)
- Effects are assets made of emitters, and emitters of twenty kinds of modules: where particles start, how fast and how large
  they are, what pulls at them, what they hit, how they look over their life. Values are constant, random, curves, or
  parameters that each source and each script can set.
- The graphics card moves, sorts and draws them, as sprites or as meshes with materials and shadows. They fade before they go
  into something solid, and bounce off what the camera sees.
- The same seed gives the same picture, also for somebody who starts watching later.
- **The page VFX**, the fifth at the bottom of the window: an effect plays while it is made, with its emitters as cards, a
  timeline and the values of what is selected. Modules and emitters are dragged, copied and pasted, also between effects. One
  that is selected in the scene plays there.
- Four commands; Lua plays effects and sets their parameters. A value that refers to a missing parameter is
  refused, and renaming a parameter also updates the values that use it.
- 100,000 sprites take 0.2 to 0.3 ms on a GeForce RTX 2080 SUPER, where 2 were the aim; 100,000 cubes with shadows about 3 ms.
- 42 tests; their reference pictures were looked at. **Drawn only on that card, and nobody has made
  an effect with a real mouse yet.**

**Prefabs** (`PREFABS.md` says how they work)
- An object is built once, kept in a file and placed any number of times. Changing the file changes all instances, except for
  what was changed on them: values, components, names, and parts that were deleted. Prefabs can contain instances of other
  prefabs.
- The changes on an instance are reverted or applied to the prefab, one by one or all at once. Everything is a step of the
  history, also what is written into the prefab's file.
- If its file is missing, an instance waits for it, and none of its changes are lost.
- In the window: made and placed by dragging, opened like a scene with a way back to where one was, a list of what is different
  about an instance. **Nobody has used it with a real mouse yet.**
- Scripts create instances while a game runs, with `World.Spawn`. A plugin can provide prefabs, such as a level from another
  program.
- Six commands. A test makes hundreds of random changes to prefabs, instances and instances in prefabs, and undoes and redoes
  them all.

**The interface inside a game** (`INTERFACE.md` says how it works, how its page is used and what its limits are)
- Menus, health bars and texts are ordinary entities: a Canvas, and on it Boxes with a picture or a plain area, a text, a button,
  or a stack that puts them in a row, a column or a grid. They are anchored to edges and scale with the display.
- Panels with rounded corners, gradients, strokes inside, across or outside the edge, shadows, glow and inner shadows. Text
  in Inter or in the project's own TrueType fonts, sharp at every size and angle. A damaged font gives a message.
- Buttons work with the mouse, the keys and a gamepad. A click on one does not also shoot, and a menu keeps the mouse for itself.
- Input fields, for names, chats and passwords: with a caret, a selection, copy and paste, one line or several, and a limit
  of characters. While somebody types, the game hears no keys but `F1` to `F12`.
- Emojis in every text and input field, all of Unicode 17, from Twemoji. They are inside the program and look the same everywhere.
- A Canvas can be linked to others: a click on a button opens one, `Esc` leads back. It can say what it is for, such as a Main
  Menu or a Heads-Up Display, and behaves accordingly. A Pause Menu opens with `Esc` or the gamepad's menu button and the game
  is paused behind it. None of that needs a script.
- Scripts change all of it, are notified of clicks, and find where something in the world is on the screen, for a name over a
  head.
- **The Interface page**, the fourth at the bottom of the window: all Canvases on endless paper, as the game draws them, and,
  if wanted, each over what the game's camera sees. It starts as empty paper. Arrows show which Canvas opens another; they are
  dragged from one to the other, and a click on one asks what the player clicks for it. Draw, drag, resize, rotate, align,
  copy, put into rows, type onto a button, drop pictures and prefabs, and see it in the shape of a phone or a wide display.
  Guide lines show what is aligned, and each drag is one step of the history.
- After the user's feedback of 25 December: the page has an outliner of its own at the left, and the main one leaves those
  items out; Canvases are moved and resized on the paper and are kept in folders with a color; the tools are in a bar
  at the bottom center; X, Y, W and H have colors; and fill, stroke, effects, text and auto layout are changed in Details,
  which shows the values of these items in the order in which one designs.
- Nine commands do the same for an agent, and one of them says where everything lies on a display of any size.
- Ten panels with texts cost 0.02 ms on the card and up to 0.05 ms on the processor; 510 of them 0.35 and 0.33 ms.
- The page was reviewed a second time on 25 December: some forty problems were fixed, among them texts that overlapped
  on an empty page, `Ctrl+G` on a Box at the top, which crashed the editor, and tools that a narrow page had no room for.
- 201 tests without a card, 110 of them about the page with a simulated mouse; 20 draw, and their new reference pictures were
  looked at before they were accepted. **The user has begun to use the page with a real mouse**; no real gamepad was tried.

**Terrain** (`TERRAIN.md` says what it consists of, what its limits are and how fast it is; milestone 8)
- Ground of up to 4096 x 4096 cells with four painted layers, each a color or a material with its bumps. It is drawn finer
  near the camera, without cracks and without jumps: a test follows all edges for hundreds of camera positions. It casts and
  receives shadows, and is seen in the wireframe view, in outlines and in the thumbnails of assets.
- **The Terrain Mode** of the viewport (Shift+2): Raise, Lower, Smooth, Flatten, Noise, Ramp and Paint. The first stroke
  makes the terrain. Whole landscapes come from a heightmap (PNG, RAW) or from a seed, and a layer can be painted automatically
  where it is steep or low.
- Everything the mouse does is a command with undo, so an agent can make a landscape as well. The terrain of the test project
  was made that way.
- Its collision matches what is seen: characters walk, balls roll and fast objects do not catch where two blocks meet. Each
  layer has its own friction.
- Scripts and plugins ask how high the ground is and which layer is there, and dig, raise and paint it while the game runs. An
  exported game includes the ground.
- 4096 x 4096 cells take 2.0 ms per frame at 1920 x 1080, a brush of 100 m takes 1 to 5 ms a step, and making hills
  everywhere 0.8 s.
- Not tried: shaping it by hand for hours. All strokes came from tests.

**Ray tracing** (`RAYTRACING.md` says how it works, what its limits are and how fast it is; milestone 10)
- Two settings of a project: ray-traced shadows, which are sharp where an object touches the ground and get softer the farther they fall,
  and reflections of what is really there, including what is behind the camera. Lights have a size.
- Both include characters in their present pose, terrain, cut out materials, materials made of nodes and particles that are meshes.
- They look the same in the viewport, in a camera's preview, in a running game and in an exported one. A script can switch them
  while the game is running.
- Soft shadows agree with a path tracer that shares no code with them, and a flat mirror with what a camera behind it would see. An
  image is right at once, and nothing leaves a trail.
- Without them, and on a card without ray tracing, every scene is drawn as before, to the pixel.
- At 1920 x 1080 on a GeForce RTX 5070, shadows take about 1 ms on the card and reflections 2 to 4 ms, depending on how much of the image is
  reflective. The feature project has both on and takes 4.0 ms for each step and frame, 99 of 100 within 4.7 ms.
- `RenderTests.RayTracing` passes on the Radeon in the processor as well.
- Not tested: a card that really does not support ray tracing (it was only switched off on the GeForce), and one whose memory is full. **Nobody has used the
  page Graphics of the Project Settings with a real mouse yet.**

**Exported games** (`EXPORT.md` says what goes along, how a game is tried without a window and what the limits are)
- **File > Export Game...** or one command makes a folder with a program that runs without the editor: under the game's name and
  with its icon, all scenes and assets in one packed file, and the plugins without their editor parts.
- Whatever would keep a game from being played is reported before anything is written, all at once. The new folder replaces
  the old one only after everything in the game has been opened once, and what somebody else put there stays.
- An exported game can be played from a recording, without a window and faster than real time, and reports the result. It
  plays the same as in the editor, step for step, with the same picture.
- **Three games were made with nothing but the automation interface**, exported and played from their title to their end by a program
  that presses keys: falling blocks, a 3D character that pushes and jumps its way over islands, and a 2D game with a fox. All
  their pictures and sounds were made by commands too. Every test run makes them again.
- On a screen that shows more than 60 frames a second everything moves smoothly between two steps of the game, also in the
  editor's viewport (`RENDERER.md`).
- **Exported games play with each other**: two of them find each other by a code and play a match, over UDP and through the
  Steam plugin, which is exported with its library. They keep running while their window is minimized, connect to Steam
  before their window opens, and join the game of the invitation that started them. The last two were only tried with a
  stand-in for Steam.
- Not tried: a computer that never had Visual Studio or this project on it. What a game needs was read from the programs' own lists of
  libraries. The code for a graphics driver that stops while a game runs is only compiled.

**Networking** (`NETWORKING.md` says how it works and what comes next)
- Sessions with a host and guests: joining, refusing with a reason, leaving, being removed, losing the connection. Messages
  that are reliable, unreliable or only the newest, on eight channels. **Nothing has gone from one computer to another yet.**
- Two editors on one computer find each other by a code and play a match through a change of scene, over UDP with ENet. Lobbies in the local
  network show a session with texts of the game's own. Not tried: two computers, and what Windows' firewall asks the host.
- Games use it from Lua and from plugins, through changes of scene. Two scripts play a match over a bad connection, the same
  each time, and each side can be recorded and played again without a network. The project says who can play together, the
  menu beside Play simulates a bad network, and commands let an agent host, join, open and find lobbies, invite, and read the
  state.
- Four players hear every reliable message in order with 200 ms delay, 20 % loss, duplicated and reordered messages, and the
  same seed gives the same game. A million damaged packets did no harm, also under AddressSanitizer.
- Lobbies on Steam: found worldwide by players of the same game, with a code or without; the player's name, their friends,
  and inviting one with a click; a game is notified when an invitation is accepted. Two editors play the match above through
  the plugin and invite each other, with `tests/Plugins/LocalSteam` in Steam's place.
- Plugins can add transports and lobbies, and are also updated while no game runs. The first is Steam (`plugins/Steam`), built where
  Valve's SDK is. What it does above Valve's functions is tested against a stand-in. The plugin with Valve's library was loaded and
  unloaded in the real editor. **Steam itself was never started by it**: two people try that with `SteamTalk`, as
  `NETWORKING.md` says.

## What is missing from milestones 0 to 3B

- **Of the window**: a game cannot yet say itself whether it wants the pointer: it is captured when the game asks how far the
  mouse moves.
- **Of plugins**: shader nodes, types of materials, project types and entries in the Create menu (`PLUGIN.md`).
- **Of modeling**: imported meshes cannot be changed. The brief does not ask for it; an editable copy of one would be a small
  command.
- **Of shaders**: groups of nodes, frames, nodes and kinds of materials from plugins, moving vertices, anything the engine's
  materials do not have themselves (`SHADERS.md`).
- **Linux** is postponed (the user, 22 December 2026). Its one CI run stopped while compiling the engine: GCC's
  `-Wmissing-field-initializers` objects to `Error{"text"}`, and warnings are errors. That may be a matter of one option in
  `ApplyProjectOptions`; what comes after it is not known. **macOS** is postponed for want of a shader compiler and has never
  run.
- **The tests that start the editor as a program** run on Windows only: `Tests::ChildProcess` is not written for other
  systems.
- **Of animation**: additive clips, inverse kinematics with more than two bones,
  morph targets. The brief asks for none of them; `ANIMATION.md` lists them as limits.
- **Of the atmosphere**: rain. The brief does not ask for it; `ATMOSPHERE.md` lists it as a limit.
- **Of global illumination**: characters that reflect light, glass that colors the light going through it. The brief asks for
  neither; `GLOBAL_ILLUMINATION.md` lists them as limits.
- **Of 2D**: normal maps on sprites and shadows from them are limits, not plans, as are isometric and hexagonal grids.
- **Of a game's interface**: scrolling lists, ready-made sliders, a project's own emotes (`:name:`), words in another color within a text,
  right-to-left writing (`INTERFACE.md`). The brief asks for none of them.
- **Of particles**: ribbons, particles that are lights, emitters that follow others, the user's own modules (`PARTICLES.md`).
  The brief asks for none of them.
- **Of terrain**: holes, layers that blend by their height, a projection from the sides for cliffs, plants that a
  brush scatters, erosion, loading a world piece by piece (`TERRAIN.md`). The brief asks for none of them.
- **Of ray tracing**: glass, sprites, tile maps and particles that are images in reflections, and the real look of materials made of nodes
  there: rays only have one image of each, so a grid on all sides of an object is only its average color in a mirror (`RAYTRACING.md`, "Limits").
- **Of sound**: OGG files, for which the user would have to agree to one more library; echo, muffling, groups inside groups
  (`AUDIO.md`).
- **Of exported games**: an installer and omitting source pictures where safe. Exporting for Linux and macOS waits for
  the engine there.
- UndefinedBehaviorSanitizer: MSVC has none. It waits for Linux.
- **A real gamepad** has not been tried. The conversion of what GLFW reports is tested; reading it from GLFW is only
  compiled.

## Next

1. Networking: the user tries Steam with two computers and two accounts (`NETWORKING.md`, "Try it with Steam"), with an exported test
   game that is kept outside this repository. What that shows decides what comes next. UDP between two computers has not been
   tried either ("Try it with two computers").
2. The gaps that are listed above, near the end (the user, 26 December 2026).
3. Ragdolls: getting up again, if a game needs it (`RAGDOLLS.md`, "Next").

## Questions for the user

None at the moment.

Answered on 22 December 2026: the engine is called Liberté Engine. The repository is public and Dioinecail is invited to it,
nobody else. CI may run as long as it is free. ImGuizmo is left out (`DECISIONS.md`, 13), `stb_image` is in (22). The editor
ships with the font Inter (SIL Open Font License), from milestone 4. On 23 December 2026: full 2D games are to be possible, and
Dear ImGui and Inter may go in now; the splash screen and the projects menu are approved as they were drawn, and
their artwork and the logo may be in the public repository. On 29 December 2026: the engine is under the MIT license
(`DECISIONS.md`, 303).

## Known problems

- Once, on a busy computer, an editor that was started with `--mcp` and told to quit by another program did not end within ten
  seconds (`UnitTests.Programs`, "An MCP server ends when another program has its editor quit"). It had already taken itself off
  the list of running editors, so it hung at the very end of the process. 1,180 more runs of that test ended as they should; the
  cause is not known.
- Now and then a suite that draws crashes on a GeForce RTX 2080 SUPER as a test begins: `RenderTests.Sprites` and
  `RenderTests.InterfacePictures` once each (access violation), `RenderTests.Scenes` three times (0xC0000096), in debug while another build
  kept the computer busy and in release without one. Run again they pass, 38 times in a debugger as well; the cause is not known. In
  that busy run `RenderTests.Window` found that the screen did not report in time when a frame was shown.
- Once `RenderTests.Overlay` could not replace a temporary file ("Access is denied"), and passed the next five times. What held the file
  is not known.
- On the processor's Radeon, light that bounces leaves dark halos around some things in the feature project, so `RenderTests.Projects` fails
  there with 3.4 % of the pixels. Without the `GlobalIllumination` both cards draw the same, and `RenderTests.GlobalIllumination` passes on
  both. The cause is not known.
- A cloud of the type `Flat` that was placed by hand has other bumps and another outline on the processor's Radeon than on the GeForce; the
  other types look alike (`PlacedCloudTypes`). The tests allow another card 5 % of the pixels, so they pass. The cause is not known.
- With more than some 20,000 objects in view the processor takes longer than the graphics card (`RENDERER.md`).
- macOS: DXC has no official build there and is not in Homebrew, so shaders need the one from the Vulkan SDK (`ENGINE_DXC`).
  Without it nothing can be configured, so CI leaves macOS out unless it is started by hand. Whether NVRHI runs on
  KosmicKrisp is not known. There is no Mac here: that needs CI's, which has no real display.
- Only one graphics device can be open at a time, because the whole program shares NVRHI's one table of Vulkan functions.
