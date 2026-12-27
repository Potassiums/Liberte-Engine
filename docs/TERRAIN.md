# Terrain

Ground to stand on, as wide as a level: hills and valleys with four painted layers. This says what it consists of and where that is;
how it is drawn is in `RENDERER.md`, how it is solid in `PHYSICS.md`, what scripts can do with it in `LUA.md`, and the mode of the
viewport in which it is made in `WINDOW.md`.

## What there is

| | |
|---|---|
| `Ground` (`Engine/Terrain/Ground.h`) | The heights at the corners of up to 4096 x 4096 cells, and in each cell how much of each layer is painted there |
| `.terrain` (`GroundFile.h`) | One of them in a file: an asset |
| `Terrain` (`Terrain.h`) | The component: which ground, how many metres a cell is wide (`Spacing`), how fine it is drawn (`Detail`), and what the four layers look like and how well they hold what stands on them |
| `GroundBook` | The grounds of all assets that were asked for, as the editor has changed them. Nobody else loads one, but the small pictures of assets have a book of their own, which is given the same grounds |
| `PlacedGround` | A ground where it lies in the world: how high it is somewhere, which way is up there, where a ray meets it, what is painted there |
| `Brush.h`, `Generate.h` | What makes other grounds of one: the tools, and hills by noise |
| `Editor/Terrain` | `GroundKeeper` writes files, `HeightPicture` reads pictures of heights |

The entity stands at `Ground::Origin`, a corner of the ground, where the height is 0. In a new ground that is the one in the middle.
`Terrain.Resize` adds or cuts off cells at the sides, and the origin goes along: so the land stays where it is in every scene that shows
it, and one file says all of it. A cell is two triangles, cut from its corner at -X -Z to the one at +X +Z. What is drawn near the eye,
what is solid and what `PlaceAt` answers are the same triangles.

Layers are numbered from 1 to 4 wherever a person, a script or an agent sees a number, and from 0 in the code.

## A ground never changes

It is cut into blocks of 128 x 128 cells, which stay as they were made. Whoever changes a ground gets another one that shares all
blocks which did not change. A lot follows from that:

- **Undo** (`TerrainChanged`) keeps both grounds, and so only the blocks that a stroke touched. The history gives up its oldest steps when
  all of them together take too much memory.
- **Whoever makes something of a block** (its place on the graphics card, what is solid of it, its bytes in the file) holds the block
  that it was made of and compares pointers. It never keeps a bare address: a freed block's address is used again.
- **Different threads** may read a ground without asking.

A new flat terrain is one block, however large it is: all places share it.

The heights where blocks meet are in both. A change asks for them once for each, so what it answers may depend on nothing but the corner
and the height that is there.

## Changing one in the editor

A command asks `EditContext::ReadGround` for the ground, makes another one of it, and gives that to `SetGround`. `ReadGround` first takes over
what another program has saved in the meantime.

A brush changes the ground many times a second and a large file takes a tenth of a second or more to write, so the file is written when
nothing has changed for a second, and before anything that needs it: saving, exporting, moving files, opening another project,
quitting (`Session::SaveGrounds`). Only blocks that are new since the last time are packed again. A file that somebody else has changed in that
time wins, and the log says so. A dab of the brush tells that by the file's time and size alone; before it is written over, the file is
read, because in its first seconds its time might not tell.

What another program saves in the middle of a step does not become a part of it: undo takes back what was done to the new ground, and
says that it cannot take back what was done to the old one.

A change raises neither the asset's version nor the assets' revision, else every stroke would have everything that watches assets look at
all of them. `GroundBook` has the newest one.

## Light that bounces

In the box of a `GlobalIllumination` the ground stops light and throws it back in the colours of its layers, also while
somebody digs or paints (`GLOBAL_ILLUMINATION.md`). "Fit to Scene" takes the ground below the things that stand there and
beside each as far as it is high, and not all the kilometres of it, and lets the light fade there (`Fade`) so that nobody sees
where the box ends. A scene of nothing but terrain gets one box over all of it, with probes far apart: small boxes where one
is close to the ground look better.

## In a game

What a script digs is in `Terrain::Dug`, a ground of its own that comes before the asset's. It lasts until the scene is loaded anew and is not
saved. Physics and drawing notice by themselves that it is another one and take over the blocks that differ.

## The file

A mark (`TRRN`), a version, a hash, the origin, which block lies where, and then each different block once, packed by itself on a thread
of its own: heights as differences from what the ones beside them let expect, so that hills take about half the room and a flat terrain
next to none. What is read is to the last bit what was written. `UnpackGround`
believes nothing: sizes, numbers that are none, shares that are not 255 together, and blocks that do not fit to each other are
errors with a message.

## Limits

| | |
|---|---|
| Cells | 128 to 4096 to each side, in steps of 128 |
| Width | 32,768 m to each side, for physics |
| Heights | 10,000 m up and down |
| Layers | four, painted cell by cell |
| Not there | holes and overhangs (put a mesh there), more than four layers, layers that show each other's bumps where they meet, plants |

## How fast it is

4096 x 4096 cells, a build for release, on 26 December 2026, on a Ryzen 7 7800X3D: `TestStarter UnitTests --test-case="What brushes cost"
--no-skip`. How long it takes to draw is in `RENDERER.md`, and to stand on in `PHYSICS.md`.

| | 10 m | 100 m | 500 m |
|---|---|---|---|
| Raise, a step of a brush with this radius | 0.1 ms | 1.2 ms | 3.6 ms |
| Smooth | 0.5 ms | 2.1 ms | 9.5 ms |
| Noise | 0.2 ms | 5.2 ms | 17 ms |
| Paint | 0.04 ms | 1.4 ms | 4.7 ms |

Hills everywhere take 0.84 s, a layer wherever it is steep 0.19 s, and smoothing all of it 0.12 s.

## Tests

`Terrain`, `TerrainLevels`, `TerrainBrush`, `TerrainPhysics` and `TerrainScripts` in `tests/Unit`; `Grounds`, `TerrainCommands` and `TerrainMode` in
`tests/Editor`; `TerrainPictures` in `tests/Render`. How light bounces off it: `GroundMesh` in `tests/Unit` and `GlobalIllumination` in
`tests/Render`.
