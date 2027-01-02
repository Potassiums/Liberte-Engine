# Plugins

How a plugin joins the engine. `tests/Plugins/Example` is a small one that adds one of everything.

## What a plugin is

A folder with a manifest and up to two native modules:

```
MyPlugin/
  Plugin.json
  bin/<platform>/MyPlugin.Runtime.dll   what a game needs while it runs
  bin/<platform>/MyPlugin.Editor.dll    what only the editor needs
```

```json
{
  "format": 1, "kind": "Plugin", "version": 1,
  "plugin": {
    "Id": "example.terrain-tools",
    "Name": "Terrain tools",
    "Note": "What it is for, in one sentence.",
    "Version": "1.2.0",
    "EngineApi": "1.0",
    "Runtime": "MyPlugin.Runtime",
    "Editor": "MyPlugin.Editor",
    "Requires": [{ "Id": "example.other", "Version": "1.0" }],
    "GameFiles": ["Data/Rocks.bin", "bin/<platform>/Helper.dll"]
  }
}
```

- `Id` never changes; it is the prefix of everything the plugin registers: component `example.terrain-tools/Brush`, command
  `example.terrain-tools/Raise`. Two plugins can therefore not collide, and a name shows which plugin it belongs to.
- `<platform>` is `windows-x64`, followed by `-debug` or `-asan` for such builds. `AddEnginePlugin` finds the name.
- The runtime module never links or loads the editor module. An exported game gets the manifest, the runtime module and what
  `GameFiles` lists, so the editor module can never end up in a game. `GameFiles` are files and folders in the plugin's folder that
  the module needs while the game is running; most plugins need none. When a folder is copied, the editor module and
  additional files of the compiler are left out. A plugin that only has an editor module is not exported at all,
  and the game does not report it as missing if another plugin `Requires` it (`EXPORT.md`).
- What a plugin prints goes to the error output whenever another program reads the output of the editor.
- A project lists the plugins it uses in its project file, each with the version it was last used with and its
  settings for this project. Plugins are loaded when a project opens, not when the editor starts.
- **A plugin is a program.** Opening a project runs its plugins, also those in its own `Plugins/` folder. Open only projects
  whose plugins you trust.

## How to make one

In a repository of its own:

```cmake
cmake_minimum_required(VERSION 3.28...4.4)
project(TerrainTools LANGUAGES C CXX)
include(${ENGINE_FOLDER}/cmake/EnginePlugin.cmake)   # the engine's source folder; the engine itself is not built
AddEnginePlugin(TerrainTools FOLDER ${CMAKE_BINARY_DIR}/TerrainTools MANIFEST Plugin.json
	RUNTIME Runtime.cpp EDITOR Editor.cpp)
```

```cpp
#include "Engine/PluginApi/PluginExport.h"

class TerrainPlugin final : public Engine::Plugin
{
	Engine::Result<void> Register(Engine::PluginRegistrar& registrar) override { return registrar.AddComponent<Brush>(); }
};
ENGINE_PLUGIN(TerrainPlugin)
```

The editor finds it in the project's `Plugins/`, with `--plugins <folder>`, in `Plugins/` beside the editor, which contains those that come with
the engine, or in `Plugins/` of the user's folder. If two have the same id, the first one is used.
`Plugin.List` lists what was found, `Plugin.Use` adds one to the project, and `Plugin.Reload` reloads it after a build.

If the plugin needs a library, such as Steam's, link it and put it beside the module, which finds it there. `AddEnginePlugin` creates the
target `TerrainToolsRuntime`: all that is needed are `target_link_libraries` and a copy into `$<TARGET_FILE_DIR:TerrainToolsRuntime>` after
the build (`plugins/Steam/CMakeLists.txt`). Tested on Windows, not on Linux.

What it may use: the headers listed in `cmake/PluginApi.cmake`, nothing else. `Engine/PluginApi/Plugin.h` and
`Editor/PluginApi/EditorPlugin.h` are the best place to start.

## Why native modules behind an interface

The engine is a static library (`SPEC.md`, section 4), so a plugin cannot link it: it would carry a second copy of the log, the
device and the type registry. It links `engine_base` instead, the part of the engine that keeps no state (values, files, JSON,
pictures, described types), of which two copies do no harm. It gets everything else through the interfaces that are passed to it. The
log is not in `engine_base`, so a plugin that uses it by mistake does not link.

