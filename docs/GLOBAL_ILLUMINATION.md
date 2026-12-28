# Global illumination

Light that bounces: a red wall that reddens the floor before it, a room that is lit through its door. A `GlobalIllumination` on
an entity makes it, in a box around that entity. In the box a grid of probes measures the light that arrives from all around,
and everything that is drawn there mixes the probes next to it: walls, characters, glass, sprites and particles. Where no box
is, everything looks exactly as it did before there was any. `DECISIONS.md`, 250 to 261, says why it is made like this.

## Parts

| | Where | |
|---|---|---|
| `GlobalIllumination` | `Render/GlobalIllumination.h` | The component |
| `RayScene` | `Render/RayScene.h`, `Rays.hlsli`, `RayTypes.hlsli` | The scene as rays meet it. Knows nothing of light or probes; shadows and mirror images use it too (`RAYTRACING.md`) |
| `AddThings` | `Render/SceneRays.h` | Puts the meshes of a `RenderScene` into it |
| `TerrainRays`, `GroundCut` | `Render/TerrainRays.h`, `Terrain/GroundMesh.h` | The same for its terrains |
| `MaterialPictures` | `Render/MaterialPictures.h`, `NodePicture.hlsl` | What materials made of nodes look like, for rays |
| `ProbeGrid` | `Render/ProbeGrid.h` | Where the probes of a box stand |
| `ProbeLight` | `Render/ProbeLight.h`, `ProbeTrace.hlsl` | The probes of one world, and which of them have to do something |
| `Probes.hlsli` | `Render/Shaders` | Looks the light up between them. `Lighting.hlsli` includes it, and so do the rays |
| `BouncedLight` | `Render/BouncedLight.h` | All of it for the renderer |
| `BakedLight`, `LightBaker` | `Render/BakedLight.h`, `Render/LightBaker.h` | The file, and what fills it |
| `LightBaking` | `Editor/Light/LightBaking.h` | Bakes beside the work in the editor |

## With and without rays

| | Mode `Live` | Mode `Baked` |
|---|---|---|
| A card that traces rays | follows everything that happens | shows the file; without one it is `Live` |
| One that does not | shows the file; without one there is no such light | the same |

A card traces rays if it has ray queries and acceleration structures (`RayTracing` in what `GraphicsDevice` says of itself).
Both cards of the computer this was made on do. `ENGINE_RAYS=0` in the environment, or `GraphicsDeviceDesc::RayTracing`, make the
engine do without, which is how the tests try the other way.

## The probes

- One stands in the middle of each cell of the box. `Spacing` says how large the cells are at most. The grid turns with the
  entity, and so does the light in it, so a baked box can be moved, turned and copied.
- A probe that would stand in a wall moves out of it, by up to half a cell. One that finds no place is not used.
- **What it knows of light**: 7 x 7 directions, each with the light from that half of the world and how much of the sky is
  in it.
- **What it knows of places**: how deep each of 12 x 12 x 12 places around it, as far as the next probes, lies behind the first
  surface on the way. Whoever is looked up behind a wall gets nothing from it, not only little.
- A pixel mixes the eight probes around it by how near they are, how well they see the place, and whether they stand before its
  surface. Where none of them sees anything it is dark, because light from somewhere else would be worse.
- Several boxes may lie in each other. The one with the finest grid has the say, and at its sides it passes into the next one.
- At a wall a box may end at once, as nobody sees it. On open ground one would see its edge, because outside there is only the
  light of the sky. There `Fade` lets it pass into that gradually, so many metres inside of its four sides. That is only
  for what is drawn: what bounces inside knows nothing of it.

## What happens in a picture

| | Pass | |
|---|---|---|
| 1 | `RayScene` | Builds what is new in the scene for rays, and what has moved |
| 2 | `ProbeSight` | Probes near whatever moved find their place and look around again |
| 3 | `ProbeRays` | 64 rays from each probe. Where one hits, the lamps are asked with a further ray each, and the probes for what had bounced already. Then the average of the last eight rounds becomes what is looked up |

