# The editor's window

What the user sees when they start `editor`. It shows a `Session` and changes it only through commands, the same ones that agents
use, so whatever is done in it can be undone, and both can work on one scene at the same time.

## Parts

All of it is in `editor/Editor/Window`, namespace `Engine::Editor::Ui`.

| | |
|---|---|
| `EditorWindow` | The window on the desktop: brings keys and mouse to the interface and to the game, puts pictures on the screen |
| `PlayWindow` | The window of its own that a game is played in (below, "Playing") |
| `TitleRow` | On Windows the first row of the interface is the title. Elsewhere the system's own stays |
| `Shell` | The frame: title, menus, toolbar, status bar, where the panels are, the questions in front (`ShellQuestions.cpp`) |
| `Workspace` | What the panels share: the session, the actions, what one wants of another |
| `Actions` | Everything with a name, an icon and a key. Menus, buttons and the list of keys are made from it |
| `ViewportPanel` | The scene: picture, camera, picking, gizmo (`GizmoLook`), pills (`ViewportBars`), navigation gizmo, compass, and what the selected camera sees. Its upper and right edge and the corner between them are pulled to give it any size and shape (`Overlays.CameraPreviewWidth` and `CameraPreviewShape`); with Shift the corner keeps the shape, and a double click brings the usual one back, 16:9. The lines of cameras have the same shape (`ViewportOverlays::ShapeOfCameras`) |
| `OutlinerPanel`, `DetailsPanel`, `LightingPanel` | The tree, the values of what is selected, sun and sky |
| `SimpleLighting` | What the Lighting shows at first: the few settings that matter most. Advanced shows every value. With ray-traced shadows its Size is another one of the light's values (`SunHandle`) |
| `BounceButtons` | Fitting and baking a box in which light bounces, in the Lighting and in Details |
| `InterfaceDetails` | What Details shows of something on a game's screen, in place of most of its rows (`INTERFACE.md`) |
| `SoundPlayer` | The row in Details with which a sound is listened to (`AUDIO.md`) |
| `Modelling` | The Modelling Mode: its panel and its tools (`MODELLING.md`) |
| `Tiles/` | The Tile Mode: its panel, its tools, and the cutting of pictures in Details (`2D.md`). `SheetView` shows a picture with its frames |
| `Terrain/` | The Terrain Mode (below): `TerrainTools` is what the mouse and the keys do, `TerrainPanel` its panel, `TerrainQuestion` what is asked before the whole terrain is changed |
| `PropertyRows` | A row for each field of any described type. Details, Lighting and materials are made of them |
| `PrefabParts` | The row in Details that says what something is a copy of, the list of what is different about it, and the menu Prefab (`PREFABS.md`) |
| `ScriptRows` | The scripts of an entity in Details, with the values each wants to be given (`LUA.md`) |
| `ParameterRows` | What an entity in Details tells the asset it plays: a row for each parameter of an Animator's graph (`ANIMATION.md`) or of a ParticleSource's effect (`PARTICLES.md`) |
| `RagdollRows` | The parts of a character that falls: the list in Details, and the values of the chosen one. `RagdollHandle` (`Editor/View`) is what the gizmo pulls at then (`RAGDOLLS.md`) |
| `ScriptEditorMenu` | The menu in which the user chooses the program that scripts are opened in |
| `CodeView` | A script's text to read, with coloured words and the places of mistakes, where a material shows its values |
| `SettingRows` | The same look for values that belong to no component: the settings of a tool |
| `Settings/` | Project Settings, a window over the panels (menu Edit): the game's name, start scene and steps, the game's window, `InputPage`, `LayersPage`, audio, graphics, network, plugins, and the user's script editor. `ListRow` is a line of such a list |
| `ExportQuestion` | **File > Export Game...** (`EXPORT.md`) |
| `BrowserPanel`, `LogPanels` | Content Browser; Output Log and History |
| `PluginPanels`, `PanelParts` | The panels of plugins (`PLUGIN.md`): where they are and what happens when one throws; and `PanelView`, what they are made of. `PanelPictures` keeps their pictures on the card |
| `ViewportParts`, `PluginDetails` | What plugins show in the viewport, with its icons and handles, and their rows in Details |
| `Pages` | The buttons at the left end of the status bar: what lies below the viewport. Pages of plugins come after the engine's |
| `Canvas`, `NodeCanvas` | Paper on which things lie: moving and zooming it, picking, dragging, copying, keys. The second one has nodes with sockets and wires. `CanvasLook` draws paper, wires and minimap |
| `ShaderEditor/` | The Shader Editor (`SHADERS.md`), on a `NodeCanvas` |
| `Animation/` | The page Animation (`ANIMATION.md`): Timeline, Animation Graph on a `NodeCanvas`, State Machine on a `Canvas`. `AnimationDesk` and `GraphDesk` are what they share, `CharacterPictures` draws the character for them |
| `GameInterface/` | The page Interface (`INTERFACE.md`), on a `Canvas`: the Canvases of a game. Not to be mixed up with `Interface`, which is Dear ImGui |
| `Effects/` | The page VFX (`PARTICLES.md`): an effect made of particles, how it plays, its time, its emitters as cards, and their values |
| `OwnPicture` | A picture a panel draws for itself with a renderer of its own, and the room that lights it |
| `AssetPictures`, `AssetPicture` | Small pictures of assets: when they are made, and how one is shown in place of an icon. `AssetShelf` has other threads read what they are made of, `SmallPicture` is how a texture or a font looks, `ThinMesh` leaves out corners that nobody would see |
| `Widgets`, `Icons`, `Theme` | Buttons, fields, pills and speech bubbles; icons as outlines; colours and fonts |
| `Interface`, `InterfaceRenderer` | Dear ImGui with these settings, and its picture through NVRHI |
| `WindowPainter` | Puts an interface into a window of the desktop, for `EditorWindow` and `ProjectsWindow` |
| `ItemBook` | Where everything is, by its name, for tests |

