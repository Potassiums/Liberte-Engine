"""Writes tests/Proof/Islands/Build.json: a figure that runs, jumps and pushes crates from island to island to a light."""
import itertools
import math

from ProofGame import Steps, WHITE, glide, linear, note, run

do = Steps()
do('Project_Create', Folder='$Folder', Name='Islands')
wasd = [{'Control': 'D', 'Part': 'X'}, {'Control': 'A', 'Part': 'X', 'Scale': -1}, {'Control': 'W', 'Part': 'Y'}, {'Control': 'S', 'Part': 'Y', 'Scale': -1},
        {'Control': 'Right', 'Part': 'X'}, {'Control': 'Left', 'Part': 'X', 'Scale': -1}, {'Control': 'Up', 'Part': 'Y'}, {'Control': 'Down', 'Part': 'Y', 'Scale': -1},
        {'Control': 'GamepadLeftX', 'Part': 'X'}, {'Control': 'GamepadLeftY', 'Part': 'Y'}]
do('Project_Set', Values={'StartScene': 'Scenes/Main.scene', 'Audio.Groups': [{'Name': 'Music', 'Volume': 0.35}, {'Name': 'Effects', 'Volume': 0.8}],
    'CollisionLayers': [{'Name': 'Ground'}, {'Name': 'Loose'}],
    'Input.Actions': [{'Name': 'Move', 'Kind': 'Vector', 'Bindings': wasd},
        {'Name': 'Look', 'Kind': 'Vector', 'Bindings': [{'Control': 'MouseX', 'Part': 'X'}, {'Control': 'MouseY', 'Part': 'Y'}]},
        {'Name': 'Look Stick', 'Kind': 'Vector', 'Bindings': [{'Control': 'GamepadRightX', 'Part': 'X'}, {'Control': 'GamepadRightY', 'Part': 'Y'}]},
        {'Name': 'Jump', 'Bindings': [{'Control': 'Space'}, {'Control': 'GamepadSouth'}]}]})

# --- how it sounds ---
do('Sound_Create', Path='Sounds/Jump.wav', Tones=[glide(280, 620, 0.16, volume=0.4)])
do('Sound_Create', Path='Sounds/Hit.wav', Tones=[glide(900, 120, 0.2, 'Noise', 0.5), glide(180, 60, 0.22, 'Sine', 0.45)])
do('Sound_Create', Path='Sounds/Fall.wav', Tones=[glide(500, 90, 0.6, volume=0.4)])
do('Sound_Create', Path='Sounds/Plate.wav', Tones=[glide(140, 80, 0.12, 'Sine', 0.7), {'Start': 0.05, **glide(420, 420, 0.25, 'Triangle', 0.25)}])
do('Sound_Create', Path='Sounds/Crystal.wav', Tones=run([79, 83, 86, 91], 0.05, 0.4, 'Sine', 0.24))
do('Sound_Create', Path='Sounds/Open.wav', Tones=run([55, 62, 67, 71, 74, 79], 0.09, 0.9, 'Triangle', 0.16))
do('Sound_Create', Path='Sounds/Win.wav', Tones=run([67, 71, 74, 79, 83, 86, 91], 0.11, 0.7, 'Triangle', 0.18))
# Slow chords that go over into each other.
pad = []
for i, chord in enumerate([[48, 55, 64, 71], [45, 52, 60, 67], [41, 48, 57, 64], [43, 50, 59, 62]]):
    for n in chord: pad.append({'Start': i * 5, 'Frequency': note(n), 'Seconds': 5, 'Shape': 'Triangle', 'Volume': 0.13, 'Attack': 1.2, 'Release': 1.4})
    for j, n in enumerate([chord[2] + 12, chord[3] + 12, chord[1] + 24, chord[3] + 12]): pad.append({'Start': i * 5 + 0.6 + j * 1.1, 'Frequency': note(n), 'Seconds': 1.1, 'Shape': 'Sine', 'Volume': 0.1, 'Release': 1.0})
do('Sound_Create', {'Tune': 'Asset'}, Path='Sounds/Tune.wav', Tones=pad)

