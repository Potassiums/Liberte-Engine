# Files next to the editor

The build copies this folder to `Resources` next to the program, deletes files there that no longer exist here, and has the editor
compile the shaders of the starters into their `.Shaders` folders.

- `Start`: the images of the splash screen and the projects menu. **The artwork and the logo belong to Liberté Engine.**
  Everybody may look at them here. Using them elsewhere needs the owner's permission: the MIT license of the engine does not
  cover them. The editor also runs without them, with plain backgrounds.
  - `Splash.jpg`: the artwork without its wireframe. `Wireframe.png`: only the lines. `WireframeLight.png`: the same lines,
    glowing. `EyeGlow.png`: the light of the iris on black, which is blended additively
  - `Glass.jpg`: a part of the artwork, for the strip on the left of the projects menu
  - `Logo.png`: its lettering is dark and needs a light background
  - `PlayArea.jpg`: rendered by the engine
- `Starters/PlayArea`: what a new 3D project starts with. `PlayArea.glb` is made by `tools/MakePlayArea.py`, `Mannequin.glb` by
  `tools/MakeMannequin.py`. The materials and `Grid.shader`, which draws their lines, were made in the editor
