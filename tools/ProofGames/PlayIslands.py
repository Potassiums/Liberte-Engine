"""Plays "Islands" as a person would: sees where the figure is, tilts the stick and presses keys. Writes Play.json and Said.txt in tests/Proof/Islands."""
import math

from ProofGame import Player

game = Player('Islands')
go, press, click, ask, numbers, shot = game.go, game.press, game.click, game.ask, game.numbers, game.shot


def fail_unless(ok, what):
    if not ok: shot('Stuck'); raise SystemExit(f'{what}: at {me()}, found {found()}, step {game.step}')
LUA = 'local p = World.Find("Player") local at = p.WorldPosition '
def me(): return numbers(LUA + 'return string.format("%.3f %.3f %.3f %d", at.x, at.y, at.z, p.Character.IsOnGround and 1 or 0)')
def place(name): return numbers(f'local q = World.Find("{name}").WorldPosition return string.format("%.3f %.3f %.3f", q.x, q.y, q.z)')
def run_to(x, z, near=0.35, most=600, jump=None, until=None, speed=1):
    # The camera looks along -Z all the time, so that the stick's x is the world's x.
    for _ in range(most // 3):
        px, py, pz, ground = me()
        dx, dz = x - px, z - pz
        far = math.hypot(dx, dz)
        if far < near or (until and until()): break
        k = min(speed, max(0.35, far / 1.2)) / far
        press(GamepadLeftX=dx * k, GamepadLeftY=-dz * k)
        if jump and ground and jump(px, py, pz): press(Space=1)
        elif game.held.get('Space') and ground == 0 and _ % 2: press(Space=0)
        go(3)
    else: raise SystemExit(f'did not get to {x} {z}, is at {me()} at step {game.step}')
    press(GamepadLeftX=0, GamepadLeftY=0, Space=0)
def hold(n, **c): press(**c); go(n); press(**{k: 0 for k in c})
found = lambda: int(ask('return World.Find("Rules"):Script("Rules").Found'))
go(20)
hold(20, D=1); hold(12, W=1) # With the keys, as most people would.
# The crate onto the plate.
run_to(3.6, 2.6)
run_to(3.6, -4, speed=0.5, until=lambda: place('Crate')[2] < -2.5)
go(40); assert abs(place('Crate')[2] + 2.6) < 1, place('Crate')
print('crate', place('Crate'), 'bridge', place('Bridge'), 'step', game.step); shot('1')
# Up the pile.
run_to(1.0, 1.0); run_to(-0.9, -3.6); go(10)
run_to(-3.0, -3.6, near=0.12, jump=lambda x, y, z: x < -1.6 and y < 1.2); go(20); fail_unless(me()[1] > 1.7, 'the first crate')
run_to(-3.8, -3.6, near=0.12, jump=lambda x, y, z: y < 2.0)
print('on the pile', me(), 'found', found())
go(20); hold(14, Space=1); go(30); fail_unless(found() == 1, 'the crystal over the pile'); shot('2')
run_to(0, -7.5); print('bridge', place('Bridge'))
run_to(0, -14); run_to(0, -20.2); fail_unless(found() == 2, 'the crystal on the bridge')
# Round the bar, jumping when it comes.
def bar_comes(x, y, z):
    return ask(LUA + 'local b = World.Find("Bar") local d = (at - b.WorldPosition):With{ y = 0 } local r = b.Right:With{ y = 0 }:Normalized() local ahead = Vec3(d.z, 0, -d.x):Normalized() if d:Length() > 5.6 then return 0 end local best = 9 for _, s in ipairs({ 1, -1 }) do local side = (r * s):Dot(d:Normalized()) local turn = (r * s):Dot(ahead) if side > 0 then best = math.min(best, math.abs(turn) * d:Length() / math.max(0.1, 1)) end end return best < 1.6 and 1 or 0') == 1
run_to(4.2, -23.0, jump=bar_comes); run_to(4.2, -28.4, jump=bar_comes); shot('3')
fail_unless(found() == 3, 'the crystal behind the bar')
run_to(0, -31.9)
# Wait for the platform, then step onto it.
for _ in range(400):
    x, y, z = place('Platform')
    if z > -35.05 and y < 0.02: break
    go(2)
run_to(0, -35, near=0.3); go(4); print('on the platform', me())
for _ in range(200):
    x, y, z = place('Platform')
    if z < -42.3: break
    go(2)
    if _ == 60: shot('4')
fail_unless(found() == 4, 'the crystal over the platform')
run_to(0, -46); run_to(0, -49, near=0.4)
run_to(0, -53, most=360); shot('5')
run_to(0, -54.6, most=240, jump=lambda x, y, z: z < -53.4 and y < 2.6); print('found', found(), me(), 'step', game.step)
if found() < 5: hold(16, Space=1); go(30)
fail_unless(found() == 5, 'the crystal behind the wall')
go(40); shot('6')
run_to(0, -57.2, near=0.6, until=lambda: ask('return Shared.HasWon and 1 or 0') == 1)
go(110); fail_unless(ask('return Shared.HasWon and 1 or 0') == 1, 'the light'); shot('Won')
click('WonPlay Again'); go(60); print('again:', me(), found())
press(Escape=1); go(2); press(Escape=0); go(20); shot('Pause'); click('PauseQuit'); assert go(3)['HasEnded']
game.finish()
