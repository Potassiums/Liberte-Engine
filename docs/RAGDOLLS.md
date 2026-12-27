# Ragdolls

A ragdoll is a character whose bones are moved by physics: it falls down stairs, over railings and against walls instead of playing the same
clip each time.

## How to use it

1. Add the component `Ragdoll` to the entity that has the `Animator`. The engine finds the parts of the body by itself.
2. A script sets `IsOn`. From this step on the character falls, starting from the pose and with the speed that it had.
3. The impulse of what hit it can be passed on:

```lua
function Enemy:Die(hit, direction)
	local ragdoll = self.Entity:Find("Model").Ragdoll
	ragdoll.IsOn = true
	ragdoll:PushAt(direction * 200, hit.Position)
end
```

To see its parts, show colliders: the parts are green, and blue lines show how far each joint bends. To try it without a script, check `IsOn`
in Details and press Play: it falls from the first step on.

| Field | |
|---|---|
| `IsOn` | Physics moves the bones. Off: the Animator moves them |
| `Mass` | Of the whole body, 70 kg by default. Divided among the parts by their size when it starts to fall |
| `Friction`, `Damping`, `Layer` | Of all parts |
| `Stiffness` | 0 is completely limp. With 1 the joints can just hold the weight of what is attached to them |
| `HitLayer` | While it stands: the layer in which rays hit its parts ("Head shots", below). Empty: they only hit its Collider |
| `Parts` | The changes to its parts, compared to what was found ("Changing parts", below). Most characters need none |

| Lua | |
|---|---|
| `ragdoll:Push(impulse)` | Pushes the whole body by impulse / Mass. Takes effect in the next step, and only while it falls |
| `ragdoll:PushAt(impulse, place)` | The part closest to that position gets faster by up to 8 m/s, and the whole body gets the rest |
| `ragdoll:PlaceOf("Head")` | The position of a joint in the world, also while it stands: for a camera or a sound |
| `ragdoll.IsAsleep` | It has come to rest |
| `Hit.Joint`, `Touch.Joint`, `Touch.OtherJoint` | The part that a ray hit, or that struck the ground. Empty: it was not a part of a ragdoll |

Agents have `Ragdoll.Read`: every part with its size, mass and limits, which entity stands still meanwhile, or why it cannot fall.
`Ragdoll.SetPart` and `Ragdoll.ResetPart` change parts. Everything else goes through `Component.Add` and `Component.Set`, and through
`Script.Run` while the game is running.

## Changing parts

Select the character. Below the values of its `Ragdoll`, Details lists the **Parts** that were found. Click a part to select it. Its values
appear below its row:

| In Details | In files and commands | |
|---|---|---|
| Part | `IsPart` | Off: it moves with its parent part, as fingers do with a hand. *Add Part* does the opposite |
| Place | `Place` | Which part of the body it is. This determines how it bends, so set it first if the name of the joint does not say it |
| Shape, Radius, Height, Size, Position, Rotation | the same | A capsule or a box, relative to its joint, without the scale of the character |
| Share | `Share` | Of the `Mass`, in percent. The other parts divide the rest among themselves |
| Limit Center | `Towards` | The center of the range of its joint, relative to the parent joint: X is the direction of the bone there, or the axis that a knee bends around |
| Swing, Side Swing, Twist | `Swing`, `Aside`, `Twist` | How far it can move from there, in degrees. For a knee or an elbow, `Twist` is how far it bends |

- **In the viewport** the selected part is orange and its limits are blue. With *Shape*, the usual tools move, rotate and scale it. With *Bend*,
  the rings rotate the center of its limits. Click another part to select it, or press Esc to deselect. To start by clicking in the viewport,
  show colliders.
- **Both Sides** makes the same changes to the other side of the body, mirrored: a change to `LeftArm` also changes `RightArm`.
- **The arrow** beside a value, or beside a part for all of its values, resets it to what was found. In an instance of a prefab, the arrow beside
  the part reverts it to the prefab.
- **Only the differences are saved.** The rest is found again when the model changes. A change to a joint that the skeleton no longer has is
  without effect. Details and `Ragdoll.Read` show it, and a game writes it to the log once.
- **Changes apply to falling and to head shots alike**, from the next fall or shot on.

## Head shots

A walking character is a single capsule, which is right for walls and stairs but not for shots. With a `HitLayer`, the same parts can be hit
while it stands, where the animation has them at that moment:

```lua
local hit = Physics.CastRay(eye, direction, 100, { Layers = { "Arena", "Limbs" }, Except = self.Entity })
local damage = hit and hit.Joint == "Head" and 40 or 20
```

1. Create a layer for it, here `Limbs`, that nothing else is in, and set it as the `HitLayer`.
2. Shots ask for that layer instead of the one that the characters walk in. They then pass between an arm and the body.

- `CastRay`, `CastShape` and `Overlap` hit the parts, in games, in plugins and in `Physics.CastRay` of the editor. `Hit.Entity` is the walking
  character, as before.
- They never block or touch anything, no matter what the layer collides with.
- What a character holds in its hands does not belong to its parts: these are meshes that only follow joints below a hand. A glove or a helmet does.
- They are where the Animator has the joints at the moment of the call, so a script that moves a character and casts a ray right away gets the
  new position.
- When the character falls they are gone, and its `Layer` is used.

## What happens to the rest of the character

- **The entity stays where it was.** Only the bones move away from it, so a camera follows with `PlaceOf("Hips")`.
- **The nearest `Character`, `RigidBody` or `Collider`** on the entity or one of its parents stands still meanwhile and is not solid, so that nobody
  collides with something invisible. When `IsOn` is switched off, it is solid again, and the Animator continues from where it was.
