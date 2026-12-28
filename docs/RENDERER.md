# The renderer

`SceneRenderer` draws a world: `GatherScene` reads its components into a `RenderScene`, a list of plain values, and `Render`
turns that into a picture. It keeps nothing about entities, so one renderer draws the edited scene, a running game or
something a tool put together. What has to live from one picture to the next (exposure, sizes, timers) is in `ViewBuffers`,
one for each viewport.

## Steps

| | Step | Where | What it does |
|---|---|---|---|
| 1 | Assets | `RenderAssets` | Uploads meshes, materials and textures to the card when something first needs them, and again when their file changed. What cannot be loaded gets a magenta checkerboard and is reported once in the log |
| 2 | Sky maps | `SkyMaps`, `SkyMaps.hlsl` | Only when the sky has changed: a cube, six blurred ones for rough reflections, one for matte surfaces. An atmosphere makes its own cube, when its sun or moon have moved (`ATMOSPHERE.md`) |
| 2a | Light that bounces | `BouncedLight`, `Probe….hlsl` | Only with a `GlobalIllumination`: builds the scene for rays and measures the light around each probe (`GLOBAL_ILLUMINATION.md`). Step 7 looks it up |
| 3 | Skins | `Skin.hlsl` | Moves the vertices of all characters that the camera or a light sees, once for all later steps. `ANIMATION.md` says where the joints come from. Meshes with vertices set by plugins are handled the same way (below) |
| 3a | Terrain | `TerrainPainter`, `TerrainLevels` | Chooses which squares each view and each shadow sees, and uploads the blocks of the ground that are new (see below). Its squares are then part of steps 4, 5, 7 and 13 |
| 4 | Shadow maps | `Cascades`, `Depth.hlsl` | Four for the brightest sun that casts shadows, 2048 pixels a side; one for each spot light, six for each point light, 1024 pixels a side |
| 5 | Depth and normals | `Depth.hlsl` | Everything solid, so that step 7 colors each pixel once |
| 5a | Particles | `ParticlePainter`, `Particle….hlsl` | Moves them, now that there is a depth to collide with, sorts them, and writes those that are meshes as instances. Their depth is added to step 5, and their shadows make step 4 wait until here (`PARTICLES.md`) |
| 6 | Ambient occlusion | `Occlusion.hlsl` | GTAO in three planes with six steps, then a blur of 4 x 4 pixels that stops at edges |
| 6a | The scene for rays | `ViewRays`, `RayScene` | Only with `RenderView::Graphics` and a card that supports ray tracing: where everything is in this frame, with characters and particles that are meshes in their present shape (`RAYTRACING.md`) |
| 6b | Ray-traced shadows | `RayTracer`, `RayShadows.hlsl` | Only with them. The lights whose shadows are traced get no map in step 4, unless something is drawn that needs one |
| 7 | Surfaces | `Surface.hlsl`, `Lighting.hlsli` | All light at once. The view is cut into 16 x 9 x 24 cells (`LightGrid`), and a pixel evaluates only the lamps of its own cell. Then the haze of an atmosphere in front of it, which `AtmosphereMaps` has worked out for the camera just before, and `Fog` |
| 8 | Sky, transparent things | `Surface.hlsl`, `AtmosphereSky.hlsl` | Transparent parts from far to near, and among them what is flat: `FlatPainter` sorts sprites, squares of tiles, emitters of particles and transparent parts together (`2D.md`) |
| 8a | Ray-traced reflections | `RayTracer`, `RayMirrors.hlsl` | Only with them, after the sky and before anything transparent: the reflections of smooth surfaces that step 7 left out |
| 9 | Exposure | `Exposure.hlsl` | Only with `AutoExposure`: counts how many pixels are how bright, and adapts |
| 10 | Bloom | `Bloom.hlsl` | Smaller and smaller pictures, put together again from the smallest up |
| 11 | Finish | `Finish.hlsl` | Tone curve, then FXAA, then noise of half a step against banding |
| 12 | Interface | `InterfacePainter`, `InterfaceDrawing.hlsl` | What the game shows on the screen (`RenderView::Interface`), in one draw call over the finished picture and in the display's own colors (`INTERFACE.md`). `DrawInterfaces` draws several by themselves, for the editor's canvas |
| 13 | Overlay | `Overlay.hlsl` | Only for an editor (`RenderView::Overlay`): draws what is outlined into a mask, then the ground's grid, the line around it with a second color that runs around it (`OutlineClock`) and a glow (`GlowWidth`), faces (`RenderOverlay::Faces`) and any other lines (`Lines`: colliders, what a modeling tool shows) over the finished picture. Each has its own width and says how much of it is seen where something hides it (`Behind`) |