- A probe's rays are always the same 512, 64 in each round, 120 rounds a second. So a scene at rest does not flicker, and gives
  the same picture every time.
- A change is taken in after an eighth of a second; what bounces again and again follows within half a second, and in a closed
  room where all is white within three. Once nothing has changed for 384 rounds no ray is sent any more, and it costs nothing
  but the looking up.
- With very many probes a round takes several pictures (`s_ProbesInOnePicture`), and light follows more slowly.
- For a single picture (`RenderView::Seconds` is infinite, as for a file) the light is computed from nothing until it stands
  still, in as many pictures as that takes (`HasUnsettledLight`). Whoever draws again and again while somebody works on the scene
  gives `BounceSeconds`, as the viewport does.
- When a scene begins its light comes from nothing too. With up to 780 probes all of it is there in the first picture; with the
  most that are possible it is dark for about a tenth of a second.
- Light is kept with the size of its brightest colour beside it (`PackLight`) and looked up in numbers of 32 bits, so that there is
  room for a sun of 100,000 lux as well as for a night without a moon.
- Several views of one world share its probes. Only one of them takes them further.

## Terrain

Ground stops light and throws it back like anything else. What is drawn of it follows the eye (`RENDERER.md`), and with that the light
would change whenever somebody looks around. So for rays it has triangles of its own, which follow the boxes instead:

- `GroundCut` cuts it into pieces of whole blocks. In a live box and right beside it triangles are at most a quarter as wide
  as probes stand apart, or up to half where the box has few layers of them (`ProbeGrid::GroundWidth`); farther away they may
  be a sixteenth as wide as they are far. Of a ground of 4096 x 4096 cells that is some fifty pieces. There are never more
  than six million triangles: rather all are coarser. Only several boxes that are a kilometre long and very thin bring that
  about, and the places where light is looked up follow (`ProbeVolume::GroundWidth`).
- Where a fine piece meets a coarse one, its corners on that edge lie on the coarse one's straight sides, so no light gets
  through between them. A test compares the edges of all pieces, over some forty arrangements.
- A pixel of the ground looks its light up at the exact ground, or where the ground lies for rays in that box if that is
  higher. At the ground as it is drawn, ground far away would be black in places, and a ditch that is too narrow for the rays
  as well: it would lie below what the rays know.
- Ground stops the light of lamps from both sides, as it does in shadow maps. A lamp may lie right on it, but in a ditch that
  is too narrow for the rays it is below the ground for them, and nothing of its light bounces if it throws shadows.
- The heights have no say in how it is cut. Whoever digs or paints has only those pieces made anew where that was, and the
  probes near them look around again.
- At each corner of a triangle stands how much of each layer there is around it, and rays read the layers' colours and pictures
  as `Terrain.hlsl` draws them. Painting changes these numbers only, and no shape.
- Where a layer changes from one cell to the next, light far away has about the average, taken from some of the cells.

## With everything else

- **The sky** is seen by the probes, so in a box its light is not added again. What is mirrored of the sky is dimmed by how much
  of it the probes see. A white thing in a white world is still not seen, which is a test.
- **Ambient occlusion** goes on: it is for what is smaller than a cell.
- **Atmosphere**: when the sun moves the light follows.
- **Materials made of nodes** are drawn once, on a square of a metre at the time 0, into pictures of 64 x 64 for their colour,
  metalness and roughness, and glow. Rays read those. So what depends on the place in the world is right on average, and what moves
  with the clock bounces as at its beginning.
- **Characters, meshes whose vertices somebody sets, sprites and particles** receive this light and give none back. Glass lets rays through.
- **Unlit materials** do not glow for rays, because how bright they are depends on the exposure. They throw light back as if they
  were painted in their colour. What is to light a room has an `Emission`.
- **What has two sides**, and ground, stops the light of lamps from both, as in shadow maps; everything else only where its
  back faces them.