`Engine/ShaderGraph/ShaderGraph.h` and `ShaderNodes.h` are in it too, so an `AssetProvider` can put a shader together from nodes
(`MakeShaderNode`, `ShaderGraph::Connect`) and give its materials that one (`SHADERS.md`). So is `Engine/Render/BakedLight.h`: a
plugin that brings levels with light of their own can put it into probes (`MakeRoom`, `SetProbe`) and provide it as an asset of the
type `BakedLight`, for the `Baked` of a `GlobalIllumination`. With `Engine/Particles/ParticleModules.h` and
`EmitterStarters.h` it can provide particle effects (`MakeEmitter`, `MakeParticleModule`), with `Engine/Script/Script.h` scripts,
which people make editable to change them, and with `Engine/Interface/Font.h` the fonts of its interface (`Font::Parse`).
`Engine/Animation/Animation.h` tells where a clip has a joint at a time (`BindTracks`, `Sample`), for a plugin that puts the
joints of an `Animator` somewhere itself (`Held`).

Rejected: the engine as a shared library, which contradicts the brief; plugins compiled into the editor, which makes users of a
plugin build the engine; Lua plugins, which cannot read binary formats fast enough. Lua plugins may still be added later for editor
tools; the interface allows it.

Plugins are built from source for their version of the engine, with the same compiler, as in Unreal. They exchange C++ types of the
standard library with the engine, so this is checked before any of these is used.

## Versions

Each module exports a C function that only returns plain data and is safe to call no matter which compiler built it (`PluginStamp.h`):

| Checked | Rule |
|---|---|
| `StructSize`, `Magic` | otherwise it is not a module of a plugin |
| `ApiMajor` | equal. It increases when something changes its meaning or is removed |
| `ApiMinor` | not newer than the engine's. It increases when something is added |
| `Build` | equal: compiler and its version, C++ runtime (debug or release), platform |
| `Key` | equal: a checksum of all headers that a plugin may use, calculated by the build |
| `Requires` in the manifest | the project uses those plugins, with the same major version and at least this version, and they are loaded first |
| `Version` in the project | the plugin is not older than the one the project was used with, because it may not know the data |

If a header for plugins includes one that is not for them, the build stops, because the key would not cover it.

Data has its own versions, independent of the plugin's: each described type has a number, and an `Upgrade` converts older data
to the present one, as for the engine's own components.

## What a plugin can register

Everything is registered through `PluginRegistrar`, inside `Plugin::Register`. Each call returns an error that says what is wrong and
what would be valid. The engine remembers what belongs to the plugin, so that all of it can be removed again.

