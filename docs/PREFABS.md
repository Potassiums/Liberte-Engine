# Prefabs

A prefab is an entity with everything below it in a file of its own, `Prefabs/Lamp.prefab`. Scenes, other prefabs and scripts
can have any number of **instances** (copies) of it. When the prefab changes, all instances change with it, except for what is
different about them.

## Using them

| In the window | Command | |
|---|---|---|
| Right-click an entity, **Prefab > Make Prefab**, or drag it from the Outliner into a folder of the Content Browser | `Prefab.Create` | Writes the file. The entity itself becomes the first instance |
| Drag the file into the viewport or onto something in the Outliner, or **Add to Scene** | `Prefab.Place` | Another instance |
| Change anything about an instance | the same as for any entity | Only that instance has the change. Details marks what is different |
| The arrow beside a marked value, or right-click it, **Revert to Prefab** | `Prefab.Revert` | It is as in the prefab again |
| Right-click it, **Apply to Prefab** | `Prefab.Apply` | The prefab gets it, and so do all instances that have not changed it themselves |
| Double-click the file, or **Open** in Details | `Scene.Open` | The prefab by itself, edited and saved like a scene |
| Right-click an instance, **Prefab > Unpack** | `Prefab.Unpack` | Ordinary entities, which no longer follow the prefab |

Instances and their parts have a color of their own in the Outliner. Below the name, Details shows which prefab something
belongs to, and how much is different about the instance: a click on that lists all of it, wherever in the instance it is, to
apply or revert each by itself or everything at once. A component that only the instance has is marked, and one that only the
prefab has can be put back there. While the prefab's file is missing, nothing can be applied or reverted; unpacking works, so
nothing is lost.

While a prefab is open, **Back to** the scene is at the top of the viewport and leads to where one was. What is created
or dropped then goes below the prefab's root, and a prefab without a sun is lit by one that is not part of it.

All of it can be undone, also what `Prefab.Apply` writes into the file. `Prefab.Changes` lists what is different about an
instance.

## What belongs to a copy, and what does not

- **Its name, position and rotation** are always the instance's own and never count as different. Its scale does.
- **Everything else** can be different: values, components that were added or removed, names, parts that were deleted.
- **Each of them is separate.** An instance with another color still gets the prefab's new intensity. The same goes for each
  script, each of its values and each parameter of an Animator. In other lists each element is separate as long as there are as
  many as in the prefab; a list that is longer or shorter is the instance's own as a whole.
- **What is put below an instance or one of its parts** belongs to the scene. `Prefab.Apply` of the whole instance adds it to
  the prefab.
- **Parts stay where they are.** One cannot be moved to another parent or another place in the order: the tree is the
  prefab's. To change it, unpack the instance or open the prefab.
- **References.** One that points from a part to another points to that part of the same instance. One that points out of the
  instance to something in the scene cannot be in a prefab: it stays with the instance when all else is applied, and the answer
  says so.

`Prefab.Apply` and `Prefab.Revert` take one value (`Component` and `Field`), a component, the name of a part (`Field` is
`Name` and there is no `Component`), a deleted part (`Part`), or with only `Entity` all that is different about it; for an
instance's root that is the whole instance.

Whatever is different about an instance stays so until it is reverted, even if the prefab later gets the same value. A component
that was added to an instance is its own, and stays so even if the prefab gets one of the same type.

The tiles of a map, the shape of a mesh and lines are always one value: whoever changes one tile of an instance makes its
whole map the instance's own.

## Prefabs in prefabs

A prefab can have instances of others, and its root can be one itself: a red lamp that is an instance of the lamp with
another color, and that has instances of its own. In a scene all of it is one instance, and what is applied goes into the
outermost prefab: the one that was placed. To change the inner one, open it. A prefab that would contain itself is refused.

## In scripts

```lua
Turret.Values = {
	{"Shot", Kind = "Prefab"},
}

function Turret:Update()
	if Input.Pressed("Fire") then
		local shot = World.Spawn(self.Shot, self.Entity.WorldPosition, self.Entity.WorldRotation)
		shot.RigidBody.Velocity = shot.Forward * 20
	end
end
```

`World.Spawn` takes a prefab, by its path or from a value, and where it goes. Its scripts start at once. While the game is
running nothing follows its prefab any more: all are ordinary entities.

## In files

`Lamp.prefab` is written like a scene, with `"kind": "Prefab"` and one root entity. In a scene there is only the
root of an instance, and only what is different about it:

```json
{
	"id": "5f0c…", "name": "Red lamp", "parent": "91ab…",
	"prefab": "c3d0…",
	"place": {"Position": [1, 0, 3], "Rotation": [0, 0, 0, 1]},
	"changed": {"Transform": {"Scale": [2, 2, 2]}},
	"parts": {
		"77e1…": {
			"name": "Bulb",
			"changed": {"PointLight": {"Color": [1, 0, 0]}},
			"added": {"SoundSource": {…}},
			"removed": ["Collider"]
		}
	},
	"without": ["04bd…"]
}
```

`changed` has the paths of fields as `Component.Set` takes them, for a script's value `List[id of the script].Values[Speed]`,
where null says that it is not set; `parts` and `without` name entities by their ids in the prefab. The entity itself has the
id `id in the prefab XOR key`, and `key` is the id of the instance's root unless the file says otherwise. An entity of the scene
that lies below a part has the instance as its `parent` and the part as `below`.

What cannot be put in its place, because the prefab is missing or no longer has such a part, is reported when the scene is
opened, kept, and saved again. It takes effect as soon as the prefab has that part again.

A plugin can bring prefabs as well, through an `AssetProvider`: it fills a `Prefab` (`Engine/World/PrefabAsset.h`) with the
same JSON as in a file, with ids that stay the same each time. Instances of it work like any others, but it cannot be opened or
changed.

In code: `Engine/World/Prefab.h` (what an instance is, how it is compared and made), `PrefabBook.h` (reads each prefab
once, and brings instances up to date), `Scene.h` (files), `Editor/Commands/PrefabCommands.cpp`.
