# The editor's window

What the user sees when they start `editor`. It shows a `Session` and changes it only through commands, the same ones that agents
use, so whatever is done in it can be undone, and both can work on one scene at the same time.

## Parts

All of it is in `editor/Editor/Window`, namespace `Engine::Editor::Ui`.

| | |
|---|---|
| `EditorWindow` | The window on the desktop: passes keys and mouse to the interface and to the game, puts frames on the screen |
| `PlayWindow` | The separate window that a game is played in (below, "Playing") |
| `TitleRow` | On Windows the first row of the interface is the title. Elsewhere the system's own stays |
| `Shell` | The frame: title, menus, toolbar, status bar, where the panels are, the dialogs in front of them (`ShellQuestions.cpp`) |
| `Workspace` | What the panels share: the session, the actions, what one asks of another |
| `Actions` | Everything with a name, an icon and a key. Menus, buttons and the list of keys are made from it |
| `ViewportPanel` | The scene: picture, camera, picking, gizmo (`GizmoLook`), pills (`ViewportBars`), navigation gizmo, compass, and a preview of what the selected camera sees. The preview's upper and right edge and the corner between them are dragged to give it any size and shape (`Overlays.CameraPreviewWidth` and `CameraPreviewShape`); with Shift the corner keeps the shape, and a double click restores the usual one, 16:9. The lines of cameras have the same shape (`ViewportOverlays::ShapeOfCameras`) |
| `OutlinerPanel`, `DetailsPanel`, `LightingPanel` | The tree, the values of the selection, sun and sky |
| `SimpleLighting` | What the Lighting panel shows at first: the few settings that matter most. Advanced shows every value. With ray-traced shadows, Size is a different value of the light (`SunHandle`) |
| `BounceButtons` | Fitting and baking a box in which light bounces, in Lighting and in Details |
| `InterfaceDetails` | What Details shows for an item on a game's screen, in place of most of its rows (`INTERFACE.md`) |
| `SoundPlayer` | The row in Details for listening to a sound (`AUDIO.md`) |
| `Modelling` | The Modeling Mode: its panel and its tools (`MODELLING.md`) |
| `Tiles/` | The Tile Mode: its panel, its layers (`LayerList`), its tools, its auto tiles (`AutoTileEditor`), and in Details the cutting of pictures and their clips (`ClipMaker`) (`2D.md`). `SheetView` shows a picture with its frames |
| `Terrain/` | The Terrain Mode (below): `TerrainTools` is what the mouse and the keys do, `TerrainPanel` its panel, `TerrainQuestion` what is asked before the whole terrain is changed |
| `PropertyRows` | A row for each field of any described type. Details, Lighting and materials are made of them |
| `TexturePreview` | The selected texture in Details, as prepared for a chosen use or as it was imported. `SheetView` keeps the same zoom and original pixel coordinates for both |
| `PrefabParts` | The row in Details that says which prefab something is an instance of, the list of what is different about it, and the menu Prefab (`PREFABS.md`) |
| `ScriptRows` | The scripts of an entity in Details, with the values that can be set for each (`LUA.md`) |
| `ParameterRows` | The parameters that an entity gives to the asset it plays: a row for each one of an Animator's graph (`ANIMATION.md`) or of a ParticleSource's effect (`PARTICLES.md`) |
| `RagdollRows` | The parts of a ragdoll: the list in Details, and the values of the selected one. `RagdollHandle` (`Editor/View`) is what the gizmo moves then (`RAGDOLLS.md`) |
| `ScriptEditorMenu` | The menu in which the user chooses the program that scripts are opened in |
| `CodeView` | A read-only view of a script's text, with colored words and marked errors, in the place where a material shows its values |
| `SettingRows` | The look of `PropertyRows` for values that belong to no component: the settings of a tool |
| `Settings/` | Project Settings, a window over the panels (menu Edit): the game's name, start scene and steps, the game's window, `InputPage`, `LayersPage`, audio, graphics, network, plugins, and the user's script editor. `ListRow` is a line of such a list |
| `ExportQuestion` | **File > Export Game...** (`EXPORT.md`) |
| `AssetReplacing` | "Make Editable", "Replaced By" and the materials of a model, in Details and in the Content Browser's menu |
| `BrowserPanel`, `LogPanels` | Content Browser; Output Log and History |
| `PluginPanels`, `PanelParts` | The panels of plugins (`PLUGIN.md`): where they are and what happens when one throws; and `PanelView`, what they are made of. `PanelPictures` keeps their pictures on the card |
| `ViewportParts`, `PluginDetails` | What plugins show in the viewport, with its icons and handles, and their rows in Details |
| `Pages` | The buttons at the left end of the status bar: which page is shown below the viewport. Pages of plugins come after the engine's |
| `Canvas`, `NodeCanvas` | Paper with items on it: panning and zooming, selecting, dragging, copying, keys. The second one has nodes with sockets and wires. `CanvasLook` draws paper, wires and minimap |
| `ShaderEditor/` | The Shader Editor (`SHADERS.md`), on a `NodeCanvas` |
| `Animation/` | The page Animation (`ANIMATION.md`): Timeline, Animation Graph on a `NodeCanvas`, State Machine on a `Canvas`. `AnimationDesk` and `GraphDesk` are what they share, `CharacterPictures` draws the character for them |
| `GameInterface/` | The page Interface (`INTERFACE.md`), on a `Canvas`: the Canvases of a game. Not to be confused with `Interface`, which is Dear ImGui |
| `Effects/` | The page VFX (`PARTICLES.md`): an effect made of particles, how it plays, its time, its emitters as cards, and their values |
| `OwnPicture` | A picture a panel draws for itself with a renderer of its own, and the room that lights it |
| `AssetPictures`, `AssetPicture` | Thumbnails of assets: when they are made, and how one is shown in place of an icon. `AssetShelf` has other threads read what they are made of, `SmallPicture` is how a texture or a font looks, `ThinMesh` leaves out vertices that nobody would see |
| `Widgets`, `Icons`, `Theme` | Buttons, fields, pills and speech bubbles; icons as outlines; colors and fonts |
| `Interface`, `InterfaceRenderer` | Dear ImGui with these settings, and its picture through NVRHI |
| `WindowPainter` | Puts an interface into a window of the desktop, for `EditorWindow` and `ProjectsWindow` |
| `ItemBook` | Where everything is, by its name, for tests |

