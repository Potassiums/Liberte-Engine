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
  Everything follows from the clock alone, also where the clouds are, so the same moment always looks the same. Only the
  twinkling of the stars depends on how long a view has been drawn; a single picture shows them still.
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
| 4 | That sky with its clouds as a cube, and blurred for reflections and matte surfaces (`SkyMaps`) | 128 | when sun or moon move |
| 5 | Haze: for 32 x 32 directions of a camera and 32 distances, the light it adds and how much comes through it | 32 x 32 x 32 | for each picture |

The sun, the moon, the stars and the high clouds are drawn into the picture for each pixel (`AtmosphereSky.hlsl`).

- **Colors.** The numbers for air and ozone are fitted to what the whole spectrum of sunlight becomes on its way. The usual
  ones, for three single wavelengths, let ozone absorb four times too little red, and dusk turns violet.
- **Haze** of 1 is a clear day on which one sees 60 km. The more there is, the more it is made of droplets instead of dust:
  gray, not brown.
- What is far away fades into exactly the sky that is drawn behind it. Close to the horizon both are looked up two degrees
  higher, because the air alone would have a dull band there.

## Thick clouds

`CloudCover` above 0 puts a layer of thick clouds into the sky. In the Lighting panel one choice, Type, sets the fields that make
fair weather, a broken or a closed layer, or a storm. `HighClouds` are something else: a thin picture of ice clouds far above.

- **Where they are.** Everything is computed, nothing is loaded. A map of 64 x 64 km says where clouds stand; its numbers are spread
  evenly, so `CloudCover` is the share of the sky that is covered when seen from straight above. From the ground it looks like more,
  because one sees their sides. The map repeats after 64 km.
- **What they look like.** The map and the height give a smooth outline with a flat bottom. Balls of four sizes, from a texture of
  128 x 128 x 128, add bumps to it, and seven times smaller ones the fine ones. `CloudDetail` says how far they stand out and
  `CloudDetailSize` how large they are. From 2 to 6.5 km of `CloudThickness` heaps turn into the towers of a storm.
- **Their light** comes from the sun, or from the moon if it is brighter. How much cloud lies between a place and the light, the sky
  and the ground is in a table of 256 x 32 x 256; the last few hundred meters toward the light are followed for each point. Light
  that bounces around inside is not followed: it fades slower than what comes straight, which makes dark undersides and bright edges.
- **Drawing.** For every group of 2 x 2 pixels one ray goes through the layer, in long steps to the first cloud and in short ones inside
  it. The result is laid over the picture by depth, so mountains and towers stand in front of clouds or inside them. A camera may
  be below, inside or above. The air in front of them dims them like everything else that is far away.
- **What they do to everything else.** They cast shadows on the scene, which also dim the light in reflections and the light that
  bounces. They are part of the light from the sky, so it gets darker and grayer under them, and they are visible in
  reflections, ray-traced or not. Close to the horizon the sun shines through them as if it stood 8 degrees high, or every evening
  would be without light.
- **Wind.** `WindSpeed` and `WindDirection` move them and their shadows, and slowly change their shape. Where they are depends only
  on the clock of the game, so the same moment always looks the same. The tables are made again after every 16 m or when the
  light has moved, not for every picture.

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
| Haze | Up to mist, 3 km. The method becomes too dark in thicker air. For fog raise `Distance`, which brings the haze closer |
| Height | Everything is seen from the ground. A camera may go up some kilometers: its haze gets thinner, its sky stays the same |
| Shadows | Mountains, towers and clouds cast none through the haze, so there are no shafts of light |
| High clouds | One thin layer. They cast no shadows and do not dim the sun |
| Thick clouds | One layer for the whole sky, so none can be placed by hand. An orthographic camera does not see them. Transparent things are always drawn in front of them |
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

Thick clouds over an empty plain at 1920 x 1080, on 28 December 2026 (`--test-case="How long thick clouds take*"`):

| | GeForce RTX 5070 | The processor's Radeon |
|---|---|---|
| Fair weather | 1.5 ms | 59 ms |
| Broken | 2.1 ms | 79 ms |
| Storm, and from inside it | 1.5 ms, 1.2 ms | 60 ms, 39 ms |
| Seen from above | 1.0 ms | 35 ms |
| Not in view | 0.04 ms | 1.2 ms |
| Making the tables again, for one picture | up to 0.9 ms | up to 28 ms |

On a graphics card like that Radeon they are far too slow for a game.

## Tests

- `UnitTests.Sky`: sun and moon against dates of the almanac (solstices, an equinox, three eclipses), the clock across the ends
  of months, years and a leap day; that the air adds no light; that no light jumps through whole days at four latitudes.
- `RenderTests.Atmosphere`: the sky on the card against the one computed on the processor; haze against its formula; sun and
  moon by their place, size and lit side; a clock that runs from sunset into moonlight, picture by picture; every setting at
  its limits; and seven references, from noon to stars.
- `RenderTests.Clouds`: the share of the sky that is covered; wind and shadows; the light below a closed layer; what stands in front of
  them and behind; mirrors with rays and without; every setting at its limits; and five references, from fair weather to a storm.
- `UnitTests.AtmosphereCommands`: the commands, saving, and the clock in a game.
