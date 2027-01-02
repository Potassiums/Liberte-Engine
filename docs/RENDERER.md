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
| 6c | Decals | `DecalPainter`, `Decal.hlsl` | Only with a visible `Decal`: writes what they change in the color, bumps, roughness and glow of solid surfaces into four textures, which step 7 mixes in (see below) |
| 7 | Surfaces | `Surface.hlsl`, `Lighting.hlsli` | All light at once. The view is cut into 16 x 9 x 24 cells (`LightGrid`), and a pixel evaluates only the lamps of its own cell. Then the haze of an atmosphere in front of it, which `AtmosphereMaps` has worked out for the camera just before, and `Fog` |
| 8 | Sky, transparent things | `Surface.hlsl`, `AtmosphereSky.hlsl` | Transparent parts from far to near, and among them what is flat: `FlatPainter` sorts sprites, squares of tiles, emitters of particles and transparent parts together (`2D.md`) |
| 8a | Ray-traced reflections | `RayTracer`, `RayMirrors.hlsl` | Only with them, after the sky and before anything transparent: the reflections of smooth surfaces that step 7 left out |
| 8b | Thick clouds | `CloudPainter`, `CloudView.hlsl` | Only with a `Cloud` in view, or with an `Atmosphere` whose `CloudCover` or `MidCloudCover` is above 0 and a camera with perspective: follows a ray for each group of 2 x 2 pixels, or 4 x 4 with the low `CloudQuality`, and lays the result over the picture. What is transparent comes later and looks up how much the clouds before it leave of it (`BehindClouds` in `Lighting.hlsli`; `ATMOSPHERE.md`) |
| 8c | Light shafts | `LightShafts` | Only with a light or an `Atmosphere` whose `LightShafts` is above 0 and a camera with perspective: follows a ray through the air for each group of 2 x 2 pixels and adds what the light does there (see below) |
| 8d | Depth of field | `DepthOfField` | Only with a camera whose `DepthOfField` is above 0: blurs what is nearer or farther than its `FocusDistance` (see below) |
| 8e | Motion blur | `MotionBlur`, `Motion.hlsl` | Only with a camera whose `MotionBlur` is above 0 and while the game is running: draws how far moving objects have moved, and blurs along their paths (see below) |
| 9 | Exposure | `Exposure.hlsl` | Only with `AutoExposure`: counts how many pixels are how bright, and adapts. The light of `Fog` is taken out first, so that brighter fog does not make the scene darker. Only where there is hardly anything but fog does it count itself |
| 10 | Bloom | `Bloom.hlsl` | Smaller and smaller pictures, put together again from the smallest up |
| 11 | Finish | `Finish.hlsl` | `Saturation`, `Contrast`, `Shadows` and `Highlights`, which all leave middle grey as it is, then the tone curve, then FXAA, then noise of half a step against banding |
| 12 | Interface | `InterfacePainter`, `InterfaceDrawing.hlsl` | What the game shows on the screen (`RenderView::Interface`), in one draw call over the finished picture and in the display's own colors (`INTERFACE.md`). `DrawInterfaces` draws several by themselves, for the editor's canvas |
| 13 | Overlay | `Overlay.hlsl` | Only for an editor (`RenderView::Overlay`): draws what is outlined into a mask, then the ground's grid, the line around it with a second color that runs around it (`OutlineClock`) and a glow (`GlowWidth`), faces (`RenderOverlay::Faces`) and any other lines (`Lines`: colliders, what a modeling tool shows) over the finished picture. Each has its own width and says how much of it is seen where something hides it (`Behind`). Thick clouds hide the grid, and everything else is seen through them |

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

## Light shafts

`LightShafts` on a `DirectionalLight`, `PointLight`, `SpotLight` or `Atmosphere` says how clearly its light is seen in the air. 0, the standard, costs
nothing. At 1 the air scatters 0.8 % of the light in each meter, which is a misty morning. In a room, where a beam is only a few meters deep,
it takes 5 to 10 to see it well. The air scatters more light forward than to the side, so shafts are brightest when one looks toward the light.

