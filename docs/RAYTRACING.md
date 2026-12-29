# Ray tracing

Shadows that are sharp where an object touches the ground and get softer the farther they fall, and floors, metal and glass that reflect
what is really there, including what is behind the camera. Both are settings of the project. Where they are off, or the graphics card does
not support ray tracing, shadow maps and the light of the sky and the probes work as they always did, and not a single number is computed
differently. `DECISIONS.md`, 330 and after, gives the reasons for this design.

## Settings

| | |
|---|---|
| Project: `Graphics.RayTracedShadows` | The sun and the lamps that cast shadows use rays instead of shadow maps |
| Project: `Graphics.RayTracedReflections` | Smooth surfaces reflect the scene instead of only the sky and the probes |
| `DirectionalLight.Size` | The width of the sun in the sky, in degrees. 0.53 as seen from the Earth. An `Atmosphere` has its own |
| `PointLight.Size`, `SpotLight.Size` | The width of the lamp, in meters. The larger it is, the softer its shadows |

A script changes both while the game is running: `Graphics.Set{ RayTracedShadows = true }`, and `Graphics.Get()` returns the current values.
The change lasts until the game ends; the project is not changed. `ShadowSoftness` and `ShadowDistance` only affect shadow maps, but
`ShadowDistance` is also how far the light shafts of the sun reach.

## Parts

| | Where | |
|---|---|---|
| `GraphicsSettings` | `Render/GraphicsSettings.h` | The two settings. `RenderView::Graphics` passes them to the renderer |
| `RayShapes` | `Render/RayScene.h` | The triangles of meshes in the form that the card needs for rays, once for all scenes that contain them |
| `RayScene` | `Render/RayScene.h` | What is where. The probes have one for each world, and each view has another one of its own |
| `ViewRays` | `Render/ViewRays.h` | Everything for one view: its `RayScene`, its ground, its moving shapes and its textures |
| `RayTracer` | `Render/ViewRays.h` | The passes, once for the renderer |
| `RayShadows.hlsl` | `Render/Shaders` | Traces shadows and denoises them |
| `RayMirrors.hlsl` | `Render/Shaders` | Traces reflections, lights what is hit, and denoises the result. It shares `LampsForRays.hlsli` with the probes |
| `RayBodies.hlsl` | `Render/Shaders` | Adds particles that are meshes to the scene, where the card itself has moved them |

## Who owns the scene for rays

- **Each view has its own**, in its `ViewBuffers`: the viewport, a camera's preview, the game behind a `Canvas`, the player. It exists only
  while one of the settings is on. Its content depends on the camera of that view: the ground is detailed where that camera is.
- **Shapes are shared.** Building the structure of a mesh takes time and memory, so `RayShapes` keeps one for each mesh, no matter how many
  views use it. Each view only has the list of what is where. The card sorts it again in a fraction of a millisecond, and not at all while
  nothing moves.
- **The probes keep theirs**, without characters and with the ground around the boxes. If they shared one, every character that walks by
  would wake them, and the light would never settle.

## What is in it

| | Shadow | Reflection |
|---|---|---|
| Meshes | as with shadow maps: everything that casts one, seen from behind; two-sided objects from both sides | yes, and a one-sided one is not visible from behind, as in the image |
| Characters | in the pose of this frame | yes |
| Terrain | about as detailed as it is drawn | yes, with its layers |
| Cut out materials | light passes through the holes | visible through the holes |
| Transparent objects | cast none, as always | are left out |
| Materials made of nodes | their shape; one that cuts holes with its nodes has those of its image | as they look on a flat square when the game starts (`MaterialPictures`) |
| Particles that are meshes | yes | yes, with their colors |
| Other particles, sprites, tile maps | cast none, as always | are left out |
| Sky and atmosphere | | yes, with its clouds |
| Haze | | as much of it as there is along the way |

**Characters.** The card already moves the vertices for drawing (`Skin.hlsl`). With rays, this is done for all characters that may matter and
not only for the visible ones: those near the image, or between it and a light. The structure of each is then adapted to the new positions
of its triangles, which costs a tenth of building it. A character that does not move costs nothing.
Meshes with vertices set by plugins (`RENDERER.md`) are treated like characters.

