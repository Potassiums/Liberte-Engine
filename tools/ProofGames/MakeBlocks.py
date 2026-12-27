"""Writes tests/Proof/Blocks/Build.json: falling blocks, with a score, the next piece, sound and a way to begin again."""
import itertools

from ProofGame import Steps, linear, note, run

do = Steps()
do('Project_Create', Folder='$Folder', Name='Blocks')
keys = lambda *names: [{'Control': n} for n in names]
do('Project_Set', Values={
    'StartScene': 'Scenes/Main.scene', 'Window.Width': 1280, 'Window.Height': 720,
    'Audio.Groups': [{'Name': 'Music', 'Volume': 0.5}, {'Name': 'Effects', 'Volume': 0.8}],
    'Input.Actions': [
        {'Name': 'Left', 'Bindings': keys('Left', 'A', 'GamepadLeft')},
        {'Name': 'Right', 'Bindings': keys('Right', 'D', 'GamepadRight')},
        {'Name': 'Down', 'Bindings': keys('Down', 'S', 'GamepadDown')},
        {'Name': 'Turn', 'Bindings': keys('Up', 'W', 'X', 'GamepadSouth')},
        {'Name': 'Turn Back', 'Bindings': keys('Z', 'Y', 'LeftControl', 'GamepadEast')},
        {'Name': 'Drop', 'Bindings': keys('Space', 'GamepadUp')}]})

# --- how it sounds ---
do('Sound_Create', Path='Sounds/Move.wav', Tones=[{'Frequency': 520, 'EndFrequency': 380, 'Seconds': 0.045, 'Shape': 'Triangle', 'Volume': 0.35, 'Release': 0.03}])
do('Sound_Create', Path='Sounds/Turn.wav', Tones=[{'Frequency': 420, 'EndFrequency': 700, 'Seconds': 0.07, 'Shape': 'Triangle', 'Volume': 0.35, 'Release': 0.05}])
do('Sound_Create', Path='Sounds/Land.wav', Tones=[
    {'Frequency': 170, 'EndFrequency': 60, 'Seconds': 0.14, 'Shape': 'Sine', 'Volume': 0.8, 'Attack': 0.001, 'Release': 0.12},
    {'Frequency': 1800, 'EndFrequency': 400, 'Seconds': 0.05, 'Shape': 'Noise', 'Volume': 0.2, 'Attack': 0.001, 'Release': 0.05}])
do('Sound_Create', Path='Sounds/Row.wav', Tones=run([72, 76, 79, 84], 0.055, 0.2, volume=0.22))
do('Sound_Create', Path='Sounds/Four.wav', Tones=run([72, 76, 79, 84, 88, 91, 96], 0.06, 0.32, volume=0.2) + run([60, 67, 72], 0.0, 0.8, 'Triangle', 0.15))
do('Sound_Create', Path='Sounds/Over.wav', Tones=run([67, 63, 60, 55, 48], 0.17, 0.45, 'Triangle', 0.5))
# A tune of its own: eight bars, broken chords over a bass that walks.
tune = []
beat = 60 / 132
chords = [[57, 60, 64, 69], [53, 57, 60, 65], [55, 59, 62, 67], [52, 56, 59, 64], [57, 60, 64, 69], [50, 53, 57, 62], [52, 56, 59, 64], [57, 60, 64, 69]]
melody = [[76, None, 72, 74], [77, 76, 72, None], [74, None, 79, 77], [76, 71, 68, None], [72, 76, 81, None], [77, 74, 69, 72], [71, None, 76, 68], [69, None, None, None]]
for bar, (chord, line) in enumerate(zip(chords, melody)):
    at = bar * 4 * beat
    for i in range(16):
        tune.append({'Start': round(at + i * beat / 4, 4), 'Frequency': note(chord[[0, 2, 1, 3][i % 4]] + 12), 'Seconds': round(beat / 4, 4), 'Shape': 'Triangle', 'Volume': 0.13, 'Release': 0.08})
    for i in range(4):
        tune.append({'Start': round(at + i * beat, 4), 'Frequency': note(chord[0] - 12 + (7 if i % 2 else 0)), 'Seconds': round(beat * 0.8, 4), 'Shape': 'Sine', 'Volume': 0.3, 'Attack': 0.01, 'Release': 0.15})
        if line[i]:
            tune.append({'Start': round(at + i * beat, 4), 'Frequency': note(line[i]), 'Seconds': round(beat * 0.95, 4), 'Shape': 'Square', 'Volume': 0.09, 'Attack': 0.01, 'Release': 0.25})