`LightShafts.hlsl` has three steps. All of them work without anything from earlier pictures, so a screenshot is right at once.

1. **See.** One ray for 2 x 2 pixels, up to the farthest of the four. A sun is asked for 32 times along the ray, closer together near the
   camera, up to its `ShadowDistance`; the last 40 % of that fade out. Lamps are asked for 16 times, only within their range and their
   cone, in steps that each span the same angle as seen from the lamp (Kulla and Fajardo 2012), so that the air close to a lamp does not
   flicker. Each question is one comparison with the shadow map. Every ray of a group of 4 x 4 begins with another part of a step.
2. **Blur.** The average of just such a group, as far as its rays go about as far.
3. **Lay.** Added to the picture between the four nearest rays, again of those that go about as far.

With thick clouds an atmosphere's shafts do one thing more: the haze loses the light that the clouds hold back, so beams stand between
them (`ATMOSPHERE.md`). Shafts behind a cloud are hidden by it. Whether a cloud that was placed by hand takes the sun away is asked at each
step, for the clouds of the sky once for the whole ray.

Limits:

| | |
|---|---|
| The air only adds light | It does not dim what is behind it. That is what the haze of an atmosphere is for |
| 32 lights | have shafts at once, the suns and then the nearest lamps |
| Shadows | are those of the shadow maps, also with ray-traced shadows: lights with shafts then get maps in step 4 as well |
| Lamps that got no shadow map | shine through walls in the air as they do on surfaces |
| Transparent things and particles | are drawn afterward, without the shafts in front of them. Reflections and light that bounces have none |
| Orthographic cameras | have none |

At 1920 x 1080 on a GeForce RTX 5070 (`--test-case="How long light shafts take*"`): 0.26 ms for the sun, 0.22 ms for eight lamps with
shadows, 0.32 ms more for the shadows of thick clouds in the haze. On the graphics of a Ryzen processor 15 to 32 ms each.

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

## Decals

A `Decal` projects a material onto the solid surfaces in its box: posters, dirt, blood, puddles, road markings. It projects along its
own -Z, so one that was just made with Create points down, and one that is dragged onto a wall has to be rotated toward it.

- **Before the light.** Step 6c draws the boxes from the inside, once the depth is known. Every pixel computes where in the box its
  surface is and reads the material there. The results are color, normal, metallic with roughness and occlusion,
  and emission: 20 bytes for each pixel, 41 MB at 1920 x 1080, and only while a scene has decals. Step 7 mixes them into the
  surface and then lights it as usual. So shadows, bounced light, lamps and ray-traced reflections affect a decal like the surface it is on.
- **The material.** All of it is used, including a shader made of nodes. The alpha of the color is the shape of the decal, whatever the
  `Mode`; Cutout cuts at its `AlphaCutoff`, and `Opacity` weakens everything. Bumps replace those of the surface only if the material has
  some, so paint keeps the bumps of the wall. Without a material a decal is a gray square, so that it is visible while one is chosen.
- **Which one is on top**: the higher `SortOrder`, then the later one in the Outliner.
- **Corners.** Surfaces that are tilted away from the decal by more than `MaxAngle` stay free, with a soft edge over the last 15 degrees.
  At 180 it covers all sides.
- **What receives decals**: meshes, characters and terrain. `ReceivesDecals` of a `MeshRenderer` turns them off: a character that walks through a puddle of paint would otherwise wear it. A decal that is a child of a moving entity moves along with it.
- **What does not**: transparent materials, sprites, tile maps, and particles. Rays do not see decals: they are missing in reflections of
  the scene, and no light bounces off their color.

## Depth of field

A `Camera` in perspective is sharp at its `FocusDistance`, over a depth of `FocusRange`, and `DepthOfField` says how much the rest is
blurred: at 1 a point that is very far away becomes a disc with a radius of 4 % of the frame's height. It is off by default, and always in
the editor's own camera. A selected camera shows its sharp plane as a frame.