**Terrain.** `GroundCut` makes triangles around the camera as it does around the boxes of the probes, but smaller ones: a cell wide up to a
distance of 64 cells, and a 64th of the distance beyond that. For most lenses this is as detailed as the ground is drawn, or half as
detailed. In an orthographic view nothing is closer than anything else, so the ground has the same detail everywhere in the image, depending
on the height of the image. The triangles are made again when the camera has moved some distance, not in each frame.
They are never exactly the triangles that are drawn, whose corners slide with every step (`RENDERER.md`, "Terrain"). A visible point can
therefore be slightly below the ground of the rays, and would be in its shadow. So each ray first checks whether there is ground right above
its point, and starts on top of it. A height field has no caves, so this is always an error and never a shadow. Only what is deeper than one
meter plus a sixteenth of the distance to the camera is a cellar, and dark. In an orthographic view, the distance is used from which a lens of
60 degrees would show the same area.

## Shadows

| | |
|---|---|
| Where | One texture as large as the view, after depth and normals. Each pixel has up to eight numbers: how much of a light reaches it |
| Which lights | The sun that casts shadows, and lamps. Lamps whose ranges do not touch share a number, so eight are enough for many more. Lamps that are left over keep their shadow map |
| Rays | One for each pixel and light that shines on it. If any of the 24 pixels around it has a different result, as in the soft edge of a shadow, five more, each toward another point on the light |
| Used by | Everything solid. Transparent objects, sprites, particles and light shafts (`RENDERER.md`) use the shadow maps instead of that texture. These are only drawn if there are any of them |

**Without noise.** Sixteen neighboring pixels look at sixteen times six different points of the light. An average of 4 x 4 pixels of the same
surface contains all 96, wherever it is, so it does not matter which pixel had which. Where the edge is sharp, because the object that casts
it is close, fewer pixels are averaged, or it would become softer than it is. Where it is wide, a second pass smooths what is left. Nothing
from the previous frame is used, so nothing leaves a trail, and an image is right at once. Where all 25 pixels agree, which is nearly
everywhere, nothing has to be averaged.

## Reflections

| | Pass | |
|---|---|---|
| 1 | Surfaces | As always, but without the reflections of the sky and the probes on smooth surfaces. Beside its light, a pixel writes how much it reflects, its normal, how far the normal turns up to the next pixel, and its roughness |
| 2 | Trace | One ray for each pixel that reflects enough to be visible: in the direction of a perfect mirror, or for a rough surface in one of the directions of its microfacets |
| 3 | Denoise | Rough surfaces only, in two passes. First, each pixel looks at the results of 24 neighboring rays, and weights each by how likely its own microfacets would have sent a ray there. Then neighboring pixels are averaged, as many as the reflection is blurred there. Where it is blurred a lot, the 24 are 4 pixels apart, so that both passes together see all 256 directions of the rays before their pattern repeats |
| 4 | Add | The result times how much the surface reflects |

- **Roughness.** Up to a roughness of 0.4, all of the reflection is traced, and from 0.6 on nothing, with a smooth transition between the two.
  Rougher surfaces show the sky and the probes as before: nothing can be recognized in their reflections.
- **What is hit is lit** as in the image: by the sun and the eight lamps that light it most, with a shadow ray each, by emission, and by the
  ambient light. Inside a box, that is the light of the probes, so bounced light is also visible in reflections. What the hit object
  itself reflects is sky and probes: a mirror in a mirror does not show another reflection.
- **Small and very bright**: only one ray in thousands hits the sun in a metal ball. So what a rough mirror hits gets wider highlights, as wide
  as the side of the ball turns within the area that the mirror gathers. The few directions farthest from the center are not used. Where the
  reflection is blurred over a few pixels only, this is half of them, or its edges would be ragged.
- **Curved mirrors** show everything smaller, so a reflection in them is blurred over fewer pixels than in a flat one, and neighboring pixels see
  different objects. Closer neighbors are used there, and more of the outermost directions are left out. Otherwise the sun in the floor would
  be a cluster of squares in a metal ball.
- **Occlusion** is not applied twice: in a corner the rays hit the walls themselves.

## Where it happens in a frame

`RENDERER.md` has the steps. New between them: the scene for rays after step 6, when characters and particles have moved, the shadows right
after it, and reflections after the sky in step 8, before anything transparent.

## Speed

A Release build:

```
cd build/windows/bin/Release
TestStarter RenderTests --test-case="How long ray tracing takes*,How long the project with everything*" --no-skip
```

On 27 December 2026, 1920 x 1080 with a moving camera, on a GeForce RTX 5070, the second of two runs, which agree within 0.02 milliseconds.
Neither the card nor the processor had other work. Everything on the card, for each frame:

