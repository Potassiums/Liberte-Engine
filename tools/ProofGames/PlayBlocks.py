"""Plays "Blocks" as a person would: looks at the board and presses keys, until it is full. Writes Play.json and Said.txt in tests/Proof/Blocks."""
from ProofGame import Player

game = Player('Blocks')
go, press, click, ask, numbers, shot = game.go, game.press, game.click, game.ask, game.numbers, game.shot


def tap(control, n=1):
    press(**{control: 1}); go(n); press(**{control: 0}); go(1)
LOOK = '''local b = World.Find("Board"):Script("Board")
local rows = {}
for y = 1, 24 do local t = {} for x = 1, 10 do t[x] = b.Rows[y][x] and "#" or "." end rows[y] = table.concat(t) end
local p = b.Piece
local out = table.concat(rows, "/") .. " " .. (p and p.Kind or "-") .. " " .. b.Lines .. " " .. b.Score
return out .. (World.Find("Over").Canvas.IsShown and " over" or " on")'''
def look():
    parts = ask(LOOK).split(' ')
    return parts[0].split('/'), parts[1], int(parts[2]), int(parts[3]), parts[4] == 'over'
P = {'I': ([(-1,0),(0,0),(1,0),(2,0)], (.5,-.5)), 'O': ([(0,0),(1,0),(0,1),(1,1)], (.5,.5)), 'T': ([(-1,0),(0,0),(1,0),(0,1)], (0,0)),
     'S': ([(-1,0),(0,0),(0,1),(1,1)], (0,0)), 'Z': ([(0,0),(1,0),(-1,1),(0,1)], (0,0)), 'J': ([(-1,0),(0,0),(1,0),(-1,1)], (0,0)), 'L': ([(-1,0),(0,0),(1,0),(1,1)], (0,0))}
def turned(kind, times):
    cells, (mx, my) = P[kind]
    for _ in range(times): cells = [(round(mx + (y - my)), round(my - (x - mx))) for x, y in cells]
    return cells
def best(rows, kind):
    top = None
    for times in range(1 if kind == 'O' else 4):
        cells = turned(kind, times)
        for x in range(-2, 13):
            fits = lambda y: all(1 <= x + cx <= 10 and y + cy >= 1 and rows[y + cy - 1][x + cx - 1] == '.' for cx, cy in cells)
            if not fits(20): continue
            y = 20
            while fits(y - 1): y -= 1
            grid = [list(r) for r in rows]
            for cx, cy in cells: grid[y + cy - 1][x + cx - 1] = '#'
            left = [r for r in grid if '.' in r]; full = 24 - len(left); left += [list('.' * 10)] * full
            heights = [max([i + 1 for i in range(24) if left[i][c] == '#'], default=0) for c in range(10)]
            holes = sum(1 for c in range(10) for i in range(heights[c]) if left[i][c] == '.')
            bumps = sum(abs(heights[i] - heights[i + 1]) for i in range(9))
            value = -0.51 * sum(heights) + 0.76 * full - 0.9 * holes - 0.18 * bumps
            if top is None or value > top[0]: top = (value, times, x)
    return top
go(30); click('TitlePlay'); go(2)
WANT = 12 # So many rows, and then it lets the blocks pile up.
pieces = 0
while True:
    rows, kind, lines, score, over = look()
    if over: break
    if kind == '-': go(4); continue
    pieces += 1
    if lines < WANT:
        value, times, x = best(rows, kind)
        for _ in range(times): tap('Up')
        # Turning may have moved it to the side: look where it is.
        at = ask('return World.Find("Board"):Script("Board").Piece.X')
        for _ in range(abs(int(at) - x)): tap('Left' if x < at else 'Right')
        if pieces == 20: shot('Middle')
    tap('Space'); go(3)
print('pieces', pieces, 'rows', lines, 'score', score)
go(30); shot('Over')
click('OverPlay Again'); go(5)
rows, kind, lines, score, over = look()
assert (lines, score, over) == (0, 0, False)
tap('Left'); tap('Space'); go(20)
press(Escape=1); go(1); press(Escape=0); go(20); shot('Pause')
click('PauseQuit'); assert go(2)['HasEnded']
game.finish()