do('Sound_Create', {'Tune': 'Asset'}, Path='Sounds/Tune.wav', Tones=tune)

# --- how it looks ---
colors = {'I': '#2fd6f5', 'O': '#ffd23e', 'T': '#b45cff', 'S': '#4be36b', 'Z': '#ff4d5e', 'J': '#4a7dff', 'L': '#ff9a3c'}
for kind, color in colors.items():
    do('Asset_Create', Path=f'Materials/{kind}.material', Values={'Color': linear(color) + [1], 'Roughness': 0.28, 'Emission': linear(color), 'EmissionStrength': 0.2})
do('Asset_Create', {'Ghost Material': 'Asset'}, Path='Materials/Ghost.material', Values={'Mode': 'Transparent', 'Color': [0.7, 0.8, 1, 0.16], 'Roughness': 0.6, 'Emission': [0.25, 0.32, 0.5], 'EmissionStrength': 0.35})
do('Asset_Create', Path='Materials/Flash.material', Values={'Color': [1, 1, 1, 1], 'Emission': [1, 1, 1], 'EmissionStrength': 4})
do('Asset_Create', {'Frame Material': 'Asset'}, Path='Materials/Frame.material', Values={'Color': linear('#5b68b0') + [1], 'Roughness': 0.4, 'Emission': linear('#5b68b0'), 'EmissionStrength': 0.25})
do('Sheet_Draw', {'Cell': 'Asset'}, Path='Pictures/Cell.png', Frames=[{'Rows': ['+' * 16] + ['+' + '.' * 14 + '+'] * 14 + ['+' * 16]}], Colors={'+': '#2a3056', '.': '#141830'})
do('Asset_Create', {'Back Material': 'Asset'}, Path='Materials/Back.material', Values={'ColorTexture': '$Cell', 'Roughness': 0.8, 'EmissionTexture': '$Cell', 'Emission': [1, 1, 1], 'EmissionStrength': 0.5})

do('Asset_Create', {'Backdrop Material': 'Asset'}, Path='Materials/Backdrop.material', Values={'Color': linear('#2b3266') + [1], 'Roughness': 0.95})

# A cube whose edges catch the light: a point for each corner of each of its sides.
h, b = 0.48, 0.41
points, index = [], {}
for corner in itertools.product((-1, 1), repeat=3):
    for axis in range(3):
        index[corner, axis] = len(points)
        points.append([s * (h if a == axis else b) for a, s in enumerate(corner)])
faces = []
for axis in range(3):
    u, v = (axis + 1) % 3, (axis + 2) % 3
    for side in (-1, 1):
        def corner(a, b_):
            c = [0, 0, 0]; c[axis], c[u], c[v] = side, a, b_
            return index[tuple(c), axis]
        faces.append([corner(-1, -1), corner(1, -1), corner(1, 1), corner(-1, 1)])
    for a, b_ in itertools.product((-1, 1), repeat=2): # The edges along this axis.
        c0, c1 = [0, 0, 0], [0, 0, 0]
        c0[axis], c1[axis] = -1, 1
        for c in (c0, c1): c[u], c[v] = a, b_
        faces.append([index[tuple(c0), u], index[tuple(c1), u], index[tuple(c1), v], index[tuple(c0), v]])