# --- what it is made of ---
def material(name, color, keep=True, **values):
    do('Asset_Create', {name + ' Material': 'Asset'}, Path=f'Materials/{name}.material', Values={'Color': linear(color) + [1], **values})
material('Grass', '#6fae4a', Roughness=0.95)
material('Rock', '#8d7f74', Roughness=0.9)
material('Stone', '#c9c2b4', Roughness=0.7)
material('Wood', '#a8713e', Roughness=0.75)
material('Iron', '#c4c8cf', Roughness=0.32, Metallic=1)
material('Gold', '#f0bb4a', Roughness=0.25, Metallic=1)
material('Red', '#d8402f', Roughness=0.4)
material('White', '#f2efe8', Roughness=0.45)
material('Dark', '#23262e', Roughness=0.3)
material('Blue', '#2f7fd8', Roughness=0.35)
material('Crystal', '#58e6ff', Roughness=0.08, Emission=linear('#38c8ff'), EmissionStrength=2.5)
material('Plate', '#d08a2a', Roughness=0.4, Metallic=0.8)
material('Sea', '#0c3a55', Roughness=0.12)
material('Leaves', '#4f9440', Roughness=0.95)
material('Plate On', '#5be37a', Roughness=0.4, Emission=linear('#3de06a'), EmissionStrength=2)
do('Asset_Create', {'Beam Material': 'Asset'}, Path='Materials/Beam.material', Values={'Mode': 'Transparent', 'IsTwoSided': True, 'Color': [1, 0.85, 0.45, 0.35], 'Emission': [1, 0.75, 0.3], 'EmissionStrength': 3})
do('Asset_Create', {'Shine': 'Asset'}, Path='Effects/Shine.particles')
do('Particles_AddEmitter', Effect='$Shine', From='Sparks', Name='Sparks')

def form(name, form_, place, parent=None, keep=None, stuff='Stone', turn=None, pivot='Base', **measures):
    more = {}
    if parent: more['Parent'] = '$' + parent
    if turn: more['Rotation'] = turn
    do('Mesh_CreateShape', keep or name, Form=form_, Name=name, Measures=measures, Pivot=pivot, Position=place, Material=f'${stuff} Material', **more)
    return keep or name
def solid(*names, **fields): do('Component_Add', Entities=['$' + n for n in names], Component='Collider', Fields=fields)
def fit(*names, **more): do('Collider_Fit', Entities=['$' + n for n in names], **more)
def script(name, on, **values): do('Script_Attach', Entities=['$' + on], Script=f'Scripts/{name}.lua', **({'Values': values} if values else {}))
for name in ('Player', 'Eye', 'Rules', 'Crystal', 'Plate', 'Platform', 'Checkpoint', 'Returns', 'Goal', 'Menu'):
    do('Script_Create', Path=f'Scripts/{name}.lua', Text=f'@Scripts/{name}.lua')

# --- the light ---
do('Entity_Create', 'Sky', Name='Sky', Components={'Atmosphere': {'Haze': 1.4, 'Distance': 12, 'Clouds': 0.6, 'GroundColor': linear('#2c5f7d'), 'ShadowDistance': 90, 'ShadowSoftness': 0.04}, 'PostProcessing': {'Bloom': 0.12, 'Occlusion': 0.9, 'OcclusionRadius': 0.8}})
do('Atmosphere_SetSun', Entity='$Sky', Height=34, IsAfternoon=True, TurnsNorth=True, Turn=-50)
do('Entity_Create', Name='Music', Components={'SoundSource': {'Sound': '$Tune', 'IsPlaying': True, 'Loops': True, 'IsInSpace': False, 'Group': 'Music', 'Priority': 10}})

do('Mesh_CreateShape', Form='Rectangle', Name='Sea', Rotation=[0, 0, 0], Measures={'Width': 1000, 'Depth': 1000}, Pivot='Middle', Position=[0, -18, -26], Material='$Sea Material')

