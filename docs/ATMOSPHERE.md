# The atmosphere

An `Atmosphere` on an entity makes the sky of a place, a date and a time, and all light that comes from it: sun, moon with
its phase, stars, thin clouds high up and thick ones below them, and the haze in front of what is far away. It takes the place of a `DirectionalLight` and
a `Sky`; while there is one, those of the scene are not used.

## Parts

| | Where | |
|---|---|---|
| `Atmosphere` | `Sky/Atmosphere.h` | The component, and its clock |
| `Heavens` | `Sky/Heavens.h` | Where sun, moon and stars stand |
| `Air` | `Sky/Air.h` | What the air does to light, in small tables on the processor |
| `DaylightMaker` | `Sky/Daylight.h` | The light that falls on the scene, the eye's adaptation, and all the graphics card needs |
| `Air.hlsli` | `Render/Shaders` | The formulas of the air, included by C++ and HLSL, so that light and picture have the same sky |
| `AtmosphereMaps` | `Render/AtmosphereMaps.h` | The tables on the card, the sky as a cube, the haze before a camera |
| `CloudPainter` | `Render/CloudPainter.h` | The thick clouds: what they are looked up in, their shadows, and drawing them |

## Time and place

- `Time` is the local solar time, so there are no time zones and no longitude. `Latitude` and the date say how
  high the sun gets; `North` rotates the whole sky.
- `Speed` moves the clock while a game runs, in its steps. After midnight comes the next day, and with it another moon.
  Sun, moon, stars, high clouds and the light of the sky follow from the clock alone, so the same moment always looks the
  same. Where thick clouds are depends on how far the wind has carried them since the game began, and the twinkling of the
  stars on how long a view has been drawn; a single picture shows them still.
- Without `MoonFollowsDate` the moon's shadow and its place are set separately: `MoonPhase` says how it is lit, whatever the sun
  does, and `MoonBehind` how far it is behind the sun on its way.
- `WithSunAt` is the reverse, for turning the sun by hand: it sets the clock to when the sun is that high, on the same side of
  noon, and rotates north. The latitude only changes as far as it must.
- Formulas: the short ones of the Astronomical Almanac, good to a hundredth of a degree for the sun and a third of one for
  the moon. Air does not bend the light here, so the sun sets some minutes earlier than in an almanac.
- `Atmosphere.SetSun` finds the time for a height of the sun, `Atmosphere.Read` tells where everything stands.

## How the sky is made

The method is that of Hillaire 2020, "A Scalable and Production Ready Sky and Atmosphere Rendering Technique".

| | Table | Size | Recomputed |
|---|---|---|---|
| 1 | How much light comes through the air, by height and direction | 256 x 64 | when the air changes |
| 2 | Light that was scattered more than once | 32 x 32 | when the air changes |
| 3 | The sky all around | 256 x 128 | when sun or moon move |
| 4 | That sky with its clouds as a cube, and blurred for reflections and matte surfaces (`SkyMaps`) | 128 | when sun or moon move, and with thick clouds after every 16 m of wind |
| 5 | Haze: for 32 x 32 directions of a camera and 32 distances, the light it adds and how much comes through it | 32 x 32 x 32 | for each picture |

The sun, the moon, the stars and the high clouds are drawn into the picture for each pixel (`AtmosphereSky.hlsl`).

- **Colors.** The numbers for air and ozone are fitted to what the whole spectrum of sunlight becomes on its way. The usual
  ones, for three single wavelengths, let ozone absorb four times too little red, and dusk turns violet.
- **Haze** of 1 is a clear day on which one sees 60 km. The more there is, the more it is made of droplets instead of dust:
  gray, not brown.
- What is far away fades into exactly the sky that is drawn behind it. Close to the horizon both are looked up two degrees
  higher, because the air alone would have a dull band there.

## Thick clouds

There are two layers of them, as meteorology divides the sky: low clouds, from `CloudCover` above 0, and middle ones, from
`MidCloudCover` above 0. Both can be there at once. `HighClouds` are the third level, and something else: a thin picture of ice clouds
far above.