for corner in itertools.product((-1, 1), repeat=3): faces.append([index[corner, a] for a in range(3)])
triangles = []
for f in faces:
    p = [points[i] for i in f]
    e, g = [p[1][i] - p[0][i] for i in range(3)], [p[2][i] - p[0][i] for i in range(3)]
    n = [e[1] * g[2] - e[2] * g[1], e[2] * g[0] - e[0] * g[2], e[0] * g[1] - e[1] * g[0]]
    if sum(n[i] * p[0][i] for i in range(3)) < 0: f = f[::-1]
    triangles += [[f[0], f[i], f[i + 1]] for i in range(1, len(f) - 1)]
cube = {'Points': points, 'Triangles': triangles}
do('Mesh_Write', 'Block', Name='Block', Mesh=cube, Materials=['$Frame Material'])
do('Prefab_Create', Entity='$Block', Path='Prefabs/Block.prefab')
do('Entity_Delete', Entities=['$Block'])
do('Mesh_Write', 'Ghost', Name='Ghost', Mesh=cube, Materials=['$Ghost Material'])
do('Component_Set', Entities=['$Ghost'], Component='MeshRenderer', Values={'CastsShadows': False})
do('Prefab_Create', Entity='$Ghost', Path='Prefabs/Ghost.prefab')
do('Entity_Delete', Entities=['$Ghost'])

do('Entity_Create', 'Board', Name='Board')
do('Mesh_CreateShape', 'Floor', Form='Box', Name='Floor', Parent='$Board', Measures={'Width': 11, 'Height': 0.5, 'Depth': 1.2}, Position=[0, -0.5, 0], Material='$Frame Material')
for name, x in (('Left Wall', -5.25), ('Right Wall', 5.25)):
    do('Mesh_CreateShape', name, Form='Box', Name=name, Parent='$Board', Measures={'Width': 0.5, 'Height': 20.3, 'Depth': 1.2}, Position=[x, 0, 0], Material='$Frame Material')
do('Mesh_CreateShape', 'Back', Form='Rectangle', Name='Back', Parent='$Board', Measures={'Width': 10, 'Depth': 20}, Pivot='Middle', Position=[0, 10, -0.55], Rotation=[90, 0, 0], Material='$Back Material')
do('Component_Set', Entities=['$Floor', '$Left Wall', '$Right Wall', '$Back'], Component='MeshRenderer', Values={'CastsShadows': False}) # On what is far behind.
do('Mesh_CreateShape', Form='Rectangle', Name='Backdrop', Measures={'Width': 110, 'Depth': 70}, Pivot='Middle', Position=[0, 10, -9], Rotation=[90, 0, 0], Material='$Backdrop Material')
do('Entity_Create', Name='Next Place', Components={'Transform': {'Position': [10.65, 15.0, 0]}})
do('Entity_Create', Name='Camera', Components={'Transform': {'Position': [0, 10.4, 31]}, 'Camera': {'FieldOfView': 40}})
do('Entity_Create', Name='Lamp', Components={'Transform': {'Rotation': [-38, 28, 0]}, 'DirectionalLight': {'Color': [1, 0.95, 0.88], 'Intensity': 3.2, 'ShadowSoftness': 0.12}})
do('Entity_Create', Name='Glow Left', Components={'Transform': {'Position': [-15, 2, -2]}, 'PointLight': {'Color': [0.45, 0.25, 1], 'Intensity': 130, 'Range': 40, 'CastsShadows': False}})
do('Entity_Create', Name='Glow Right', Components={'Transform': {'Position': [15, 19, -2]}, 'PointLight': {'Color': [0.1, 0.6, 1], 'Intensity': 130, 'Range': 40, 'CastsShadows': False}})
do('Entity_Create', Name='Look', Components={'Sky': {'Color': linear('#141a3a')}, 'PostEffects': {'Tonemapper': 'Neutral', 'Bloom': 0.18, 'Occlusion': 0.6}})
do('Entity_Create', Name='Music', Components={'SoundSource': {'Sound': '$Tune', 'IsPlaying': True, 'Loops': True, 'IsInSpace': False, 'Group': 'Music', 'Priority': 10}})

