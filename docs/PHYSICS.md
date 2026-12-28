# Physics

What is solid, what moves by itself, and what a figure that somebody controls can do. The same components serve 3D games and
2D ones. The work is done by Jolt; its types stay inside `Engine/Physics`.

## Parts

| | Where | |
|---|---|---|
| `Collider`, `RigidBody`, `Character`, `Joint`, `PhysicsRules` | `Physics/PhysicsComponents.h` | The components |
| `CollisionLayer` | the same | What passes through what: a list in the project's settings |
| `PhysicsWorld` | `Physics/PhysicsWorld.h` | Moves everything, one step at a time. The only part that knows Jolt's world |
| `PhysicsJoints` | `Physics/PhysicsJoints.h` | Its part that holds bodies together |
| `Ragdoll`, `PhysicsRagdolls`, `RagdollShape` | the same, `Physics/PhysicsRagdolls.h`, `Physics/RagdollShape.h` | Characters whose bones are moved by physics: `RAGDOLLS.md` |
| `PhysicsHitParts` | `Physics/PhysicsHitParts.h` | Their limbs while they stand, so that rays can hit them (head shots). The same document |
| `PhysicsView` | `PluginApi/PhysicsView.h` | What can be asked: rays, shapes, touches, breaks. Systems and plugins get it in every step |
| `SolidShape` | `Physics/SolidShape.h` | How large a collider is and where, without Jolt |
| `SolidTiles` | `Physics/SolidTiles.h` | Which tiles of a map are solid, put together into few large pieces |
| `SolidMeshes` | `Physics/SolidMeshes.h` | The hulls around meshes and their triangles, made once and shared |
| `SolidGround` | `Physics/SolidGround.h` | The triangles of a terrain, block by block, made once and shared |
| `JointShape` | `Physics/JointShape.h` | What a joint holds, where, and how far it can go, without Jolt |
| `ColliderLines` | `Editor/View/ColliderLines.h` | The lines that show all of it |

## To make something solid

- **A `Collider` alone** is a part of the world that others bump into: ground, walls.
- **With a `RigidBody`** beside it or above it in the tree it is moved: `Dynamic` by what pulls and hits it, `Kinematic` only by its
  velocity or by whoever changes its place, and nothing stops it (an elevator). Several colliders below one `RigidBody` move as one.
- **A `Character`** beside a Box, Sphere or Capsule is a figure that is controlled: it walks, climbs steps and slopes, slides
  along walls, rides on elevators, pushes what is light and never falls over.
- **`PhysicsRules`** sets gravity for the whole scene, and whether it is flat.

An agent does it with `Component.Add`, then `Collider.Fit`, which gives a collider the size of what is drawn of its entity.
`Render.Screenshot` with `Colliders` shows the result: green is solid, yellow is a trigger, an arrow marks the side on which a one-way
platform is solid, blue are the joints. `Physics.CastRay` and `Physics.Overlap` tell what is where, also without playing.

A game's code works through the components as well. It changes a `Transform` to put something elsewhere, a `Velocity` to send it
off, calls `RigidBody::Push` or `Force`, and after the step reads there what became of it. Physics is the last system of a step, so what
the others set has its effect at once.

## Colliders from meshes

| Shape | What is solid | For |
|---|---|---|
| `Convex` | The hull around the mesh, as if it were wrapped tightly in paper. Its dents are filled | What moves: crates, stones, furniture |
| `Mesh` | Its triangles as they are, from the side they face | What stands still or is `Kinematic`: ground, houses, whole levels |

A box, a ball or a capsule costs less than either, so `Collider.Fit` prefers those by itself.

- **Which mesh**: what the entity shows, imported or modeled, together with all below it that has no collider or body of its
  own. So a model placed from a file with many parts becomes solid by one collider on its topmost entity. Or it is the one that
  `Collider.Mesh` names, to let a simple one stand in for a detailed one; an entity that shows nothing can have it too.
- **`Collider.Fit` with `EachPart`** gives every part of a model a collider of its own. That is the way to make a table that falls:
  a `RigidBody` on the model and a `Convex` on each leg. Nothing here cuts one mesh into several hulls by itself: that takes
  another library.
- **Triangles cannot fall.** A `Dynamic` body with a `Mesh` does nothing, and the log and `Collider.Fit` say what would be right.
  Two objects made of triangles pass through each other, for example a `Kinematic` one through the level.
- **Scale, rotation and mirroring** of the entities are applied, uneven scales as well.
- **What moves over triangles does not catch on the edges between them.** Only the edges that stick out push to the side.
- A `Mesh` is not filled: what is inside it does not touch it. As a trigger it notices only what goes through its
  triangles; a trigger should be a simple shape.
