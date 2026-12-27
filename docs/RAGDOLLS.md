# Ragdolls

A ragdoll is a character whose bones physics moves: it falls down stairs, over railings and against walls instead of playing the same
clip each time.

## What one does with it

1. Add the component `Ragdoll` beside the `Animator`. The engine finds the parts of the body by itself.
2. A script sets `IsOn`. From this step on the character falls out of the pose it had, as fast as it moved.
3. A push from what hit it goes along:

```lua
function Enemy:Die(hit, direction)
	local ragdoll = self.Entity:Find("Model").Ragdoll
	ragdoll.IsOn = true
	ragdoll:PushAt(direction * 200, hit.Position)
end
```

To see what it is made of, show colliders: its parts are green, and blue lines show how far each joint bends. To try it without a script, tick
`IsOn` in Details and press Play: it falls from the first step on.

| Field | |
|---|---|
| `IsOn` | Physics moves the bones. Off: the Animator does |
| `Mass` | Of the whole body, 70 kg. Shared out by the size of the parts, when it begins to fall |
| `Friction`, `Damping`, `Layer` | Of all parts |
| `Stiffness` | 0 is limp as a rag. With 1 the joints can just hold what hangs on them |
| `HitLayer` | While it stands: the layer in which rays meet its parts ("Head shots", below). Empty: only its Collider is met |
| `Parts` | What of its parts is other than it was found ("Changing parts", below). Most characters need none |

| Lua | |
|---|---|
| `ragdoll:Push(impulse)` | The whole body, by impulse / Mass. Counts with the next step, and only while it falls |
| `ragdoll:PushAt(impulse, place)` | The part nearest to that place gets as much as makes it 8 m/s faster, and the whole body the rest |
| `ragdoll:PlaceOf("Head")` | Where a joint is in the world, also while it stands: for a camera or a sound |
| `ragdoll.IsAsleep` | It lies still |
| `Hit.Joint`, `Touch.Joint`, `Touch.OtherJoint` | Which part a ray hit, or which one struck the ground. Empty: it was none |

Agents have `Ragdoll.Read`: every part with its size, weight and limits, who stands still meanwhile, or why it cannot fall. `Ragdoll.SetPart`
and `Ragdoll.ResetPart` change parts. The rest goes through `Component.Add` and `Component.Set`, and while a game is played through
`Script.Run`.

## Changing parts

Select the character. Below the values of its `Ragdoll`, Details lists the **Parts** that were found. A click on one chooses it, and its values
appear below its row:

| | |
|---|---|
| `Part` | Off: it goes along with the part above it, as fingers do with a hand. *Add Part* does the opposite |
| `Place` | What it is to the body. How it bends follows from that, so set it first when the name of the joint says nothing |
| `Shape`, `Radius`, `Height`, `Size`, `Position`, `Rotation` | A capsule or a box, seen from its joint, before the character is scaled |
| `Share` | Of the `Mass`, in percent. The other parts share what is left |
| `Towards` | The middle of what its joint can do, seen from the joint above: X is where the bone points then, or what a knee turns around |
| `Swing`, `Aside`, `Twist` | How far it goes from there, in degrees. Of a knee or an elbow `Twist` is how far it bends |

- **In the viewport** the chosen part is orange and its limits are blue. With *Shape* the usual tools move, turn and scale it. With *Bend* the rings
  turn `Towards`. A click on another part chooses that one, and Esc is done with it. To begin with a click there, show colliders.
- **Both Sides** does the same to the other side of the body, mirrored: to `RightArm` what is done to `LeftArm`.
- **The arrow** beside a value, or beside a part for all of it, puts back what was found. In a copy of a prefab the one beside the part
  puts back what the prefab has.
- **Only what differs is saved.** The rest is found anew when the model changes. What was changed for a joint that the skeleton no longer has does
  nothing; Details and `Ragdoll.Read` say so, and a game writes it into the log once.
- **It counts for falling and for head shots alike**, from the next fall or shot on.

## Head shots

A character that walks is one capsule, which is right for walls and stairs but not for shots. With a `HitLayer` the same parts can be hit while it
stands, where the animation has them at that moment:

```lua
local hit = Physics.CastRay(eye, direction, 100, { Layers = { "Arena", "Limbs" }, Except = self.Entity })
local damage = hit and hit.Joint == "Head" and 40 or 20
```

1. Make a layer for it, here `Limbs`, that nothing else is in, and name it in `HitLayer`.
2. Shots ask for that layer in place of the one that the characters walk in. They then pass between an arm and the body.

- `CastRay`, `CastShape` and `Overlap` meet them, in games, in plugins and in `Physics.CastRay` of the editor. `Hit.Entity` is who walks, as before.
- They stop nobody and touch nothing, whatever the layer says.
- What somebody holds in their hands is no part of them: meshes that only follow joints below a hand. A glove or a helmet is.
- They are where the Animator has the joints when it is asked, so a script that moves a character and asks at once gets the new place.
- When it falls they are gone, and its `Layer` counts.

## What happens to the rest of the character

- **The entity stays where it was.** Only the bones go away from it, so a camera follows with `PlaceOf("Hips")`.
- **The nearest `Character`, `Body` or `Collider`** on the entity or above it stands still meanwhile and is not solid, so nobody bumps
  into someone invisible. When `IsOn` is taken back it is there again, and the Animator goes on where it was.
