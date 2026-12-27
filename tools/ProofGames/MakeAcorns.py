"""Writes tests/Proof/Acorns/Build.json: a flat game in which a fox runs home and gathers acorns on the way."""
import math
import random

from ProofGame import Steps, WHITE, glide, linear, note, run

do = Steps()
random.seed(5)
do('Project_Create', Folder='$Folder', Name='Acorns', Scene='Flat')
keys = lambda *names: [{'Control': n} for n in names]
do('Project_Set', Values={'StartScene': 'Scenes/Main.scene', 'Audio.Groups': [{'Name': 'Music', 'Volume': 0.4}, {'Name': 'Effects', 'Volume': 0.8}],
    'CollisionLayers': [{'Name': 'Ground'}],
    'Input.Actions': [{'Name': 'Run', 'Kind': 'Axis', 'Bindings': [{'Control': 'D'}, {'Control': 'A', 'Scale': -1}, {'Control': 'Right'}, {'Control': 'Left', 'Scale': -1},
            {'Control': 'GamepadLeftX'}, {'Control': 'GamepadRight'}, {'Control': 'GamepadLeft', 'Scale': -1}]},
        {'Name': 'Jump', 'Bindings': keys('Space', 'W', 'Up', 'GamepadSouth')}]})

# --- how it sounds ---
do('Sound_Create', Path='Sounds/Jump.wav', Tones=[glide(330, 760, 0.12, 'Square', 0.16)])
do('Sound_Create', Path='Sounds/Land.wav', Tones=[glide(160, 90, 0.06, 'Triangle', 0.35)])
do('Sound_Create', Path='Sounds/Acorn.wav', Tones=run([83, 88], 0.06, 0.18, 'Square', 0.15))
do('Sound_Create', Path='Sounds/Squash.wav', Tones=[glide(500, 110, 0.16, 'Square', 0.2), glide(1200, 200, 0.08, 'Noise', 0.2)])
do('Sound_Create', Path='Sounds/Hurt.wav', Tones=[glide(420, 130, 0.28, 'Saw', 0.25)])
do('Sound_Create', Path='Sounds/Lantern.wav', Tones=run([67, 72, 79], 0.07, 0.3, 'Triangle', 0.3))
do('Sound_Create', Path='Sounds/Over.wav', Tones=run([64, 60, 57, 52], 0.18, 0.4, 'Triangle', 0.4))
do('Sound_Create', Path='Sounds/Won.wav', Tones=run([67, 72, 76, 79, 84, 88], 0.09, 0.4, 'Square', 0.15) + run([48, 55, 60], 0.0, 1.0, 'Triangle', 0.18))
tune, beat = [], 60 / 112
bass = [48, 45, 41, 43]
tops = [[72, None, 76, 79, 76, None, 72, None], [69, None, 72, 76, 72, None, 69, 71], [65, None, 69, 72, 69, None, 72, 74], [74, None, 71, 67, 71, None, 74, None]]
for bar in range(8):
    at, low, line = bar * 4 * beat, bass[bar % 4], tops[bar % 4]
    for i in range(4):
        tune.append({'Start': round(at + i * beat, 4), 'Frequency': note(low + (12 if i % 2 else 0)), 'Seconds': round(beat * 0.6, 4), 'Shape': 'Triangle', 'Volume': 0.3, 'Release': 0.12})
        tune.append({'Start': round(at + (i + 0.5) * beat, 4), 'Frequency': 6000, 'EndFrequency': 5000, 'Seconds': 0.03, 'Shape': 'Noise', 'Volume': 0.05, 'Release': 0.02})
    for i, n in enumerate(line):
        if n: tune.append({'Start': round(at + i * beat / 2, 4), 'Frequency': note(n + (5 if bar == 6 and i > 4 else 0)), 'Seconds': round(beat * 0.45, 4), 'Shape': 'Square', 'Volume': 0.1, 'Release': 0.12})
do('Sound_Create', {'Tune': 'Asset'}, Path='Sounds/Tune.wav', Tones=tune)