A material with a shader made of nodes (`SHADERS.md`) goes through the same steps with pipelines of its own. In step 7
`Graph.hlsl` takes the place of `Surface.hlsl`: both fill the `Surface` of `Surface.hlsli`, and everything after that is the
same code. In steps 4, 5 and 13 it does so only if the material is cut out.

Light is multiplied with the exposure as soon as it is computed (step 7), so that a sun of 100,000 lux fits into 16-bit
floats as well as a candle does.

## One part of the picture

`RenderView::Show` asks for something other than the finished picture. `Occlusion` and `Normals` are steps 5 to 7 with that one
property of each surface in place of its light (`ShownSurface.hlsli`).

`Wireframe` is the edges of all triangles on a plain dark ground. `Wireframe.hlsl` takes the place of steps 4 to 10: it needs to
know where the vertices are and nothing of the materials, so one pipeline draws every mesh, whichever way it faces, cut out
or transparent, and another one the outlines of sprites and of the tiles of maps. Nothing hides anything there, and as no depth
is written, nothing hides what the overlay shows either. The lines of the selection are white. Where triangles are narrow in
the picture, because they are fine or far away, their lines are weaker (`EdgeGaps` says how wide those of each part are): otherwise a
ball or a figure would be one bright patch. Each pixel has four samples, in a picture that is made when a view begins to show
lines and released when it shows something else. Particles are left out, and are afterward where they would have been.

## Terrain

`TERRAIN.md` says what a terrain is; here is how it is drawn. For drawing, the ground is never made into a mesh; for light
that bounces it is (`GLOBAL_ILLUMINATION.md`, "Terrain"), and `Rays.hlsli` mixes its layers as `Terrain.hlsl` does. The ground is on
the card as three textures: heights (32 bits, one for each corner), slopes and the shares of the four layers (one for each
cell, with mips). One square of 32 x 32 cells is all the geometry there is, a list of indices without a vertex buffer, and
`PlaceOnTerrain` (`Terrain.hlsli`) reads from the heights where its corners are.

- **Levels.** A square of level *l* has cells 2^*l* times as wide as the terrain's. `TerrainLevels` starts with one that has
  all of the terrain in it and divides each that is nearer than six times the width of its quarters (times `Terrain::Detail`,
  and farther out for a lens narrower than 50 degrees, which brings what is far away nearer). So
  the squares are about equally large in the picture, and there are about as many for a small terrain as for a large one: of 4096
  x 4096 cells some 300 are seen, of which each has 2,048 triangles.
- **No holes and no jumps.** Before the next level begins, each corner that it does not have moves onto one that it has. The
  processor chooses by `TerrainDistance` and the shader moves by it, so both have to get the same result: it is one function in a
  header that both include, and the shader gets the eye position that the processor used, also for shadows. The distance is counted
  in cells and never grows by more than one from a cell to the next, whatever the terrain's scale. That is what keeps two squares
  beside each other from being more than one level apart. A test goes along all edges of all squares for hundreds of eyes and
  looks for one that has no other beside it.
- **Without a perspective** all squares are of one level, whose cells are at least four pixels wide.
- **Light** comes from slopes and not from normals. The mean of slopes is the slope of the ground as a whole, which is what a
  mip should be, and they stay the same when the spacing or the scale change.
- **Layers** take the colors, pictures, bumps and numbers of a material, but not its `Mode`, `IsUnlit`, `Emission` or `Shader`. A
  shader made of nodes would be another pipeline for each mixture (`RenderAssets::GetPlainMaterial`). Their pictures begin at the
  ground's origin, so they stay where they are when it gets larger.
- **Changes.** A `Ground` shares all blocks that did not change with the one before it. The painter remembers the ground that
  is on the card and uploads only the blocks that differ: a stroke costs the same on a large terrain as on a small one.
  When the same entity gets an entirely different ground its textures are reused if the size is the same. Terrains with the
  same ground share it, and one that is only out of sight keeps its own. What no scene has had for 300 pictures is released.
  `RenderStatistics::TerrainBlocks` says how many blocks a picture uploaded, and `TerrainsLeftOut` for how many terrains the
  card had no memory. What no terrain of the scene uses any more is released then; one that is only out of sight keeps its memory.
- **Not there**: holes, a projection from the sides for cliffs, shadows of the sun beyond its `ShadowDistance`.

## Light