- What throws no shadows (`CastsShadows`) lets the light of lamps through and is hit by all other rays.

## Baking

`GlobalIllumination.Bake`, or "Bake" in the Lighting panel, traces 8,192 rays for each probe instead of 512, and keeps
their average in a `.bakedlight` file beside the scene. The editor goes on meanwhile; changing the
scene does not disturb it, because it works on a copy. When a material, a texture or a mesh changes, it begins again. It takes
a computer whose card traces rays. The file works on every other.

- The file holds what the probes hold, 2.1 kB for each before it is packed, and knows its grid: when `Size` or `Spacing` are
  changed that counts from the next time it is baked. `Fade` counts at once, from the sides of the box as it is set, or from
  those that it was baked with if they lie farther out.
- What gets the file is one step to undo, when the bake is done. It is an edit like any other: what was undone before cannot be
  redone after it. Baking into the same file again is no step, and what was in it is gone.
- A copy of a box shows the same file, until it is baked itself: then it gets one of its own.
- `GlobalIllumination.Read` says what is shown and how far a bake is, `.StopBaking` ends one or all. With `Waits` a bake answers when
  it is done, for whoever has no window.
- Terrain that is shaped while a bake goes on stays in it as it was when the bake began.

## Shapes of another kind

`RayScene::Add` takes any triangles that are on the card already (`RayShape`): positions of three floats, the attributes of
`MeshOnCard` (36 bytes), indices of 32 bits. The buffers have to be made with `isAccelStructBuildInput`. `TerrainRays` is an example,
with attributes and a kind of surface of its own (`RaySurfaceIsGround`). `Version` says when something else was written into the
same buffers. Other attributes with the same positions are the same shape, and only what it looks like has changed.
`Changes()` tells where anything has come, gone or moved, and `Version()` whether a ray may find something else than before.

## Limits

| | |
|---|---|
| Probes | 16,384 in a box, and they stand farther apart if it would take more; 32,768 in all boxes together |
| Boxes | 8 at once |
| Walls | Nothing leaks through one that is as thick as a fifth of `Spacing`. Thinner ones may let light through |
| Exactness | In a room of four metres with a probe each metre the light that bounced is 8 % off on average, with one each half metre 5 %, and in corners up to a third. Nearly always it is too bright, because probes stand before the walls and not on them. Two of these per cent are no fault of the probes: surfaces send back a little more of the light from all around than of that from a lamp, with probes as without |
| Narrow places | A cupboard in which no probe has room is dark |
| Lamps | 256, those that reach nearest to the boxes. Where a ray hits, the three that matter most are asked, and one of the others by chance |
| Shadows of lamps | sharp for the rays, whatever `ShadowSoftness` says. Between probes nobody sees that |
| Outside of all boxes | it is the light of the sky, as ever |
| Haze | has the light of the sky inside a box, too |
| Terrain | is as thin as paper: a cellar below it needs walls and a ceiling of its own, as thick as any other. Where a box has few probes, narrow ditches are rounded off, and a lamp in one gives no light that bounces |
| "Fit to Scene" | A box on an entity that cannot be moved, because there is more to it than the box, grows to both sides alike. Hills on the side where nothing stands may then reach out of its top, where one sees its edge. An entity of its own for the light has no such case |
| Memory of the card | A card that has no room left for what rays need of the shapes ends the program: NVRHI does not say so in time |

Mirror images of what is in the scene are for ray-traced reflections (`RAYTRACING.md`).

## Tests

`GlobalIllumination` in `RenderTests`:

- *A room with coloured walls* against a path tracer (`PathTracer.h`) that runs on the processor and shares nothing with the
  engine but the list of boxes and lamps. It may be 10 % off on average.
- *A room that glows* against the sum of all bounces, which can be worked out by hand.
- *A closed white room*, where light bounces eighty times, comes to rest only when all of it is there.
- *Sky and sun* through a window, against the same path tracer.
- *A character, glass, a sprite and a particle* in a room whose light can be worked out by hand: each sends back what a wall of its
  colour would, and nothing without the box.