- **How.** After everything that is lit, and before exposure and bloom, so that a small bright lamp becomes a bright disc. At half
  the resolution, 49 samples in a circle around each pixel: once behind what is sharp, where nothing sharp may leak in,
  and once in front of it, where the blur extends past the edges of the object itself. The result is laid over the image, whose
  sharp pixels stay as they were, bit for bit.
- **The disc of something nearer** grows as fast as in a lens, up to a maximum size.
- **What has no depth** is blurred like what is behind it: glass, sprites, particles that are images. A game's interface is never blurred.
- The focus is interpolated between two steps like the camera itself, so a focus that a script moves changes smoothly.

## Motion blur

`Camera.MotionBlur` is the exposure time as a fraction of 1/30 s: movies use about 0.6. It does not depend on the frame rate, so a game
looks the same on every computer, and the blur does not get weaker on a faster one.

- **Where everything was** is in `RenderMotion`, which `BetweenSteps` fills in: the position of everything one step before the frame,
  extrapolated from the last step. The renderer itself remembers nothing. So a single image, a paused game and a step in the editor
  are sharp, and what is teleported leaves no streak across the screen.
- **Motion of each pixel.** What does not move by itself moves only because the camera does, and the depth is enough to compute how
  far. Only objects, characters, particles that are meshes and terrain that do move are drawn once more, into a texture of 16-bit
  pairs, at the depth that is there already. Skins are moved once more for it, to where their joints were, and vertices that a plugin
  sets (`MeshRenderer::Shape`) are written once more, where they were.
- **The blur.** Each pixel samples along the longest path near it and along its own, to both sides, at up to 32 points. A pixel that is
  still samples across the longest path instead, or something would leave no streak next to something faster that moves another way.
  What passed in front of the pixel is included, and what is behind it only as far as the pixel's own streak reveals it, so something
  sharp behind something fast stays sharp. A streak extends at most 4 % of the frame's height to each side.
- **What has no depth** moves with what is behind it: glass, sprites, particles that are images.
- It comes after depth of field and before exposure and bloom.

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
nothing and has no noise. It is before solid and transparent things, sprites, particles, the sky with its thick clouds (as far as
`SkyAffect` says) and what rays see in mirrors, and comes after the haze of an atmosphere. It has light of its own and is not lit by
the scene: no lamp shines into it, and probes and the pictures of a bake do not know it. The beams of `LightShafts` get weaker by as
much fog as there is before each part of them.

## Volumes

A `Volume` is a box in which the scene looks different: the `Fog`, `PostProcessing` and `DirectionalLight` on its entity, or on one
below it, count only while the camera is in the box, and there in place of those of the scene. `LookFrom` works out what
counts for a camera, for each view of its own.

- Around the box the values pass into those outside over `BlendDistance`. Fog without any other around it gets thinner; a sun turns
  into the other one, because only one of them can have shadows.
- With `IsEverywhere` the box does not matter: it applies to every camera, and to a bake. *Create > Cameras > Post Process Volume*
  makes such a one with the settings that are seen already, over all others. Details says of a component that is not seen from
  where the view is why that is (`SceneLook`).
- Where boxes overlap they are applied one after the other by `Priority`, the highest last. Of the same priority the later one in
  the outliner wins.
- It is about the camera, not about what it looks at: a room that is seen through a door from outside has the light of outside.
- Light that bounces is worked out with the sun of the camera's place, a bake with that of the scene.

## Texture copies on Windows

Select a picture in **Details**, or use `Asset.Set` with `Values` such as `{"MaxSize": 2048, "Compression": "Automatic"}`.
Both settings are saved in the `.asset` label. The original file is always the starting point, including after undo.

- **Max Size** limits the longer side in pixels. The default **2K** (2048) makes a 6000 × 4000 picture 2048 × 1365 and leaves
  a 1024 × 512 picture alone. The shorter side is rounded to the nearest pixel, at least one. The menu offers powers of two
  from 4 pixels to 16K and **Original** (zero). `Asset.Set` also accepts exact limits between those sizes.