What the user has set for themself, among it where the panels and the window are, is in `Preferences`, in the file `Editor.json` of
the user's folder (`README.md`). It belongs to no project. An agent reads and changes it with `Preferences.Read` and `.Set`.
Several editors may be open: each writes only what was changed in it, so none undoes what another one has set.

## The start

Everything that comes before the editor's window is in `Editor/Window/Start`. `RunWindow` in `Editor/Program.cpp` goes through it:

1. **`SplashScreen`** comes up, once: `LoadingScreen` sees to it that there is no other one for what is loaded later. It has a
   thread of its own and no graphics card. `SplashPicture` puts its picture together, `SplashMotion` says what is seen when,
   and how it goes.
2. The card is opened, and `WarmUp` has it draw a few small pictures that nobody sees, so that the shaders are ready.
3. Other programs can use the editor from here on.
4. Without a project, or with one that cannot be opened, **`ProjectsWindow`** shows the `ProjectsMenu`, behind the splash screen
   as long as that is there. What is chosen in it is a `ProjectWish`, and `Fulfil` does it.
5. The project is opened. `Session::FollowLoading` says how far that is. The splash screen shows it if the program was started
   with a project, and else the projects menu, at its lower edge.
6. `EditorWindow` comes up behind the splash screen or over the projects menu, which go once there is a picture in it. For a project
   that is opened after that it says what it is about to do, and stands still for as long as that takes.

With `--hidden` it is the same, and nothing is shown.

`ProjectsMenu` draws itself into any window of Dear ImGui and does nothing itself. In the editor it is a popup of the `Shell`
(Projects, New Project). Its measures are points of a window of 1280 x 736 and are scaled with it. What it says about a
project comes from its files without opening it (`ProjectFacts`), and its picture is drawn when the project is closed
(`KeepPicture`), into `Projects` in the user's folder. The program's own pictures and the starters are in `editor/Resources`,
which the build copies beside the program.

A new starter: a folder in `editor/Resources/Starters` with a `Scenes/Main.scene`, a value of `ProjectStart`, and a line in
`s_Starters` of `ProjectsMenu.cpp`.

## Pages

General (Content Browser, Output Log, History), the Shader Editor, Animation, Interface and VFX share one dock below the viewport, so
it stays as high as the user made it whichever page is shown. The panels of the other pages are left out, and each page comes back with the
panel in front that was seen last. A panel that the user has put elsewhere belongs to no page and stays. `Show` turns to the
page of a panel by itself, and so does whoever waits on a page's button while dragging something. In a layout from when each page had a dock of its own, `Pages::ShareOneDock` moves them into that of
General; one from before there were pages gets the new panels added.

