# Shaders made of nodes

The look of a material comes from its own values, or from a **shader** that somebody has put together from nodes, as in Blender or
Godot. The shader is an asset of its own, a file `.shader`; `Material.Shader` names it. A material without one is drawn
exactly as before, by the engine's own shader.

## From the nodes to the picture

| | Where | What it does |
|---|---|---|
| `ShaderGraph` | `Engine/ShaderGraph` | The nodes and wires: the asset. Checks that they make sense |
| `ShaderNodes` | the same | What kinds of nodes there are, with their inputs, outputs and choices |
| `ShaderWriter` | the same | Writes one function of it: `void FillSurface(ShaderPoint at, inout Surface surface)`. What does not lead to the Output is left out. It also says which line belongs to which node |
| `ShaderCompiler` | `Editor/ShaderGraph` | Compiles that with the engine's own files around it to SPIR-V, with the DXC that builds the engine: `dxcompiler.dll`, 22 MB, lies beside the editor |
| `ShaderMaker` | the same | Does so in the background, for all shaders of the project, and keeps the results |
| `CompiledShader` | `Engine/ShaderGraph` | The result as a file: `.Shaders/<id>.spirv` in the project |
| `GraphShaders` | `Engine/Render` | Uploads shaders and their values to the card |
| `Surface.hlsli`, `Graph.hlsli`, `Graph.hlsl` | `Render/Shaders` | The surface that is filled, what the nodes are made with, and the entries for each pass |
| `GraphDecal.hlsl` | the same | The entry for decals whose material is made of nodes (`RENDERER.md`, "Decals") |
| `NodePicture.hlsl` | the same | What nodes make of a square: the pictures under them, and what a material looks like for rays (`GLOBAL_ILLUMINATION.md`) |

**Numbers, colors and textures are not compiled in.** They lie in a buffer (`g_ShaderValues`), and `Instance.FirstValue`
says where those of a shader begin. So a number that is dragged shows at once; only changed nodes, wires, choices and code are
compiled.

**One shader for many materials.** Material Values gives the nodes the colors and numbers of the material that is drawn, and with
its `Source` an Image Texture or a Normal Map shows that material's own texture instead of one that is chosen in the node. So
all water of a game can be one shader. A texture of a material that no node reads is not loaded.

**A shader from a plugin** (`AssetProvider`) is compiled by the editor like one of the project, and an exported game takes the
result along.

**A game has no compiler.** It takes the file in `.Shaders`, which the editor writes for every shader of the project, used or
not. In the file is a key made of the written HLSL and of the engine's own shader files. If it no longer matches, the
file is stale and the editor makes it again. The folder can be deleted, and need not be kept under version control, unless
somebody wants to play the project without having opened it in the editor. `editor --compile-shaders <folder>` writes the files
of a whole project without opening it, and lists the errors if one cannot be compiled. The build does this for the starters
beside the editor, so that nothing has to be compiled in a new project. If you only build the target `editor`, build
`starter_shaders` as well.

**While a shader is made**, or when it cannot be, the last one that worked is drawn, with the numbers it had. If there was
none: the material's own values while it is made, magenta squares and one message in the log when it failed.

**The surface** (`Surface.hlsli`: color, opacity, normal, metalness, roughness, occlusion, emission) is the same
that the engine's own shader fills. A plugin's material kinds (`PLUGIN.md`) will fill it as well.

Shaders with a clock (Time, Scroll) get the seconds of the game, counted by its steps. While a scene is edited the viewport's
clock runs as long as something in it moves. `Render.Screenshot` shows them at 0, or at its `Seconds`.

## The page

"Shader Editor" at the left end of the status bar, or Shift+F3. It shows the material of the selection, or the material or
shader that was clicked last in the Content Browser; the pin keeps it. A material without a shader is shown as nodes that look
like it, and with nothing to show the page has a `Material Output` and waits for nodes. Both are drafts: the first change makes
the files, in the same undo step, and a drag does so when it is released. These are the `.shader` beside its material, a copy of
the material for the entity if it came out of a model's file, or `Materials/New Material` for the empty page. Moving nodes around
does not count as a change.

| | |
|---|---|
| Add a node | Shift+A or a right click on the empty canvas; type to search. A wire that is released there offers what fits. A texture can be dragged in |
| Select | Click, Shift or Ctrl for more, drag a box, A for all, Alt+A for none |
| Move | Drag, or G. A node without wires that is dropped on a wire is inserted into it. Esc cancels |
| Copy | Shift+D duplicates, Ctrl+C and Ctrl+V go through the clipboard as text, also to another shader |
| Wires | Drag from a socket. Drag one off its input to move or remove it. Ctrl and the right button cut |
| Remove | X or Delete; Ctrl+X joins the wires on both sides |
| Others | M mutes, H collapses, F2 or a double click on the title renames, the eye shows what comes out of a node |
| Look around | Wheel zooms, the middle or right button pans, Home shows all, F the selection |

Beside the canvas is the material on a ball, a cube, a plane or the entity's own mesh, imported or modeled, which can be
rotated, and below it the values that are meant to be set: those of the material itself that its nodes read through Material
Values, and those of the nodes Value, Color, Vector and of textures. The button `</>` shows the HLSL, with the lines of the
selected node marked. An error is shown at the node it comes from, at its lines, and at the bottom of the canvas; a click there
goes to the node.

All of it is in `Editor/Window/ShaderEditor`. `ShaderDesk` holds a copy of the nodes that the mouse changes; `Commit` finds
the difference and applies it through the commands below, each gesture as one undo step. `ShaderPictures` draws the
preview and the pictures of nodes, only when there is something new to see. It has a renderer of its own, because the light
of a sky is worked out once for each renderer. What a canvas with nodes does by itself is `NodeCanvas`, which the Animation
Graph has as well (`WINDOW.md`).