The user's own settings, including where the panels and the window are, are in `Preferences`, in the file `Editor.json` in
the user's folder (`README.md`). It belongs to no project. An agent reads and changes it with `Preferences.Read` and `.Set`.
`ClosedPanels` remembers panels by name, such as `Lighting`, and plugin panels by `<plugin>/<Panel>`. Switching pages or modes
can hide an open panel without closing it. **Window > Reset Layout** opens the panels again in their default places.
Several editors may be open: each writes only what was changed in it, so none undoes what another one has set. What an editor cannot
read stays in the file. If it can read nothing of it, the file is kept as `Editor.json.broken`, and a new one is begun.

## The start

Everything that comes before the editor's window is in `Editor/Window/Start`. `RunWindow` in `Editor/Program.cpp` goes through it:

1. **`SplashScreen`** appears, once: `LoadingScreen` makes sure that there is no second one for what is loaded later. It has a
   thread of its own and needs no graphics card. `SplashPicture` puts its picture together, `SplashMotion` says what is seen
   when, and how it disappears.
2. The card is opened, and `WarmUp` has it draw a few small pictures that nobody sees, so that the shaders are ready.
3. Other programs can use the editor from here on.
4. Without a project, or with one that cannot be opened, **`ProjectsWindow`** shows the `ProjectsMenu`, behind the splash screen
   as long as that is there. What is chosen in it is a `ProjectWish`, and `Fulfil` carries it out.
5. The project is opened. `Session::FollowLoading` reports the progress. The splash screen shows it if the program was started
   with a project, otherwise the projects menu does, at its lower edge.