- **Compression** at `Automatic` skips pixelated pictures, those whose longer side is now below 128 and sprites with several
  frames. `Always` includes them; a block of 4 × 4 pixels may then mix colors from neighboring frames. `Never` keeps RGBA8,
  even when the picture is made smaller. `Never` and a size of zero together restore the original rendering.
- HDR stays as it is. Textures in models use the defaults until made editable. Assets that a worker cannot open, such as
  those of a provider, keep their source format and size.

`RenderAssets` asks for a copy for each use. Color and Sprite take BC7 sRGB, Data takes BC7 linear and Normal takes BC5
with X and Y (the shader finds Z). A resized copy without block compression has the same color space as its source use.
The area filter averages colors in linear light, weights them by opacity, averages data channels separately and normalizes
directions. Sprites have opacity multiplied in once, before filtering. `MakeMips` then makes the smaller levels.
The Windows renderer requires `textureCompressionBC`.

Frames, pivots, borders, pixels per meter, sheet editing and collisions all use the original pixels. `Frames.hlsli` converts
to the uploaded size for sampling and choosing mips. A sprite stays at full resolution if any frame would lose its last
whole pixel. This can give a picture different resolutions when used as a sprite and on a material.

The editor's `TextureMaker` prepares pictures requested by the scene renderer and the selected texture in Details.
**Preview** shows the prepared copy for the chosen use, even if the texture is absent from the scene. Choose **Original**
to compare it at the same zoom. The Content Browser's thumbnails still use the sources.
It runs one job per picture on up to half the processor's threads. `Finish` allows all threads to work. A job writes
a temporary file; only the editor can put it in place, after checking that the request still matches the asset.
Until a copy is ready the original can still take its full space on the card. The renderer swaps finished copies between
pictures, in batches at most once a second and when the queue empties. `Render.Screenshot` waits for the work it requests.
Details and `Asset.Read` give sizes and formats. Hover over the size in the preview for bytes including mips, before
device-specific alignment, and any reason a sheet had to keep its original size.

`.Textures/<id>.<use>.texture` in the project holds those levels, dimensions, sampler settings and checksums. Keep this
folder out of version control. It can be deleted with the editor closed. The key includes the file and companion contents,
import settings, use and processing version. If the key changes but the original pixels, both sizes, use and format match,
the encoder can reuse the old data. Raise `s_TextureVersion` for a change to the file format, filters or encoder settings.

### What the card reserves

One Windows Release run on 30 December 2026, GeForce RTX 2080 SUPER and i7-9700K. `Splash.jpg` and `Logo.png` on an
unlit cube at 1280 × 720. **Pixels** includes all mip levels. **On card** is what NVRHI says the texture requires,
including padding. It excludes the rest of the scene and any temporary upload buffers.

| Picture | Uploaded size | Format | Pixels (MiB) | On card (MiB) | Swap frame (ms) | First frame (ms) | Median frame (ms) |
|---|---|---|---:|---:|---:|---:|---:|
| Splash | 2000 × 1125 | RGBA8 | 11.44 | 12.33 | — | 77.41 | 1.24 |
| Splash | 2000 × 1125 | BC7 | 2.87 | 4.25 | 21.33 | 29.53 | 1.09 |
| Splash | 1000 × 563 | RGBA8 | 2.86 | 3.54 | 13.57 | 25.49 | 1.24 |
| Splash | 1000 × 563 | BC7 | 0.72 | 1.32 | 13.00 | 16.11 | 1.18 |
| Logo | 1024 × 1024 | RGBA8 | 5.33 | 5.33 | — | 101.29 | 1.08 |
| Logo | 1024 × 1024 | BC7 | 1.33 | 1.34 | 13.32 | 18.30 | 1.18 |
| Logo | 512 × 512 | RGBA8 | 1.33 | 1.33 | 10.38 | 12.57 | 1.23 |
| Logo | 512 × 512 | BC7 | 0.33 | 0.34 | 14.60 | 25.69 | 1.12 |