## The grid

**Grid Texture** draws a grid by calculation: lines around each square, and thin lines that subdivide it. All its sizes are in
meters. It covers the play area that a new project can start with, by one shader, `Materials/Grid.shader`, that all of its
materials share: each has its own color and roughness, which the shader reads through Material Values.

- **Where the lines are.** Without a wire to `Vector`, they are on all sides of an object at once. On each side, one direction is
  level and the other goes up the slope, starting at the height 0. So squares are squares on walls, ramps and rotated objects, and start at
  the foot of a ramp. No UVs are needed, and scaling an object gives it more squares, not larger ones. Lines continue around the
  edges of a block. Where walls meet at another angle, only the lines at the same height do; horizontally, each wall has
  its own. Parents with an uneven scale do not change the squares, although they skew the object.
- **Round objects** have no such sides, so the position is projected along the nearest axis there. Squares get up to 1.4 times as
  long where the surface leans away. Lines continue without a break on an upright column and on a sphere that is not stretched; on
  other objects there may be a break where the nearest axis changes. A bend with a radius of more than a kilometer counts as
  flat.
- **Space: Object** (`"Follows": "Thing"` in a file) starts at the object's own origin and follows its axes: a moving object takes
  its lines with it, and a rotated block keeps them along its edges. **World** starts at the origin of the world: blocks beside each
  other share their lines wherever they are, and the lines stay in place while an object moves through them.
- A wire to `Vector` places the grid differently, for example along UVs (these have to be in meters then, if `Size` should be).
- **The width of a line on the screen.** Each pixel gets the share of it that is covered by lines, calculated exactly for the area
  that the pixel covers on the surface, not looked up at one point. So a line that is thinner than a pixel becomes fainter
  instead of broken. Where a square is less than five pixels wide, its lines start to fade into their average color, and
  at two pixels only that is left. This happens separately for both directions and for thick and thin lines: when looking along the lines at
  a flat angle, those across the view disappear long before those along it. Otherwise the pattern of the lines would interfere
  with that of the pixels (moiré). A wire to `Size` should have the same value for the whole object: a size that varies across
  the surface is not included in that calculation.
- **What rays see** is an image of one square meter (`GLOBAL_ILLUMINATION.md`), which is placed along the mesh's UVs. These do not
  tell where a grid on all sides has its lines, so rays see its average color. With a wire to `Vector` they see the lines, if a
  whole number of squares fits into a meter.

## Commands

`Shader.Kinds` lists the nodes. `Shader.Create` makes a shader, also `From` a material; `Asset.Set` assigns it to one.
`Shader.Add`, `Set`, `Remove`, `Connect`, `Disconnect` and `Arrange` change it and can be undone. `Shader.Read` waits for the
compiler and tells what is wrong at which node; `Render.Screenshot` waits as well.

## How to add a node

A `ShaderNodeKind`, before `Count`, its name in `Describe`, and one `add` in `ShaderNodes.cpp` with its sockets, choices and
notes. A function in `Graph.hlsli`. `ShaderWriter` has a `case` for each. The menus, the commands and the look follow. The
test "Every node compiles" in `TestShaderMaker.cpp` covers it by itself, with each of its choices.

## Speed

On 23 December 2026, on a Ryzen 7 7800X3D and a GeForce RTX 5070. The compiler, from the change to the drawn shader, its four
passes in parallel: 0.2 s for 17 nodes with 5 noises among them, 2 s for 180 nodes with 60 noises. It inlines every
function, so what matters is how much HLSL a node brings. For that reason the noises are written as loops,
which costs the card about a tenth more. Before that, and with one pass after the other, it was 1.3 s and 23 s.

The card, for a floor that fills 1920 x 1080 (`TestStarter RenderTests --test-case="How long nodes*" --no-skip`), all of its
light in it:

| | Surfaces |
|---|---|
| Without nodes | 0.07 ms |
| Voronoi Texture | 0.09 ms |
| Noise Texture, Detail 5 | 0.34 ms |
| The same in colors: three of them | 0.86 ms |
| Grid Texture | 0.12 ms |

The grid was measured on 27 December 2026, when the floor without nodes took 0.09 ms. The play area takes as long with it as it
did with an image of the lines: 1.2 ms for all of the card's work, 0.23 ms of it for surfaces.

Materials without a shader cost what they did: they are drawn by the same code as before.

## Tests

`UnitTests`: `ShaderGraph` (what fits together, the HLSL, the kept files), `ShaderMaker` (every node through the compiler,
errors at their nodes), `ShaderCommands`, `ShaderEditor` (the page by mouse and keys). `RenderTests`: `Shaders`, where nodes
made from the materials of the showcase give the picture of the materials themselves, `ShaderChanges`, `Grid` (how wide its
lines are near and far, compared with numbers calculated by hand), and four pictures of the page in `Workspaces`. `ExportedGame`
makes a play area, draws it before anything could be compiled, and exports it.

## Limits

- The Output has what the engine's materials have: no clear coat, no light through skin or leaves, no sheen, no moving of vertices.
- Depth, shadows and outlines run through the nodes only for materials that are cut out.
- Colors painted on a mesh, and those of particles that are meshes, are used only through the Vertex Color node, which **Use
  Nodes** does not add.
- No groups of nodes, no frames or notes, no pictures of nodes on the real surface: they are drawn on a flat square, a meter
  wide.
- Sprites and tile maps have no materials, so no shaders either.
- A shader deleted in the Content Browser leaves its file in `.Shaders`.
- Plugins cannot bring nodes of their own yet (`PLUGIN.md`).
- On Linux the compiler is loaded from `libdxcompiler.so`. **That is written, but not compiled or run.**
