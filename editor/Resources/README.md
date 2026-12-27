# What lies beside the editor

The build copies this folder to `Resources` beside the program, takes out there what is gone from here, and has the editor
compile the shaders of the starters, into their `.Shaders`.

- `Start`: the pictures of the splash screen and of the projects menu. **The artwork and the logo belong to Liberté Engine.**
  Everybody may look at them here; using them elsewhere needs its owner's permission.
  - `Splash.jpg`: the artwork without its wireframe. `Wireframe.png`: the lines alone. `WireframeLight.png`: the same lines as
    they shine. `EyeGlow.png`: the light of the iris on black, which is added
  - `Glass.jpg`: a part of the artwork, for the strip at the left of the projects menu
  - `Logo.png`: its lettering is dark and needs a light ground
  - `PlayArea.jpg`: drawn by the engine
- `Starters/PlayArea`: what a new 3D project begins with. `PlayArea.glb` is made by `tools/MakePlayArea.py`, `Mannequin.glb` by
  `tools/MakeMannequin.py`. The materials and `Grid.shader`, which draws the lines on them, were made in the editor
