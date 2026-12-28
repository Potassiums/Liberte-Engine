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
    "Note": "What it is for, in a sentence.",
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
  `example.terrain-tools/Raise`. Two plugins can therefore not collide, and a name says whose it is.
- `<platform>` is `windows-x64`, with `-debug` and `-asan` after it for builds of that kind. `AddEnginePlugin` finds the name.
- The runtime module never links or loads the editor module. An exported game gets the manifest, the runtime module and what
  `GameFiles` names, so the rule "no plugin's editor part in a game" is kept by what is copied, not by care. `GameFiles` are files
  and folders in the plugin's own that the module needs while a game is played; most need none. Of a folder the editor's module and
  what a compiler leaves beside its programs are left out. A plugin that has only a part for the editor does not go along at all,
  and a game does not miss it if another plugin `Requires` it (`EXPORT.md`).
- What a plugin prints goes to the error output whenever another program reads the answers of this one.
- A project names the plugins it uses in its project file, each with the version it was last used with and what the plugin has
  set for this project. Plugins are loaded when a project opens, not when the editor starts.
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

The editor finds it in the project's `Plugins/`, with `--plugins <folder>`, in `Plugins/` beside the editor, where those lie that come with the
engine, or in `Plugins/` of the user's folder. The first of two with the same id counts.
`Plugin.List` tells what was found, `Plugin.Use` adds one to the project, `Plugin.Reload` loads it anew after a build.