- *Ground* in place of the floor and the box in that room, against the path tracer as well; with a picture on a layer, against a
  mesh with the same one; and followed within half a second when a game digs or paints.
- *Leaks*: a room without light beside a bright one, behind 20 cm, in twelve arrangements. Every pixel has to be exactly black.
- *A lamp that jumps* and *a door that opens* are followed within half a second.
- *The white furnace*, the same picture twice, baked against live, and all of it on a card that traces no rays.

`LightBaking` bakes within an editor session, `GlobalIlluminationCommands` in `UnitTests` has what goes without a card.
`ENGINE_ADAPTER=radeon` runs any of them on another card.

## Speed

A build for release:

```
cd build/windows/bin/Release
TestStarter RenderTests --test-case="*bounces takes at 1920*,*everything there is takes*" --no-skip
```

On 26 December 2026, 1920 x 1080 while the camera moves, on a GeForce RTX 5070, the middle one of three runs. Other programs used
the card, too. From run to run the whole picture differed by 1 % with one showcase and by up to 11 % with a hundred.

| Scene | Probes | Looking up, more for `Surfaces` | `RayScene` | `ProbeSight` | `ProbeRays` | The whole picture on the card | Without the box |
|---|---|---|---|---|---|---|---|
| Showcase, at rest | 720 | 0.34 ms | 0 | 0 | 0 | 1.63 ms | 1.24 ms |
| With a lamp that never rests | 720 | 0.35 ms | 0 | 0 | 0.08 ms | 1.72 ms | |
| And ten crates that never rest | 720 | 0.35 ms | 0.05 ms | 0.07 ms | 0.07 ms | 1.82 ms | |
| A hundred showcases with the same lamp and crates | 16,384 | 0.35 ms | 0.12 ms | 0.06 ms | 2.7 ms | 5.2 ms | 2.0 ms |
| The same, at rest | 16,384 | 0.5 ms | 0 | 0 | 0 | 2.6 ms | |

The processor needs up to 0.4 ms more for the largest of them, and nothing worth mentioning for the others.

On a terrain of 4096 x 4096 cells (`--test-case="*bounces off terrain*"`, the first of two runs, which differed by 1 % on the
card), a box of 24 x 8 x 24 metres with 4,608 probes:

| | `RayScene` | `ProbeSight` | `ProbeRays` | The whole picture on the card | The processor |
|---|---|---|---|---|---|
| Without the box | | | | 1.58 ms | 0.23 ms |
| At rest | 0 | 0 | 0 | 1.88 ms | 0.30 ms |
| Somebody digs in every picture, 4 m across | 0.63 ms | 0.32 ms | 0.34 ms | 3.2 ms | 2.0 ms, the digging included |
| 100 m across | 1.2 ms | 0.6 ms | 0.35 ms | 4.1 ms | 4.0 ms, the digging included |
| A box over all of it, 15,987 probes, at rest | 0 | 0 | 0 | 2.2 ms | 0.30 ms |

The first picture with the box, in which all of its ground is made and all of its light computed, takes a tenth of a second.

The feature project, played, has 850 probes in a box that always has something to do: 1.7 ms on the card for each picture,
0.16 ms of it for the three passes, and 2.4 ms together with the step of the game (99 of 100 within 3.3 ms). 60 pictures a
second leave 16.7 ms.

The Radeon inside the Ryzen 7 7800X3D is about forty times slower and too slow for this size with or without light that bounces:

| Scene | Without the box | In it, at rest | In it, with the lamp and the crates | Of that the three passes |
|---|---|---|---|---|
| Showcase | 53 ms | 64 ms | 70 ms | 5 ms |
| A hundred of them | 89 ms, with the lamp and the crates | 107 ms | 170 ms | 61 ms |
| The feature project, played | | | 62 ms | 3.7 ms |
