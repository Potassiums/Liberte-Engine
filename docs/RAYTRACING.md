# Ray tracing

Shadows that begin sharp where a thing stands on the ground and grow softer the farther they fall, and floors, metal and glass
that mirror what is really there, also what stands behind the camera. Both are settings of the project. Where they are off, or
the graphics card cannot trace rays, shadow maps and the light of the sky and the probes do what they always did, and not a
single number is computed in another way. `DECISIONS.md`, 330 and after, says why it is made like this.

## Settings

| | |
|---|---|
| Project: `Graphics.RayTracedShadows` | The sun and the lamps that cast shadows ask rays instead of shadow maps |
| Project: `Graphics.RayTracedReflections` | Smooth surfaces mirror the scene instead of the sky and the probes alone |
| `DirectionalLight.Size` | How wide the sun is in the sky, in degrees. 0.53 as seen from the Earth. An `Atmosphere` brings its own |
| `PointLight.Size`, `SpotLight.Size` | How wide the lamp is, in metres. The wider, the softer its shadows |

A script changes both while the game is played: `Graphics.Set{ RayTracedShadows = true }`, and `Graphics.Get()` tells how they are.
That lasts until the game ends; the project is not changed. `ShadowSoftness` and `ShadowDistance` count for shadow maps only.

## Parts

| | Where | |
|---|---|---|
| `GraphicsSettings` | `Render/GraphicsSettings.h` | The two settings. `RenderView::Graphics` hands them to the renderer |
| `RayShapes` | `Render/RayScene.h` | The triangles of meshes as the card wants them for rays, once for all scenes that have them |
| `RayScene` | `Render/RayScene.h` | What stands where. The probes have one for each world, each view has another of its own |
| `ViewRays` | `Render/ViewRays.h` | All of it for one view: its `RayScene`, its ground, its moving shapes and its pictures |
| `RayTracer` | `Render/ViewRays.h` | The passes, once for the renderer |
| `RayShadows.hlsl` | `Render/Shaders` | Traces shadows and cleans them |
| `RayMirrors.hlsl` | `Render/Shaders` | Traces what surfaces mirror, lights what is hit, and cleans it. `LampsForRays.hlsli` is shared with the probes |
| `RayBodies.hlsl` | `Render/Shaders` | Puts particles that are bodies into the scene, where the card itself has moved them |

## Who owns the scene for rays

- **Each view has its own**, in its `ViewBuffers`: the viewport, a camera's preview, the game behind a `Canvas`, the player. It is
  there only while one of the settings is on. What it holds follows that view's eye: the ground is fine where that eye is.
- **Shapes are shared.** Building the structure of a mesh takes time and memory; `RayShapes` keeps one for each mesh, whoever asks.
  What is left for each view is the list of what stands where. The card sorts it anew in a fraction of a millisecond, and not at
  all while nothing moves.
- **The probes keep theirs**, without characters and with the ground around the boxes. Were it the same one, a character that walks by
  would wake them, and no light would ever come to rest.

## What is in it

| | Shadow | Mirror image |
|---|---|---|
| Meshes | as with shadow maps: whatever casts one, seen from behind; two-sided things from both sides | yes, and a one-sided one is not seen from behind, as in the picture |
| Characters | as they stand in this picture | yes |
| Terrain | about as fine as it is drawn | yes, with its layers |
| Cut out materials | through the holes | through the holes |
| Transparent things | cast none, as always | are left out |
| Materials made of nodes | their shape; one that cuts holes by its nodes has those of its picture | as a flat square looks at the beginning of the game (`MaterialPictures`) |
| Particles that are bodies | yes | yes, with their colours |
| Other particles, sprites, tile maps | cast none, as always | are left out |
| Sky and atmosphere | | yes, with its clouds |
| Haze | | as much of it as lies on the way |

**Characters.** The vertices are moved on the card already, for drawing (`Skin.hlsl`). With rays that is done for all characters that
may matter and not only for those that are seen: whoever is near the picture, or between it and a light. Then the structure of each
is adapted to where its triangles have gone, which costs a tenth of building it. One that stands still costs nothing.
Meshes whose vertices somebody sets (`RENDERER.md`) are treated as characters are.