A library of its own (Steam's, say) is linked and lies beside the module, which finds it there. `AddEnginePlugin` has made the
target `TerrainToolsRuntime`: `target_link_libraries` and a copy into `$<TARGET_FILE_DIR:TerrainToolsRuntime>` after the build are all it
takes (`plugins/Steam/CMakeLists.txt`). Tried on Windows; not on Linux.

What it may use: the headers listed in `cmake/PluginApi.cmake`, nothing else. `Engine/PluginApi/Plugin.h` and
`Editor/PluginApi/EditorPlugin.h` are where to begin.

## Why native modules behind an interface

The engine is a static library (`SPEC.md`, section 4), so a plugin cannot link it: it would carry a second copy of the log, the
device and the type registry. It links `engine_base` instead, the part of the engine that keeps no state (values, files, JSON,
pictures, described types), of which two copies do no harm. Everything else it reaches through the interfaces it is handed. The
log is not in `engine_base`, so a plugin that uses it by mistake does not link.

Rejected: the engine as a shared library, which breaks a fixed choice; plugins compiled into the editor, which makes users of a
plugin build the engine; Lua plugins, which cannot read binary formats fast enough. A Lua kind may still come later for editor
tools; the interface has nothing against it.

Plugins are built from source for the engine they are for, with the same compiler, as in Unreal. C++ types of the standard
library cross the border, so this is checked before any of them does.

## Versions

Each module exports a C function that gives out plain data only and is safe to call whatever built it (`PluginStamp.h`):

| Checked | Rule |
|---|---|
| `StructSize`, `Magic` | not a module of a plugin otherwise |
| `ApiMajor` | equal. It goes up when something that exists changes its meaning or goes away |
| `ApiMinor` | not newer than the engine's. It goes up when something is added |
| `Build` | equal: compiler and its version, C++ runtime (debug or release), platform |
| `Key` | equal: a checksum over all headers a plugin may use, made while building |
| `Requires` in the manifest | those plugins are used by the project, with the same first number and at least this version, and load first |
| `Version` in the project | the plugin is not older than the one the project was used with, because it may not know the data |

A header for plugins that includes one that is not for them stops the build: the key would say nothing about it.

Data has versions of its own, independent of the plugin's: each described type has a number, and an `Upgrade` brings older data
to the present one, as for the engine's own components.

## What a plugin can register

All through `PluginRegistrar`, inside `Plugin::Register`. Each call returns an error that says what is wrong and what would be
valid, and what was registered is remembered as the plugin's, so that it can all be taken out again.

| What | Module | How it behaves |
|---|---|---|
| **Component types** | both | The same registration the engine's own components use. Serialization, inspector, Lua and automation follow from it |
| **Systems** | both | Called in every step of a game, after or before named ones. `PluginStep::Physics` tells what touches what, which joints broke and what a ray hits (`PHYSICS.md`); bodies are moved through their components. `PluginStep::Audio` plays sounds (`AUDIO.md`); one that uses it and names no other says `.Before = "Sound"`, or it is heard a step late. `PluginStep::Network` is the session with other players, and the lobby that shows it (`NETWORKING.md`); one that reads what they sent says `.After = "NetworkReceive"`. `PluginStep::Terrain` tells how the ground is somewhere, digs in it and paints it (below). `PluginStep::World.Spawn` puts a copy of a prefab into the game |
| **Input actions** | both | `AddInputAction`: what its systems ask the player for, with the keys and sticks that it has at first. An action of the same name in Project Settings > Input takes its place, and two plugins that bring one of the same name share it. If one is bound to how far the mouse moves, the pointer is held while the game is played, as with the project's own (`INPUT.md`) |
| **Importers** | both | Files of the project to assets, of the engine's kinds or its own. With `Content` they are made and changed in the editor like materials. In an exported game the files lie in a pack, so whatever reads them later goes through `AssetSource::Files`, as `WaveFile` in the example does |
| **Asset providers** | both | Assets that lie outside the project, read-only, listed at once and loaded on demand: another program's files, an archive. Each has a stable id made from the plugin, the provider and its key there, so references survive. In an exported game the plugin brings them there too, from wherever it takes them. A provider says whether they may be given away; if not, the export names those that the game uses. One of the kind `Prefab` can be a whole level of a foreign format: what is changed on a copy is saved with the scene, and everything else comes from the provider each time (`PREFABS.md`; "Ring" in the example). An asset can have parts, like the meshes and materials of a glTF file: the Content Browser shows them inside it ("Hat"). `ProvidedAsset::Size` is about how much has to be read for the asset, so that no whole level is loaded only for its thumbnail |
| **Functions for scripts** | both | `AddFunction<Gust, Damage>("Blow", note, run)`: a described struct for what it takes, one for what it gives back, `void` for neither. Scripts write `Plugins["<plugin>"].Blow{ Strength = 3 }`; checks, `Script.Api` and the text editors' hints follow. It gets what a system gets, and may change the world (`LUA.md`) |
| **Transports** | both | A way to other computers, for addresses that begin with its name: `steam:7656119...` (`NETWORKING.md`). It is opened when somebody wants it, and may outlive the plugin's `Stop`; its connections are closed then. Once one of its functions has thrown, it is not called again and all its connections are told as closed |
| **Lobby services** | both | A place where games find each other, by a name such as `steam` for `Lobbies.Open("steam")`; one that knows friends can also invite them (`NETWORKING.md`). Opened and guarded as transports are. With `ConnectsAtStart` an exported game connects it before it has a window; the editor never does |
| **Settings** | both | A described struct for each user, one for each project. Both are shown under the plugin in Project Settings > Plugins. Changes to project settings can be undone; user settings are saved immediately |
| **Commands** | editor | See below |
| **Queries** | editor | Commands that only tell something. They have no menu entry and no undo step |
| **Panels** | editor | In the editor's window. See below |
| **Pages** | editor | A page of the bottom bar, like the Shader Editor, with panels of the plugin on it. It can be the place where assets of one kind are opened |
| **Viewport parts** | editor | Lines, faces, texts, icons and draggable handles in the viewport. Each part can be switched off under Overlays |
| **Details parts** | editor | Rows below the fields of a component, or below the settings of an asset |
| **Thumbnails** | editor | For a kind of asset that the engine draws none for, in the Content Browser and wherever such an asset is chosen |
| **Icons** | editor | For components and kinds of assets from plugins, in the Outliner, in Details and in the Content Browser |

**The ground of a terrain** is reached through `TerrainAccess` (`Engine/PluginApi/TerrainView.h`), with the same strokes as the
editor's tools. What it changes belongs to the game that is played, as what scripts dig (`LUA.md`). The fields of the component
`Terrain` are there like those of any other, but a plugin makes no `Ground` itself and sets no `Terrain::Dug`: whoever draws a
ground or makes it solid remembers its blocks for longer than a plugin may be there, and what is made in a plugin's code cannot
be freed any more once that is gone. The functions of `Ground.h` and `Terrain.h` are therefore not in `engine_base`, and a plugin
that calls one does not link. In the editor a plugin changes grounds as everybody does, with the commands `Terrain.Sculpt`,
`Terrain.Paint` and `Terrain.SetHeights` through `EditorHost::Run`.

To come, each with what it is about:

| What | With |
|---|---|
| Shader nodes, project types, entries in the Create menu | when a plugin needs them |
| Material kinds: parameters, and an HLSL function that fills the engine's surface structure. The structure is there (`Surface.hlsli`), and so is what compiles such a function, keeps it for games and gives it its numbers (`SHADERS.md`); what a plugin registers is not | when a plugin needs them |

Not offered: Vulkan, NVRHI, EnTT, ImGui or files of the editor. What proves missing is added to the interface, not worked
around.

## Commands: one layer, no private path

- A command is registered once: name, label, note, **arguments as a described struct**, and a function. From that come the menu
  entry, the automation method with its schema, the MCP tool and the undo step. None of these can be registered alone.
- The function of an edit gets an `EditAccess`. All that it does with it in one call is one undo step, and is taken back as a
  whole when it fails. A plugin never writes undo code, and the history never holds a plugin's code, only records of values
  before and after. A plugin can thus go without breaking the history.
- `EditorHost::Run` runs any other command, also several between `Edit.BeginGroup` and `Edit.EndGroup`. Only not in the middle
  of an edit. What goes wrong is only in its answer, and the plugin has to tell the user.
- What is written outside of the project (a mod's files, for example) is an action, not an edit: it cannot be undone, and its
  note has to say so.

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

- `Draw` is called in every picture in which the panel can be seen, and says anew what is there. A panel keeps its own data
  and nothing of the window. Each part tells what the user did to it in this picture. The window draws all of them with its
  own widgets, so such a panel looks like every other one and gets their colours, their size and their keys for nothing.
- There are sections that fold, texts, values, progress, buttons, check boxes, numbers, texts to type, choices, colours, a
  search, lists and trees that stay quick with ten thousand entries, pictures made of pixels, several of these side by side,
  and `Fields`: a row for each field of a described struct, as Details has them. That alone covers most needs
  (`Editor/PluginApi/PanelView.h`).
- What the user can use has an id. Two parts with one label are two, and so are parts with one id in two panels. A second use
  of an id in one panel becomes another part too, but which of them is which then hangs on their order.
- **A panel changes nothing but through commands**, like everybody. `PanelView::Run` has one run as soon as all panels are
  drawn, because it may change what is being drawn, or take out the very plugin that asks. Whatever is run while the mouse
  button is down is one step for Undo, and so is all that one press leads to. The user is told what goes wrong.
- `PanelView::Host` is the plugin's `EditorHost`, for what has to be read. Its `Run` does a command at once and gives the
  answer back; what was taken from `Scene()` before that is out of date then. No plugin is loaded or taken out before `Draw`
  is over.
- **A panel must not be the only way to anything.** Agents do not see it. `Plugin.Read` names it as something for people, and
  a plugin's commands are where they find the same. A panel that only calls commands keeps this rule by itself.
- The window is drawn only when something happens. A panel that shows how far a task is asks with `DrawAgainIn` for the next
  picture.
- It opens as one more tab beside Details, behind the one that is being looked at, and the menu Window lists it below the
  engine's. Where the user puts it is remembered by `<plugin>/<Panel>`, also while its plugin is away. After a reload it is
  where it was, but it is a new object: what has to outlive that belongs into the settings.

Not offered: menus, questions and windows of a panel's own, dragging things in or out, and drawing freely; a `Picture` is as
near as it gets. Its pixels are given in every picture of the window and go to the graphics card only when they are others.

## Pages

```cpp
registrar.AddPage({.Id = "Sea", .Label = "Waves", .Note = "Make waves for buoys", .Icon = ViewIcon::Curve,
	.Opens = "example.buoys/Wave"});
registrar.AddPanel({.Id = "Wave", .Label = "Wave", .Note = "The shape of one wave", .Icon = ViewIcon::Curve,
	.Page = "Sea"}, std::make_unique<WavePanel>());
```

- The button of a page is in the bottom bar as soon as there is a panel on it. Panels of a page lie below the viewport, and only
  those of the page in front are shown, as for the engine's own pages.
- `Opens` names a kind of asset that a plugin brings. A double click on such an asset turns to the page, and `EditorPanel::Open`
  tells its panels which one it is. The kinds that the engine brings keep their own editors. If the pages of two plugins name the
  same kind, both are there and the one that came first opens it; the log says so.
- **A page is ready to be worked on when it opens**, like all others: no "New" button has to be pressed first. With nothing open it
  shows what a new asset would be, and the first change makes the file (`WavePanel` in the example).
- When its plugin goes while the page is in front, General takes its place, and the page is in front again when the plugin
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
registrar.AddViewportPart({"Range", "Horns", "How far horns are heard", ViewIcon::Sound}, std::make_unique<RangePart>());
```

- As in a panel, `Draw` says anew in every picture what is there, in metres and in the world. Lines and faces go into the picture of
  the scene, so what stands in front of them hides them; `Behind` says how much is still seen then. Icons, texts and handles lie over
  it and always have the same size on the screen.
- A click on an icon with an `Entity` selects it, with Ctrl and Shift as everywhere. Without one, `Marker` returns true.
- A handle moves on a line (`Along`), in a plane (`Across`) or freely, and follows the settings for snapping. All that is run because of
  one drag is one step for Undo, and Esc takes it back (`ViewEdit::IsTakenBack`). It can only be dragged while the scene is edited.
  Where one lies on an arrow of the engine's own, it comes first.
- `IsHidden` tells whether an entity is hidden in the Outliner; a part leaves those out itself.
- Under Overlays each part can be switched off, and Icons, Handles and Outlines (G) switches off all of them.
- A part draws at most 500,000 lines and faces. One that asks for more is stopped like one that throws.
- Nothing of it is in the scene, in `Render.Screenshot` or in a game, and nothing is drawn while the viewport shows what the game's
  camera sees.
- **While it draws it can only read.** `ViewportView::Run` waits until the picture is finished; `EditorHost::Run` refuses everything
  but queries here, because the world that is being drawn must not change. The same holds for Details parts, and for whatever
  paints a thumbnail.
- A part that throws is left out until somebody clicks on it under Overlays, which also shows the message, or until the plugin is
  loaded anew. All others go on.

Not offered: clicks on lines and faces, the place in the scene under the pointer, handles that turn or scale, and menus.

## Details parts, thumbnails and icons

- `AddDetailsPart` puts rows below the fields of a `Component`, or below what can be set of an asset of one `AssetKind`. They are drawn
  with a `PanelView`, like a panel. `DetailsSubject` says what is selected: the entities, of which the main one is the last, or the
  asset. Component fields that the plugin describes have their rows already; this is for what cannot be a field, such as a picture or
  a button. The Lighting panel and searches in Details leave these rows out. The plugin that brings the component has to be this one or
  in its `Requires`.
- `AddThumbnail<T>` paints one from the loaded asset. Its longer side should be as long as `side` says; a picture that is more than four
  times as long is refused. It is made again when the asset changes, on the thread of the window, so it has to be quick. An error
  means that this asset has none: then it has its icon, as it has when its file is larger than 128 MB. The kinds that the engine draws
  itself are refused. If two plugins paint the same kind, the one that came first does.
- `AddIcon` gives an icon to a component or a kind of asset that a plugin brings, by its full name: `example.buoys/Buoy`. Entities with
  such a component have it in the Outliner. If a plugin names something of its own that does not exist, a warning is in the log, unless
  it has a provider, whose kinds of assets are only known later. Nothing is said about names of other plugins, which may be loaded
  later. If two plugins give an icon to the same thing, it has that of the one that came first.

## Life

```
found -> checked -> loaded -> registered -> started -> stopped -> taken out -> unloaded
```

| Step | What happens |
|---|---|
| found | Folders are searched: the project's `Plugins/`, those given to the program, the one beside it, the user's. Manifests are read; nothing is run |
| checked | Manifest, versions, requirements. A circle is an error that names its members |
| loaded | A copy of the module is opened, so that a compiler can replace the file meanwhile. Its stamp is compared, its `Plugin` made |
| registered | `Register` is called. If it fails halfway, all of it is taken out again: a plugin is there whole or not at all |
| started | `Start(host)`: may begin work on other threads, through `RunTask` only |
| *meanwhile* | `Update()` again and again, whether a game runs or not: before each picture of the program, or once a second at least when nothing is shown. For what has to be asked for its news. If it throws, it is not called again |
| stopped | `Stop()`. Tasks still running are asked to end and waited for, and named in the log if that takes longer than a second |
| taken out | Its commands, panels and all else in the window, systems, importers and providers go. Its components on entities become *kept* components (below) |
| unloaded | The object is destroyed, then the module closed. If somebody still holds one of its assets, the module stays in memory until that is let go: whatever a plugin gave out holds the module that made it |

The editor's module comes after the one for games and goes before it. A plugin is not loaded or taken out while a game is
played or while a plugin's own code is running; it happens right after.

## When it fails

- **It cannot be loaded**: the project opens without it. Its components are *kept*: shown as raw data with the plugin's name,
  and written back when saving, byte for byte the same. Opening a project without a plugin never loses work. The same holds for
  settings that cannot be read.
- **It throws**: every call into a plugin goes through one guard (`PluginGuard.h`) that catches exceptions and logs plugin,
  part and message. An edit is rolled back as a whole; a function that a script called stops that script; a system stops for
  that game, because nobody knows what it would do without the step that failed; a panel shows the message in its place until
  somebody presses **Try Again** there or the plugin is loaded anew; a file is an asset with a problem; a check or an upgrade
  that throws is data that cannot be read; a viewport part is left out, and rows in Details show the message in their place, both
  until somebody tries them again. `Plugin.List` shows the last message of each part.
- **It uses an entity that is gone**: an exception too, not a crash.
- **It crashes or hangs**: native code in the same process takes the editor with it, and only a second process would change
  that. While a plugin is loaded, a file says so (`PluginsBeingLoaded/`). One that ended the program is left out the next time,
  until `Plugin.Reload` asks for it.
- **In an exported game** a runtime module that cannot be loaded ends the game with a message before it begins.

## Tests

`tests/Editor/TestPlugins.cpp` with three plugins: one that adds one of everything, one that throws in each of its functions in
turn, one from "another compiler". Among them: loading and taking out in a loop, also under AddressSanitizer and with assets
still held; a scene saved without its plugin, compared byte for byte; the history across the coming and going of a plugin. A
fourth builds the example outside of the engine's build, as somebody else would.

`tests/Editor/TestPluginPanels.cpp` clicks through the panels of the first two in the window, and through others that it makes
itself, one for each kind of part. `tests/Editor/TestPluginWindow.cpp` does the same for pages, the viewport and Details;
what they look like is in `tests/Render/TestPluginWindow.cpp`, and the thumbnails are in `TestAssetPictures.cpp` there.
