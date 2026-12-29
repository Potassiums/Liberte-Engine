# Modeling

Shapes that are made in the editor instead of being imported: rooms, stairs, walls, pipes, whole levels. The user does it in the
Modeling Mode, an agent through commands, with the same geometry behind both.

## Parts

| | Where | |
|---|---|---|
| `EditMesh`, `Spline` | `Engine/Modelling/EditMesh.h` | Triangles that know which face they are part of, and curves. In meters, in double precision |
| `EditableMesh`, `Splines` | `Engine/Modelling/ModellingComponents.h` | The components that hold them, in the scene itself |
| `Shared<T>` | `Engine/Core/Shared.h` | Something large that is never changed in place, so that copies of it cost nothing |
| Forms, outlines, paths | `Editor/Modelling/Forms.h` | Makes a mesh from dimensions or from what was drawn |
| Combining, tidying, checks | `Editor/Modelling/MeshTools.h` | Unites, cuts, measures; `WhatIsWrong` finds what is damaged |
| Cubes on a grid | `Editor/Modelling/CubeGrid.h`, `GridPlace.h` | What the CubeGrid tool calculates |
| Commands | `Editor/Commands/MeshCommands.cpp` | `Mesh.*` and `Spline.*` |
| The mode | `Editor/Window/Modelling` | `Modeller` holds the tool in use; each tool is a `ModelTool`; `ModellingPanel` shows them |

The geometry knows neither window nor scene, and the engine knows only how to show the result, so an exported game contains
none of the tools.

## What a mesh is

An entity with an `EditableMesh` and a `MeshRenderer` whose `Mesh` is empty shows it. Everything else works as with an imported
one: materials, shadows, picking, a `Collider` that is fitted to it or made of it (`PHYSICS.md`).

Each triangle has a `Group`, the face it is part of. Faces are what is painted, gets its texture mapped and has its borders
drawn. Triangles with the same `Smooth` number are shaded as one smooth surface; 0 is flat.

Points are kept in double precision, because shapes are cut out of each other again and again and have to stay closed. A mesh
that was closed stays closed. Where two bodies meet in a way that cannot be worked out, the command says so and changes nothing.

A step of the history keeps the mesh before and after, but both are shared with whoever else has them, so it costs only what is
new.

## Commands

| | |
|---|---|
| `Mesh.CreateShape` | A box, sphere, cylinder, capsule, cone, torus, arrow, rectangle, disc or stairs, by dimensions |
| `Mesh.Extrude`, `Mesh.ExtrudePath` | An outline with holes, extruded upward; a wall, road or ramp along a path |
| `Mesh.Revolve` | An outline revolved around an axis; with `Rise` it becomes a screw |
| `Mesh.FromSplines` | A plate, tubes or ribbons made from lines |
| `Mesh.EditCubes` | Blocks on a grid, added or removed. The quickest way to rooms, doorways and ramps |
| `Mesh.Combine` | Unites bodies, cuts them out, or keeps what they have in common |
| `Mesh.MapUv`, `Mesh.Paint` | The texture and the material of faces |
| `Mesh.Read`, `Mesh.Write` | Describes a mesh; writes a whole one, corner by corner |
| `Spline.Draw`, `Spline.FromMesh` | A line through points; the borders of faces as lines |

What is drawn on the ground has X to the right and Y ahead, which is -Z.

## The mode

Shift+5, or the menu left of Create in the toolbar; Shift+1 goes back. The panel at the left has the 18 tools, and below them the
settings of the one in use. What a tool makes is not part of the scene until it is accepted (Enter, or the button in the
viewport). Then it is one step of the history, and selected. Esc cancels what is in progress, then ends the tool.

- **Ctrl+Z** undoes the tool's own steps and those of the scene, the latest first. It also brings back a tool that was
  canceled, as soon as whatever was done after it is undone.
- **Another tool**, another mode and playing accept what is ready. Saving does not: the status bar then says that the shape is
  not in the file. Before another scene is opened, or the editor is closed, it asks.
- **The gizmo** moves and rotates what is being made, with both at once: arrows inside, rings around them.
- **Snapping** is that of the viewport. Tools that draw always snap to its grid, unless Ctrl is held.
- When what a tool works on is changed by somebody else, or by undoing, the tool is set aside, and comes back when that is as it
  was.

### CubeGrid

Cells of a grid are selected on whatever is there and pulled out or pushed in, as in Unreal.

| | |
|---|---|
| Click, drag, Shift+click | Select a cell, several, everything up to there |
| E, Q | Pull out, push in |
| Shift+E, Shift+Q | Move the selection without building |
| Ctrl+E, Ctrl+Q | Larger, smaller cells. The selection stays where it is |
| Ctrl+drag | Pull with the pointer |
| Z | Corner mode: only the selected corners move, for ramps and roofs. Z again applies it |
| T | Flip the selection to its other side |
| R | A gizmo for the grid itself |
| Ctrl+middle click | Put the grid onto that surface |

It continues a closed mesh that is selected; otherwise it starts a new one.

## How to add a tool

A `ToolId`, its text in `TextOf` (`ModelTool.cpp`), its icon, and a class: `SteppedTool<State>`, where `State` is all that can be
undone. `Work` reads the mouse and changes `m_Now`; `Show` says what is seen; `Finish` returns the result, and `Modeller`
runs the commands. The mesh itself belongs in `Editor/Modelling`, where it can be tested without a window.

## Tests

`UnitTests`, suites `Forms`, `Modelling` and `MeshCommands`: bodies of random dimensions, cubes, cuts and combinations, each checked
for being closed, for its volume and for how its texture lies. Suite `ModellingMode` clicks and types its way through every tool.
`RenderTests`, suites `Scenes` and `Interface`, compare pictures.

## Limits

- Imported meshes cannot be changed here. `Asset.MakeEditable` makes a `.glb` of one from outside the project, for programs such as
  Blender.
- Single points and edges of a finished mesh cannot be moved; only what the CubeGrid can choose.
- A mesh is stored in the scene's file. If two entities have the same one, it is stored twice.
- The CubeGrid works on 512 cells each way at once, and on closed bodies only.