# --- islands: a round top of grass on rock that hangs down ---
def island(name, x, z, radius, top=0.0):
    do('Entity_Create', name, Name=name, Components={'Transform': {'Position': [x, top, z]}})
    form('Grass', 'Cylinder', [0, -0.6, 0], name, name + ' Grass', 'Grass', Radius=radius, Height=0.6, Slices=28)
    form('Rock', 'Cone', [0, -0.6, 0], name, name + ' Rock', 'Rock', turn=[180, 0, 0], Radius=radius * 0.96, Height=radius * 1.1, Slices=14, HeightParts=3)
    do('Component_Add', Entities=[f'${name} Grass', f'${name} Rock'], Component='Collider', Fields={'Layer': 'Ground'})
    do('Collider_Fit', Entities=[f'${name} Grass', f'${name} Rock'], Shape='Convex')
    # It is touched anywhere on the island, and whoever comes back to it does so at the edge, away from what stands there.
    edge = radius * 0.83
    do('Entity_Create', name + ' Point', Name=name + ' Point', Parent='$' + name, Components={'Transform': {'Position': [0, 1, edge]}, 'Collider': {'Shape': 'Box', 'Center': [0, 0, -edge], 'Size': [radius * 1.4, 2, radius * 1.4], 'IsTrigger': True}})
    script('Checkpoint', name + ' Point')
def tree(at, x, z, size=1.0):
    do('Entity_Create', f'{at} Tree {x}', Name='Tree', Parent='$' + at, Components={'Transform': {'Position': [x, 0, z], 'Scale': [size] * 3}})
    k = f'{at} Tree {x}'
    form('Trunk', 'Cylinder', [0, 0, 0], k, k + ' Trunk', 'Wood', Radius=0.16, Height=1.4, Slices=10)
    for i, (r, y, h) in enumerate(((1.1, 1.0, 1.7), (0.85, 1.9, 1.5), (0.55, 2.8, 1.2))):
        form('Leaves', 'Cone', [0, y, 0], k, f'{k} Leaves {i}', 'Leaves', Radius=r, Height=h, Slices=12)
    if at in ('Start', 'Middle', 'Far'): solid(k + ' Trunk', Layer='Ground'); fit(k + ' Trunk')
island('Start', 0, 0, 9)
island('Middle', 0, -26, 7)
island('Far', 0, -52, 8, 1.5)
for at, x, z, s in (('Start', -6.2, 2.5, 1.2), ('Start', 6.4, 3.0, 0.95), ('Start', -6.6, 5.0, 1.4), ('Middle', -5.2, 2.2, 1.0), ('Far', 5.6, 2.6, 1.3), ('Far', -6.0, 0.5, 1.1)): tree(at, x, z, s)
def stone(at, i, x, z, size, turn): # Half in the ground.
    form('Stone', 'Sphere', [x, -0.1, z], at, f'{at} Stone {i}', 'Rock', turn=[0, turn, 0], pivot='Middle', Radius=size, Across=7, Up=5)
    do('Component_Set', Entities=[f'${at} Stone {i}'], Component='Transform', Values={'Scale': [1.25, 0.75, 1]})
    solid(f'{at} Stone {i}'); fit(f'{at} Stone {i}', Shape='Convex')
for at, i, x, z, size, turn in (('Start', 1, 7.4, -1.2, 0.55, 20), ('Start', 2, 6.7, -2.0, 0.35, 70), ('Start', 3, -7.6, -1.4, 0.7, 45), ('Middle', 1, -4.4, -3.6, 0.6, 10), ('Middle', 2, 5.6, 1.4, 0.45, 80),
        ('Far', 1, -5.4, 4.0, 0.65, 30), ('Far', 2, 5.9, -2.8, 0.8, 55)): stone(at, i, x, z, size, turn)
# Far away, only to be looked at.
for i, (x, y, z, r) in enumerate(((-46, -4, -48, 9), (52, 3, -70, 12), (-30, 9, -108, 10), (34, -7, -24, 6), (12, -2, -130, 14))):
    do('Entity_Create', f'Islet {i}', Name='Islet', Components={'Transform': {'Position': [x, y, z]}})
    form('Grass', 'Cylinder', [0, -0.6, 0], f'Islet {i}', f'Islet {i} Grass', 'Grass', Radius=r, Height=0.6, Slices=24)
    form('Rock', 'Cone', [0, -0.6, 0], f'Islet {i}', f'Islet {i} Rock', 'Rock', turn=[180, 0, 0], Radius=r * 0.96, Height=r * 1.2, Slices=11, HeightParts=2)
    for x_, z_, s in ((-0.4, 0.2, 2.2), (0.35, -0.3, 2.8), (0.1, 0.5, 1.8)): tree(f'Islet {i}', round(x_ * r, 2), round(z_ * r, 2), s)