# --- pictures: one letter is a pixel ---
C = {'k': '#2b1d2e', 'o': '#e8772e', 'O': '#c4551f', 'y': '#f7a14b', 'w': '#fff1dc', 'e': '#1a1220', 'd': '#5b2b26',
     'g': '#7cc04b', 'G': '#4f9a43', 'h': '#b4e06a', 'b': '#8a5a3c', 'B': '#6d4330', 'n': '#a87350', 's': '#9a948c', 'S': '#6f6a70',
     'p': '#c78b4e', 'P': '#8f5b34', 'q': '#e3b26c', 't': '#5d8f6b', 'T': '#3f6b57', 'l': '#8fc28a',
     'm': '#5fc7c0', 'M': '#3a97a0', 'i': '#a5f0e2', 'r': '#e0405a', 'R': '#a82a4a', 'f': '#ffd45e', 'F': '#ff9c3a', 'x': '#fff7c2', 'u': '#6a5f8f', 'U': '#4d4675'}
def blank(w, h): return [['.'] * w for _ in range(h)]
def draw(into, rows, x=0, y=0, flip=False):
    for j, row in enumerate(rows):
        for i, c in enumerate(row[::-1] if flip else row):
            if c != '.' and 0 <= y + j < len(into) and 0 <= x + i < len(into[0]): into[y + j][x + i] = c
    return into
def outline(p, c='k'):
    h, w = len(p), len(p[0])
    out = [r[:] for r in p]
    for y in range(h):
        for x in range(w):
            if p[y][x] == '.' and any(0 <= y + b < h and 0 <= x + a < w and p[y + b][x + a] != '.' for a, b in ((1, 0), (-1, 0), (0, 1), (0, -1))): out[y][x] = c
    return out
def sheet(name, frames, keep, pivot=(0.5, 0), clips=None, **more):
    rows = [[''.join(r) for r in f] for f in frames]
    used = sorted({c for f in rows for r in f for c in r if c != '.'})
    do('Sheet_Draw', {keep: 'Asset'}, Path=f'Pictures/{name}.png', Frames=[{'Rows': r} for r in rows], Colors={c: C[c] for c in used}, PixelsPerMeter=16, Pivot=list(pivot))
    values = {'Sheet.Clips': clips} if clips else {}
    values.update(more)
    if values: do('Asset_Set', Asset='$' + keep, Values=values)

# The fox, facing right.
HEAD = ['..o...o..', '..oo.oo..', '.oooooooo', '.ooooeooo', '.oooowwwe', '.ooowwww.', '..oooww..']
BODY = ['..yyyyyyy.', '.ooooooooo', 'oooooooooo', 'ooooooooww', '.OOoooowww', '..OOOOwww.']
TAIL = [['oo...', 'ooo..', 'wooo.', 'wwooo', '.wwoo'], ['.....', 'oo...', 'oooo.', 'wwooo', '.wwoo']]
def fox(legs, bob=0, tail=0, ears=0):
    p = blank(20, 18)
    draw(p, TAIL[tail], 1, 6 + bob); draw(p, BODY, 4, 8 + bob); draw(p, HEAD, 10, 2 + bob + ears)
    for x, length in legs: draw(p, ['O'] * (length - 1) + ['d'], x, 13 + bob)
    for x, length in legs: draw(p, ['O'] * (length - 1) + ['d'], x + 1, 13 + bob)
    return outline(p)
still = [(6, 4), (11, 4)]
FOX = [fox(still), fox([(6, 3), (11, 3)], 1), fox([(5, 4), (12, 3)], 0, 1), fox([(7, 3), (10, 4)], 0, 0), fox([(8, 4), (9, 3)], 0, 1), fox([(6, 3), (12, 4)], 0, 0),
       fox([(4, 3), (13, 2)], -1, 1), fox([(7, 3), (11, 3)], 0, 0, -1)]
sheet('Fox', FOX, 'Fox Picture', clips=[{'Name': 'Stand', 'Frames': [0, 0, 0, 1], 'Rate': 4}, {'Name': 'Run', 'Frames': [2, 3, 4, 5], 'Rate': 12},
    {'Name': 'Jump', 'Frames': [6]}, {'Name': 'Fall', 'Frames': [7]}])