As in glTF: a sun in lux, lamps in candela, one unit is one meter. A white surface that a sun of 3.14 lux hits straight on is
exactly as bright as white on a screen, at an exposure of 0. Each step of `Exposure` doubles that. A test computes a few of
these by hand and compares.

- Surfaces: metallic-roughness with GGX. Light that bounces between microfacets more than once is not lost: a white surface
  in a white world disappears, whatever its roughness (the "white furnace", which is a test).
- `NormalStrength` multiplies the slopes of a normal texture, as in glTF: 3 makes them three times as steep, however steep they
  are already (`UnpackNormal`).
- A lamp fades to nothing at its `Range`. glTF lamps without one get the distance where 0.005 lux are left.
- Shadows are blurred by `ShadowSoftness` meters, everywhere the same, by 32 comparisons, up to 8 texels of the map. The
  cascades move in whole texels and keep their size when the camera turns, so that edges stand still. What stands between
  the sun and a cascade is drawn into it too. That needs `VK_EXT_depth_clip_enable` and `VK_EXT_depth_range_unrestricted`:
  on a card without them the log warns, and parts of these shadows are missing.
- The sky gives light from its image (`.hdr`, twice as wide as high) or from one color. The image's center is ahead, along -Z.
- An `Atmosphere` takes the place of that sky and of all suns.
- In the box of a `GlobalIllumination` probes take the place of the sky's light, and what bounces is in it too. Without one
  every number is computed exactly as before.

## Fog

A `Fog` is a color that hides what is far away: `Density` for each meter behind `StartDistance`, as dense everywhere up to `Height`
and thinner above it by `HeightFalloff`. How much of it lies before a point has an exact answer (`Fog.hlsli`), so it costs almost
nothing and has no noise. It is before solid and transparent things, sprites, particles, the sky (as far as `SkyAffect` says) and
what rays see in mirrors, and comes after the haze of an atmosphere. It has light of its own and is not lit by the scene: no lamp
shines into it, and probes and the pictures of a bake do not know it.

## Volumes

A `Volume` is a box in which the scene looks different: the `Fog`, `PostProcessing` and `DirectionalLight` on its entity, or on one
below it, count only while the camera is in the box, and there in place of those of the scene. `LookFrom` works out what
counts for a camera, for each view of its own.

- Around the box the values pass into those outside over `BlendDistance`. Fog without any other around it gets thinner; a sun turns
  into the other one, because only one of them can have shadows.
- Where boxes overlap they are applied one after the other by `Priority`, the highest last. Of the same priority the later one in
  the outliner wins.
- It is about the camera, not about what it looks at: a room that is seen through a door from outside has the light of outside.
- Light that bounces is worked out with the sun of the camera's place, a bake with that of the scene.

## A second layer

`Detail` puts another texture over the color of a material: moss on a wall, dirt along the edge of a road, fine grain on something
large. It is `Mix`, `Multiply`, `Multiply2x`, `Add`, `Subtract` or `SoftLight`, as in an image editor, and is computed in the
colors of a screen as there, not in amounts of light. How much of it there is at a place is the texture's own opacity times
`DetailStrength`, times the opacity of `DetailMask` and, with `DetailUsesVertexAlpha`, of the vertices, which then no longer make
anything transparent. The layer has a tiling of its own and can follow the second UVs. `Detail.hlsli` is the one place for it;
pictures, rays and the nodes of `ShaderGraphOf` use the same formulas. A terrain draws its layers without it.

## Limits

| | |
|---|---|
| Suns | 4, one of them with shadows |
| Shadow maps for lamps | 24, the nearest lamps first. The rest shine through walls, and `LampsWithoutTheirShadow` counts them |
| Textures at once | 16,384 |
| Transparent things | cast no shadows and get no ambient occlusion; they are sorted by their center, so two that pass through each other are drawn wrong |
| Shadows | are redrawn for each picture, also those of lamps that never move |
| Objects | the processor's time grows with their number, see below. Culling and drawing by the card are for the finish (milestone 12) |

Not there: decals, depth of field, motion blur, lamps that light fog. Objects of the scene are only reflected with
ray tracing, where these limits of shadow maps do not apply either (`RAYTRACING.md`).

## Tests

`RenderTests` draws without a window, with Vulkan's validation layers, and fails on a single message of theirs.

- *Worked out*: what can be computed is, and no picture is needed: the furnace, light units, exposure, the order of
  transparent things, where the edges of a cube are, that the same scene gives the same picture twice, that odd sizes and
  invalid numbers do no harm.
- *Looked at*: `tests/References`, compared pixel by pixel. They are from a GeForce RTX 5070. Cards filter textures seen at a
  flat angle differently, so on others pictures with textures may differ in 5 % of their pixels (`Stage::WithTextures`).