# --- what is written beside it ---
white, grey = [1, 1, 1, 1], linear('#98a2cf') + [1]
panel = linear('#1b2145') + [0.85]
def text(name, parent, words, low, size, color=white, keep=None, align='Left', strong=False, box=None):
    do('Interface_Create', keep or name, Kind='Text', Parent=parent, Name=name, Text=words, TopLeft=low, Size=box or [260, round(size * 1.4)], Anchor='Top' if box else 'TopLeft')
    do('Component_Set', Entities=['$' + (keep or name)], Component='Label', Values={'Size': size, 'Color': color, 'Align': align, 'HasEvenDigits': True})
do('Interface_Create', 'Numbers', Kind='Canvas', Name='Numbers')
do('Interface_SetPurpose', Canvases=['$Numbers'], For='HeadsUpDisplay')
do('Interface_Create', 'Left Panel', Kind='Panel', Parent='$Numbers', Name='Left Panel', TopLeft=[300, 150], Size=[320, 540], Anchor='Middle')
do('Interface_Create', 'Right Panel', Kind='Panel', Parent='$Numbers', Name='Right Panel', TopLeft=[1300, 150], Size=[320, 300], Anchor='Middle')
for side in ('Left Panel', 'Right Panel'):
    do('Component_Set', Entities=['$' + side], Component='Picture', Values={'IsFilled': side == 'Left Panel', 'Color': panel, 'Radius': 18, 'Border': 2, 'BorderColor': linear('#4a558f') + [1]})
for i, (title, name) in enumerate((('SCORE', 'Score'), ('ROWS', 'Rows'), ('LEVEL', 'Level'), ('BEST', 'Best'))):
    text(name + ' Title', '$Left Panel', title, [30, 24 + i * 128], 24, grey)
    text(name, '$Left Panel', '0', [30, 54 + i * 128], 52)
text('Next Title', '$Right Panel', 'NEXT', [30, 24], 24, grey)

def menu(name, purpose, title, lines, buttons):
    do('Interface_Create', name, Kind='Canvas', Name=name)
    do('Interface_SetPurpose', Canvases=['$' + name], For=purpose)
    do('Component_Set', Entities=['$' + name], Component='Canvas', Values={'Color': linear('#0a0d22') + [0.72]})
    do('Script_Attach', Entities=['$' + name], Script='Scripts/Menu.lua')
    text(name + ' Title', '$' + name, title, [460, 270], 120, white, align='Middle', box=[1000, 160])
    y = 450
    for key, words, size, color in lines:
        text(key, '$' + name, words, [460, y], size, color, align='Middle', box=[1000, round(size * 1.4)])
        y += round(size * 1.4) + 6
    y = max(y + 30, 520)
    for i, words in enumerate(buttons):
        do('Interface_Create', name + words, Kind='Button', Parent='$' + name, Name=words, Text=words, TopLeft=[790, y + i * 96], Size=[340, 78])
        do('Component_Set', Entities=['$' + name + words], Component='Picture', Values={'Color': linear('#4a5bff' if i == 0 else '#2a3060') + [1], 'Gradient': 'Plain', 'Radius': 16})
do('Script_Create', Path='Scripts/Board.lua', Text='@Scripts/Board.lua')
do('Script_Create', Path='Scripts/Menu.lua', Text='@Scripts/Menu.lua')
do('Script_Attach', Entities=['$Board'], Script='Scripts/Board.lua')
menu('Title', 'MainMenu', 'BLOCKS', [('Help', 'Arrows move and turn, Space drops, Esc pauses', 30, grey)], ['Play', 'Quit'])
menu('Pause', 'PauseMenu', 'PAUSE', [], ['Go On', 'Play Again', 'Quit'])
menu('Over', 'GameOver', 'GAME OVER', [('Final Score', '0', 84, white), ('Final Best', 'Best 0', 32, grey)], ['Play Again', 'Quit'])
do('Scene_Save', Path='Scenes/Main.scene')
do('Project_Save')
do.write('Blocks')