# --- things that move ---
form('Bridge', 'Box', [0, -0.35, -14.1], None, 'Bridge', 'Stone', Width=2.6, Height=0.35, Depth=10.4)
form('Plate', 'Cylinder', [3.6, 0, -2.6], None, 'Plate', 'Dark', Radius=1.25, Height=0.06, Slices=28)
form('Top', 'Cylinder', [0, 0.06, 0], 'Plate', 'Plate Top', 'Plate', Radius=1.05, Height=0.1, Slices=28)
do('Component_Add', Entities=['$Plate'], Component='Collider', Fields={'Shape': 'Box', 'Center': [0, 0.35, 0], 'Size': [1.5, 0.5, 1.5], 'IsTrigger': True})
do('Component_Add', Entities=['$Bridge'], Component='Collider'); fit('Bridge')
do('Component_Add', Entities=['$Bridge'], Component='RigidBody', Fields={'Kind': 'Kinematic'})
script('Plate', 'Plate', Bridge='$Bridge')
def crate(name, x, y, z, size=1.0, mass=12, stuff='Wood', friction=0.5):
    form('Crate', 'Box', [x, y, z], None, name, stuff, pivot='Middle', Width=size, Height=size, Depth=size)
    for i, (a, b) in enumerate(((-1, -1), (1, -1), (-1, 1), (1, 1))): # A frame of iron along its upright edges.
        form('Edge', 'Box', [a * size / 2, 0, b * size / 2], name, f'{name} Edge {i}', 'Iron', pivot='Middle', Width=0.09, Height=size + 0.02, Depth=0.09)
    solid(name, Friction=friction, Layer='Loose'); do('Component_Set', Entities=['$' + name], Component='Collider', Values={'Size': [size] * 3})
    do('Component_Add', Entities=['$' + name], Component='RigidBody', Fields={'Mass': mass})
crate('Crate', 3.6, 0.5, 0.6, mass=26, friction=0.9); script('Returns', 'Crate')
for i, (x, y, z) in enumerate(((-3.4, 0.5, -3.6), (-4.5, 0.5, -3.6), (-3.95, 1.5, -3.6))): crate(f'Pile {i}', x, y, z, 1.0, 40, friction=0.9); script('Returns', f'Pile {i}')
form('Post', 'Cylinder', [0, 0, -25.6], None, 'Post', 'Iron', Radius=0.28, Height=1.1, Slices=20)
solid('Post'); fit('Post')
form('Bar', 'Box', [0, 0.55, -25.6], None, 'Bar', 'Red', pivot='Middle', Width=9.6, Height=0.3, Depth=0.3)
for i, x in enumerate((-3.6, -1.2, 1.2, 3.6)): form('Stripe', 'Box', [x, 0, 0], 'Bar', f'Stripe {i}', 'White', pivot='Middle', Width=0.7, Height=0.32, Depth=0.32)
solid('Bar'); do('Component_Set', Entities=['$Bar'], Component='Collider', Values={'Size': [9.6, 0.3, 0.3]})
do('Component_Add', Entities=['$Bar'], Component='RigidBody', Fields={'Kind': 'Kinematic', 'AngularVelocity': [0, 75, 0]})
form('Platform', 'Cylinder', [0, 0, -35], None, 'Platform', 'Blue', Radius=1.5, Height=0.35, Slices=28)
form('Rim', 'Torus', [0, 0.3, 0], 'Platform', 'Platform Rim', 'Gold', MajorRadius=1.5, MinorRadius=0.07, MajorSlices=36, MinorSlices=8)
solid('Platform'); fit('Platform', Shape='Convex')
do('Component_Add', Entities=['$Platform'], Component='RigidBody', Fields={'Kind': 'Kinematic'})
script('Platform', 'Platform', Way=[0, 1.2, -7.4], Seconds=3.2, Rest=1.2)
for row in range(3):
    for i in range(4 - row):
        crate(f'Wall {row} {i}', -1.8 + row * 0.6 + i * 1.2, 1.5 + 0.55 + row * 1.1, -51.5, 1.1, 5, 'White' if (row + i) % 2 else 'Wood')

