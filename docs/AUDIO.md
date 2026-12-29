# Sound

Sounds from files, with or without a position in space, sorted into volume groups. The same components serve 3D games and
2D ones. miniaudio reads the files and opens the speakers; its types stay inside `Engine/Audio`. Everything in between is our
own code.

## Parts

| | Where | |
|---|---|---|
| `SoundSource`, `SoundListener`, `AudioSettings` | `Audio/AudioComponents.h` | The components, and what a project says: volume, groups, how many at once |
| `Sound` | `Audio/Sound.h` | The asset: a WAV, FLAC or MP3 file |
| `AudioAccess` | `PluginApi/AudioView.h` | How a game's code plays something by itself. Systems and plugins get it in every step |
| `AudioWorld` | `Audio/AudioWorld.h` | All sounds of one game: where they are, how loud that makes them, which are heard when there are too many |
| `AudioMixer` | `Audio/AudioMixer.h` | Mixes them into left and right, and measures what comes out. Knows no places and no entities |
| `Speakers` | `Audio/Speakers.h` | Plays what mixers make. The only way to a device, with `AudioDevice` |
| `SoundDecoder`, `SoundStream` | `Audio/` | Read a file, and read a long one while it is played |
| `SoundDesk` | `Editor/Audio/SoundDesk.h` | What the editor itself plays: the running game, and sounds that somebody listens to |
| `SoundCheck` | `Editor/Audio/SoundCheck.h` | What a scene would sound like, in numbers |

## To make something sound

- **Files** in the project's folder are assets of the kind Sound, whatever their sample rate. More than two channels become two. A
  sound is read whole and held in memory if it is short, and streamed if it is longer than 10 s; its `LoadType` can say which. A
  streamed one costs next to no memory, a held one 192 KB for each second and channel. With a `LoopStart`, a sound that loops
  continues from there: music has an opening that is heard only once.
- **`Sound.Create`** makes such a file out of tones, for an agent that has none: each has a frequency it may glide away from, a shape
  (sine, triangle, square, saw, noise), a loudness, an attack and a release. That is enough for beeps, jumps, crashes and small
  tunes; the games in `tests/Proof` have no others.
- **A `SoundSource`** is a sound that belongs to an entity: the hum of a machine, the music of a level. It is played from the
  start of the game if its `IsPlaying` is set. In space it comes from where the entity is; with `IsInSpace` off it is the
  same everywhere, and needs no `Transform`.
- **A one-off sound**, a shot, a click, is played by the game's code with `AudioAccess::Play`, at a place or without one.
- **A `SoundListener`** is where the game is heard from. Without one it is the camera that the picture is drawn from.

An agent does it with `Component.Add` and hears it with `Sound.Check`, which says for a scene that is not running what it
would sound like: how loud on each side and in each group over time, when each sound starts and ends, and what is probably a
mistake. With a `Path` it saves what it heard as a WAV file. In a running game `Sound.Read` says what is played now,
`Sound.Levels` how loud it was, and `Sound.SetGroup` changes a group.

## A game's code

```cpp
SoundHandle shot = step.Audio.Play({.Sound = m_Shot, .At = muzzle, .Volume = 0.8f});
if (!step.Audio.IsPlaying(m_Alarm)) …
step.Audio.SetGroupVolume("Music", 0.3f, 2); // Within two seconds.

source.Play();             // A SoundSource, from its beginning.
source.IsPlaying = false;  // Ends it, within its FadeSeconds. The game sees it turn false when the sound is over.
```

- A handle belongs to one game. A component is the right place for it: a new game starts with a new copy of the scene, so it
  is empty then. A member of the plugin would keep it into the next game.
- **The system "Sound" is the last of a step.** What the systems before it play starts with that step. What systems after it
  play is heard one step later. A system of a plugin that says neither `After` nor `Before` comes at the end: give it `.Before =
  "Sound"`.
- `Prepare` reads a sound before it is needed. What the scene's sources name is read with the first step.
- Footsteps: `Animator` reports the events of its clips (`ANIMATION.md`), and a script plays a sound for each in its
  `OnEvent`, a system by reading them there. Scripts call the same functions under `Sound` (`LUA_API.md`).

## How loud

The volume of a sound is a product: its own, its fade, its group's, the overall one (`Audio.Volume`, which a game calls
"Master"), and what its distance leaves. Up to `Near` that is all of it, from `Far` on nothing. Between them, `Natural`
halves it with each doubling of the distance, as outdoors, and fades to nothing toward `Far`; `Linear` falls evenly.

Left and right follow from the direction. The sum of their squares stays the same, so nothing gets louder or softer while it
passes; straight ahead each side has 0.71 of it. What is closer than `Near` moves toward the center, so a sound that goes
through the listener does not jump. Only the direction to the side matters: there is no difference between front and behind,
above and below.

**Flat games**: depth is ignored, and right is +X. A scene is flat if its `PhysicsRules`
say so, or, without any, if its camera looks along -Z without perspective. `Near` and `Far` are then measured from the center
of the picture. A game that wants no distance at all turns `IsInSpace` off.

**Too many**: at most `Audio.MaxSounds` (64) are heard at once. If there are more, those with the lower `Priority` are left out
first, and of equal ones the softest, so mostly the farthest. They continue unheard, and come back in the right place when there
is space. One that is heard already counts as a quarter louder, or two equally loud ones would take turns. Sounds below -80 dB,
and those beyond their `Far`, are not mixed and take nobody's place. Music needs a higher `Priority`.