Characters, the atmosphere, light that bounces, rays, sprites, particles and terrain have their own (`ANIMATION.md`, `ATMOSPHERE.md`,
`GLOBAL_ILLUMINATION.md`, `RAYTRACING.md`, `2D.md`, `PARTICLES.md`, `TERRAIN.md`).

`tests/Assets/Showcase` has every feature of a glTF material and light once. `tools/MakeShowcase.py` makes it.

## Speed

A build for release, with nothing else running:

```
cd build/windows/bin/Release
TestStarter RenderTests --test-case="*1920*" --no-skip
```

It draws 1920 x 1080 while the camera moves. On 23 December 2026, on a GeForce RTX 5070 and a Ryzen 7 7800X3D:

| Scene | Parts in the picture | A picture | 99 of 100 within | Processor | Card |
|---|---|---|---|---|---|
| Showcase | 16 | 1.2 ms | 2.3 ms | | 1.2 ms |
| A hundred of them: 3.6 million triangles, 314 lamps, 24 of their shadow maps | 1,093 | 1.6 ms | 3.3 ms | 1.1 ms | 1.5 ms |
| With 20,000 boxes more | 11,393 | 7.7 ms | 11.8 ms | 7.6 ms | 2.3 ms |

60 pictures a second leave 16.7 ms for each. While other programs kept the processor busy, the last scene took 9 to 10 ms.
What light that bounces costs is in `GLOBAL_ILLUMINATION.md`, and what rays do in `RAYTRACING.md`.

Terrain with a sun, its shadows and four layers with textures and bumps, on 26 December 2026 (`--test-case="How long terrain takes"`):

| Cells | Squares, triangles | A picture | 99 of 100 within | Processor | Card | The first picture |
|---|---|---|---|---|---|---|
| 512 x 512 | 51, 0.4 million | 2.0 ms | 3.5 ms | 0.2 ms | 1.9 ms | 40 ms |
| 4096 x 4096 | 141, 0.8 million | 2.0 ms | 3.2 ms | 0.3 ms | 1.9 ms | 281 ms |

The first picture uploads the whole ground to the card. A stroke of 200 m makes one picture 1 to 4 ms longer.

The whole of the editor's window with a project of your own, 3840 x 2160, at rest and while somebody flies through it:

```
MEASURE_PROJECT=<folder of a copy> TestStarter RenderTests --test-case="How long the window takes*" --no-skip
```

If it uses plugins, `MEASURE_PLUGINS=<the folder they lie in>` goes with it.

On 24 December 2026, with a scene of 60 entities, clouds, shadows and three lamps, flying:

| Build | A picture | 99 of 100 within | Of that the interface | The most on the card |
|---|---|---|---|---|
| Release | 4.1 ms | 4.5 ms | 0.3 ms | Occlusion 2.2 ms, surfaces 0.5 ms |
| Debug | 7.9 ms | 8.3 ms | 2.5 ms | the same |

## How old a picture is

A picture that is drawn quickly is not yet a recent one. Pictures that are done before the screen needs them wait in a queue, and
whoever reads the mouse and only then finds the queue full shows where the mouse was. `Swapchain::WaitForScreen` comes first
instead: it waits until the screen shows the last picture, then the mouse is read, then the next picture is made. In a hidden
window what one sees was 84 ms old before that, five pictures at 60 a second, and is 16 to 18 ms old with it, with as
many pictures as before ("Whoever waits for the screen first…"). `ScreenPace` allows one or two pictures more where the
screen would otherwise show some twice, and tries again with fewer after a rest.

- It needs `VK_KHR_present_wait`. Without that it is as it was before.
- Of two windows that are drawn in turns only one may wait (`Swapchain::SetVerticalSync`): the editor and a game in a window of
  its own (`WINDOW.md`, "Playing").
- The numbers are from a hidden window, which the driver shows at a pace of its own. With a window on the desktop Windows may
  need one more picture. That has not been measured.

## Pictures between two steps of a game

A game moves in steps of 1/60 s, unless its project says otherwise, and few screens show their pictures exactly then: on one with
144 a second most objects would stand still for two pictures and jump in the third. `BetweenSteps` therefore remembers where
everything was after the last two steps that were drawn, and moves objects, sprites, terrain, lights and the boxes they bounce
in, particle sources, joints, vertices set by plugins and the camera to where they are in between. That makes a picture up to a step late, and smooth
on every screen. The simulation knows nothing of it.