- **What hangs on a joint** with a `JointAttachment` goes along. Colliders below the character and its own limbs pass through each other.
- **Touches and hits** name that Character or Body as the entity, the one with the Ragdoll as the part, and the joint.
- **Time stands still for the Animator.** What its graph is told meanwhile counts once it goes on.
- **In a network each computer lets the body fall by itself.** Only the beginning is to be sent: where, which way, how hard. The bodies then
  lie a little differently for each player, so nothing that counts may depend on how one lies.

## How the parts are found

`RagdollShape` does it, without Jolt. Each vertex counts for the joint that moves it the most. A joint becomes a part when its vertices reach over
at least a tenth of the figure; what is smaller, like fingers and toes, goes along with the part above it. A joint that lies on the bone of
its neighbour only spreads how a limb twists, and is none. What an animation has scaled to nothing when the fall begins, like a weapon that
is put away, does not count. Round parts become capsules, the others boxes.

Both characters that there are come to 17 parts: hips, spine and chest in three or four pieces, head, and on each side upper arm, forearm, hand,
thigh, shin and foot. It is worked out once for each character, in the first step of a game, so that nobody waits for it in a fight.

**How far they bend** follows from the names of the joints (`LeftArm`, `upper_arm.L`, `mixamorig:LeftForeArm`, `Bip01 R Calf`). Knees and
elbows bend one way only; a rest pose that is a little bent there says which. Which way is ahead follows from the feet. A name that
says nothing gets a joint that bends 40 degrees to all sides, so animals and monsters fall as well, only less convincingly.

A pose beyond these limits is taken as it is: the joint may go that far for this fall. It would snap back otherwise.

**When it does not look right**: Details and `Ragdoll.Read` tell which `Place` in a body each part was taken for. `Other` means that the name of the
joint said nothing. Give it the right one, or change its numbers ("Changing parts").

**Changes** come in two steps. `IsPart` and `Place` count while the parts are found, because the others follow from them. All numbers are put in
afterwards, so whoever pulls at a part does not wait until all are found again. `RagdollShape::Found` keeps what each part would be without
its own changes; `RagdollEdit` (editor) compares with it, and so knows what is a change and what is none.

## In a step

| | |
|---|---|
| Before Jolt | `PhysicsRagdolls::Refresh`: whoever was switched on becomes bodies, from the pose of now and the one a step later, which tells how fast each joint is |
| Jolt | The limbs are bodies like all others. Between them are its own joints for bodies, which swing and twist |
| After Jolt | `WriteBack`: where each joint is goes into `Animator::Held`. Who draws, asks or hangs on it reads it there. Then what hangs on it is placed once more, or it would lag by a step |

- **Light limbs with a heavy body on them** are the hard case. Measured over twelve falls: with Jolt's usual settings joints bent up to 93 degrees too
  far. With four times the moment of inertia and as many rounds as other joints get, 99 of 100 steps are below 9 degrees and the worst is 22.
- **Fast limbs** are followed along their way, so an explosion throws no hand through a wall.
- **On a terrain** limbs are treated as other bodies are (`PHYSICS.md`): what falls through in one step is put back onto it, and ground that rises
  lifts what lies there. The limbs of one figure are lifted together, or its joints would be torn.
- **The same game has the same result** to the last bit.
- **Who stands has no bodies for its limbs.** `PhysicsHitParts` places them when a ray asks and keeps them until the step is over, so the nine pellets
  of a shot place them once, and a game in which nobody shoots pays nothing.

## Limits

- Each axis has to be scaled alike, and not to nearly nothing. A character that is stretched, mirrored or in a flat scene cannot fall, and the log
  says so once.
- Limits come from names. They were tried with two characters only.
- A part stays one capsule or one box, and hangs on the next part above it in the skeleton.
- A part that is made larger does not get heavier: its `Share` is what was found until it is set too.
- Not there: getting up again, limbs that come off, cloth and hair.

## Speed

`TestStarter UnitTests --test-case="What falling figures cost" --no-skip`, in Release, on a processor with 8 cores of which it uses one. Per step, for eight
Mannequins with 17 parts each:

| | |
|---|---|
| They stand | 0.02 ms |
| They stand, and nine rays go through their `HitLayer` | 0.18 ms |
| The step in which all eight begin to fall | 1.5 ms |
| They fall | 0.66 ms |
| They lie still | 0.02 ms |

One alone lies still after 2 to 3 seconds. Of eight close together the last one took 10.

## Tests

- *Unit*: `Ragdolls`. Parts and names; pose and speed when it begins; that it holds together, stays above the floor, comes to rest, also down
  stairs; two runs; who stands still; pushes; rays, touches, layers; attachments; what is refused; who stands and is hit in the head, a hand, or not
  at all beside the ear, while walking, moved by a script, hidden and fallen.
  Changed parts: each value, what is left out or added, a fall with them, and shots. On the slope of a terrain, and while the ground rises.
- *Editor*: `RagdollCommands` (reading, the lines, setting, resetting, undo, both sides, what is refused, where a ray meets a part), `RagdollWindow`
  (the list in Details, clicks and handles in the viewport, copies of a prefab), `Games` (from Lua, in `tests/Projects/Features`).
- *Drawn*: `Characters`, *Figures fall down* and *The parts of a figure that falls, as one works on them*.

## Next

**Getting up**, and being thrown about while alive. Only if a game needs it.