6. `EditorWindow` appears behind the splash screen or over the projects menu, which close once it has drawn a frame. When another
   project is opened after that, it says what it is about to do, and freezes for as long as that takes.

With `--hidden` all of this is the same, but nothing is shown.

`ProjectsMenu` draws itself into any window of Dear ImGui and does nothing itself. In the editor it is a popup of the `Shell`
(Projects, New Project). Its sizes are in points for a window of 1280 x 736 and are scaled with it. What it says about a
project comes from its files without opening it (`ProjectFacts`), and its picture is drawn when the project is closed
(`KeepPicture`), into `Projects` in the user's folder. The program's own pictures and the starters are in `editor/Resources`,
which the build copies beside the program.

A new starter: a folder in `editor/Resources/Starters` with a `Scenes/Main.scene`, a value of `ProjectStart`, and a line in
`s_Starters` of `ProjectsMenu.cpp`.

## Pages

General (Content Browser, Output Log, History), the Shader Editor, Animation, Interface and VFX share one dock below the viewport, so
it stays as high as the user made it whichever page is shown. The panels of the other pages are hidden, and each page comes
back with the panel in front that was seen last. A panel that the user has put elsewhere belongs to no page and stays. `Show`
switches to the page of a panel by itself, and so does hovering over a page's button while dragging something. In a layout
from when each page had a dock of its own, `Pages::ShareOneDock` moves them into that of General; a layout from before there
were pages gets the new panels added.

A new page: a `WindowPage` (`Preferences.h`), a line in `s_Pages`, its panels in `PageOf`, and a place in
`Shell::DefaultLayout`. `Pages::MakePlaces` gives it one in layouts that are older than it.

**Every page begins empty and ready to be worked on** (decision 207), so a new one has to do so too, and gets its test in
`tests/Editor/TestBlankPages.cpp`. Where nothing is open it shows its canvas with dots, its tools and its context
menu, never a note with a button "New …". What is worked on is a draft without a file; the first change makes the file and
belongs to the same step of the history. `GraphDesk::CommitDraft` is the pattern, and `CanBegin` is asked before a file is made.

## When it draws

Not all the time: when idle it takes about 1 % of one core. After the last event (a key, the mouse, somebody's
command) it keeps drawing for a second, because hints appear and names fade; then twice a second, for changes that nobody
announces. While the game is running or the view flies it draws every frame. Whoever draws something that moves calls
`Workspace::StayAwake`, or `DrawAgainIn` where fewer frames are enough: the color that travels around the selection needs thirty
a second, and only while the window is the one in use (`Frame.IsWatched`). In tests it stands still.

A panel that shows an asset in every frame has to hold it (`std::shared_ptr`). The database forgets what nobody holds and
reads the file again for whoever asks next. `CountedAssets` in the tests counts that.
Details holds even a texture inside a model until the selection or its version changes. Read-only textures, materials and meshes
keep their **Make Editable** and replacement controls.

Editable and read-only materials, meshes and models have a **Preview** section in Details. Click its heading to fold it.
Drag with the left mouse button to look around the asset, and double-click to reset the view. The angle stays through edits,
undo and folding the section. Selecting another asset resets it.

- A material is shown on a sphere under fixed lights, so its reflections change as the view turns.
- A mesh is lit from just above and to the left of the camera. The light follows the view. Each part uses its own material,
  including any replacement chosen under **Materials** on the model. Select the whole model to see the meshes together.
  A glTF file with no meshes has no preview.

`AssetPictures` uses the browser thumbnail for a material at its starting angle. It keeps one separate picture for the
rotated sphere or for a mesh or model, so turning the view leaves the browser thumbnails alone. Only a change of angle or
content needs a redraw.

While the user moves or resizes the window, the system blocks the program. `TitleRow` and the refresh callback then call
`EditorWindow::GoOn`, so the game and the automation interface keep working. The window of a game is not opened or
closed from within such a call.

## Playing