| What | Module | How it behaves |
|---|---|---|
| **Component types** | both | The same registration the engine's own components use. Serialization, inspector, Lua and automation follow from it |
| **Systems** | both | Called in every step of a game, before or after the systems that they name. `PluginStep::Physics` reports touches, broken joints and what a ray hits (`PHYSICS.md`); bodies are moved through their components. `PluginStep::Audio` plays sounds (`AUDIO.md`); a system that uses it and names no other needs `.Before = "Sound"`, or its sounds start a step late. `PluginStep::Network` is the session with other players, and the lobby that shows it (`NETWORKING.md`); a system that reads what they sent needs `.After = "NetworkReceive"`. `PluginStep::Terrain` returns the height and layers of the ground at a position, digs in it and paints it (below). `PluginStep::Interface` returns where things lie on the screen, where a place in the world is seen there, and which button was clicked (`INTERFACE.md`, "Plugins"). `MeshRenderer::Shape` sets where each vertex of a mesh is, for cloth and hair (`RENDERER.md`, "Vertices set by plugins"; `Squeeze` in the example). `PluginStep::World.Spawn` adds a prefab instance to the running game |
| **Input actions** | both | `AddInputAction`: what its systems need from the player, with its default keys and sticks. An action with the same name in Project Settings > Input replaces it, and two plugins that add one with the same name share it. If one is bound to the movement of the mouse, the pointer is captured while the game is running, as with the project's own (`INPUT.md`) |
| **Importers** | both | They turn files of the project into assets, of the engine's types or their own. With `Content` they are made and changed in the editor like materials. In an exported game the files are in a pack, so code that reads them later has to use `AssetSource::Files`, as `WaveFile` in the example does |
| **Asset providers** | both | Read-only assets from outside the project, listed at once and loaded on demand: another program's files, an archive. Each has a stable id made from the plugin, the provider and its key there, so references stay valid. In an exported game, the plugin has to provide them as well, except those that the user has replaced. A provider says whether they may be distributed; if not, the export lists those that the game uses. An asset of type `Prefab` can be a whole level of another format: changes to an instance are saved with the scene, and everything else comes from the provider each time (`PREFABS.md`; "Ring" in the example). An asset can have parts, like the meshes and materials of a glTF file: the Content Browser shows them inside it ("Hat"). `ProvidedAsset::Size` is roughly how much has to be read for the asset, so that no whole level is loaded only for its thumbnail. The user can replace every provided asset, or have it copied into the project to edit it ("Make Editable", `Asset.MakeEditable`, `Asset.Replace`): a provider needs nothing for that, but whatever it reads with `AssetView::Load` may be such a replacement. An asset that is made from others lists them in `ProvidedAsset::MadeFrom`, and is read again when one of them is replaced or changes; `Read(asset, assets)` gets the view to load them with. A model lists there the meshes that it names but does not have as parts: otherwise nobody knows that it changes with them. A plugin can add only one provider of each name |
| **Functions for scripts** | both | `AddFunction<Gust, Damage>("Blow", note, run)`: a described struct for its arguments and one for its result, or `void` for either. Scripts write `Plugins["<plugin>"].Blow{ Strength = 3 }`; checks, `Script.Api` and the text editors' hints follow. It gets the same arguments as a system, and may change the world (`LUA.md`). With `ScriptWait` in place of the result, the script waits until what `run` returns says true (`WaitForWaves` in the example) |
| **Calling scripts** | both | `PluginStep::Scripts` starts a function of an entity's script, as `self:Run` does, tells whether it is still running, and stops it: for a plugin that decides when something happens, like a quest or a trigger area (`OnHit` in the example). It also returns the path of the scene that is played, and how many scenes scripts have loaded (`World.Load`): with another number, all entities are new, so a system that remembers any begins anew |
| **Transports** | both | A connection to other computers, for addresses that start with its name: `steam:7656119...` (`NETWORKING.md`). It is opened when it is first used, and may outlive the plugin's `Stop`; its connections are closed then. If one of its functions throws, it is not called again, and all its connections are reported as closed |
| **Lobby services** | both | A place where games find each other, with a name such as `steam` for `Lobbies.Open("steam")`; one that has a list of friends can also invite them (`NETWORKING.md`). They are opened and guarded like transports. With `ConnectsAtStart`, an exported game connects it before it has a window; the editor never does |
| **Settings** | both | One described struct for each user and one for each project. Both are shown under the plugin in Project Settings > Plugins. Changes to the project's settings can be undone like everything else in it; user settings are saved immediately |
| **Commands** | editor | See below |
| **Queries** | editor | Commands that only return information. They have no menu entry and no undo step |
| **Panels** | editor | In the editor's window. See below |
| **Pages** | editor | A page of the bottom bar, like the Shader Editor, with panels of the plugin on it. It can open one type of assets |
| **Viewport parts** | editor | Lines, faces, texts, icons and draggable handles in the viewport. Each part can be switched off under Overlays |
| **Details parts** | editor | Rows below the fields of a component, or below the settings of an asset, in Details |
| **Thumbnails** | editor | For a type of asset that the engine does not draw any for, in the Content Browser and wherever such an asset is selected |
| **Icons** | editor | For components and types of assets from plugins, in the Outliner, in Details and in the Content Browser |

**The ground of a terrain** is available through `TerrainAccess` (`Engine/PluginApi/TerrainView.h`), with the same strokes as the
editor's tools. Its changes belong to the running game, like those of scripts (`LUA.md`). The fields of the component
`Terrain` are accessible like those of any other, but a plugin must not create a `Ground` itself or set `Terrain::Dug`: the renderer and
physics keep the blocks of a ground for longer than a plugin may be loaded, and what was created in a plugin's code cannot
be freed once the plugin is unloaded. The functions of `Ground.h` and `Terrain.h` are therefore not in `engine_base`, and a plugin
that calls one does not link. In the editor, a plugin changes the ground like everything else, with the commands `Terrain.Sculpt`,
`Terrain.Paint` and `Terrain.SetHeights` through `EditorHost::Run`.