**Terrain.** `GroundCut` makes triangles around the eye as it does around the boxes of the probes, but finer: a cell wide as far as 64 cells
away, and then as wide as a 64th of the way. For most lenses that is as fine as the ground is drawn, or half as fine. Without a perspective nothing is
nearer than anything else: there the ground is equally fine wherever the picture sees it, by how high the picture is. They are
made anew when the eye has gone some way, not in each picture.
They are never quite the triangles that are drawn, whose corners slide with every step (`RENDERER.md`, "Terrain"). A place that is seen can
therefore lie a little under the ground of the rays, and would be in its shadow. So each ray first looks whether there is ground right
above its place, and begins on top of it. A height field has no caves, so that is always a mistake and never a shadow. Only what lies more than
a metre and a sixteenth of the way to the eye under it is a cellar, and dark. Without a perspective a way counts that would show as much through a lens
of 60 degrees.

## Shadows

| | |
|---|---|
| Where | One picture as large as the view, after depth and normals. Each pixel has up to eight numbers: how much of a light arrives |
| Which lights | The sun that casts shadows, and lamps. Lamps whose ranges do not touch share a number, so eight are enough for many more. Those left over keep their shadow map |
| Rays | One for each pixel and light that shines on it. Where any of the 24 pixels around has found something else, in the soft edge of a shadow, five more, each toward another place on the light |
| Who reads them | Everything solid. Transparent things, sprites and particles are nowhere in that picture and go on with the shadow maps, which are drawn only if there is one of these |

**Without noise.** Sixteen pixels beside each other look at sixteen times six different places of the light. An average of 4 x 4 pixels that belong to
the same surface has all 96, wherever it lies, so it does not matter which pixel had which. Where the edge is sharp, because
what casts it is near, fewer pixels take part, or it would become softer than it is; where it is wide, a second round smooths what is
left. Nothing of the last picture is used: nothing drags behind, and a picture is right at once. Where all 25 pixels around agree, which is nearly
everywhere, there is nothing to average, and nothing is.

## Reflections

| | Pass | |
|---|---|---|
| 1 | Surfaces | As always, but what a smooth surface would mirror of sky and probes is left out. Beside its light a pixel writes how much it mirrors, which way it looks, how far that turns up to the next pixel and how rough it is |
| 2 | Trace | One ray for each pixel that mirrors enough to be seen: the way a mirror sends it, or for a rough surface one of the ways its microfacets do |
| 3 | Clean | Rough surfaces only, in two rounds. First each pixel looks at what the rays of 24 neighbours have found, and counts each as much as its own microfacets would have sent a ray there. Then neighbours are averaged, as many as the image is blurred there. Where it is blurred much the 24 are 4 pixels apart, so that both rounds together see all 256 ways in which rays are sent before their pattern repeats |
| 4 | Add | What came back times how much is mirrored |

- **How rough.** Up to a roughness of 0.4 all of it is traced, from 0.6 on nothing; between the two one passes into the other. What is
  rougher shows the sky and the probes as before: there is nothing to be recognised in it.
- **What is hit is lit** as the picture is: the sun and the eight lamps that shine on it most with a shadow ray each, emission, and the light from around, which is
  that of the probes where there is a box, so that light that bounced is seen in a mirror too. What that thing mirrors itself is
  sky and probes: a mirror in a mirror shows no further one.
- **Small and very bright**: the sun in a metal ball is met by one ray in thousands. So what a rough mirror finds has wider highlights, as
  wide as the ball's side turns within all that the mirror gathers. Of the ways a ray may take, the few farthest from the middle are left out;
  where the image is blurred over few pixels only, half of them, or its edges would be ragged.
- **Curved mirrors** show everything small, so an image in them is blurred over fewer pixels than in a flat one, and neighbours see
  other things: they are asked nearer by, and more of the outermost ways are left out. Otherwise the sun in the floor would be a
  heap of squares in a ball of metal.
- **Occlusion** is not counted twice: in a corner the rays find the walls themselves.

## Where it lies in the picture

`RENDERER.md` has the steps. New between them: the scene for rays after step 6, when characters and particles have moved, right after it the shadows,
and reflections after the sky in step 8, before anything transparent.

## Speed

A build for release:

```
cd build/windows/bin/Release
TestStarter RenderTests --test-case="How long ray tracing takes*,How long the project with everything*" --no-skip
```

On 27 December 2026, 1920 x 1080 while the camera moves, on a GeForce RTX 5070, the second of two runs, which agree within 0.02
milliseconds. Neither the card nor the processor had anything else to do. All of it on the card, for each picture:

| | Without | With shadows | With both | The scene for rays | Shadows | Mirror images |
|---|---|---|---|---|---|---|
| Showcase, a sun and two lamps on a smooth floor | 1.23 ms | 1.87 ms | 3.76 ms | 0 | 0.72 ms | 1.86 ms |
| With twenty characters who run | 1.37 ms | 2.48 ms | 4.67 ms | 0.19 ms | 1.02 ms | 2.13 ms |
| A hundred showcases: 1,420 things for rays, 82 lights with shadows | 1.68 ms | 2.76 ms | 6.31 ms | 0.25 ms | 0.90 ms | 3.53 ms |

The processor needs up to 0.6 ms more for the hundred, and less than 0.3 ms for the others. What a picture costs goes by how much of it lies
in the soft edges of shadows, where six rays are sent and neighbours are asked, and how much of it mirrors.

The feature project, played, has both settings on, terrain, characters, particles and light that bounces: 3.1 ms on the card for each
picture, 1.1 ms of it for rays, and 4.0 ms together with the step of the game (99 of 100 within 4.7 ms). 60 pictures a second leave 16.7 ms.

On the card shadows take 20 bytes for each pixel, 40 where more than four lights with shadows can shine on one place, and mirror images 32:
at 1920 x 1080 that is 41 or 83 MB, and 66 MB.

## Limits

- Not in mirror images: transparent things, sprites, tile maps, particles that are pictures, and the disc of the sun itself. Its
  highlight is there, as everywhere.
- A mirror in a mirror shows sky and probes, no third room.
- Shadows in a mirror are sharp, however wide the light is. Of more than eight lamps with shadows that shine on one place, the weaker ones
  share one ray there, and a clear mirror shows that as a fine pattern.
- Through a lens much narrower than 50 degrees the ground is drawn finer than rays know it. Low things on rough ground far away can then lose the
  beginning of their shadows. The same goes for a terrain whose `Detail` is far above 1.
- What is hit is lit without its normal map and without occlusion. In the image of a thing nobody misses them; in a large flat mirror
  close to a rough wall one can.
- Rays know one picture of each material made of nodes, a square metre as it looks when the game begins, and lay it on by the thing's texture
  coordinates. In a mirror one that moves stands still, and what a graph draws by the place in the world is only its average colour there.
- Something that is scaled to no thickness at all is not met by rays. A plane is no such thing.
- Of more than eight lights that shine on one place, the others keep their shadow map.
- Transparent things and particles that are lit take their shadows from shadow maps, also beside surfaces that take them from rays.
- NVRHI does not notice when the card has no memory left for the structure of a shape, and the program ends. That was so before for
  light that bounces. For all other memory the picture is drawn without rays, and the log says so.
- Edges in a mirror are as hard as its pixels: what smooths the picture's edges at the end is all that smooths these.
  Where something glows in a floor that is nearly smooth, its edge is uneven by a pixel or two.

## Tests

`tests/Render/TestRayTracing.cpp`; `tests/Unit/TestViewRays.cpp` for what is decided without a card. They do nothing where the card
cannot trace rays, but for the last one.

| | Held against |
|---|---|
| Soft shadows of a wide sun, of the sun as it is, of one, of three and of eight lamps | a path tracer on the processor (`PathTracer.cpp`), which shares no code with the shaders |
| Mirror images, sharp, a little rough and rough | the same |
| Under an empty sky | what the pictures of the sky say, which is right there |
| A flat mirror with things of all kinds, with characters, with coloured bodies, in the light of many lamps, with haze before towers far away, without a perspective | what an eye behind the mirror would see. That is drawn without any mirror |
| A closed room | darkness in its corners |
| Without a perspective, close by and from 400 m away | each other: nothing may differ |
| Stars in a mirror that blurs them | the same sky without stars, which is hardly darker |
| A ninth lamp, glass, a lit sprite | shadow maps, which still do their part |
| Characters | the same moment drawn by somebody who has never seen another, so that nothing of the last picture is left |
| What has holes, what one looks through | where light must arrive on the floor and where not |
| Ground from above and from the side | its heights, point by point along the way to the sun |
| The sun in a metal ball, in a rough mirror | its surroundings: no pixel may stand out |
| The sun, its image in the floor and a lamp in a ball of metal, in three sizes | their number: each is one spot, without dots beside it |
| A straight edge in a floor that is nearly smooth | itself: it lies at the same height in every column |
| A cellar under the ground | darkness |
| Two views of one world | each of them alone |
| Nothing at all in a scene | no messages of the validation layers |
| `Stage other({}, true, false)`, a renderer without rays | the same picture with the settings off, pixel by pixel |