A new page: a `WindowPage` (`Preferences.h`), a line in `s_Pages`, its panels in `PageOf`, and a place in
`Shell::DefaultLayout`. `Pages::MakePlaces` gives it one in layouts that are older than it.

**Every page begins empty and ready to be worked on** (decision 207), so a new one does too, and gets its test in
`tests/Editor/TestBlankPages.cpp`. Where nothing is open it shows its canvas with dots, its tools and its menu under the right
mouse button, never a note with a button "New …". What is worked on is a draft without a file; the first change makes the file and
belongs to the same step of the history. `GraphDesk::CommitDraft` is the pattern, and `CanBegin` is asked before a file is made.

## When it draws

Not all the time: at rest it takes about 1 % of one core. After the last thing that happened (a key, the mouse, somebody's
command) it draws on for a second, because hints appear and names fade; then twice a second, for what nobody announces. While a
game is played or the view flies it draws every picture. Whoever draws something that moves calls `Workspace::StayAwake`, or
`DrawAgainIn` where fewer pictures do: the colour that travels around what is selected needs thirty a second, and only while
the window is the one in use (`Frame.IsWatched`). In tests it stands still.

A panel that shows an asset in every picture has to hold it (`std::shared_ptr`). The database forgets what nobody holds and
reads the file again for whoever asks next. `CountedAssets` in the tests counts that.

While the user moves or resizes the window the system holds the program up. `TitleRow` and the refresh callback then call
`EditorWindow::GoOn`, so the game and those who ask through the automation interface go on. The window of a game is not opened or
closed out of such a call.

## Playing

The user plays in one of three ways (`PlayMode`), and the button plays the way that was chosen last. It is the same game each
time, the `Simulation` of the session, so the panels, pause, single steps and the automation interface go on working.

- **In the viewport** it is seen through its own camera, and has the keys and the mouse until Esc.
- **In a new window** it is as a player gets it. The project's settings say how large the window is, whether it begins on the
  whole screen and what its icon is; it is never larger than the screen that the editor is on. The viewport looks from where the
  editor looks, and one flies around in it. `PlayWindow` holds the `GameWindow` that an exported game has too (`EXPORT.md`), so
  keys, the mouse, gamepads and Alt and Enter are the same there. Alt and P or closing the window stops the game, and so does Esc
  unless the game itself has something for it. When the game ends its window goes, whoever ended it. While the editor has paused
  the game, nothing that is pressed there reaches it.
- **Simulating**, nobody plays, and the viewport looks from where the editor looks.

`Shell` only wishes for a window (`WindowFrame::WantsGameWindow`), and `EditorWindow::FollowPlay` opens and closes it. If it
cannot be opened, the game is stopped and the status bar says why. A game that an agent begins with `Play.Start` is seen in the
viewport.

Both windows are drawn in one round, with one card and one `SceneRenderer`, so shaders, meshes and textures are there once.
**Only one of the two waits for the screen** (`EditorWindow::ChooseWhoWaits`), the one that the user works in, or both would show
half as many pictures. That is why the project's `VerticalSync` does not count here.

## Small pictures of assets

`Workspace::Pictures` gives them to whoever shows an asset: `Find` while the interface is made, for what can be seen only, and
`DrawAssetPicture` or `DrawAssetSign` in place of the icon. A `Button`, a `ChoiceRow` and a `ListField` take one too. The
place is as large without one, so nothing moves when it comes. Textures, fonts, materials, shaders, meshes, models, prefabs and
terrains have them, and so do kinds for which a plugin paints one (`PLUGIN.md`), all others their icon.

The window never waits for one. `AssetDatabase::Load` reads a file while its caller waits, so the pictures do not call it: the
`AssetShelf` lets other threads read (`AssetDatabase::FileForThread`), three files at a time. Its renderer sees only what lies
there, and a picture is drawn when all that it shows does. Between two pictures of the window it makes two of textures or one
that has to be drawn, and none while a game runs. Until then the icon is shown, or how the asset was before.

- A file of more than 128 MB, counted with those that it needs, is not read for a picture alone. What needs such a file keeps its
  icon too, until something uses it, in a scene for instance (`AssetDatabase::WasRead`).
- What is sent to the graphics card is made smaller before that by the thread that read it, because sending it holds the
  window up: a texture to 256 pixels, a mesh to 60,000 corners unless that would show, as with foliage. A sheet is halved as
  long as its frames keep 256 whole pixels, so a large one with small frames is sent as it is. The first prefab with a sprite
  of it then costs one picture of the window up to 0.15 s, for 4096 x 4096 pixels.