Planned:

| What | With |
|---|---|
| Shader nodes, project types, entries in the Create menu | when a plugin needs them |
| Types of materials: parameters, and an HLSL function that fills the engine's surface structure. The structure exists (`Surface.hlsli`), and so does everything that compiles such a function, stores it for games and passes the parameters to it (`SHADERS.md`). Only the registration by plugins is missing | when a plugin needs them |

Not available: Vulkan, NVRHI, EnTT, ImGui or files of the editor. If something turns out to be missing, it is added to the interface,
not worked around.

## Commands: one layer, no shortcuts

- A command is registered once: name, label, note, **arguments as a described struct**, and a function. They provide the menu
  entry, the automation method with its schema, the MCP tool and the undo step. None of these can be registered alone.
- The function of an edit gets an `EditAccess`. Everything that it does in one call is one undo step, and is undone as a
  whole if it fails. A plugin never writes undo code, and the history never contains a plugin's code, only values
  before and after a change. So a plugin can be unloaded without breaking the history.
- `EditorHost::Run` runs any other command, also several between `Edit.BeginGroup` and `Edit.EndGroup`, but not in the middle
  of an edit. Errors are only in its result, so the plugin has to show them to the user.
- What is written outside of the project (a mod's files, for example) is an action, not an edit: it cannot be undone, and its
  note has to say this.

## Panels

```cpp
class RocksPanel final : public EditorPanel
{
	void Draw(PanelView& view) override
	{
		if (view.Button("Raise", "Raise", {.Icon = ViewIcon::Up, .IsEnabled = !view.IsPlaying()}))
			view.Run("example.terrain-tools/Raise", Json::MakeObject({{"Height", m_Height}}));
		view.Number("Height", "Height", m_Height, {.Low = 0, .High = 100, .Unit = "m"});
	}
	float m_Height = 1;
};
// In Register:
registrar.AddPanel({"Rocks", "Rocks", "The rocks of the scene", ViewIcon::Layers}, std::make_unique<RocksPanel>());
```

- `Draw` is called in every frame in which the panel is visible, and defines its content each time. A panel keeps its own data
  and nothing of the window. Each part returns what the user did with it in this frame. The window draws all of them with its
  own widgets, so a panel automatically has the same colors, sizes and keys as every other one.
- These parts are available (`Editor/PluginApi/PanelView.h`), also several side by side:
  - sections that fold, texts, values and progress bars
  - buttons, check boxes, numbers, text fields, choices and colors
  - a search field, and lists and trees that stay fast with ten thousand entries
  - images made of pixels
  - `Fields`: a row for each field of a described struct, as in Details. This alone covers most needs
- Everything that the user can operate has an id. Two parts may have the same label, and parts in two panels may have the same id. If
  an id is used twice in one panel, these are two parts as well, but only their order tells them apart.
- **A panel only makes changes through commands**, like everything else. `PanelView::Run` runs a command as soon as all panels are
  drawn, because it may change what is being drawn, or even unload the plugin itself. Everything that is run while the mouse
  button is down is one undo step, and so is everything that one press leads to. Errors are shown to the user.
  If a panel opens a scene with `Scene.Open`, the window first asks what to do with unsaved changes.
- `PanelView::Host` is the plugin's `EditorHost`, for reading. Its `Run` runs a command at once and returns the
  result; anything that was taken from `Scene()` before that is out of date then. No plugin is loaded or unloaded before `Draw`
  has returned.
- **A panel must not be the only way to do something.** Agents do not see it. `Plugin.Read` lists it as something for people, and
  agents find the same in the plugin's commands. A panel that only calls commands follows this rule automatically.
- The window is only drawn when something happens. A panel that shows the progress of a task requests the next frame with
  `DrawAgainIn`.
- It opens as another tab beside Details, behind the visible one, and the menu Window lists it below the engine's panels. Its
  position is remembered as `<plugin>/<Panel>`, also while its plugin is not loaded. After a reload it is
  where it was, but it is a new object: data that has to be kept belongs in the settings.

- A panel can open assets that plugins provide: if `EditorPanel::CanOpen` returns true for one, a double-click on it in the Content Browser
  brings the panel to the front and calls `Open`. Files of the project and types with a page of their own open as always.

Not available: menus, dialogs and windows of a panel's own, dragging something in or out, and free drawing; a `Picture` comes
closest to it. Its pixels are passed in every frame of the window and only sent to the graphics card when they have changed.

## Pages

```cpp
registrar.AddPage({.Id = "Sea", .Label = "Waves", .Note = "Make waves for buoys", .Icon = ViewIcon::Curve,
	.Opens = "example.buoys/Wave"});
registrar.AddPanel({.Id = "Wave", .Label = "Wave", .Note = "The shape of one wave", .Icon = ViewIcon::Curve,
	.Page = "Sea"}, std::make_unique<WavePanel>());
```

- The button of a page appears in the bottom bar as soon as the page has a panel. The panels of a page are below the viewport, and only
  those of the selected page are shown, as for the engine's own pages.
- `Opens` is a type of asset that comes from a plugin. A double-click on such an asset opens the page, and `EditorPanel::Open`
  tells its panels which one it is. The engine's own types keep their editors. If the pages of two plugins have the
  same type, both pages exist and the one that was registered first opens it; the log says so.
- **A page is ready to work with when it opens**, like all others: no "New" button has to be pressed first. If nothing is open, it
  shows what a new asset would look like, and the first change creates the file (`WavePanel` in the example).
- If its plugin is unloaded while the page is selected, General is shown instead. The page is selected again when the plugin
  returns, also after a restart.

## Viewport parts

```cpp
class RangePart final : public ViewportPart
{
	void Draw(ViewportView& view) override
	{
		view.Scene().Each<Horn>([&](Entity entity, const Horn& horn)
		{
			const EntityId id = view.Scene().IdOf(entity);
			const vec3 middle(view.Scene().PlaceOf(entity)[3]);
			view.Marker(id.ToText(), middle, {.Icon = ViewIcon::Sound, .Entity = id});
			if (!view.IsSelected(id))
				return;
			view.Sphere(middle, horn.Range);
			vec3 end = middle + vec3(horn.Range, 0, 0);
			if (view.Handle(id.ToText(), end, {.Note = "Range", .Along = vec3(1, 0, 0)}))
				view.Run("Component.Set", ...); // The new range is end.x - middle.x.
		});
	}
};
// In Register:
registrar.AddViewportPart({"Range", "Horns", "How far horns can be heard", ViewIcon::Sound}, std::make_unique<RangePart>());
```

- As in a panel, `Draw` defines the content in every frame, in meters and in world space. Lines and faces are drawn into the
  scene, so objects in front hide them; `Behind` sets how visible they still are then. Icons, texts and handles are drawn on
  top and always have the same size on the screen.
- A click on an icon with an `Entity` selects it, with Ctrl and Shift as everywhere. Without one, `Marker` returns true.
- A handle moves along a line (`Along`), in a plane (`Across`) or freely, and follows the settings for snapping. Everything that is run
  during one drag is one undo step, and Esc cancels it (`ViewEdit::IsTakenBack`). It can only be dragged while the game is not running.
  If it is on top of one of the engine's own arrows, the handle has priority.
- `IsHidden` returns whether an entity is hidden in the Outliner; a part has to leave those out itself.
- Each part can be switched off under Overlays, and Icons, Gizmos and Outlines (G) switches all of them off.
- A part can draw up to 500,000 lines and faces. If it draws more, it is stopped as if it had thrown an exception.
- None of it is in the scene, in `Render.Screenshot` or in a game, and nothing is drawn while the viewport shows the view of the game's
  camera.
- **While it draws, it can only read.** `ViewportView::Run` waits until the frame is finished; `EditorHost::Run` refuses everything
  but queries here, because the world that is being drawn must not change. The same applies to Details parts and to code that
  paints a thumbnail.
- A part that throws is left out until somebody clicks it under Overlays, which also shows the message, or until the plugin is
  reloaded. All others continue.

Not available: clicks on lines and faces, the position in the scene under the pointer, handles that rotate or scale, and menus.

## Details parts, thumbnails and icons

- `AddDetailsPart` adds rows below the fields of a `Component`, or below the settings of an asset of one `AssetKind`. They are drawn
  with a `PanelView`, like a panel. `DetailsSubject` contains the selection: the entities, with the main one last, or the
  asset. Fields of a component that the plugin describes already have their rows; this is for what cannot be a field, such as an image or
  a button. The Lighting panel and searches in Details leave these rows out. The component has to come from this plugin or from one
  in its `Requires`.
- `AddThumbnail<T>` paints one from the loaded asset. Its longer side should be as long as `side`; an image that is more than four
  times as long is refused. It is painted again when the asset changes, on the window's thread, so it has to be fast. If the function
  returns an error, the asset shows its icon instead, as it does if its file is larger than 128 MB. The types that the engine draws
  itself are refused. If two plugins paint the same type, the one that was registered first is used.
- `AddIcon` gives an icon to a component or a type of asset from a plugin, by its full name: `example.buoys/Buoy`. Entities with
  such a component show it in the Outliner. If a plugin names something of its own that does not exist, the log has a warning, unless
  the plugin has a provider, whose types of assets are only known later. There is no warning for names of other plugins, which may be loaded
  later. If two plugins give an icon to the same component or type, the first one is used.

## Life

```
found -> checked -> loaded -> registered -> started -> stopped -> unregistered -> unloaded
```

| Step | What happens |
|---|---|
| found | Folders are searched: the project's `Plugins/`, those given on the command line, the one beside the program, the user's. Only the manifests are read; no code is run |
| checked | Manifest, versions, requirements. A circular dependency is an error that lists its members |
| loaded | A copy of the module is opened, so that a compiler can replace the file meanwhile. Its stamp is compared, and its `Plugin` is created |
| registered | `Register` is called. If it fails halfway, everything is removed again: a plugin is registered completely or not at all |
| started | `Start(host)`: may start work on other threads, but only through `RunTask` |
| *meanwhile* | `Update()` is called repeatedly, whether a game is running or not: before each frame, or at least once a second when nothing is shown. For everything that has to be polled. If it throws, it is not called again |
| stopped | `Stop()`. Tasks that are still running are asked to end. The engine waits for them, and lists them in the log if that takes longer than a second |
| unregistered | Its commands, panels and everything else in the window, systems, importers and providers are removed. Its components on entities become *kept* components (below) |
| unloaded | The object is destroyed, then the module is closed. If one of its assets is still in use, the module stays in memory until that is released: everything that a plugin hands out keeps its module loaded |

The editor module is loaded after the runtime module and unloaded before it. A plugin is not loaded or unloaded while a game is
running or while a plugin's own code is running, but right after that.

## When it fails

- **It cannot be loaded**: the project opens without it. Its components are *kept*: shown as raw data with the plugin's name,
  and saved unchanged, byte for byte. Opening a project without a plugin never loses work. The same applies to
  settings that cannot be read.
- **It throws**: every call into a plugin goes through one guard (`PluginGuard.h`) that catches exceptions and logs plugin,
  part and message. This is what happens then:
  - An edit is rolled back as a whole.
  - A function that a script called stops that script.
  - A system stops for that game, because its state is unknown after a step that failed.
  - A panel shows the message instead of its content until somebody presses **Try Again** there or the plugin is reloaded. The same applies
    to rows in Details, and a viewport part is left out.
  - A file becomes an asset with an error.
  - If a check or an upgrade throws, the data counts as unreadable.

  `Plugin.List` shows the last message of each part.
- **It uses an entity that no longer exists**: this is an exception too, not a crash.
- **It crashes or hangs**: native code in the same process crashes the editor as well, and only a second process would change
  that. While a plugin is being loaded, there is a file for it (`PluginsBeingLoaded/`). If it crashed the program, it is left out the next
  time, until `Plugin.Reload` loads it.
- **In an exported game** a runtime module that cannot be loaded ends the game with a message before it starts.

## Tests

`tests/Editor/TestPlugins.cpp` with three plugins: one that adds one of everything, one that throws in each of its functions in
turn, one from "another compiler". They cover loading and unloading in a loop, also with AddressSanitizer and with assets
still in use; a scene saved without its plugin, compared byte for byte; and the history while a plugin is loaded and unloaded. Another
test builds the example outside of the engine's build, as another developer would.

`tests/Editor/TestPluginPanels.cpp` clicks through the panels of the first two in the window, and through others that it creates
itself, one for each kind of part. `tests/Editor/TestPluginWindow.cpp` does the same for pages, the viewport and Details;
what they look like is in `tests/Render/TestPluginWindow.cpp`, and the thumbnails are in `TestAssetPictures.cpp` there.