BC7 at original size saved 65.6% on the card for Splash and 75.0% for Logo. The **swap frame** includes the wait for
the card and the upload after encoding finishes. **First frame** uses a new renderer with any copies already on disk.
Both timings include drawing and reading the frame back; each is a single observation. The median uses the moving
camera test under Speed. To repeat in `build/windows/bin/Release`:

```
TestStarter RenderTests --test-case="Texture resolution and block compression on the card" --no-skip
```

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

Not there: `Fog` that suns and lamps light. Objects of the scene are only reflected with
ray tracing, where these limits of shadow maps do not apply either (`RAYTRACING.md`).

## Tests

`RenderTests` draws without a window, with Vulkan's validation layers, and fails on a single message of theirs.

- *Worked out*: what can be computed is, and no picture is needed: the furnace, light units, exposure, the order of
  transparent things, where the edges of a cube are, that the same scene gives the same picture twice, that odd sizes and
  invalid numbers do no harm.
- *Looked at*: `tests/References`, compared pixel by pixel. They are from a GeForce RTX 5070. Cards filter textures seen at a
  flat angle differently, so on others pictures with textures may differ in 5 % of their pixels (`Stage::WithTextures`).

Suite `Decals` compares a decal on a wall with a wall that has the decal's material itself, for each kind of texture and
for nodes; then where its edges are, which one is on top, and what receives none.

Suite `DepthOfField` measures how large the discs of small lights are, near and far, that no light is lost, and that what is sharp is the
same picture as without.

Suite `MotionBlur` runs games of two steps: how long a streak is, that it is as bright in total as the object was, and what leaves none.

Suite `LightShafts` compares the light in the air with the formula, for the sun and for a lamp, then looks for a beam under a hole in a roof,
for the shadow of a ball in a lamp's cone and for the shadows of clouds in the haze. Three pictures are references.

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

Decals of 0.6 m with a texture and bumps, in a circle around the showcase, on 27 December 2026 (`--test-case="How long decals take*"`; the processor was busy with other
work, so only what the card took is given):

| Decals | Step 6c | Step 7 longer by | Together |
|---|---|---|---|
| none | | | 1.25 ms |
| 1 | 0.01 ms | 0.01 ms | 1.27 ms |
| 100 | 0.07 ms | 0.02 ms | 1.33 ms |
| 1,000 | 0.28 ms | 0.03 ms | 1.57 ms |
| 1,000, and one over the whole picture | 0.33 ms | 0.04 ms | 1.62 ms |

A scene without decals takes as long as before there were any.

Depth of field takes 0.18 ms at 1920 x 1080, however strong it is and wherever the camera is focused (27 December 2026,
`--test-case="How long depth of field*"`). Motion blur takes 0.37 ms, however long the streaks are, when everything in the picture
moves (`--test-case="How long motion blur*"`). Both are the time on the card, the same in three runs, although other programs were running.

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
  and HLSL both read), `RenderAssets::AddMaterial`, and `SurfaceOf` in `MaterialSurface.hlsli`. If glTF has it:
  `GltfFile::ReadMaterial` and the showcase. For nodes: an input of the Output (`ShaderNodes.cpp`, `Writer::WriteOutput`) and
  what `ShaderGraphOf` makes of it.
- **A step**: a shader with a line `AddShader` in `engine/CMakeLists.txt`, a `ComputePass` or `ScreenPass`, and its place in
  `SceneRenderer::Render` between `Timer.Begin` and `Timer.End`, so that it shows up in the measurement.
- **Something with a place of its own**: a line in `BetweenSteps::Remember` and one in `Place`, otherwise it jumps while a game is
  running.
- **A kind of light**: a component, `GatherScene`, `LightFrom` in `Lighting.hlsli`, and `Cascades` if it casts shadows.

NVRHI's rules that are easy to miss: register numbers are used once in a whole pipeline, whatever their space; push constants
are set again after every `setGraphicsState`; the order of an input layout is the order of locations in the vertex shader.