- **In a flat scene** `Convex` is the outline of what one sees from the front, with at most 32 corners, and `Mesh` is the lines
  around it, with dents and holes.
- Bones move no collider. `Collider.Fit` says so, and leaves out meshes that are bound to them. For a character that falls down,
  use a `Ragdoll` (`RAGDOLLS.md`).

`SolidMeshes` works out each hull and each set of triangles once, independently of the position and scale of its entity, and keeps it beside
the assets: a hundred equal crates share one, and a game that is restarted finds it there. It is found by all that it was made
from, so a mesh that has changed gets a new one at once. What is no longer used is removed when too much has piled up.

## Terrain

A `Collider` with the shape `Terrain` beside a `Terrain` makes its ground solid: the same triangles that are drawn, from above. It
stands still or is `Kinematic`. It cannot fall, be a trigger or be in a flat scene, and the log says what to do instead.
`Collider.Fit` refuses it then for the same reasons, and otherwise tells how many triangles are solid.

- **How well it grips** is the `Friction` of the layers that are painted under the point of contact, mixed as they are. The
  collider's own is ignored.
- **It can be dug into while the game is running**, by setting another `Terrain::Dug`. A step tells by the addresses of the blocks which
  are new, makes only those, and puts them into the existing body, so joints on it stay as they are. It wakes only what is around
  corners whose height has changed, or around cells whose friction has changed, however little it is: a weak brush changes
  them by one of 255 in each step.
- **What was above the ground stays above it.** Triangles have no inside that could push something out, so two things are done:
  - Where the ground has risen over the center of a `Dynamic` object or a figure, that is lifted by as much before anything moves.
    What lies on it goes along, and so does what a joint holds to it, unless it is a rope that is long enough. So stacks and chains
    stay as they are, and nothing gains speed from it.
  - What has its center above the ground before a step and below it afterward, such as a small object that falls fast, is put back
    to where it went through, and loses its speed into the ground. Its touch tells how fast it came. The same goes for what comes
    over the edge of the terrain in the same step; then its path tells whether it went through the ground or past it.

  What `IsOneWay`, is made of `Tiles`, or lies on a layer that ignores the terrain's is left alone, and so is what was below the
  ground already.
- **The seams between blocks have no effect.** What slides or rolls over one uses the triangles on both sides. What has
  `ContinuousCollision` could hit the edge of the next block, because a block does not know its neighbors. `HitsSeam` ignores that
  wherever the ground continues evenly and the object moves along it: only the push of an edge would throw it up. What goes into
  the triangle itself hits it, so a wall whose foot is right there still stops objects.
- **Scale, rotation and mirroring** of the entity are applied. Below one that is scaled unevenly it must not be rotated.

`SolidGround` makes one height field for each block of 128 x 128 cells, on several threads, and keeps it beside the assets for as long as
the block is there. All flat blocks share one.

## Joints

A `Joint` holds the `RigidBody` of its entity to another one, or to the world when it has no `ConnectedBody`.

| Kind | Holds | For |
|---|---|---|
| `Fixed` | everything | What breaks off, what is hung on something |
| `Hinge` | all but the rotation around `Axis` | Doors, wheels, the planks of a bridge |
| `Slider` | all but the movement along `Axis` | Lifts, drawers, and with limits of 0 and 0 and a `Frequency` the suspension of a wheel |
| `Ball` | the point only | Chains, lamps, limbs |
| `Distance` | how far two points are from each other | Rods; with limits ropes, which hold only when they are taut; with a `Frequency` springs |

- **The pose in which the game starts is 0** for its limits and its motor. So one places a door closed, not at an angle that has
  to be worked out. `Physics.Read` and `Joint.Travel` tell how far it has gone from there.
- **An entity has one joint.** What is held in several places has the other joints on entities below it: the last plank of a
  bridge has one at each end.
- **A motor** turns or drives with a `Speed`, or goes to a `Target` and stays there. It never pushes harder than its
  `Strength`. With a speed of 0 it is a brake. A script opens a door by changing `Target`.
- **`Frequency` makes it soft**: limits, or the length of a `Distance`, give way like a spring.
- **It breaks** when it holds more than `BreakForce` or `BreakTorque`. `Breaks()` lists those of the last step, as `Touches()` does the
  touches. A script can break one by setting `IsBroken`, and repair it by clearing that; then the pose of the two at that
  moment is the new 0. When what it is held to is destroyed, it breaks as well.