- A prefab is read by the window's thread, because its components may be a plugin's. So it is one between two pictures of the
  window, and none of more than 2 MB, counted with the prefabs in it.
- What a plugin reads can only be read by the window's thread. That opens one file at a time, reads as many of its parts as take
  no longer than opening it, and then rests four times as long.
- What a plugin paints (`WindowRegistry::ThumbnailFor`) is painted between two pictures of the window too, one at a time. The asset is
  read as all others are, and let go of as soon as its thumbnail is there.
- A picture remembers the versions of all that it is made of, and is made again when one of them is another. So a texture that
  changes also changes its materials, and the prefabs in which these are.
- A ground changes without its version (`TERRAIN.md`), so the pictures of terrains, and of prefabs with one, compare the ground
  itself. They follow when its file has been written, about a second after the last change: a brush would have them made anew all
  the time. A ground of more than 1024 x 1024 cells is there only as its own picture, seen from above, and a prefab with one keeps
  its icon.
- 256 of them are kept, and 64 MB of what they are made of, or as much as those need that are being made. What was not seen for
  the longest time goes first. Prefabs that nothing else uses are let go a while after the last picture was made. Nothing is
  written to the disk.
- A file that is being read cannot be renamed or deleted on Windows, nor can its folder. So `RenameFile` and `MoveToTrash` try
  again for up to a second.
- One that cannot be read keeps its icon and says nothing: whoever uses it is told (`Log::Silence`).

## Sizes and colours

All sizes are written in points and go through `Pixels()`: 1 on a screen with 96 dots an inch, larger by the system's scale and by
the user's (Ctrl and plus or minus). Colours are in `s_Colors`. They are the screen's own numbers, so the window's pictures are
not sRGB ones: see-through greys look as they were meant only if they are mixed that way.

On a canvas that is zoomed, `Zoomed` makes all of that larger while it lives, so the same widgets are used there. What opens
above it, like menus and hints, is `Unzoomed`.

## The sun in the viewport

An `Atmosphere` has an icon there, also without a `Transform`: then it stands three metres above the origin. `SunHandle` says
what the gizmo does with it. Moving moves the icon and nothing else. Turning turns the sun (`WithSunAt`: the time of day and
north change), and scaling is the sun's size. The icon stays as it is. A `DirectionalLight` turns as everything does, and its
scale is how soft its shadows are.

## The Terrain Mode

Shift+2, or the menu of modes. Not in a flat scene (`PhysicsRules.IsFlat`), where it is grey and says why. The mouse shapes and
paints the ground; `TerrainTools` turns that into `Terrain.Sculpt` and `Terrain.Paint`, so an agent can do the same.

- **The first stroke makes the terrain** where there is none, and both are one step. The file stays when that is undone, so the
  next first stroke takes it again, as long as nobody uses it, nothing is in it, and no scene was saved with it.
- A stroke sends one command in each picture, with the places that the pointer has passed (`IsSpray`) and with an amount that
  comes from the time, so that it does not matter how many pictures there are in a second. Ramps and lines are one command, when
  the button is let go.
- The pointer is always cast onto the ground **as it was when the stroke began**, or the brush would climb what it piles up.
- The terrain under the pointer is the nearest one, but the selected one goes first.
- Its keys are asked before those of the actions (`UseKeys`), because R is a tool here and the gizmo is not there. Del leaves the
  terrain alone while one works on it. With Ctrl held the wheel belongs to the brush and not to the view (`TakesWheel`).
- What the brush is like is in the preferences (`TerrainSettings`). Heights and slopes that were chosen are not: they belong to
  what is being done just now.

## Binding a control by pressing it

`Shell::SendToGame` hands what was pressed to the page Input as well as to the game. While the question "Press a Key or a Button" is
open, the first event that is meant is bound: not the mouse moving, not a stick that is nearly at rest, and not Esc, which
closes it. Those can be chosen from the list. The question is a popup, and while one is open no key runs an action of the editor. It
keeps the window awake, because nothing says when a gamepad is touched.

## How to add