- What is teleported is not shown in between. That is what goes more than a quarter of a meter in a step and more
  than four times as far as in the step before, or comes back farther than it went, as ground does that starts over again and
  again. A camera or an object that rotates by 90 degrees or more in a step counts as teleported too. Where fewer
  pictures are drawn than steps are taken, all this is counted over the steps between two of them. Another camera, another
  scene, and what has just been made are shown where they are from the start.
- Particles are moved to the moment that a picture shows, as their source is (`RenderParticles::Seconds`), and where they begin
  and how fast does not depend on how many pictures are drawn.
- What a game keeps on whole pixels (`Camera.PixelsPerMeter`) moves by whole ones.
- Pictures that are meant for comparison are exact: those of `Play.Step`, of `Render.Screenshot`, of a recording and of a paused
  game show the last step as it is.
- The game's interface is not smoothed: bars and numbers change with the steps.
- Where something is drawn between two steps, the editor's markers and the mouse still see it where the last step left it.

## Vertices set by plugins

Cloth, hair, a flag in the wind: joints cannot describe what is simulated for each vertex. A system, of a plugin for example, fills
`MeshRenderer::Shape` in a step, and the mesh is drawn like that until it is changed again.

```cpp
const std::shared_ptr<const Mesh> mesh = *step.Assets.Load<Mesh>(renderer.Mesh);
renderer.Shape.Positions = mesh->Positions; // As many, and in the same order.
for (vec3& position : renderer.Shape.Positions)
	position.z += 0.1f * std::sin(position.x * 9 + time);
```

- `Positions` are in the space of the mesh's own entity, even if the mesh is bound to joints and there is an Animator: the Shape
  replaces the joints. With an empty Shape, the mesh follows its joints again.
- There must be as many as the mesh has vertices once it is loaded. That can be more than it was created with: `Mesh::Complete` splits
  vertices at hard edges. For an edited mesh, it is the number that `ToMesh` creates.
- Without `Normals` or `Tangents`, the mesh keeps its own. They may have any length. Tangents are made perpendicular to the
  normals. UVs, colors, triangles and materials stay those of the mesh.
- If the lists have another length, or positions are not finite numbers, the mesh is drawn without the Shape. The log says so once for each entity and mesh.
- Shadows, outlines, rays and the mouse in the editor use the new positions. Physics does not. Like characters,
  such a mesh receives indirect light and does not reflect any (`GLOBAL_ILLUMINATION.md`).
- Between two steps, each vertex moves in a straight line from its last position, if the mesh is the same and has as many vertices. If
  their center jumps, so do they.
- The Shape is not saved, not shown in Details, and removed when the game stops.

`RenderThing::Shape` passes it on, `HasShape` checks whether it fits, and `ShapeMain` in `Skin.hlsl` writes the vertices to the same buffer
as those of characters, so that all later steps treat both the same way.

On 27 December 2026, on a GeForce RTX 5070 and a Ryzen 7 7800X3D, Release, 1920 x 1080, with every vertex set anew for every picture:

| | Processor | Card, `Skins` |
|---|---|---|
| 1 mesh of 16,384 vertices | 0.2 ms more | 0.02 ms |
| 4 meshes of 16,384 vertices | 0.9 ms more | 0.08 ms |

In a game, mixing the four between two steps takes 0.4 ms more. In Debug that is 20 ms.
`TestStarter RenderTests --test-case="*vertices somebody sets*" --no-skip` measures it.

## How to add

- **To a material**: a field in `Material` with its line in `Describe`, one in `MaterialData` (`SharedTypes.hlsli`, which C++
  and HLSL both read), `RenderAssets::AddMaterial`, and `GetSurface` in `Surface.hlsl`. If glTF has it:
  `GltfFile::ReadMaterial` and the showcase. For nodes: an input of the Output (`ShaderNodes.cpp`, `Writer::WriteOutput`) and
  what `ShaderGraphOf` makes of it.
- **A step**: a shader with a line `AddShader` in `engine/CMakeLists.txt`, a `ComputePass` or `ScreenPass`, and its place in
  `SceneRenderer::Render` between `Timer.Begin` and `Timer.End`, so that it shows up in the measurement.
- **Something with a place of its own**: a line in `BetweenSteps::Remember` and one in `Place`, otherwise it jumps while a game is
  running.
- **A kind of light**: a component, `GatherScene`, `LightFrom` in `Lighting.hlsli`, and `Cascades` if it casts shadows.

NVRHI's rules that are easy to miss: register numbers are used once in a whole pipeline, whatever their space; push constants
are set again after every `setGraphicsState`; the order of an input layout is the order of locations in the vertex shader.