- **The two bodies that it holds pass through each other**, as a door has to with its frame, unless `EnableCollision` is set.
- **In a flat scene** a `Hinge` and a `Ball` turn around Z, and a `Slider` needs an `Axis` in the plane.
- One that holds nothing, because it has no body, no dynamic one or nothing at the other end, is reported once in the log and
  drawn in red, and `Physics.Read` tells its `Problem`.

**A bridge or a rope between two shores should sag.** Built straight and taut it pulls at its ends many times harder than it
weighs, as a real one would, and breaks under a small load.

**Chains stretch a little**, more so the heavier their load is than their links, and the faster it swings. For thirty links with
1 kg each, 9 m long:

| It carries | At rest | Pushed to 4 m/s | To 8 m/s |
|---|---|---|---|
| 5 kg | 0.5 % | 1.0 % | 1.6 % |
| 20 kg | 1.1 % | 3.0 % | 5.7 % |
| 50 kg | 2.3 % | 8.5 % | 11 % |

A ball of 2 kg that hits the first one in the center at 5 m/s stretches it by 2 %. Released from horizontal, with nothing at
its end, it stretches by 6 % for moments, and one of a hundred links by 17 %.

**For more than about ten times the weight of a link, put a rope beside the chain**: an entity below the weight with a `Distance` that
`HasLimits`, to where the chain hangs. With it the chain that carries 50 kg keeps its length to within 3 mm. Heavier links help as well.

**What several joints hold far outside itself is harder to rotate than it would be.** A small ball with a long arm on each side takes next
to nothing to rotate, and a chain of them would tear. So it resists rotation at least as a fifth of its mass would, as far from its
center as it is held. Boxes, balls and capsules that are held within themselves are not affected by this, nor is what only
one joint holds: a pendulum swings as it should. A car whose wheels are held beside it rolls to the side somewhat more slowly.

**What is joined together sleeps and wakes together.** `Force` is that of the last step before it fell asleep; what has only
just been hung up may show a few percent too little there.

**Bodies that are joined only through a third one collide**: a wheel is held to its hub and the hub to the car, so the wheel
bumps into the car. Leave space between them, or put them on layers that ignore each other.

## Flat scenes

With `PhysicsRules.IsFlat` everything collides as if it lay in the plane of X and Y, wherever its Z is. Nothing leaves the
plane or tilts out of it. Z stays what it is and only decides what covers what. Shapes are as thick as they need to be, so a
ball and a box always meet. A new flat scene has these rules.

**Tile maps**: a `Collider` with the shape `Tiles` beside a `TileMap`. Every tile is solid as a whole square, unless the sheet's
`TileShapes` give its frame another outline, or none, for grass and flowers. They turn and flip with the tile. Squares beside each
other become one piece, so nothing catches on the seams between them.

`IsOneWay` lets through what comes from below and from the sides. A figure drops through while its `FallsThrough` is set.

A game seen from above sets `Gravity` to 0: a figure then goes everywhere and slides along walls.

## A step

1. What has changed in the components is taken in. The world keeps a list of the entities that came, went or moved in the tree,
   so only those are put together again. What the ground of a terrain has risen over is lifted with it.
2. Figures walk. They go first, so that they push what they walk into, and stand on what has not moved yet.
3. What a figure carries follows it.
4. Everything else moves, and the joints hold it. A step longer than 1/60 s is cut into several, because stacks shake
   otherwise. A joint that had to hold too much breaks. What got below the ground of a terrain is put back onto it.
5. Figures are put back onto what they stand on, if that went up or down. Everything else is written into its components.
6. What touches what is compared with the step before: a touch begins, stays or ends. Each is listed twice, once from either side.

It runs on one thread, in an order that comes from the scene alone. The same game with the same input is the same to the last
bit; a test compares two runs.

## Limits

| | |
|---|---|
| Bodies at once | 65,536. Any beyond that do nothing, and the log says so |
| Pairs that are near each other, and that touch | 65,536 and 20,480 in one step. Beyond that objects go through each other, and the log says so |
| Layers | 63 |
| Corners of a Polygon | 32, convex only |
| Smallest size | 1 mm |
| Largest size, farthest place | 1,000 km. Positions are exact to a millimeter up to 10 km from the origin of the world, to a centimeter up to 100 km |
| Numbers that make no sense | in a component, like a speed that was divided by zero, are put back to what they were, and the log says so |
| Corners | of boxes and polygons are rounded by up to 5 cm, a tenth of the smallest half side at most. This makes them roll and slide better. A corner reaches 2 cm less far than it is drawn, more where it is pointed |
| Steps | a figure with a round lower end climbs a little more than its `StepHeight` |
| A box that is tilted out of the plane of a flat scene | is as wide as it looks from the front |
| Corners of a Convex | 256. A round mesh with more loses those that matter the least |
| Thinnest Convex | 1 mm. What is flat has no hull; it is a Mesh or a Box |
| Widest terrain | 32,768 m, both by itself and as scaled by its entity. A wider one is not solid, and the log says so |
| Heights of a terrain | are exact to a 131,000th of what lies between the lowest and the highest of 4 x 4 cells: below 1 mm even in a block that rises by 1 km |
| Corners where two blocks of a terrain meet | count as one up to 2 mm. Far from the entity of a terrain that is turned or has wide cells they are up to that far apart, because places there are rounded. Beyond 16 km from it, where only land lies that was added at one side, it is more, and what slides there may catch |
| Colliders in the body of a terrain | 31 others beside one of 4096 x 4096 cells. With more nothing of it is solid, and the log says so. It still moves if it is `Kinematic` |
| Threads | one; only the blocks of a terrain are made on several |