**Too loud**: when everything together would be louder than a file can be, all of it is turned down just before, only as far
as needed, and comes back within a second. `TurnedDown` in the levels says when that happens. What is not too loud is not
changed: a sound with volume 1 and 48000 samples a second comes out bit for bit.

## A game's time

All of it follows the steps of the game. A step of 1/60 s mixes 800 frames, whether anybody hears them or not, and what a
game is told about its sounds comes from its steps, never from the speakers. So without speakers the same game gives the same
samples to the last bit, and a test, or `Sound.Check`, needs neither time nor a device. The mixer works in blocks of 32
frames; volumes and places move in straight lines across a step.

With speakers, they do the mixing, exactly when they need more, with what the game has said by then. When the game is late,
held up or too slow, its sounds continue without a gap.

- **Paused**, everything fades out within 10 ms and later resumes from the same place. Single steps are silent.
- **Stopped**, by the game or because an entity is gone, a sound fades out within 10 ms, so it does not click.
- A game in the editor that runs slower than real time sounds as it should but lags behind; sounds that its code plays then
  come late.

## What may be heard

**Nothing here opens a device unless it is told to.** `AudioWorld` and `AudioMixer` have no way to do it; only whoever makes
`Speakers` has.

| | |
|---|---|
| `editor` with its window | plays aloud: the running game, and sounds that somebody listens to. `Play with Sound` in the menu Game turns the game's sound off |
| `--headless`, `--mcp`, `--hidden` | silent. `--sound` allows sound. Without it `Sound.Play` says so |
| Tests | silent, whatever they do. `TestStarter` and the test programs set `ENGINE_NO_SOUND`, with which no device is opened, not even in the editors they start |

The speakers are only open while there is something to hear, and five seconds longer. When a device is unplugged, or there is
none, the game continues, `Sound.Read` says why it is silent, and the device is tried again every three seconds. All of that
is on a thread of its own.

A game that is simulated is also heard from its own listener or camera, not from where the viewport's camera is.

Lines and icons for sources are in the viewport like those of lamps: the inner circle is `Near`, the outer one `Far`.

## Limits

| | |
|---|---|
| Files | WAV (8 to 32 bits, also floating point), FLAC, MP3. **No OGG**: see below |
| Length | 24 hours streamed, 5 minutes held |
| Rate | 1,000 to 384,000 samples a second. Everything is mixed at 48,000 |
| Sounds at once | 256 heard, 4096 started |
| Groups | 32, none inside another |
| Pitch | 0.05 to 16 |
| Output | Left and right. No surround, and no difference between front and behind |
| Delay | 2.7 ms in the mixer, plus that of the device, which was not measured |
| Damaged files | give a message or play as far as they can be read. A streamed file that disappears while it plays goes silent |

**Not there**: echo and reverb, walls that muffle, the Doppler effect, filters, recording. None of them is in the brief. The
mixer is one function for each sound and one for each group, so an effect of a group would have a clear place.

**OGG Vorbis** would need one more decoder: `stb_vorbis` (public domain or MIT, one file, from the same people as `stb_image`),
or Xiph's `libogg` and `libvorbis` (BSD, two libraries). miniaudio can use either. The work is a day at most: an entry in
`Dependencies.cmake`, one more backend in `SoundDecoder`, the file extension in the importer, and tests. The user has to
agree to the library first.

**An exported game** is heard through one `Speakers` (`Engine/Player`), with everything a scene or a script plays. While its
window is minimized the sound is paused with it. Sounds are in the pack as they are, so music is streamed from there.

## Tests

`UnitTests.Sound` has files and the mixer, `UnitTests.Audio` whole games, `UnitTests.SoundCommands` what agents and people do
in the editor. All of them look at the samples: how loud each side is at a distance, that a loop has no seam, that nothing
clicks (no step from one sample to the next that the sound does not have itself), that the same comes out twice, however it
is cut into pieces. The tones are calculated in the tests; `tools/MakeSoundSamples.py` writes the short FLAC and MP3 files
bit by bit into `tests/Unit/SoundSamples.h`. `Speakers` are tested with a simulated device.

`python tools/MakeSoundRoom.py <new folder> <editor.exe>` makes a project to listen to.

`RenderTests.Interface` has a picture of the window with a source, `WindowSound.png`, which was looked at.

## Speed

A build for release, `TestStarter UnitTests --test-case="What sound costs" --no-skip`, on 24 December 2026, on a Ryzen 7
7800X3D that had other work to do as well. A step is 1/60 s, so 16.7 ms long:

| Scene | |
|---|---|
| A step without a sound | 0.005 ms |
| 64 sounds with 48000 samples a second, at their own speed | 0.11 ms, at most 0.26 |
| 64 sounds at another speed, or with another rate, like 44100 | 2.0 ms, at most 2.8 |
| 64 sounds three times as fast | 5.1 ms, at most 7.2 |
| 1000 sounds at another speed, of which 64 are heard | 2.2 ms, at most 3.7 |
| 8 streamed WAV files, read in the step itself | 0.02 ms, at most 3.2 |

With speakers, nearly all of it is on their thread and not in the step, and so is the reading of streamed files. With
many sounds at once, files with 48000 samples a second save the most time.