# --- what is looked for ---
h, w = 0.55, 0.3
eight = {'Points': [], 'Triangles': []}
for a, b, up in itertools.product((-1, 1), (-1, 1), (-1, 1)):
    p = [[a * w, 0, 0], [0, 0, b * w], [0, up * h, 0]]
    if a * b * up > 0: p[0], p[1] = p[1], p[0]
    n = len(eight['Points']); eight['Points'] += p; eight['Triangles'].append([n, n + 1, n + 2])
do('Mesh_Write', 'Crystal', Name='Crystal', Mesh=eight, Materials=['$Crystal Material'], Position=[-3.95, 4.1, -3.6])
do('Component_Add', Entities=['$Crystal'], Component='Collider', Fields={'Shape': 'Sphere', 'Radius': 0.7, 'IsTrigger': True})
do('Component_Add', Entities=['$Crystal'], Component='PointLight', Fields={'Color': [0.35, 0.8, 1], 'Intensity': 6, 'Range': 5, 'CastsShadows': False})
script('Crystal', 'Crystal')
do('Prefab_Create', {'Crystal Prefab': 'Prefab'}, Entity='$Crystal', Path='Prefabs/Crystal.prefab')
for i, at in enumerate(([0, 1.3, -14], [4.2, 1.1, -28.4], [0, 2.5, -38.9], [0, 2.8, -54.2])): do('Prefab_Place', Prefab='$Crystal Prefab', Name=f'Crystal {i + 2}', Position=at)

# --- the end ---
do('Entity_Create', 'Goal', Name='Goal', Components={'Transform': {'Position': [0, 1.5, -57.2]}, 'Collider': {'Shape': 'Box', 'Center': [0, 1, 0], 'Size': [1.6, 2, 1.6], 'IsTrigger': True}})
form('Ring', 'Torus', [0, 0.05, 0], 'Goal', 'Goal Ring', 'Gold', MajorRadius=1.25, MinorRadius=0.12, MajorSlices=40, MinorSlices=10)
form('Beam', 'Cylinder', [0, 0, 0], 'Goal', 'Beam', 'Beam', Radius=1.1, Height=14, Slices=32)
do('Component_Set', Entities=['$Beam'], Component='MeshRenderer', Values={'CastsShadows': False})
do('Entity_Create', Name='Goal Lamp', Parent='$Goal', Components={'Transform': {'Position': [0, 1.5, 0]}, 'PointLight': {'Color': [1, 0.75, 0.35], 'Intensity': 60, 'Range': 12, 'CastsShadows': False}})
script('Goal', 'Goal')

# --- who is steered ---
do('Entity_Create', 'Player', Name='Player', Components={'Transform': {'Position': [0, 0.85, 5]}, 'Collider': {'Shape': 'Capsule', 'Radius': 0.4, 'Height': 1.6}, 'Character': {'StepHeight': 0.35, 'Strength': 220}})
do('Entity_Create', 'Look', Name='Look', Parent='$Player')
form('Trunk', 'Capsule', [0, -0.42, 0], 'Look', 'Body Trunk', 'White', Radius=0.34, Length=0.28)
form('Belt', 'Torus', [0, -0.08, 0], 'Look', 'Belt', 'Red', MajorRadius=0.335, MinorRadius=0.05, MajorSlices=28, MinorSlices=8)
form('Head', 'Sphere', [0, 0.32, 0], 'Look', 'Head', 'White', Radius=0.36, Across=24, Up=16)
form('Visor', 'Sphere', [0, 0.38, -0.12], 'Look', 'Visor', 'Dark', Radius=0.29, Across=24, Up=16)
do('Component_Set', Entities=['$Visor'], Component='Transform', Values={'Scale': [1.02, 0.62, 1]})
for name, x in (('Left Eye', -0.1), ('Right Eye', 0.1)): form(name, 'Sphere', [x, 0.5, -0.375], 'Look', name, 'Crystal', Radius=0.045)
form('Aerial', 'Cylinder', [0, 1.0, 0.05], 'Look', 'Aerial', 'Iron', Radius=0.018, Height=0.28, Slices=8)
form('Tip', 'Sphere', [0, 1.25, 0.05], 'Look', 'Tip', 'Red', Radius=0.055)
for name, x in (('Left Foot', -0.17), ('Right Foot', 0.17)):
    form(name, 'Sphere', [x, -0.78, -0.04], 'Player', name, 'Dark', Radius=0.16)
    do('Component_Set', Entities=['$' + name], Component='Transform', Values={'Scale': [0.85, 0.7, 1.3]})