**Scripts** find everything in the components, are notified of touches and breaks by `OnTouch`, `OnTouchEnd` and
`OnJointBreak`, and ask with `Physics.CastRay` and the functions beside it (`LUA_API.md`).

**Still missing**: cutting a mesh into several hulls needs a library that the brief does not name. Between two steps nothing is moved on
smoothly yet; that comes with the editor's viewport.

## Tests

`UnitTests.Physics` mostly compares with what can be worked out: how far something falls, how high it bounces, where a figure
stands on a slope, how fast an elevator carries it. One test changes the tree at random for a while and compares with a world made
afresh from the same scene. `UnitTests.PhysicsCommands` has the commands, and compares the drawn lines with where something is
solid, and where a joint's lines end with where the thing gets to. `UnitTests.SolidMeshes` and `UnitTests.Joints` do the same for
meshes and joints, each with a game that is played twice and compared to the last bit. So does `UnitTests.TerrainPhysics`: it compares
a terrain with where it is drawn, digs, raises and paints under what lies there, and lets small things fall fast, also on one that is
turned, tilted, mirrored and stretched, on one that stands upright, and over the line between two.
`UnitTests.Automation` has an agent that builds a door, a chain, a bridge, an elevator and a car through MCP and plays them.
`RenderTests.Overlay` has five pictures of the lines: `Colliders.png`, `CollidersFlat.png`, `CollidersOfMeshes.png`, `Joints.png` and
`JointsFlat.png`, which were looked at.

## Speed

A build for release, `TestStarter UnitTests --test-case="What * cost*" --no-skip`, on 23 December 2026, on a Ryzen 7 7800X3D
that had other work to do as well:

| Scene | |
|---|---|
| The first body of a game | 0.6 ms |
| 10,000 things that stand still: to make them | 15 ms |
| A step beside them, with a figure that walks | 0.9 ms |
| The same with a bullet that is made and removed in every step | 0.9 ms |
| 1000 boxes and balls that fall on a heap, a step | 3.3 ms, at most 6.5 |
| The same in a flat scene | 1.9 ms, at most 3.0 |
| A flat map of 400,000 cells, a fifth of them holes: to make it | 5 ms |
| A step beside it | 0.06 ms |
| A step in which one of its tiles changes | 0.5 ms |

Meshes and joints, on 24 December 2026, the median of five runs. Other programs were being compiled and tested meanwhile,
which kept the processor at 65 to 90 %:

| Scene | |
|---|---|
| A level of 2,000,000 triangles as one `Mesh`, for the first time | 2.5 s |
| To begin a game again beside it | 0.8 ms |
| 1000 balls that roll on it and a figure that walks, a step | 3.1 ms, at most 7.4 |
| A ray down to it | 0.001 ms |
| 1000 barrels of the same mesh as `Convex`: to make them, the hull with them | 5 ms |
| They fall on a heap, a step | 3.4 ms, at most 12 |
| A chain of 100 links that swings, a step | 0.25 ms |
| The same with hinges | 0.35 ms |
| 100 doors that turn by motors, a step | 0.38 ms |

The programs from before and after meshes and joints were added were run in turn, ten times each: scenes that have none
take as long as they did.

Terrain of 4096 x 4096 cells, on 26 December 2026, on the same computer with little else to do:

| Scene | |
|---|---|
| To make it solid for the first time | 110 ms |
| To begin a game again beside it | 1.1 ms |
| A step beside it | 0.001 ms |
| A step in which somebody digs 20 x 20 cells | 1.2 ms |
| 1000 balls that roll on it and a figure that walks, a step | 3.1 ms, at most 7.9 |
| A ray down to it | 0.001 ms |

All of it on one thread. A step has 16.7 ms, together with everything else that a game does.