- **What is attached to a joint** with a `JointAttachment` moves with it. Colliders below the character and its own limbs pass through each other.
- **Touches and hits** report that Character or RigidBody as the entity, the one with the Ragdoll as the part, and the joint.
- **The Animator is paused.** Parameters of its graph that are set meanwhile take effect when it continues.
- **In a network, each computer simulates the fall by itself.** Only its start has to be sent: position, direction and strength. The bodies then
  lie slightly differently for each player, so nothing important may depend on how one lies.

## How the parts are found

`RagdollShape` does this, without Jolt. Each vertex belongs to the joint that moves it the most. A joint becomes a part when its vertices span
at least a tenth of the figure. Smaller joints, such as fingers and toes, move with their parent part. A joint that lies on the bone of the
joint beside it only distributes the twist of a limb, and is not a part. What an animation has scaled to nothing when the fall starts, such as a
weapon that was put away, is ignored. Round parts become capsules, the others boxes.

Both of the existing characters get 17 parts: hips, spine and chest in three or four pieces, head, and on each side upper arm, forearm, hand,
thigh, shin and foot. This is calculated once for each character, in the first step of a game, so that it does not cause a delay in a fight.

**How far they bend** is derived from the names of the joints (`LeftArm`, `upper_arm.L`, `mixamorig:LeftForeArm`, `Bip01 R Calf`). Knees and
elbows bend in one direction only. If they are slightly bent in the rest pose, this shows the direction. The direction of the feet shows where
the front is. A joint whose name is not recognized bends 40 degrees to all sides, so animals and monsters fall as well, only less convincingly.

A pose beyond these limits is accepted: the joint may bend that far for this fall. Otherwise it would snap back.

**If it does not look right**: Details and `Ragdoll.Read` show the `Place` in the body that was found for each part. `Other` means that the name
of the joint was not recognized. Set the right one, or change its numbers ("Changing parts").

**Changes** are applied in two steps. `IsPart` and `Place` are used while the parts are found, because the other values depend on them. All
numbers are applied afterwards, so that dragging a part does not have to wait until all parts are found again. `RagdollShape::Found` keeps
what each part would be without its own changes. `RagdollEdit` (editor) compares with it to tell which values are changes.

## In a step

| | |
|---|---|
| Before Jolt | `PhysicsRagdolls::Refresh`: characters that were switched on get bodies, from the present pose and the one a step later, which shows how fast each joint moves |
| Jolt | The limbs are bodies like all others. They are connected by Jolt's own joints for ragdolls, which swing and twist |
| After Jolt | `WriteBack`: the position of each joint is written to `Animator::Held`. Drawing, scripts and attachments read it there. Then everything that is attached to a joint is placed again, or it would lag by a step |

- **Light limbs that carry a heavy body** are the difficult case. Measured over twelve falls: with Jolt's default settings, joints bent up to 93
  degrees too far. With four times the moment of inertia and as many iterations as other joints get, 99 of 100 steps are below 9 degrees, and
  the worst is 22.
- **Fast limbs** are checked along their whole path, so an explosion does not throw a hand through a wall.
- **On a terrain**, limbs are treated like other bodies (`PHYSICS.md`): what falls through it in one step is put back on top, and rising ground
  lifts what lies on it. The limbs of one figure are lifted together, or its joints would be torn apart.
- **The same game has the same result**, to the last bit.
- **A standing character has no bodies for its limbs.** `PhysicsHitParts` places them when a ray asks for them and keeps them until the step is
  over. The nine pellets of a shot therefore place them only once, and a game without shots pays nothing.

## Limits

- The scale has to be the same along all axes, and not close to zero. A character that is stretched, mirrored or in a 2D scene cannot fall, and
  the log says so once.
- The limits of the joints come from their names. They were tested with two characters only.
- A part is a single capsule or a single box, and is attached to the next part above it in the skeleton.
- A part that is made larger does not get heavier: its `Share` stays as it was found until it is set too.
- Not available: getting up again, limbs that come off, cloth and hair.

## Speed

`TestStarter UnitTests --test-case="What falling figures cost" --no-skip`, in Release, on a processor with 8 cores, of which it uses one. Per
step, for eight Mannequins with 17 parts each:

| | |
|---|---|
| They stand | 0.02 ms |
| They stand, and nine rays go through their `HitLayer` | 0.18 ms |
| The step in which all eight start to fall | 1.5 ms |
| They fall | 0.66 ms |
| They lie still | 0.02 ms |

A single one lies still after 2 to 3 seconds. Of eight close together, the last one took 10 seconds.

## Tests

- *Unit*: `Ragdolls`. Parts and names; pose and speed at the start; that it holds together, stays above the floor and comes to rest, also on
  stairs; two runs with the same result; what stands still; pushes; rays, touches, layers; attachments; what is refused; a standing character that
  is hit in the head, in a hand, or not at all beside the ear, while walking, moved by a script, hidden and fallen. Changed parts: each value,
  parts that are left out or added, a fall with them, and shots. On the slope of a terrain, and while the ground rises.
- *Editor*: `RagdollCommands` (reading, the lines, setting, resetting, undo, both sides, what is refused, where a ray hits a part),
  `RagdollWindow` (the list in Details, clicks and handles in the viewport, instances of a prefab), `Games` (from Lua, in
  `tests/Projects/Features`).
- *Drawn*: `Characters`, *Figures fall down* and *The parts of a figure that falls, as one works on them*.

## Next

**Getting up**, and being thrown around while alive. Only if a game needs it.