# A slime, flat and high.
def slime(h, w):
    p = blank(16, 14)
    for y in range(h):
        half = w / 2 * math.sqrt(max(0, 1 - ((h - 1 - y) / h) ** 2)) if y < h - 1 else w / 2 - 0.5
        for x in range(16):
            if abs(x - 7.5) <= half: p[13 - h + y][x] = 'M' if y > h * 0.62 else 'm'
    draw(p, ['ii', 'i.'], 4, 15 - h)
    for x in (5, 9): draw(p, ['e', 'e'], x, 13 - h // 2 - 1)
    return outline(p)
flat = blank(16, 14); draw(flat, ['..mmmmmmmm..', '.MMeMMMMeMM.'], 2, 11)
sheet('Slime', [slime(9, 12), slime(8, 13), slime(7, 14), slime(8, 13), outline(flat)], 'Slime Picture', clips=[{'Name': 'Walk', 'Frames': [0, 1, 2, 3], 'Rate': 7}, {'Name': 'Flat', 'Frames': [4]}])
ACORN = ['....P....', '....P....', '..PPPPP..', '.PpPpPpP.', '.pPpPpPp.', '..qyyyF..', '..qyyyF..', '..qyyyF..', '...yyF...', '....F....']
def shine(at):
    p = draw(blank(12, 12), ACORN, 1, 1)
    for y in range(12):
        for x in range(12):
            if p[y][x] in 'qyF' and x + y == at: p[y][x] = 'x'
    return outline(p)
sheet('Acorn', [shine(-1), shine(11), shine(12), shine(13), shine(14)], 'Acorn Picture', (0.5, 0.5), clips=[{'Name': 'Shine', 'Frames': [0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4], 'Rate': 14}])
# A puff, for whatever goes away.
puffs = []
for i in range(5):
    p = blank(16, 16)
    for k in range(8):
        a = k * math.pi / 4 + 0.3; d = 1.5 + i * 1.35; r = 2.6 - i * 0.5
        for y in range(16):
            for x in range(16):
                if math.hypot(x - 7.5 - math.cos(a) * d, y - 7.5 - math.sin(a) * d) < r: p[y][x] = 'x' if (k + i) % 3 else 'w'
    puffs.append(p)
sheet('Puff', puffs, 'Puff Picture', (0.5, 0.5), clips=[{'Name': 'Puff', 'Frames': [0, 1, 2, 3, 4], 'Rate': 20, 'Loops': False}])
HEART = ['.rr...rr.', 'rwrr.rrrr', 'rrrrrrrrr', 'rrrrrrrRR', '.rrrrrRR.', '..rrrRR..', '...rRR...', '....R....']
grey = [r.replace('r', 'u').replace('R', 'U').replace('w', 'u') for r in HEART]
sheet('Heart', [outline(draw(blank(11, 10), HEART, 1, 1))], 'Heart Picture', (0.5, 0.5)); sheet('Lost', [outline(draw(blank(11, 10), grey, 1, 1))], 'Lost Picture', (0.5, 0.5))
# The lantern on its post, off and on.
def lantern(lit):
    p = blank(12, 24)
    draw(p, ['PP'] * 14 + ['PPPP'], 5, 9); draw(p, ['....kk....', '..kkkkkk..'], 1, 1)
    a, b = ('x', 'f') if lit else ('u', 'U')
    draw(p, [b + a * 4 + b] * 2 + [b * 6] * 3 + ['kkkkkk'], 3, 3)
    return outline(p)
sheet('Lantern', [lantern(False), lantern(True)], 'Lantern Picture')
# A hollow tree to come home to.
p = blank(48, 56)
for y in range(56):
    for x in range(48):
        trunk = 11 + max(0, y - 44) * 0.7
        if y > 22 and abs(x - 23.5) < trunk: p[y][x] = 'B' if (x * 7 + y // 5 * 3) % 9 == 0 else ('n' if x < 17 else 'b')
        if math.hypot((x - 23.5) / 1.0, (y - 42) / 1.35) < 8 or (y > 42 and abs(x - 23.5) < 8 and y < 55): p[y][x] = 'e' if math.hypot(x - 23.5, (y - 42) / 1.35) > 6.4 and y <= 42 or abs(x - 23.5) > 6.4 else ('F' if y > 38 else 'k')
for cx, cy, r in ((23, 12, 12), (11, 18, 10), (36, 18, 10), (17, 24, 8), (31, 24, 8)):
    for y in range(56):
        for x in range(48):
            d = math.hypot(x - cx, y - cy)
            if d < r: p[y][x] = 'h' if d < r * 0.45 and x + y < cx + cy - r * 0.25 else ('g' if x + y < cx + cy + r * 0.35 else 'G')
sheet('Home', [outline(p)], 'Home Picture')
# Tiles: grass on earth, a plank, thorns, and what grows on the grass.
def earth(stones=False):
    p = [['b'] * 16 for _ in range(16)]
    for _ in range(9): x, y = random.randrange(15), random.randrange(16); p[y][x] = p[y][x + 1] = 'B'
    for _ in range(5): p[random.randrange(16)][random.randrange(16)] = 'n'
    if stones: draw(p, ['.ss.', 'sssS', '.SS.'], 3, 4); draw(p, ['.ss', 'sSS'], 10, 10)
    return p
def grass(left=False, right=False):
    p = earth()
    for x in range(16):
        deep = 4 + [0, 1, 2, 1, 0, 0, 1, 1, 0, 2, 1, 0, 1, 2, 1, 0][x]
        for y in range(deep): p[y][x] = 'h' if y == 0 else ('g' if y < deep - 1 else 'G')
    for on, x, inner in ((left, 0, 1), (right, 15, 14)):
        if on:
            for y in range(1, 16): p[y][x] = 'G' if y < 6 else 'B'
            p[0][x] = '.'; p[1][x] = 'g'
    return p
def plank(kind):
    p = blank(16, 16)
    for x in range(16):
        for y, c in enumerate('qppP'): p[y][x] = c
    for x in (5, 12): p[1][x] = p[2][x] = 'P'
    if kind == 0: p[0][0] = '.'
    if kind == 2: p[0][15] = '.'
    return p
thorn = blank(16, 16)
for cx in (2, 7, 12):
    for y in range(9):
        for x in range(16):
            if abs(x - cx - 0.5) < (y + 1) * 0.31: thorn[7 + y][x] = 'S' if x > cx else 's'
tuft = draw(blank(16, 16), ['..h.....h...', '.gh..g..hg..', '.gG.hg.gGg.h', 'gGGgGGgGGGgG'], 2, 12)
flower = draw(blank(16, 16), ['..r.......', '.rfr...x..', '..r...xfx.', '..G....x..', '.GG.g..G..', '..GgG.gG..'], 3, 10)
mushroom = draw(blank(16, 16), ['..rrrr..', '.rwrrwr.', 'rrrrrrRR', '..wwww..', '..wwqw..'], 4, 11)
sheet('Tiles', [grass(), grass(left=True), grass(right=True), grass(True, True), earth(), earth(True), plank(0), plank(1), plank(2), outline(thorn), tuft, flower, mushroom], 'Tiles',
    **{'Sheet.TileShapes': [{'Frames': [9], 'Points': [[1, 9], [15, 9], [15, 16], [1, 16]]}]})
sheet('Nut', [shine(-1)], 'Nut Picture', (0.5, 0.5))
lift = blank(48, 8)
for x in range(48):
    for y, c in enumerate('qpppP'): lift[y][x] = c
for x in (0, 1, 46, 47):
    for y in range(6): lift[y][x] = 'S' if y else 's'
sheet('Lift', [lift], 'Lift', (0.5, 1))

# What lies far behind. It goes on without a seam: all waves in it end where they began.
W, H = 256, 144
def ridge(base, waves, x): return base + sum(a * math.sin(2 * math.pi * n * x / W + s) for a, n, s in waves)
def far(name, top, body, edge, trees=0, seed=1):
    p = blank(W, H); r = random.Random(seed)
    line = [ridge(*top, x) for x in range(W)]
    for x in range(W):
        for y in range(H):
            if y > line[x]: p[y][x] = edge if y < line[x] + 2 else body
    for i in range(trees):
        cx = int((i + 0.5 + r.uniform(-0.3, 0.3)) * W / trees); size = r.randint(14, 26); ground = int(line[cx % W]) + 3
        for y in range(size):
            half = (y % (size // 3 + 1)) * 0.32 + y * 0.18
            for x in range(-9, 10):
                if abs(x) <= half and 0 <= ground - size + y < H: p[ground - size + y][(cx + x) % W] = edge if x < -half + 1.5 else body
    sheet(name, [p], name + ' Picture', (0.5, 0))
C.update({'1': '#8fb7c9', '2': '#a5cbd6', '3': '#6d9fae', '4': '#7fb2ba', '5': '#4d8285', '6': '#5f9893'})
far('Mountains', (46, [(14, 2, 0.4), (7, 5, 1.0), (3, 11, 2.0)]), '1', '2')
far('Hills', (56, [(8, 3, 1.3), (4, 7, 0.2)]), '3', '4', 11, 3)
far('Wood', (66, [(5, 2, 2.2), (3, 5, 0.7)]), '5', '6', 15, 8)
def cloud():
    p = blank(48, 18)
    for cx, cy, r in ((12, 12, 6), (21, 8, 8), (31, 10, 7), (39, 13, 5)):
        for y in range(16):
            for x in range(48):
                if math.hypot(x - cx, y - cy) < r: p[y][x] = 'w'
    return p
sheet('Cloud', [cloud()], 'Cloud', (0.5, 0.5))

# --- the level, x to the right and y up, a cell is a metre ---
ground, planks, thorns, grows = {}, {}, {}, {}
def land(x0, x1, top, low=-3):
    for x in range(x0, x1 + 1):
        for y in range(low, top + 1): ground[x, y] = 1
def board(x0, x1, y):
    for x in range(x0, x1 + 1): planks[x, y] = 6 if x == x0 else 8 if x == x1 else 7
land(-12, -1, 12)
land(0, 18, 2); land(12, 18, 3)
land(22, 34, 2); board(25, 28, 5)
land(35, 38, 0); board(36, 37, 4)
land(39, 50, 3); land(44, 46, 5)
land(61, 75, 2); board(64, 66, 5); board(68, 70, 7); board(72, 74, 9); land(76, 80, 4)
land(84, 100, 3); land(101, 114, 12)
for x in (35, 36, 37, 38): thorns[x, 1] = 9
for x in (89, 90): thorns[x, 4] = 9
acorns = [(6, 4), (8, 4), (14, 5), (20.6, 7.4), (25.5, 7), (26.5, 7), (27.5, 7), (36.5, 6), (45, 7), (53.8, 7), (56.2, 7), (58.6, 7), (65, 7), (69, 9), (73, 11), (78, 6), (82.6, 8.4), (90, 7.4)]
slimes = [(30, 3), (48, 4), (69, 3), (94, 4)]
tiles = {}
for (x, y) in ground:
    if (x, y + 1) not in ground:
        left, right = (x - 1, y) not in ground, (x + 1, y) not in ground
        tiles[x, y] = 3 if left and right else 1 if left else 2 if right else 0
        if (x, y + 1) not in thorns and 0 <= x <= 100 and random.random() < 0.42: grows[x, y + 1] = random.choice((10, 10, 10, 11, 12))
    else: tiles[x, y] = 5 if random.random() < 0.13 else 4
LETTERS = '0123456789ABC'
def tilemap(name, cells, layer, **collider):
    parts = {'TileMap': {'Texture': '$Tiles', 'Layer': layer}}
    if collider: parts['Collider'] = {'Shape': 'Tiles', **collider}
    do('Entity_Create', name, Name=name, Components=parts)
    xs, ys = [x for x, _ in cells], [y for _, y in cells]
    rows = [''.join(LETTERS[cells[x, y]] if (x, y) in cells else '.' for x in range(min(xs), max(xs) + 1)) for y in range(max(ys), min(ys) - 1, -1)]
    do('TileMap_Write', Entity='$' + name, At=[min(xs), max(ys)], Rows=rows, Legend={c: i for i, c in enumerate(LETTERS) if any(c in r for r in rows)})

for name in ('Fox', 'Eye', 'Rules', 'Slime', 'Acorn', 'Puff', 'Lift', 'Lantern', 'Home', 'Menu'): do('Script_Create', Path=f'Scripts/{name}.lua', Text=f'@Scripts/{name}.lua')
def script(name, on, **values): do('Script_Attach', Entities=['$' + on], Script=f'Scripts/{name}.lua', **({'Values': values} if values else {}))

# What the flat scene begins with: its camera, one colour behind everything, and flat physics.
do('Entity_Find', {'Eye': 'Entities.0.Entity'}, Name='Camera')
do('Entity_Find', {'Background': 'Entities.0.Entity'}, Name='Background')
do('Entity_Find', {'Physics': 'Entities.0.Entity'}, Name='Physics')
do('Component_Set', Entities=['$Background'], Component='Sky', Values={'Color': linear('#d3ecec')})
do('Component_Set', Entities=['$Physics'], Component='PhysicsRules', Values={'Gravity': [0, -38, 0]})
do('Component_Set', Entities=['$Eye'], Component='Camera', Values={'PixelsPerMeter': 16})
do('Component_Set', Entities=['$Eye'], Component='Transform', Values={'Position': [9, 5.4, 10]})
def behind(name, bottom, layer): # As wide as three pictures and more, so that the camera never sees an end.
    do('Entity_Create', name, Name=name, Parent='$Eye', Components={'Transform': {'Position': [0, bottom, -14]},
        'SpriteRenderer': {'Texture': '$' + name + ' Picture', 'Size': [64, 9], 'Fill': 'Tiled', 'Layer': layer}})
behind('Mountains', -4.6, -40); behind('Hills', -5.4, -30); behind('Wood', -6.2, -20)
do('Entity_Create', 'Clouds', Name='Clouds', Parent='$Eye', Components={'Transform': {'Position': [0, 0, -14]}})
for i, (x, y, size, seen) in enumerate(((-5, 3.4, 1, 0.9), (2.5, 2.3, 0.75, 0.7), (7, 3.9, 1.25, 0.95))):
    for k in (-1, 0, 1, 2):
        do('Entity_Create', Name='Cloud', Parent='$Clouds', Components={'Transform': {'Position': [x + 16 * k, y, 0]},
            'SpriteRenderer': {'Texture': '$Cloud', 'Color': [1, 1, 1, seen], 'Size': [3 * size, 1.125 * size], 'Layer': -38}})

# --- the level ---
tilemap('Ground', tiles, 0, Layer='Ground')
tilemap('Boards', planks, 0, Layer='Ground', IsOneWay=True)
tilemap('Thorns', thorns, 1, IsTrigger=True)
tilemap('Grass', grows, 2)
def flat(name, picture, x, y, layer=3, script_=None, body=None, **collider):
    parts = {'Transform': {'Position': [x, y, 0]}, 'SpriteRenderer': {'Texture': '$' + picture, 'Layer': layer}}
    if collider: parts['Collider'] = collider
    if body: parts['RigidBody'] = body
    do('Entity_Create', name, Name=name, Components=parts)
    if script_: script(script_, name)
flat('Fox', 'Fox Picture', 3.5, 3, 6, Shape='Capsule', Radius=0.32, Height=0.86, Center=[0, 0.43, 0])
do('Component_Add', Entities=['$Fox'], Component='SpriteAnimator', Fields={'Playing': 'Stand'})
do('Component_Add', Entities=['$Fox'], Component='Character', Fields={'MaxSlope': 50, 'StepHeight': 0.2})
script('Fox', 'Fox')
script('Eye', 'Eye', Target='$Fox', Right=101)
do('Entity_Create', 'Puff', Name='Puff', Components={'SpriteRenderer': {'Texture': '$Puff Picture', 'Layer': 8}, 'SpriteAnimator': {'Playing': 'Puff'}})
script('Puff', 'Puff')
do('Prefab_Create', Entity='$Puff', Path='Prefabs/Puff.prefab')
do('Entity_Delete', Entities=['$Puff'])
def many(name, places, make):
    make(places[0])
    do('Prefab_Create', {name + ' Prefab': 'Prefab'}, Entity='$' + name + ' 1', Path=f'Prefabs/{name}.prefab')
    for i, (x, y) in enumerate(places[1:]): do('Prefab_Place', Prefab=f'${name} Prefab', Name=f'{name} {i + 2}', Position=[x, y, 0])
def first_acorn(at):
    flat('Acorn 1', 'Acorn Picture', *at, 4, 'Acorn', Shape='Sphere', Radius=0.42, IsTrigger=True)
    do('Component_Add', Entities=['$Acorn 1'], Component='SpriteAnimator', Fields={'Playing': 'Shine'})
def first_slime(at):
    flat('Slime 1', 'Slime Picture', *at, 5, 'Slime', body={'Kind': 'Kinematic'}, Shape='Box', Size=[0.8, 0.55, 1], Center=[0, 0.3, 0], IsTrigger=True)
    do('Component_Add', Entities=['$Slime 1'], Component='SpriteAnimator', Fields={'Playing': 'Walk'})
many('Acorn', acorns, first_acorn); many('Slime', slimes, first_slime)
flat('Lift', 'Lift', 52.6, 4, 3, 'Lift', body={'Kind': 'Kinematic'}, Shape='Box', Size=[3, 0.4, 1], Center=[0, -0.2, 0], IsOneWay=True, Layer='Ground')
for i, (x, y) in enumerate(((40.5, 4), (77.5, 5))):
    flat(f'Lantern {i + 1}', 'Lantern Picture', x, y, 3, 'Lantern', Shape='Box', Size=[0.8, 1.5, 1], Center=[0, 0.75, 0], IsTrigger=True)
flat('Home', 'Home Picture', 97, 4, 2, 'Home', Shape='Box', Size=[0.8, 1.4, 1], Center=[0, 0.7, 0], IsTrigger=True)
do('Entity_Create', 'Rules', Name='Rules', Components={'SoundSource': {'Sound': '$Tune', 'Group': 'Music', 'IsPlaying': True, 'Loops': True, 'IsInSpace': False}})
script('Rules', 'Rules')

# --- what is on the screen ---
DARK, LIGHT = linear('#2b1d2e') + [1], [1, 1, 1, 0.55]
def text(name, parent, words, low, size, box, color=WHITE, align='Left', anchor='TopLeft'):
    do('Interface_Create', name, Kind='Text', Parent='$' + parent, Name=name, Text=words, TopLeft=low, Size=box, Anchor=anchor)
    do('Component_Set', Entities=['$' + name], Component='Text', Values={'Size': size, 'Color': color, 'Align': align, 'HasEvenDigits': True, 'ShadowOffset': [0, 3], 'ShadowColor': LIGHT if color == DARK else [0.02, 0.01, 0.03, 0.6]})
def picture(name, texture, low, size):
    do('Interface_Create', name, Kind='Panel', Parent='$Numbers', Name=name, TopLeft=low, Size=size, Anchor='TopLeft')
    do('Component_Set', Entities=['$' + name], Component='Image', Values={'Texture': '$' + texture, 'Color': WHITE, 'Radius': 0, 'Border': 0})
do('Interface_Create', 'Numbers', Kind='Canvas', Name='Numbers')
do('Interface_SetPurpose', Canvases=['$Numbers'], For='HeadsUpDisplay')
for i in range(3): picture(f'Heart {i + 1}', 'Heart Picture', [48 + i * 74, 44], [66, 60])
picture('Nut', 'Nut Picture', [48, 124], [60, 60])
text('Found', 'Numbers', '0 / 0', [122, 122], 46, [300, 60], DARK)
text('Time', 'Numbers', '0:00', [1612, 44], 46, [260, 60], DARK, align='Right', anchor='TopRight')
def menu(name, purpose, title, lines, buttons):
    do('Interface_Create', name, Kind='Canvas', Name=name)
    do('Interface_SetPurpose', Canvases=['$' + name], For=purpose)
    do('Component_Set', Entities=['$' + name], Component='Canvas', Values={'Color': linear('#2b1d2e') + [0.55]})
    script('Menu', name)
    text(name + ' Title', name, title, [360, 250], 120, [1200, 160], align='Middle', anchor='Top')
    for i, (key, words, size) in enumerate(lines): text(key, name, words, [360, 420 + i * 70], size, [1200, 70], align='Middle', anchor='Top')
    for i, words in enumerate(buttons):
        do('Interface_Create', name + words, Kind='Button', Parent='$' + name, Name=words, Text=words, TopLeft=[790, 580 + i * 96], Size=[340, 78], Anchor='Top')
        do('Component_Set', Entities=['$' + name + words], Component='Image', Values={'Color': linear('#d9622a' if i == 0 else '#5a4257') + [1], 'Gradient': 'Plain', 'Radius': 14})
menu('Title', 'MainMenu', 'Acorns', [('Help', 'A and D run, Space jumps, Esc pauses', 34)], ['Play', 'Quit'])
menu('Pause', 'PauseMenu', 'Pause', [], ['Go On', 'Play Again', 'Quit'])
menu('Over', 'GameOver', 'Out of hearts', [], ['Play Again', 'Quit'])
menu('Won', 'GameOver', 'Home at last', [('Won Found', '', 48), ('Won Time', '', 48)], ['Play Again', 'Quit'])
do('Scene_Save', Path='Scenes/Main.scene')
do('Project_Save')
do.write('Acorns')