The user plays in one of three ways (`PlayMode`), and the button plays the way that was chosen last. It is the same game each
time, the `Simulation` of the session, so the panels, pause, single steps and the automation interface keep working.

- **In the viewport** it is seen through its own camera, and has the keys and the mouse until Esc. While it holds the pointer
  (`Simulation::HoldsPointer`), the editor's interface has no mouse at all, so a shot cannot press a button of the editor.
- **In a new window** it is as a player gets it. The project's settings say how large the window is, whether it starts in
  full screen and what its icon is; it is never larger than the screen that the editor is on. The viewport keeps the editor's
  camera, and one can fly around in it. `PlayWindow` holds the `GameWindow` that an exported game has too (`EXPORT.md`), so
  keys, the mouse, gamepads and Alt+Enter work the same there. Alt+P or closing the window stops the game, and so does Esc
  unless the game itself uses it. When the game ends, its window closes, whoever ended it. While the editor has paused
  the game, nothing that is pressed there reaches it.
- **Simulating**: nobody plays, and the viewport keeps the editor's camera.

`Shell` only asks for a window (`WindowFrame::WantsGameWindow`), and `EditorWindow::FollowPlay` opens and closes it. If it
cannot be opened, the game is stopped and the status bar says why. A game that an agent starts with `Play.Start` is seen in the
viewport.

Both windows are drawn in one loop, with one card and one `SceneRenderer`, so shaders, meshes and textures exist only once.
**Only one of the two waits for the screen** (`EditorWindow::ChooseWhoWaits`), the one that the user works in, otherwise both
would run at half the frame rate. That is why the project's `VerticalSync` is ignored here.

## Small pictures of assets

`Workspace::Pictures` gives them to whoever shows an asset: `Find` while the interface is built, only for what can be seen, and
`DrawAssetPicture` or `DrawAssetSign` in place of the icon. A `Button`, a `ChoiceRow` and a `ListField` take one too. The
space is as large without one, so nothing moves when it appears. Textures, fonts, materials, shaders, meshes, models, prefabs and
terrains have them, and so do types for which a plugin draws one (`PLUGIN.md`). All others show their icon.

The window never waits for one. `AssetDatabase::Load` reads a file while its caller waits, so the pictures do not call it: the
`AssetShelf` lets other threads read (`AssetDatabase::FileForThread`), three files at a time. Its renderer sees only what is on
that shelf, and a thumbnail is drawn when all that it shows is there. In each frame of the window it makes two of textures or one
that has to be rendered, and none while a game runs. Until then the icon is shown, or the asset's previous thumbnail.

- A file of more than 128 MB, including those that it needs, is not read just for a thumbnail. What needs such a file keeps its
  icon too, until something uses the file, in a scene for instance (`AssetDatabase::WasRead`). Opening a material, mesh
  or model preview in Details requests it even when the model or one of its textures exceeds this limit.
- What is sent to the graphics card is first made smaller by the thread that read it, because sending it blocks the
  window: a texture to 256 pixels, a mesh to 60,000 vertices unless that would show, as with foliage. A sheet is halved as
  long as its frames keep 256 whole pixels, so a large one with small frames is sent as it is. The first prefab with a sprite
  from it then delays one frame of the window by up to 0.15 s, for 4096 x 4096 pixels.
- A prefab is read by the window's thread, because its components may be a plugin's. So only one is read per frame of the
  window, and none of more than 2 MB, including the prefabs in it.
- What a plugin reads can only be read by the window's thread. That thread opens one file at a time, reads as many of its
  parts as take no longer than opening it, and then rests four times as long.
- What a plugin draws (`WindowRegistry::ThumbnailFor`) is also drawn between two frames of the window, one at a time. The asset is
  read like all others, and released as soon as its thumbnail is there.
- A thumbnail remembers the versions of all that it is made of, and is made again when one of them changes. So a texture that
  changes also updates the thumbnails of its materials, and of the prefabs that use these.