- **An action**: an `ActionId`, an entry in `Shell::AddActions` and a line in a menu. `Can` says when it is possible.
- **A panel**: a `Panel`, a `PanelId`, its name and icon in `s_PanelTexts`, and a place in `Shell::DefaultLayout`.
- **A part for the panels of plugins**: a function of `PanelView` (`Editor/PluginApi`), drawn in `PanelParts` with the widgets
  there are, a use of it in `TestPluginPanels.cpp` and in the picture `PluginPanels`. It gets its place from `BeginCell` and
  its name from `Named`, and calls nothing of the plugin while something of Dear ImGui is open that only the next line would
  close.
- **Something else that plugins show in the viewport**: a function of `ViewportView`, drawn by `ViewportParts`, a use of it in
  `tests/Plugins/Example/Window.cpp`, a case in `TestPluginWindow.cpp` and the picture `PluginWindow`. Clicks and drags are decided
  by where things were in the last picture (`ViewportParts::Use`), before the parts are asked for this one.
- **Something with nodes**: a panel that is a `NodeCanvas`. It says which nodes and wires there are (`Gather`), draws one node
  and does what the canvas asks for (`Join`, `Separate`, `Remove`, `Commit`). `GraphPanel` is the pattern.
- **Something else on paper**: a panel that is a `Canvas`. What is there and where, what a drag of it does (`MoveBy`) and what
  is drawn below it (`DrawGround`) are its own; zooming, picking, copying and keys are the canvas'. What only it can do with the mouse,
  like pulling at a corner, begins as `Act::Own` and goes on in `Pull`. `InterfaceCanvas.cpp` is the pattern.
- **A project setting**: a row of its page in `ProjectSettingsWindow`. The pages Window and Audio have their rows by
  themselves, from the descriptions.
- **A component**: nothing. Its section in Details follows from its description. `ComponentSections` has what a few of them get
  besides.
- **A tool that makes shapes**: `MODELLING.md`.
- **A view mode**: a value of `RenderShow`, what `SceneRenderer` makes of it, and its line in `ViewportPanel::DrawBars`, in the same
  order. Alt and its number come with that.
- **A change**: `workspace.Run("Some.Command", …)`. It tells the user what went wrong. A value that is dragged gets
  `workspace.DragKey()` as its `MergeKey`, so that the whole drag is one step. `workspace.EndDrag()` follows when the `Edit` that
  the field returns says `IsDone` or `IsTakenBack`; a `ColorField` says it also when Esc closes its colours.

## Tests

- `WindowFixture` is the whole interface with a mouse and a keyboard that a test moves: `Click("Outliner/Crate")`,
  `Press(ImGuiMod_Ctrl | ImGuiKey_S)`. It needs neither a window nor a card, and has a clipboard of its own, for the other one
  belongs to whoever works on the computer. `UnitTests`, suites `Window`, `ModellingMode`, `TileMode`, `TerrainMode`,
  `SheetCutter`, `ShaderEditor`, `Timeline`, `BlankPages`, `GraphPanels`, `StatesPanel`, `ScriptPanels`, `ProjectSettings`,
  `PrefabWindow`, `InterfacePage`, `InterfaceSheets`, `InterfaceLooks`, `PluginPanels`, `PluginWindow` and `AssetPictures`.
- `RenderTests`, suites `Interface`, `Workspaces`, `PluginWindow` and `AssetPictures`, draws it into a texture and compares (`WindowStage`, whose
  `Picture` waits until all assets that are seen have theirs); suite `EditorWindow` makes the real window, which is never shown,
  and starts the whole program with `--hidden`.
- `RenderTests`, suite `PlayWindow`, plays games in the window of their own, with keys and clicks that are put into its queue of
  messages. It is not shown either, and then never holds the mouse: that would move the real one.
- The start: `UnitTests`, suite `Start`, for the splash screen and for the menu with a made-up mouse; `RenderTests`, suite
  `StartScreens`, for how both look and for the menu's real window.
- The editor without an option opens its window. No test may start it like that.

## Limits

- The user has one viewport. Panels can be moved, put beside others and closed, but not dragged out of the window.
- Sounds, clips and effects have an icon of their kind and no small picture of themselves.
- The questions for files and folders are the system's on Windows. Elsewhere paths are typed or files dropped onto the window,
  and the title is the system's. **Neither Linux nor macOS has been built with the window.**
- Hidden windows and one on a desktop that is not shown were tried by programs. Moving, snapping and flying with a real mouse is
  for the user to try.