script('Player', 'Player')
do('Entity_Create', 'Camera', Name='Camera', Components={'Transform': {'Position': [0, 4, 13]}, 'Camera': {'FieldOfView': 55}})
script('Eye', 'Camera', Target='$Player')
do('Entity_Create', 'Rules', Name='Rules'); script('Rules', 'Rules')

# --- what is written over it ---
def text(name, parent, words, low, size, box, color=WHITE, align='Left', anchor='TopLeft'):
    do('Interface_Create', name, Kind='Text', Parent='$' + parent, Name=name, Text=words, TopLeft=low, Size=box, Anchor=anchor)
    do('Component_Set', Entities=['$' + name], Component='Text', Values={'Size': size, 'Color': color, 'Align': align, 'HasEvenDigits': True, 'ShadowOffset': [0, 2], 'ShadowColor': [0, 0, 0, 0.5]})
do('Interface_Create', 'Numbers', Kind='Canvas', Name='Numbers')
do('Interface_SetPurpose', Canvases=['$Numbers'], For='HeadsUpDisplay')
do('Interface_Create', 'Jewel', Kind='Panel', Parent='$Numbers', Name='Jewel', TopLeft=[62, 60], Size=[34, 34], Anchor='TopLeft')
do('Component_Set', Entities=['$Jewel'], Component='Image', Values={'Color': linear('#58e6ff') + [1], 'Gradient': 'Plain', 'Radius': 5, 'Border': 0, 'Shadow': 18, 'ShadowColor': linear('#58e6ff') + [0.8]})
do('Component_Set', Entities=['$Jewel'], Component='Box', Values={'Rotation': 45})
text('Found', 'Numbers', '0 / 5', [122, 46], 46, [260, 60])
text('Time', 'Numbers', '0:00.0', [1600, 46], 46, [260, 60], align='Right', anchor='TopRight')
text('Hint', 'Numbers', 'W A S D run   Space jumps   The mouse looks around', [460, 980], 28, [1000, 40], [1, 1, 1, 0.85], 'Middle', 'Bottom')
def menu(name, purpose, title, lines, buttons):
    do('Interface_Create', name, Kind='Canvas', Name=name)
    do('Interface_SetPurpose', Canvases=['$' + name], For=purpose)
    do('Component_Set', Entities=['$' + name], Component='Canvas', Values={'Color': linear('#0c1a2c') + [0.55]})
    script('Menu', name)
    text(name + ' Title', name, title, [360, 260], 110, [1200, 150], align='Middle', anchor='Top')
    for i, (key, words) in enumerate(lines): text(key, name, words, [460, 430 + i * 80], 56, [1000, 76], align='Middle', anchor='Top')
    for i, words in enumerate(buttons):
        do('Interface_Create', name + words, Kind='Button', Parent='$' + name, Name=words, Text=words, TopLeft=[790, 560 + i * 96], Size=[340, 78])
        do('Component_Set', Entities=['$' + name + words], Component='Image', Values={'Color': linear('#1c8fe0' if i == 0 else '#24405c') + [1], 'Gradient': 'Plain', 'Radius': 16})
menu('Pause', 'PauseMenu', 'Pause', [], ['Go On', 'Play Again', 'Quit'])
menu('Won', 'GameOver', 'You reached the light', [('Won Time', '0:00.0')], ['Play Again', 'Quit'])
do('Scene_Save', Path='Scenes/Main.scene')
do('Project_Save')
do.write('Islands')