- A ground changes without getting a new version (`TERRAIN.md`), so the thumbnails of terrains, and of prefabs with one, compare
  the ground itself. They follow when its file has been written, about a second after the last change: otherwise a brush would
  have them made again all the time. A ground of more than 1024 x 1024 cells has only a thumbnail of its own, seen from
  above, and a prefab with one keeps its icon.
- 256 thumbnails are kept, and 64 MB of what they are made of, or as much as those being made need. What was not seen for
  the longest time goes first. Prefabs that nothing else uses are released a while after the last thumbnail was made. Nothing is
  written to the disk.
- A file that is being read cannot be renamed or deleted on Windows, nor can its folder. So `RenameFile` and `MoveToTrash` try
  again for up to a second.
- An asset that cannot be read keeps its icon and logs nothing: the error is reported to whoever uses it (`Log::Silence`).

## Sizes and colors

All sizes are written in points and go through `Pixels()`: a factor of 1 on a screen with 96 dots an inch, times the system's
scale and the user's (Ctrl and plus or minus). Colors are in `s_Colors`. They are the screen's own values, so the window's
textures are not sRGB ones: transparent grays look as intended only if they are blended that way.

On a canvas that is zoomed, `Zoomed` makes all of that larger while it lives, so the same widgets are used there. What opens
above it, like menus and hints, is `Unzoomed`.

## The sun in the viewport

An `Atmosphere` has an icon there, also without a `Transform`: then it is three meters above the origin. `SunHandle` says
what the gizmo does with it. Moving moves the icon and nothing else. Rotating rotates the sun (`WithSunAt`: the time of day and
north change), and scaling sets the sun's size. The icon stays as it is. A `DirectionalLight` rotates as everything does, and its
scale sets how soft its shadows are.

## The Terrain Mode

Shift+2, or the menu of modes. Not available in a flat scene (`PhysicsRules.IsFlat`), where it is grayed out and says why.
The mouse shapes and paints the ground; `TerrainTools` turns that into `Terrain.Sculpt` and `Terrain.Paint`, so an agent can
do the same.

- **The first stroke makes the terrain** where there is none, and both are one step. The file stays when that is undone, so the
  next first stroke uses it again, as long as nobody uses it, nothing is in it, and no scene was saved with it.
- A stroke sends one command in each frame, with the places that the pointer has passed (`IsSpray`) and with an amount that
  comes from the time, so that the frame rate does not matter. Ramps and lines are one command, when
  the button is released.
- The pointer is always cast onto the ground **as it was when the stroke began**, otherwise the brush would climb what it
  piles up.
- The terrain under the pointer is the nearest one, but the selected one takes precedence.
- Its keys are checked before those of the actions (`UseKeys`), because R is a tool here and there is no gizmo. Del does not
  delete the terrain while one works on it. With Ctrl held the wheel belongs to the brush and not to the view (`TakesWheel`).
- The settings of the brush are in the preferences (`TerrainSettings`). Heights and slopes that were chosen are not: they belong
  to the current work.

## Binding a control by pressing it

`Shell::SendToGame` hands what was pressed to the page Input as well as to the game. While the question "Press a Key or a Button" is
open, the first deliberate input is bound: not the mouse moving, not a stick that is nearly at rest, and not Esc, which
closes it. Those can be chosen from the list. The question is a popup, and while one is open no key runs an action of the editor. It
keeps the window awake, because nothing announces that a gamepad is touched.

## How to add

- **An action**: an `ActionId`, an entry in `Shell::AddActions` and a line in a menu. `Can` says when it is possible.
- **A panel**: a `Panel`, a `PanelId`, its name and icon in `s_PanelTexts`, and a place in `Shell::DefaultLayout`.
- **A part for the panels of plugins**: a function of `PanelView` (`Editor/PluginApi`), drawn in `PanelParts` with the existing
  widgets, a use of it in `TestPluginPanels.cpp` and in the picture `PluginPanels`. It gets its place from `BeginCell` and
  its name from `Named`, and calls nothing of the plugin while something of Dear ImGui is open that only the next line would
  close.