| | Without | With shadows | With both | The scene for rays | Shadows | Reflections |
|---|---|---|---|---|---|---|
| Showcase, a sun and two lamps on a smooth floor | 1.23 ms | 1.87 ms | 3.76 ms | 0 | 0.72 ms | 1.86 ms |
| With twenty running characters | 1.37 ms | 2.48 ms | 4.67 ms | 0.19 ms | 1.02 ms | 2.13 ms |
| A hundred showcases: 1,420 objects for rays, 82 lights with shadows | 1.68 ms | 2.76 ms | 6.31 ms | 0.25 ms | 0.90 ms | 3.53 ms |

The processor needs up to 0.6 ms more for the hundred, and less than 0.3 ms for the others. The cost of a frame depends on how much of it is
in the soft edges of shadows, where six rays are sent and neighboring pixels are averaged, and on how much of it is reflective.

The feature project, while it is running, has both settings on, and terrain, characters, particles and bounced light: 3.1 ms on the card for
each frame, 1.1 ms of it for rays, and 4.0 ms together with the step of the game (99 of 100 within 4.7 ms). At 60 frames per second there are
16.7 ms for each.

On the card, shadows take 20 bytes for each pixel, or 40 where more than four lights with shadows can shine on one place, and reflections
take 32: at 1920 x 1080 that is 41 or 83 MB, and 66 MB.

## Limits

- Not in reflections: transparent objects, sprites, tile maps, particles that are images, and the disc of the sun itself. Its highlight is
  there, as everywhere.
- A mirror in a mirror shows the sky and the probes, not another reflection.
- Shadows in a reflection are sharp, no matter how wide the light is. If more than eight lamps with shadows shine on one place, the weaker ones
  share one ray there, and a clear mirror shows this as a fine pattern.
- Through a lens much narrower than 50 degrees, the ground is drawn in more detail than it has for rays. Low objects on rough ground far away
  can then lose the start of their shadows. The same applies to a terrain whose `Detail` is far above 1.
- What is hit is lit without its normal map and without occlusion. This is not noticeable in the reflection of an object, but it can be in a
  large flat mirror close to a rough wall.
- For each material made of nodes, rays only have one image: a square meter as it looks when the game starts, placed by the texture
  coordinates of the object. In a reflection, animated materials stand still, and what a graph draws by the position in the world is only its
  average color.
- An object that is scaled to a thickness of zero is not hit by rays. A plane is not affected.
- If more than eight lights shine on one place, the others keep their shadow maps.
- Transparent objects and lit particles get their shadows from shadow maps, also beside surfaces that get them from rays.
- NVRHI does not notice when the card has no memory left for the structure of a shape, and the program ends. This was already so for bounced
  light. If any other memory runs out, the image is drawn without rays, and the log says so.
- Edges in a reflection are as hard as its pixels: they are only smoothed by the anti-aliasing at the end of the frame. If something glows in a
  floor that is nearly smooth, its edge is uneven by a pixel or two.

## Tests

`tests/Render/TestRayTracing.cpp`, and `tests/Unit/TestViewRays.cpp` for what is decided without a card. Where the card does not support ray
tracing, the drawn ones do nothing, except for the last one in this table.

| | Compared with |
|---|---|
| Soft shadows of a wide sun, of the sun at its real size, of one, three and eight lamps | a path tracer on the processor (`PathTracer.cpp`), which shares no code with the shaders |
| Reflections, sharp, slightly rough and rough | the same |
| Under an empty sky | the textures of the sky, which are exact there |
| A flat mirror with objects of all kinds, with characters, with colored meshes as particles, in the light of many lamps, with haze in front of distant towers, in an orthographic view | what a camera behind the mirror would see. That is drawn without any mirror |
| A closed room | darkness in its corners |
| In an orthographic view, close by and from 400 m away | each other: nothing may differ |
| Stars in a mirror that blurs them | the same sky without stars, which is hardly darker |
| A ninth lamp, glass, a lit sprite | shadow maps, which still do their part |
| Characters | the same moment drawn by a renderer that has never drawn another one, so that nothing of the previous frame is left |
| Objects with holes, objects that can be seen through | where light must reach the floor and where not |
| Ground from above and from the side | its heights, point by point along the way to the sun |
| The sun in a metal ball, in a rough mirror | its surroundings: no pixel may stand out |
| The sun, its reflection in the floor and a lamp in a metal ball, in three sizes | their number: each is one spot, without dots beside it |
| A straight edge in a floor that is nearly smooth | itself: it is at the same height in every column |
| A cellar under the ground | darkness |
| Two views of one world | each of them alone |
| An empty scene | no messages from the validation layers |
| `Stage other({}, true, false)`, a renderer without rays | the same image with the settings off, pixel by pixel |