In the Lighting panel each layer has one choice, Type, that sets the fields of its layer. Everything can be changed afterwards. The types
follow the [cloud atlas of the World Meteorological Organization](https://cloudatlas.wmo.int/en/cloud-classification-summary.html):

| Low clouds | In the atlas | Middle clouds | In the atlas |
|---|---|---|---|
| Fair | Cumulus | Cells | Altocumulus |
| Towering | Cumulus congestus | Ripples | Altocumulus undulatus |
| Streets | Cumulus radiatus | Lenses | Altocumulus lenticularis |
| Broken | Stratocumulus | Veil | Altostratus |
| Rolls | Stratocumulus undulatus | | |
| Overcast | Stratus | | |
| Storm | Cumulonimbus with an anvil | | |

- **Where they are.** Everything is computed, nothing is loaded. For each layer a map says where clouds stand, 64 x 64 km for the low one
  and 32 x 32 km for the middle one, times its size. After that it repeats. `CloudPattern` says how they stand: `Scattered`, in `Rows` along
  the wind, in `Waves` across it, in `Cells` with thin gaps, or as smooth `Lenses`. The card counts the numbers of a map and spreads
  them evenly, and what bumps add to an outline is taken off again. So the cover is the share of the sky that is covered when seen
  from straight above, within a tenth, in every pattern. From the ground it looks like more, because one sees their sides.
- **What they look like.** The map and the height give a smooth outline with a flat bottom. Balls of four sizes, from a texture of
  128 x 128 x 128, add bumps to it, and seven times smaller ones the fine ones. `CloudDetail` says how far they stand out and
  `CloudDetailSize` how large they are. From 2 to 6.5 km of `CloudThickness` heaps turn into the towers of a storm. `CloudAnvil` spreads
  the tops of such towers into a flat sheet that the wind carries ahead of them.
- **Their light** comes from the sun, or from the moon if it is brighter. How much cloud lies between a place and the light, the sky and
  the ground is in a table of 256 x 32 x 256 for each layer; the last few hundred meters toward the light are followed for each point. A
  layer dims the light on the one below it, at most to a third. Where the two reach into each other, each takes light from the other as it
  does from itself. Light that bounces around inside is not followed: it fades slower than what comes straight, which makes dark
  undersides and bright edges.
- **Drawing.** For every group of 2 x 2 pixels one ray goes through the clouds, in long steps to the first one and in short ones inside
  it. In empty air it skips as far as no cloud can be, and gets slower close to one. It has 512 steps for each layer; when those that are
  left would not lead to the end, all of them get longer, so that the clouds behind the edge of a near one are not lost. The result is
  laid over the picture by depth, so mountains and towers stand in front of clouds or inside them. A camera may be below, inside or above.
  The air in front of them dims them like everything else that is far away.
- **Layers that reach into each other** are followed at the same time: the next step is always taken in the layer in which the ray has not
  come as far. So middle clouds can stand among the towers of a storm, in front of one and behind the next. Layers that are apart are
  followed one after the other, which shows the same and takes less time (`CloudPainter::NearestFrom` decides).
- **No stripes in their shading.** The short steps begin exactly where the cloud does, so rays beside each other look at the light at
  the same depth (decision 338). Toward the light there are four looks, or two where little is seen. Each stands for a part of the way, and
  the edge of a cloud is as wide for it as that part; otherwise every look would draw the outline of the cloud into its shading once
  more.
- **For slower graphics cards** the project setting `Graphics.CloudQuality` can be `Low`: one ray for every 4 x 4 pixels, which takes about a
  third of the time. The clouds are the same ones with softer edges. A game can offer it to its players:
  `Graphics.Set{ CloudQuality = "Low" }`.
- **What they do to everything else.** They cast shadows on the scene, which also dim the light in reflections and the light that
  bounces. They are part of the light from the sky, so it gets darker and grayer under them, and they are visible in
  reflections, ray-traced or not. Close to the horizon the sun shines through them as if it stood 8 degrees high, or every evening
  would be without light.
- **Beams between them.** With `LightShafts` the haze loses the light that the clouds hold back, so the sun shines through their gaps in
  beams. More `Haze` makes them clearer. The same number makes the sun visible in the air close to the camera, between trees or through windows
  (`RENDERER.md`).
- **Wind.** `WindSpeed` and `WindDirection` move them and their shadows, and slowly change their shape. With `WindShear` the wind is stronger
  higher up, so clouds lean. A game adds up in its steps how far the wind has gone, so the same game always looks the same, and
  clouds do not jump when a script lets the wind rise. The cube of the sky is made again after every 16 m of wind, and the tables
  after every 160 m, when the shapes have risen by 16 m, or when the light has moved, not for every picture.

## The light

- One light with shadows: the sun's or the moon's, whichever is stronger, reduced by the strength of the other. When
  one takes over from the other there is none, so no shadow ever jumps. Sunlight fades out over the last two degrees.
- **Adaptation.** A moonlit night has less than a hundred thousandth of the light of a day. An eye adapts to that, and so
  does this: everything is made brighter by one factor, along a curve that goes from noon to a quarter of its brightness in
  moonlight. So `PostProcessing` needs no other `Exposure` at night, and lamps outshine the moon. At 0 the light is what it is,
  for scenes with `AutoExposure` or lamps in real units.
- At night the sky is drawn darker than the light that comes from it, or it would look like a daytime sky.

## Limits

| | |
|---|---|
| Atmospheres | One. Of several the first one in the outliner is used |
| Haze | Up to mist, 3 km. The method becomes too dark in thicker air. For fog raise `Distance`, which brings the haze closer, or add a `Fog` (`RENDERER.md`) |
| Height | Everything is seen from the ground. A camera may go up 20 km: its haze gets thinner, its sky stays the same |
| Shadows | Mountains and towers beyond `ShadowDistance` cast none through the haze. Thick clouds only do so with `LightShafts` |
| High clouds | One thin layer. They cast no shadows and do not dim the sun |
| Thick clouds | Two layers for the whole sky, so none can be placed by hand. Both have the same wind, and another `WindDirection` turns all of them around the middle of the world at once. An orthographic camera does not see them. Transparent things are always drawn in front of them |
| Baked light | sees them where they are when the game begins |

Not there: rain, lightning, eclipses, planets, the real constellations.

## Speed

With a clock that runs, so that the whole sky is recomputed for each picture, in the Showcase at 1920 x 1080 on 23 December
2026 (`RENDERER.md` says how to measure; other programs kept the computer busy, which hardly affects the times of the card):

| | GeForce RTX 5070 | The processor's Radeon |
|---|---|---|
| Tables, cube and blurring | 0.13 ms | 2.6 ms |
| Haze | 0.02 ms | 0.05 ms |
| Drawing the sky, on top of what an image of one costs | 0.01 ms | 0.5 ms |

It adds about 0.1 ms to the processor's work. When the clock stands, only the last two are left. A change of the air itself
costs four milliseconds of processor time, once.

Thick clouds over an empty plain at 1920 x 1080, on 28 December 2026 (`--test-case="How long thick clouds*"`; other programs were at
work too):

| | GeForce RTX 5070, High | Low | The processor's Radeon, High | Low |
|---|---|---|---|---|
| Fair | 1.3 ms | 0.5 ms | 47 ms | 13 ms |
| Broken | 1.6 ms | 0.5 ms | 66 ms | 16 ms |
| Storm, and from inside it | 1.6 ms, 1.8 ms | 0.5 ms, 0.6 ms | 63 ms, 68 ms | 15 ms, 19 ms |
| Storm with Cells in it | 2.3 ms | 0.7 ms | 98 ms | 26 ms |
| Between towers close by, and with Cells among them | 2.5 ms, 3.3 ms | 1.2 ms, 1.3 ms | 77 ms, 124 ms | 22 ms, 35 ms |
| Seen from above | 1.3 ms | 0.4 ms | 49 ms | 13 ms |
| Middle clouds alone, Cells | 1.3 ms | 0.5 ms | 52 ms | 16 ms |
| Fair and Cells at once | 1.8 ms | 0.6 ms | 71 ms | 19 ms |
| Not in view | 0.05 ms | 0.04 ms | 1.9 ms | 1.5 ms |
| Making the tables again, for one picture | up to 1.0 ms, with both layers 2.0 ms | the same | up to 27 ms | the same |

On a graphics card like that Radeon, High is far too slow for a game, and Low is only for one that draws little else.

## Tests

- `UnitTests.Sky`: sun and moon against dates of the almanac (solstices, an equinox, three eclipses), the clock across the ends
  of months, years and a leap day; that the air adds no light; that no light jumps through whole days at four latitudes.
- `RenderTests.Atmosphere`: the sky on the card against the one computed on the processor; haze against its formula; sun and
  moon by their place, size and lit side; the same sky seen from 20 km up; a clock that runs from sunset into moonlight, picture by picture; every setting at
  its limits; and seven references, from noon to stars.
- `RenderTests.Clouds`: the share of the sky that is covered, in every pattern and both layers; rows and waves by the wind; anvils; clouds
  that lean; the middle layer above the low one; wind and shadows; the light below a closed layer; what stands in front of
  them and behind; layers that reach into each other; clouds behind the edge of a near one; stripes and holes in smooth ones; the
  editor's grid behind them; mirrors with rays and without; every setting at its limits; the low quality against the high one; and eleven
  references.
- `UnitTests.AtmosphereCommands`: the commands, saving, and the clock in a game.
