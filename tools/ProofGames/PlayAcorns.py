"""Plays "Acorns" as a person would: sees where the fox is, and presses keys. Writes Play.json and Said.txt in tests/Proof/Acorns."""
from ProofGame import Player

game = Player('Acorns')
go, press, click, ask, numbers, shot = game.go, game.press, game.click, game.ask, game.numbers, game.shot


def me(): return numbers('local f = World.Find("Fox") local at = f.WorldPosition return string.format("%.3f %.3f %d", at.x, at.y, f.Character.IsOnGround and 1 or 0)')
def slime(x): # The nearest, and how far it is.
    v = ask(f'local best for _, s in ipairs(World.FindAll("Slime*")) do if not s:Script("Slime").IsFlat and (not best or math.abs(s.WorldPosition.x - {x}) < math.abs(best.WorldPosition.x - {x})) then best = s end end return best and string.format("%.3f %.3f", best.WorldPosition.x, best.WorldPosition.y) or ""')
    return [float(k) for k in v.split()] if v else None
def state(): return numbers('local r = World.Find("Rules"):Script("Rules") return string.format("%d %d", r.Found, r.Hearts)')
def stuck(what): shot('Stuck'); raise SystemExit(f'{what}: at {me()}, found and hearts {state()}, step {game.step}')
def towards(x, near=0.12):
    d = x - me()[0]
    press(D=1 if d > near else 0, A=1 if d < -near else 0)
    return abs(d) <= near
def run_to(x, jump=None, hold=24, most=500):
    # `jump`: from which x on it jumps, once. `hold`: for how many steps the key is down.
    left = 0
    for _ in range(most):
        fx, fy, ground = me()
        if left > 0:
            left -= 1
            if left == 0: press(Space=0)
        if jump is not None and ground and fx >= jump: press(Space=1); left, jump = hold, None
        if towards(x) and ground and jump is None: break
        go(1)
    else: stuck(f'did not get to {x}')
    press(D=0, A=0, Space=0)
def squash():
    # Jumps when it is near enough, and steers so that it comes down on it.
    for _ in range(400):
        fx, fy, ground = me(); s = slime(fx)
        if s is None or abs(s[0] - fx) > 12: return
        if ground and abs(s[0] - fx) < 2.6: press(Space=1, D=int(s[0] > fx), A=int(s[0] < fx)); break
        press(D=int(s[0] > fx + 2.4), A=int(s[0] < fx - 2.4)); go(1)
    before = s
    for i in range(80):
        go(1); fx, fy, ground = me(); s = slime(fx)
        if i == 10: press(Space=0)
        if s is None or abs(s[0] - before[0]) > 1.5: break
        before = s; press(D=int(s[0] > fx + 0.1), A=int(s[0] < fx - 0.1))
    press(D=0, A=0, Space=0)
    while not me()[2]: go(1)
go(30); click('TitlePlay'); go(20)
run_to(9); shot('1'); run_to(14.6, 11, 6); run_to(16); run_to(22.6, 17.9); squash(); print('over the gap', me(), state())
run_to(23.4); run_to(25.5, 23.5); run_to(27.8); print('on the board', me(), state()); shot('2')
print('one slime less', me(), state()); shot('3')
run_to(36.5, 34.0); print('over the thorns', me(), state())
run_to(38.4); go(20); print('in the thorns', me(), state()); shot('4')
run_to(41, me()[0], 26); print('at the lantern', me(), state())
run_to(45, 42.6); squash(); print('two slimes less', me(), state())
run_to(50.4)
lift = lambda: numbers('return string.format("%.3f", World.Find("Lift").WorldPosition.x)')[0]
for _ in range(900):
    if lift() < 52.62: break
    go(1)
go(8)
run_to(lift()); print('on the lift', me(), lift()); shot('5')
jumped = 0
for _ in range(500):
    fx, fy, ground = me()
    if lift() > 58.55 and ground: break
    towards(lift(), 0.2)
    if ground and any(x - 0.9 < fx < x + 0.4 and jumped < x for x in (53.8, 56.2, 58.6)): press(Space=1); jumped = min(x for x in (53.8, 56.2, 58.6) if jumped < x and x + 0.4 > fx)
    elif ground or fy > 6.3: press(Space=0)
    go(1)
run_to(62.6, 59.9); print('across', me(), state())
squash(); run_to(63); run_to(65, 63.0); run_to(69, 65.8); run_to(73, 69.6); print('high up', me(), state()); shot('6')
run_to(77.5, 74.0, 6); run_to(79.4); run_to(85, 80.2); print('second lantern', me(), state())
run_to(92, 88.0); squash(); print('all slimes flat', me(), state()); shot('7')
press(D=1)
for _ in range(200):
    if ask('return Shared.IsOver and 1 or 0') == 1: break
    go(1)
press(D=0)
go(110); print('home', me(), state(), 'step', game.step); shot('8')
click('WonPlay Again'); go(60); assert state() == [0, 3], state()
press(D=1); go(60); press(D=0, Escape=1); go(2); press(Escape=0); go(20); shot('Pause')
click('PauseQuit'); assert go(3)['HasEnded']
game.finish()
