# Liberté Engine

A small game engine with an editor, for 3D and 2D, on Windows, Linux and macOS.

It is at an early stage: [docs/STATUS.md](docs/STATUS.md) says what works.

## Build

You need git, [CMake](https://cmake.org) 3.28 or newer and a C++20 compiler. The first configure downloads the libraries
(about 90 MB) into `.deps/`; after that no network is needed.

**Windows 10/11**: tested with MSVC 14.51 and Visual Studio 2026. In the Visual Studio Installer, choose "Desktop development
with C++".

```
cmake --preset windows
cmake --build --preset windows-debug
ctest --preset windows-debug
```

**Ubuntu 24.04**

```
sudo apt install build-essential ninja-build xorg-dev libwayland-dev wayland-protocols libxkbcommon-dev \
    libvulkan1 mesa-vulkan-drivers vulkan-validationlayers
cmake --preset linux
cmake --build --preset linux-debug
ctest --preset linux-debug
```

**macOS 26 on Apple silicon**: not tested yet. It needs Ninja, and `dxc` and KosmicKrisp from the Vulkan SDK.

```
cmake --preset macos
cmake --build --preset macos-debug
ctest --preset macos-debug
```

For the optimized build, write `release` instead of `debug`. The programs are in `build/<preset>/bin/`.

## Use it

Start `build/windows/bin/Debug/editor.exe`, or the faster one in `Release` if you built that. It shows your recent projects
and can create a new one, as an empty 2D scene or as a 3D play area to walk around in. F1 shows all keyboard shortcuts. In the
viewport, hold the right mouse button to look around, and fly with W A S D. Your preferences are kept in `Editor.json` in
`%LOCALAPPDATA%/liberte-engine`.

**File > Export Game...** makes a folder with a game that runs without the editor. Export from a `Release` build if others are
to play it.

## Use it from an agent or a program

Other programs can make the editor do everything it can do, with or without its window. Started with `--mcp`, it is an MCP
server. For Claude Code, put this into a file `.mcp.json` in the folder you work in; other MCP clients take the
same command and arguments:

```json
{
  "mcpServers": {
    "liberte-engine": {
      "command": "<this folder>/build/windows/bin/Debug/editor.exe",
      "args": ["--mcp"]
    }
  }
}
```

Then ask, for example: "Make a project in C:/Games/Hall, import this glTF model, light it with a sun and show me a picture of
it."

`"--project", "<folder>"` opens a project at once, `"--plugins", "<folder>"` looks for plugins in that folder. `"--attach"` uses
an editor that is already running, so that you see in its window what the agent does. An editor without a window makes no
sound, unless `"--sound"` allows it.

Without MCP, `editor --headless` prints one line with its address and the token of this run, and answers JSON-RPC 2.0:

```
curl http://127.0.0.1:<port>/rpc -H "Authorization: Bearer <token>" \
    -d '{"jsonrpc": "2.0", "id": 1, "method": "Entity.Create", "params": {"Name": "Tree"}}'
```

`Editor.Commands` lists all commands with their arguments. The editor answers only programs on this computer that know the
token. `Editor.Quit` closes it.

`editor --compile-shaders <folder>` compiles the shaders of a project, lists their errors, and exits.

## Tests

- `ctest --preset windows-debug -LE gpu` leaves out the tests that need a graphics card.
- The rendering tests use Vulkan's validation layers if they are found. Without the Vulkan SDK, build them once
  with `cmake -P tools/BuildValidationLayers.cmake` (a few minutes, into `.deps/`, nothing is installed) and configure again.
- `ENGINE_ADAPTER=nvidia` picks a graphics card by part of its name.
- `TestStarter RenderTests --test-case="*1920*" --no-skip` in `build/windows/bin/Release` measures the renderer.
- A rendering test that fails leaves its picture and the differences in `tests/Output/`.

## More

- [docs/SPEC.md](docs/SPEC.md): what is to be built
- [docs/STATUS.md](docs/STATUS.md): what works and what is missing
- [docs/DECISIONS.md](docs/DECISIONS.md): why it is built the way it is
- [docs/RENDERER.md](docs/RENDERER.md): how it draws, what its limits are and how fast it is
- [docs/ATMOSPHERE.md](docs/ATMOSPHERE.md): sun, moon and sky
- [docs/GLOBAL_ILLUMINATION.md](docs/GLOBAL_ILLUMINATION.md): light that bounces
- [docs/RAYTRACING.md](docs/RAYTRACING.md): ray-traced soft shadows and reflections
- [docs/ANIMATION.md](docs/ANIMATION.md): how characters move
- [docs/LUA.md](docs/LUA.md): how scripts control a game, and [docs/LUA_API.md](docs/LUA_API.md): what they can call
- [docs/PREFABS.md](docs/PREFABS.md): objects that are built once and placed many times
- [docs/PHYSICS.md](docs/PHYSICS.md): colliders, moving bodies and joints
- [docs/RAGDOLLS.md](docs/RAGDOLLS.md): characters that fall as physical bodies
- [docs/PARTICLES.md](docs/PARTICLES.md): fire, smoke and sparks
- [docs/AUDIO.md](docs/AUDIO.md): sounds and music
- [docs/2D.md](docs/2D.md): 2D games
- [docs/INTERFACE.md](docs/INTERFACE.md): menus, health bars and text in a game
- [docs/TERRAIN.md](docs/TERRAIN.md): landscapes that can be shaped and painted
- [docs/SHADERS.md](docs/SHADERS.md): materials made of nodes
- [docs/INPUT.md](docs/INPUT.md): keys, mouse and gamepads
- [docs/EXPORT.md](docs/EXPORT.md): how a game becomes a program of its own
- [docs/WINDOW.md](docs/WINDOW.md): the editor's window
- [docs/MODELLING.md](docs/MODELLING.md): making shapes in the editor
- [docs/NETWORKING.md](docs/NETWORKING.md): multiplayer games, and Steam
- [docs/PLUGIN.md](docs/PLUGIN.md): how plugins work
- [AGENTS.md](AGENTS.md): rules for working on the code
- [THIRD_PARTY.md](THIRD_PARTY.md): libraries and their licenses

## License

The engine is under the [MIT license](LICENSE): use it, change it, and make and sell games with it. Every exported game contains the
text of the license in its `Licenses.txt`, and that is all it asks for.

The license does not cover the logo and the artwork in `editor/Resources/Start`
([whose they are](editor/Resources/README.md)), nor the libraries, fonts and pictures by others, which have their own
([THIRD_PARTY.md](THIRD_PARTY.md)).