- **Another kind of part that plugins can show in the viewport**: a function of `ViewportView`, drawn by `ViewportParts`, a use of it in
  `tests/Plugins/Example/Window.cpp`, a case in `TestPluginWindow.cpp` and the picture `PluginWindow`. Clicks and drags use the
  positions from the last frame (`ViewportParts::Use`), before the parts are drawn for this one.
- **Something with nodes**: a panel that is a `NodeCanvas`. It says which nodes and wires there are (`Gather`), draws one node
  and does what the canvas asks for (`Join`, `Separate`, `Remove`, `Commit`). `GraphPanel` is the pattern.
- **Something else on paper**: a panel that is a `Canvas`. What is there and where, what a drag of it does (`MoveBy`) and what
  is drawn below it (`DrawGround`) are its own; zooming, selecting, copying and keys come from the `Canvas`. What only it can
  do with the mouse, like dragging a corner, starts as `Act::Own` and continues in `Pull`. `InterfaceCanvas.cpp` is the pattern.
- **A project setting**: a row of its page in `ProjectSettingsWindow`. The pages Window and Audio get their rows
  automatically, from the descriptions.
- **A component**: nothing. Its section in Details follows from its description. `ComponentSections` has what a few of them get
  in addition.
- **A text**: in American English, as other editors have it (Color, Center, meter), and so are ids such as `PixelsPerMeter`.
- **A tool that makes shapes**: `MODELLING.md`.
- **A view mode**: a value of `RenderShow`, what `SceneRenderer` makes of it, and its line in `ViewportPanel::DrawBars`, in the same
  order. The shortcut, Alt and its number, follows from that.
- **A change**: `workspace.Run("Some.Command", …)`. It tells the user what went wrong. A value that is dragged gets
  `workspace.DragKey()` as its `MergeKey`, so that the whole drag is one step. `workspace.EndDrag()` follows when the `Edit` that
  the field returns says `IsDone` or `IsTakenBack`; a `ColorField` also says it when Esc closes its color picker.

## Tests

- `WindowFixture` is the whole interface with a mouse and a keyboard that a test moves: `Click("Outliner/Crate")`,
  `Press(ImGuiMod_Ctrl | ImGuiKey_S)`. It needs neither a window nor a card, and has a clipboard of its own, because the real one
  belongs to whoever works on the computer. `UnitTests`, suites `Window`, `ModellingMode`, `TileMode`, `TerrainMode`,
  `SheetCutter`, `ShaderEditor`, `Timeline`, `BlankPages`, `GraphPanels`, `StatesPanel`, `ScriptPanels`, `ProjectSettings`,
  `PrefabWindow`, `InterfacePage`, `InterfaceSheets`, `InterfaceLooks`, `PluginPanels`, `PluginWindow` and `AssetPictures`.
- `RenderTests`, suites `Interface`, `Workspaces`, `PluginWindow` and `AssetPictures`, draws it into a texture and compares (`WindowStage`, whose
  `Picture` waits until all assets that are seen have theirs); suite `EditorWindow` makes the real window, which is never shown,
  and starts the whole program with `--hidden`.
- `RenderTests`, suite `PlayWindow`, plays games in their separate window, with keys and clicks that are put into its message
  queue. It is not shown either, and so never captures the mouse: that would move the real one.
- The start: `UnitTests`, suite `Start`, for the splash screen and for the menu with a simulated mouse; `RenderTests`, suite
  `StartScreens`, for how both look and for the menu's real window.
- The editor without an option opens its window. No test may start it like that.

## Limits

- The user has one viewport. Panels can be moved, put beside others and closed, but not dragged out of the window.
- Sounds, clips and effects have an icon of their kind and no thumbnail.
- The dialogs for files and folders are the system's on Windows. Elsewhere paths are typed or files dropped onto the window,
  and the title is the system's. **Neither Linux nor macOS has been built with the window.**
- Hidden windows and one on a desktop that is not shown were tried by programs. Moving, snapping and flying with a real mouse are
  for the user to try.
