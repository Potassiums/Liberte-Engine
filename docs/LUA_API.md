# What scripts can do

This file is generated from the engine's bindings: do not edit it by hand. A test compares the two and writes a new file to `tests/Output` when they differ. [LUA.md](LUA.md) explains how to write scripts.

`name?` is optional, and a result with `?` can be `nil`. Wherever an asset is expected, its path works as well: `"Sounds/Shot.wav"`.

## Script

What a script receives as self. The script file returns a table whose functions are shared by every entity with the script. self belongs to a single entity: store its data there.

| | |
|---|---|
| `self.Entity: Entity` | The entity that the script is attached to. |
| `self.Values: table` | In the script's table: the values that can be set for each entity, as { {"Speed", 4, Min = 0, Unit = "m/s"} }. Each is available as self.Speed. A default value can be a number, true or false, a text, a vector, a Rotation, a Color or an asset. Besides Min, Max, Unit and Note there are Whole = true for whole numbers, Choices = {"Easy", "Hard"} for texts, and Kind = "Entity" or an asset type for values without a default. |
| `self:After(seconds: number, run: function): Timer` | Calls run(self) once, after this time. |
| `self:Every(seconds: number, run: function): Timer` | Calls run(self) repeatedly, for the first time after this time. |
| `self:Run(run: function)` | Starts run(self) as a coroutine, in which Wait(seconds) and WaitUntil(function) pause the function while the game continues. |
| `self:Create()` | Called once, when the game starts or the script is added to its entity. |
| `self:FixedUpdate(seconds: number)` | Called in every step, before physics: move bodies and characters here. seconds: the duration of a step. |
| `self:Update(seconds: number)` | Called in every step, after physics and all other callbacks. |
| `self:OnTouch(touch: Touch)` | Called when its entity, or the body it belongs to, starts to touch something. |
| `self:OnTouchEnd(touch: Touch)` | Called when it no longer touches it. |
| `self:OnJointBreak(how: JointBreak)` | Called when the Joint of its entity breaks because the force was too great. |
| `self:OnEvent(event: AnimationEvent)` | Called by an event in an animation clip, for example when a foot touches the ground. The event comes from the Animator or SpriteAnimator of its entity, or from one below it. |
| `self:OnClick(button: Entity)` | Called when a Button is clicked, on its entity or anywhere below it: a script on the top entity of a menu receives the clicks of all its buttons, and button.Name is the name of the button. |
| `self:OnTextChanged(field: Entity, text: string)` | Called when the player has changed the text of an InputField, on its entity or anywhere below it. It is not called when a script changes the text. |
| `self:OnSubmit(field: Entity, text: string)` | Called when the player presses Enter in an InputField, on its entity or anywhere below it: Ctrl+Enter if it IsMultiline. Never for one that IsReadOnly. Typing ends then; call field.InputField:Focus() to continue, for example in a chat. |
| `self:OnSessionStart()` | Called when this player has joined a session, as host or as client. OnPeerJoined follows for the players who were already there. |
| `self:OnSessionEnd(reason: string, text: string)` | Called when the session has ended, or could not be joined. reason: "Left" (by this player), "HostLeft", "Removed", "Full", "OtherGame", "OtherVersion", "OtherContent", "Unreachable", "Lost" or "Broken". text is a longer explanation for the player, or empty. |
| `self:OnPeerJoined(peer: integer)` | Called when another player has joined the session. |
| `self:OnPeerLeft(peer: integer, reason: string, text: string)` | Called when another player has left: "Left", "Removed", "Lost" or "Broken". |
| `self:OnMessage(peer: integer, name: string, values: table)` | Called when a script of this peer has called Network.Send. It is called before FixedUpdate, and also while a PauseMenu is open. A manipulated game can send anything, so check important values before using them. |
| `self:OnLobbies(lobbies: list of Lobby, problem: string)` | The result of Lobbies.Find: all lobbies that were found, which can be none. problem is empty, or the reason why the search failed. |
| `self:OnInvited(lobby: Lobby)` | Called when the player has accepted a friend's invitation, in Steam and not in the game. To join, call Network.Join(lobby.Address), after Network.Leave() if they are already in a session. Only works after Lobbies.Connect. |
| `self:OnReload()` | Called when the script's file was changed while the game is running. self keeps its data. |
| `self:Destroy()` | Called before the entity or the script is removed. Everything is still available. Not called when the game ends. |

## Timer

The result of After and Every.

| | |
|---|---|
| `timer:Stop()` | Stops the timer. |
| `timer:IsWaiting(): boolean` | Whether the timer will still be called. |

## Entity

An object in the scene. Its components are available by name: entity.RigidBody is nil if it has none, and its fields are read and set like entity.RigidBody.Mass. Two references to the same entity are ==, and an entity can be the key of a table.

| | |
|---|---|
| `entity.Name: string` | The name shown in the Outliner. Can be set. |
| `entity.Id: string` | A unique id of 16 digits that never changes. |
| `entity.Parent: Entity?` | The entity that it moves with, or nil. When it is changed, the entity keeps the values of its Transform. Can be set. |
| `entity.Children: list of Entity` | A list of its direct children. |
| `entity.WorldPosition: Vec3` | Its position in the world. entity.Transform.Position is the position relative to its parent. Can be set. |
| `entity.WorldRotation: Rotation` | Its rotation in the world. Can be set. |
| `entity.Forward: Vec3` | Its forward direction in the world: -z. |
| `entity.Right: Vec3` | Its right direction in the world: +x. |
| `entity.Up: Vec3` | Its up direction in the world: +y. |
| `entity:IsAlive(): boolean` | Whether it still exists. Nothing else can be used on a destroyed entity. |
| `entity:Has(component: string): boolean` | Whether it has this component. |
| `entity:Add(component: string, values?: table): Component` | Adds a component: entity:Add("RigidBody", { Mass = 5 }). Fields that are not given have their default value. |
| `entity:Remove(component: string): boolean` | Removes a component. Returns false if it had none. |
| `entity:Destroy()` | Removes it from the game with all its children, after all scripts have been updated. Until then it still exists, but IsAlive returns false. |
| `entity:Copy(parent?: Entity): Entity` | Duplicates it with all its children and scripts, with the same parent or another one. |
| `entity:Find(name: string): Entity?` | Returns the first entity with this name anywhere below it, or nil. |
| `entity:IsInside(other: Entity): boolean` | Whether it is anywhere below the other one, or the same. |
| `entity:LookAt(place: Vec3)` | Rotates it to face a position in the world. |
| `entity:ToWorld(place: Vec3): Vec3` | Converts a position relative to this entity to a position in the world. |
| `entity:ToLocal(place: Vec3): Vec3` | Converts a position in the world to a position relative to this entity. |
| `entity:Touches(): list of Touch` | Everything that touches it now, as of the last physics step. |
| `entity:Script(name?: string): Script?` | Returns the self of its script with this name, or nil: door:Script("Door"):Open(). Without a name, the first one. |
| `entity:AddScript(script: Script, values?: table): Script?` | Attaches a script and calls its Create at once: enemy:AddScript("Scripts/Enemy.lua", { Speed = 3 }). |
| `entity:RemoveScript(name: string)` | Removes a script, at the end of the current FixedUpdate or Update phase. |

## World

The scene that is being played.

| | |
|---|---|
| `World.Create(name: string, components?: table, parent?: Entity): Entity` | Creates an entity: World.Create("Ball", { Transform = { Position = Vec3(0, 5, 0) }, RigidBody = {} }). It always has a Transform. Its scripts start at once. |
| `World.Spawn(prefab: Prefab, position?: Vec3, rotation?: Rotation, parent?: Entity): Entity` | Creates an instance of a prefab: World.Spawn("Prefabs/Shot.prefab", self.Entity.WorldPosition). The position is in the world; without it the instance is at the position of its parent. Its scripts start at once. |
| `World.Find(name: string): Entity?` | Returns the first entity with this name in the order of the Outliner, or nil. |
| `World.FindAll(name: string): list of Entity` | Returns all entities with this name, in which * stands for any text: World.FindAll("Coin*"). |
| `World.With(component: string): list of Entity` | Returns all entities that have this component, in the order of the Outliner. |
| `World.Roots(): list of Entity` | Returns all entities without a parent. |
| `World.Load(path: string)` | Loads another scene, which begins with the next step: World.Load("Scenes/Level2.scene"). Use the table Shared for data that has to be kept. |
| `World.Reload()` | Restarts this scene. |
| `World.Scene(): string` | The path of this scene. |

## Component

A component of an entity, or a part of one. Its fields are available by name. This is a reference and not a copy, so body.Mass = 5 changes the body. pairs() iterates over the fields.

| | |
|---|---|
| `component:Change(values: table)` | Sets several fields at once, all or none: joint:Change{ Min = 10, Max = 20 }. Parts are given by their path: ["Position.y"] = 2. |
| `component:ToTable(): table` | Returns a copy of all its values as a plain table. |

## List

A list in a component, from 1 to #list. list[i] is a reference to the element and not a copy; list[#list + 1] = value appends an element.

| | |
|---|---|
| `list:Add(value: any)` | Adds an element at the end. |
| `list:Insert(index: integer, value: any)` | Inserts an element there, and moves the following ones up by one. |
| `list:Remove(index?: integer)` | Removes an element; the following ones move down by one. Without an index, the last one. |
| `list:Clear()` | Removes all elements. |
| `list:ToTable(): table` | Returns a copy of all its values as a plain table. |

## Input

Local players from 1, default 1. Changes that return text give an empty string on success and an explanation on failure.

| | |
|---|---|
| `Input.IsDown(action: string, player?: integer): boolean` | Whether it is held down. |
| `Input.WasPressed(action: string, player?: integer): boolean` | Whether it was pressed since the last step. |
| `Input.WasReleased(action: string, player?: integer): boolean` | Whether it was released since the last step. |
| `Input.Value(action: string, player?: integer): number` | The value of an action of type Axis: from -1 to 1. |
| `Input.Vector(action: string, player?: integer): Vec2` | The value of an action of type Vector: x to the right and y up, with a length of at most 1. |
| `Input.Control(control: string, player?: integer): number` | The value of a key, button or stick, regardless of the actions: Input.Control("Space") is 1 while it is held down. |
| `Input.Pointer(): Vec2` | The position of the mouse pointer, in pixels from the top left corner of the screen. |
| `Input.Devices(): list of InputDevice` | The connected devices with Id, Name, Guid, Type and Player. Player 0 means the shared keyboard or an unassigned gamepad. |
| `Input.AssignDevice(device: integer, player: integer): string` | Assigns a connected gamepad to a player. 0 unassigns it. |
| `Input.ControlDisplayName(control: string, device: integer): string` | The button label for a recognized gamepad, otherwise the control name. |
| `Input.CanRebind(action: string, player?: integer): boolean` | Whether the player can change the bindings of the action. |
| `Input.DeadZone(action: string, player?: integer): number` | The dead zone of the stick for this action, as of this step. |
| `Input.SetDeadZone(action: string, zone: number, player?: integer): string` | Sets the dead zone from 0 to 0.9 in the current profile. |
| `Input.Bindings(action: string, player?: integer): list of InputBinding` | The binding slots of the selected profile. Use Id to change one. Disabled slots can be assigned again. |
| `Input.BeginRebind(options: RebindOptions): string` | Waits for the player to press the new control, before menus and gameplay receive it. Set Action, Binding (slot Id), and optionally Player, Device and Timeout in seconds (default: no timeout). |
| `Input.RebindState(): RebindResult` | The Status: Idle, Listening, InvalidInput (Message explains why; still listening), Conflict, Completed, Canceled, TimedOut, Rejected or DeviceDisconnected. |
| `Input.CancelRebind()` | Keeps the previous binding and stops listening. |
| `Input.ResolveConflict(choice: string): string` | Resolves a conflict: Swap or Replace the OtherBinding of OtherAction. CancelRebind keeps both unchanged. |
| `Input.Bind(options: RebindOptions, control: string, direction?: string): string` | Binds a control directly. The rules of BeginRebind apply; check RebindState for a Conflict. Direction: Both, Positive or Negative. |
| `Input.ClearBinding(options: RebindOptions): string` | Disables a binding slot if this is allowed. |
| `Input.ResetBindings(player: integer, action?: string): string` | Restores the project's defaults for one action or the whole selected profile. |
| `Input.Profiles(player: integer): list of string` | The names of this player's control profiles. |
| `Input.Profile(player: integer): string` | The name of the selected profile. |
| `Input.SelectProfile(player: integer, name: string): string` | Selects a profile. A new one is created from the project's defaults. |
| `Input.SaveBindings(): string` | Saves the profiles and selections for the next run. The project's defaults are not changed. |

## Game

The game as a whole.

| | |
|---|---|
| `Game.Seconds(): number` | The time since the start, in game time. |
| `Game.Step(): integer` | The number of the current step, from 1. |
| `Game.StepSeconds(): number` | The duration of a step. It is always the same. |
| `Game.IsPaused(): boolean` | Whether the game is paused because a Canvas with the Purpose PauseMenu is open. Until it is closed, only the scripts on the open menu are updated, and all others only receive clicks. |
| `Game.Save(name: string, values: table): string` | Saves a table for the next time this game is played on this computer: Game.Save("Settings", { Speed = 2 }). It can contain numbers, texts, true and false, lists and tables with text keys; a vector becomes a list of its numbers. It replaces the data with the same name and writes a file, so do not call it in every step. Returns an empty text, or the reason why it failed. |
| `Game.Load(name: string): table\|nil` | Returns the table that Game.Save has saved under this name, or nil. Players can change the file, so check its contents before using them. |
| `Game.Quit()` | Ends the game after this step. |

## Log

Writes to the Output Log, like print(...).

| | |
|---|---|
| `Log.Info(what: any)` | Any value; the contents of tables are not shown. |
| `Log.Warning(what: any)` | The same as a warning. |
| `Log.Error(what: any)` | Only writes a line. To stop the script, use error("..."). |

## Plugins

The functions that the project's plugins provide for scripts, by plugin id: Plugins["example.wind"].Blow{ Strength = 3 }. Each function takes one table with named arguments, all of them optional, and returns one table or nothing. The available functions are listed by the plugins, by Script.Api and by code completion.

## Shared

A table for data that all scripts share: Shared.Score = 3. It is kept when another scene is loaded, and is cleared when the game ends.

## Asset

A mesh, a sound, a texture or another asset. Wherever an asset is expected, its path works as well.

| | |
|---|---|
| `asset.Path: string` | The path of its file, relative to the project's folder. |
| `asset.Name: string` | The name of its file without the extension, or of the part in it. |
| `asset.Kind: string` | The type: "Mesh", "Sound", ... |
| `asset.Id: string` | Its id, as 16 digits. It stays the same when the file is moved. |

## Assets

The assets of the project.

| | |
|---|---|
| `Assets.Get(path: string, kind?: string): Asset` | Returns the asset with this path, "Models/Crate.glb", or a part of a file, "Models/Crate.glb/Lid". With a type, such as "Mesh", also the only one of that type in a file. Built-in assets are found by name: "Cube". |
| `Assets.All(kind?: string): list of Asset` | Returns a list of all assets, or of all assets of one type. |

## Physics

Physics queries, based on the last physics step.

| | |
|---|---|
| `Physics.CastRay(from: Vec3, direction: Vec3, length: number, options?: PhysicsOptions): Hit?` | Returns the first object along the ray, or nil. Objects that the ray starts in are ignored. |
| `Physics.CastShape(shape: Collider, from: Vec3, direction: Vec3, length: number, options?: PhysicsOptions): Hit?` | Does the same for a moving shape: { Shape = "Sphere", Radius = 0.5 }, as in a Collider. Objects that it overlaps at the start are hit at a Distance of 0. |
| `Physics.Overlap(shape: Collider, at: Vec3, options?: PhysicsOptions): list of Entity` | Returns a list of everything that a shape would overlap there. |

## Terrain

The ground of a Terrain. Every function uses the terrain whose ground is nearest, directly below or above the position, or the entity given as the last argument. Functions that read return nil where there is no ground. Functions that change something return nil if there is no terrain, and false if the position is too far from it. Layers are numbered from 1 to 4. Changes are visible at once, last until the scene is loaded again and are never saved.

| | |
|---|---|
| `Terrain.HeightAt(place: Vec3, terrain?: Entity): number?` | The height of the ground at this position, in the world: transform.Position = place:With{ y = Terrain.HeightAt(place) }. |
| `Terrain.NormalAt(place: Vec3, terrain?: Entity): Vec3?` | The normal of the ground at this position, with a length of 1: its y is 1 where the ground is flat and smaller where it is steeper. |
| `Terrain.LayerAt(place: Vec3, terrain?: Entity): integer?` | The strongest painted layer at this position: for example for footsteps. |
| `Terrain.SharesAt(place: Vec3, terrain?: Entity): list of number?` | The strength of each of the four layers at this position: four numbers that add up to 1. |
| `Terrain.Size(terrain?: Entity): Vec2?` | The size in meters along its own X and its own Z. Without an argument, that of the first terrain. Its entity is at the center, unless Terrain.Resize has added more to one side than to the other. |
| `Terrain.Heights(from: Vec3, to: Vec3, columns: integer, rows: integer, terrain?: Entity): list of number?` | Returns many heights at once, over a rectangle between two corners: a list, row by row from -Z to +Z, each from -X to +X, with the outer ones on the edges. false where there is no ground. At most 65536 numbers. Without a terrain argument, the terrain whose ground is nearest to the center of the rectangle is used; the y of the corners only matters for this. |
| `Terrain.Raise(place: Vec3, radius: number, meters: number, falloff?: number, terrain?: Entity): boolean?` | Raises the ground by this many meters, or lowers it if the number is negative: fully at the center, and less toward the radius. falloff is the part of the radius over which the effect fades out: 0 gives vertical walls, 1 a round bowl; 0.5 by default. Returns whether the ground has changed. |
| `Terrain.Flatten(place: Vec3, radius: number, height: number, strength?: number, terrain?: Entity): boolean?` | Flattens the ground at a height in the world, so that something can stand on it. With a strength below 1 it only moves part of the way, for gradual changes. Returns the same as Raise. |
| `Terrain.Smooth(place: Vec3, radius: number, strength?: number, terrain?: Entity): boolean?` | Removes bumps that are narrower than a quarter of the radius, or than three cells if that is more. Returns the same as Raise. |
| `Terrain.Paint(place: Vec3, radius: number, layer: integer, strength?: number, terrain?: Entity): boolean?` | Paints a layer, 1 to 4: tracks, ash around a fire. With a strength below 1 it is mixed with the existing layers. Returns the same as Raise. |
| `Terrain.SetHeights(from: Vec3, to: Vec3, columns: integer, heights: list of number, terrain?: Entity): boolean?` | Sets the ground to a grid of heights, in the same order as Heights: they are spread over the rectangle between two corners, with the given number of columns in each row, and interpolated smoothly. A few heights are enough for wide hills. false: the ground stays unchanged there. Without a terrain argument, the same terrain as in Heights is used. Returns the same as Raise. |

## Sound

For sounds that do not belong to an entity. For an entity's own sounds use a SoundSource.

| | |
|---|---|
| `Sound.Play(sound: Sound, options?: SoundOptions): PlayingSound` | Plays a sound at the same volume everywhere: the click of a button. |
| `Sound.PlayAt(sound: Sound, place: Vec3, options?: SoundOptions): PlayingSound` | Plays a sound at a position in the world: a shot, a footstep. |
| `Sound.Prepare(sound: Sound)` | Loads a sound now, so that there is no delay when it is played for the first time. |
| `Sound.SetGroupVolume(group: string, volume: number, fadeSeconds?: number)` | Sets the volume of one of the project's Audio.Groups, or of "Master", which is everything. |
| `Sound.GroupVolume(group: string): number` | The current volume of a group. |

## PlayingSound

The result of Sound.Play. It has no effect once the sound is over.

| | |
|---|---|
| `playingSound:IsPlaying(): boolean` | Whether it is still playing. |
| `playingSound:Seconds(): number` | The current time in the sound. 0 when it is over. |
| `playingSound:Stop(fadeSeconds?: number)` | Stops it, at once or with a fade-out. |
| `playingSound:SetVolume(volume: number, fadeSeconds?: number)` | 1 is the original volume. |
| `playingSound:SetPitch(pitch: number)` | 2 is twice as fast and one octave higher. |
| `playingSound:Move(place: Vec3)` | Moves a sound that was started with Sound.PlayAt. |

## Graphics

The graphics settings of the game. They start with those of the project, and are kept when the scene changes.

| | |
|---|---|
| `Graphics.Get(): GraphicsSettings` | Returns the current settings. |
| `Graphics.Set(settings: GraphicsSettings)` | Changes the settings that are in the table. The others stay as they are. |

## Interface

The interface that the player sees on the screen. It consists of entities with a Canvas, a Box, an Image, a Text, a Button or an InputField, which are changed like any others: self.Entity.Text.Text = "3".

| | |
|---|---|
| `Interface.Pixels(): Vec2` | The size of the game's view. |
| `Interface.SizeOf(entity: Entity): Vec2` | The current size of a Box, in units of its Canvas, or the size of the visible area of a Canvas: its Size, or more on one side. |
| `Interface.FromPixels(pixels: Vec2, entity: Entity): Vec2` | Converts a position on the screen to a position in a Canvas or a Box, in its units from its top left corner: Interface.FromPixels(Input.Pointer(), self.Entity), for example for dragging or a slider. |
| `Interface.FromWorld(place: Vec3, entity: Entity): Vec2?` | Converts a position in the world in the same way, or returns nil if it is behind the camera: for example for a name above a character's head. Use it as the Position of a Box with the Anchor TopLeft. |
| `Interface.At(pixels: Vec2): Entity?` | Returns the topmost visible Box at a position on the screen, or nil: for example the Box that an item was dropped on. |
| `Interface.IsPointerOver(): boolean` | Whether the mouse is over a button, an input field or a Box that BlocksPointer, or a menu is shown: clicks then do not reach the game. |
| `Interface.Chosen(): Entity?` | The entity with the button or the input field that the mouse is over or that is selected with the keyboard, or nil. |
| `Interface.Choose(button?: Entity): boolean` | Selects a button or an input field, as the keyboard does; nil: none. Returns false if it cannot be selected because it is not visible or not enabled. |

## Network

The session with other players, who are called peers and have numbers. One of them is the host. It continues when another scene is loaded. The script callbacks OnSessionStart, OnPeerJoined, OnMessage and others report what happens in it, and none of its values change during a step.

| | |
|---|---|
| `Network.Host(address: string, options?: SessionOptions): string` | Lets others join. The prefix of the address decides how they connect: "udp:" is the local network, "steam:" uses Steam, "memory:name" is for games in the same program. Returns an empty text, or the reason why it failed. OnSessionStart follows in the next step. |
| `Network.Join(address: string, options?: SessionOptions): string` | Joins the session of a host, using the host's Network.Address(). Returns an empty text, or the reason why it cannot be tried. This takes a while: then OnSessionStart is called, or OnSessionEnd if it failed. |
| `Network.Leave()` | Leaves the session, and ends it for everybody if this player is the host. OnSessionEnd follows. Does nothing without a session. |
| `Network.State(): string` | "Idle", "Joining", "Running" or "Ended". Messages can only be sent while it is Running. |
| `Network.IsHost(): boolean` | Whether this player is the host of a session. |
| `Network.Me(): integer` | The number of this player, or 0 while there is no session. |
| `Network.Address(): string` | For a host: the address that others pass to Network.Join. |
| `Network.Members(): list of SessionMember` | Returns a list of all players in the session with Id and Name, including this one, in the order in which they joined. |
| `Network.Peers(): list of integer` | A list of the numbers of all others in the session. |
| `Network.Ping(peer: integer): number?` | The round-trip time of a message in seconds. nil if it is unknown: a client only knows that of the host. |
| `Network.Send(name: string, values?: table, options?: MessageOptions): boolean` | Calls OnMessage(peer, name, values) in all scripts of the other players, or of one of them. The table can contain numbers, texts, true and false, vectors, rotations, lists and tables with text keys, but no entities: they are different for each player. It is sent at the end of the step. Returns false if there is no session, or the peer has left. |
| `Network.Remove(peer: integer, text?: string): boolean` | For a host: removes a player, who can read the text. Returns false if they are not in the session, or this is not the host. |

## Lobbies

Lobbies let players find a session. A lobby shows a session to others, with the game's own texts, such as a code or a map. The service says where: "local" is the local network and this computer. Only games with the same Game and Version in their project's Network settings find each other.

| | |
|---|---|
| `Lobbies.Open(service: string, texts?: table): string` | For a host: lets others find the session, by texts such as { code = Lobbies.MakeCode() }. The lobby contains the session's address and the number of players, and closes with the session. Calling this again changes its texts. Returns an empty text, or the reason why it failed. |
| `Lobbies.Close()` | New players can no longer find the session. Players who have joined stay. |
| `Lobbies.Find(service: string, texts?: table): string` | Searches for all lobbies that match each of these texts, or for all lobbies. The result arrives in OnLobbies, after about a second. Returns an empty text, or the reason why the search is not possible. |
| `Lobbies.MakeCode(): string` | Returns six random letters and digits that players can tell each other, such as "K7QX2M". They are always different, even in a game that starts with the same Seed. |
| `Lobbies.Connect(service: string): string` | Connects to a service with user accounts: "steam", with the engine's plugin for it. After that MyName and Friends return data and OnInvited is called; Steam shows that the player is playing. Open and Find also connect. Returns an empty text, or the reason why it failed, for example because Steam is not running. |
| `Lobbies.MyName(service: string): string` | The player's name in the service, or an empty text if it is not connected or has no names, such as "local". |
| `Lobbies.Friends(service: string): list of Friend` | Returns a list of the player's friends in the service with Id, Name, IsOnline and IsPlaying. Empty in the same cases as MyName. It changes when friends come and go, so call it again every few seconds. |
| `Lobbies.Invite(service: string, friend: string): string` | Invites a friend, by the Id from Friends, to the open lobby in that service. They receive a message in Steam, and their game receives OnInvited once they have accepted. Returns an empty text, or the reason why it failed. |

## Global names

These do not belong to a table. Vectors and colors are values like numbers: they are never changed, only replaced.

| | |
|---|---|
| `Wait(seconds?: number)` | In a function started with self:Run: continues after this time. |
| `WaitUntil(isTrue: function)` | In a function started with self:Run: continues when isTrue() returns true. |
| `Vec2(x?: number, y?: number): Vec2` | Two numbers. Vec2(1) is Vec2(1, 1), Vec2() is Vec2(0, 0). |
| `Vec3(x?: number, y?: number, z?: number): Vec3` | Three numbers: a position or a direction. +y is up, -z is forward. |
| `Vec4(x?: number, y?: number, z?: number, w?: number): Vec4` | Four numbers. |
| `Color(r: number, g: number, b: number, a?: number): Vector` | Linear red, green and blue from 0 to 1, and optionally opacity: a Vec3 or a Vec4 that is shown as a color in Details. |

## Vector

Vec2, Vec3 and Vec4. Their components are x, y, z and w, or r, g, b and a. They are added, subtracted, multiplied and divided per component, or by a single number; -v and == work too.

| | |
|---|---|
| `vector:With(changes: table): Vector` | Returns a copy with some components replaced: position:With{ y = 0 }. |
| `vector:Length(): number` | The length. |
| `vector:Normalized(): Vector` | The same direction with a length of 1. A vector of length 0 stays as it is. |
| `vector:Distance(other: Vector): number` | The distance to another position. |
| `vector:Dot(other: Vector): number` | The dot product. |
| `vector:Cross(other: Vec3): Vec3` | The cross product of two Vec3: perpendicular to both. |
| `vector:Mix(other: Vector, share: number): Vector` | Interpolates between the two: 0 is this one, 1 the other. |
| `vector:Towards(other: Vector, step: number): Vector` | Moves by this distance toward the other, but not beyond it. |
| `vector:Limited(length: number): Vector` | The same vector, but no longer than this. |

## Rotation

A rotation. a * b rotates by b first and then by a; rotation * Vec3 rotates a direction. All angles are in degrees.

| | |
|---|---|
| `Rotation.Degrees(x: number, y: number, z: number): Rotation` | Creates a rotation around x (up and down), y (to the left) and z (roll), as shown in Details. |
| `Rotation.Around(axis: Vec3, degrees: number): Rotation` | Creates a rotation around an axis of any length. |
| `Rotation.Look(direction: Vec3): Rotation` | Creates a rotation that points forward, -z, in this direction. |
| `rotation:ToDegrees(): Vec3` | The three angles, in the same format as for Rotation.Degrees. |
| `rotation:Inverse(): Rotation` | The opposite rotation. |
| `rotation:Angle(other: Rotation): number` | The angle between the two in degrees. |
| `rotation:Mix(other: Rotation, share: number): Rotation` | Interpolates between the two the shortest way: 0 is this one, 1 the other. |
| `rotation:Towards(other: Rotation, degrees: number): Rotation` | Rotates by this angle toward the other, but not beyond it. |

## math

Lua's standard math functions, and these.

| | |
|---|---|
| `math.clamp(value: number, least: number, most: number): number` | Limits the value to this range. |
| `math.mix(from: number, to: number, share: number): number` | Interpolates between the two: 0 is the first, 1 the second. |
| `math.towards(from: number, to: number, step: number): number` | Moves by this amount toward the second value, but not beyond it. |
| `math.round(value: number): integer` | Rounds to the nearest whole number. |
| `math.sign(value: number): integer` | The sign: -1, 0 or 1. |

## Tables

Tables that some functions take or return. All fields of the tables that they take are optional.

### Touch

A contact between two objects, seen from the one whose script is called.

| Field | Type | |
|---|---|---|
| `Other` | Entity | nil if it no longer exists |
| `Part` | Entity | The entity with the Collider that is touched, if a body has several |
| `OtherPart` | Entity | The same for the other object |
| `IsTrigger` | boolean | One of the two is a trigger, so nothing is blocked |
| `Position` | Vec3 | The position, in the world |
| `Normal` | Vec3 | The normal of the other object's surface, toward this one |
| `Speed` | number in m/s | The speed at which they met |
| `Joint` | string | The joint of its skeleton, if it is a falling Ragdoll: "Head". Otherwise it is empty |
| `OtherJoint` | string | The same for the other object |

### JointBreak

A joint that broke because the force was too great.

| Field | Type | |
|---|---|---|
| `Position` | Vec3 | The position of the joint, in the world |
| `Force` | number in N | The force on the joint |
| `Torque` | number in N m |  |

### AnimationEvent

An event from an animation clip.

| Field | Type | |
|---|---|---|
| `Name` | string | The event's name in the clip: "Step" |
| `Motion` | string | The motion or clip that contains it |

### Lobby

A session that was found. All of this was written by other players.

| Field | Type | |
|---|---|---|
| `Address` | string | For Network.Join |
| `Name` | string | The host's name, as they entered it |
| `Members` | integer | The number of players, including the host |
| `Max` | integer | The maximum number of players |
| `Data` | any | Its texts by name, as given to Lobbies.Open |

### InputDevice

| Field | Type | |
|---|---|---|
| `Id` | integer |  |
| `Player` | integer |  |
| `Type` | string |  |
| `Name` | string |  |
| `Guid` | string |  |

### InputBinding

| Field | Type | |
|---|---|---|
| `Control` | "A", "B", "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q", "R", "S", "T", "U", "V", "W", "X", "Y", "Z", "Digit0", "Digit1", "Digit2", "Digit3", "Digit4", "Digit5", "Digit6", "Digit7", "Digit8", "Digit9", "F1", "F2", "F3", "F4", "F5", "F6", "F7", "F8", "F9", "F10", "F11", "F12", "Escape", "Enter", "Tab", "Space", "Backspace", "Insert", "Delete", "Home", "End", "PageUp", "PageDown", "Left", "Right", "Up", "Down", "CapsLock", "ScrollLock", "NumLock", "PrintScreen", "Pause", "Menu", "LeftShift", "LeftControl", "LeftAlt", "LeftSuper", "RightShift", "RightControl", "RightAlt", "RightSuper", "Apostrophe", "Comma", "Minus", "Period", "Slash", "Semicolon", "Equal", "LeftBracket", "Backslash", "RightBracket", "Backquote", "IntlBackslash", "Keypad0", "Keypad1", "Keypad2", "Keypad3", "Keypad4", "Keypad5", "Keypad6", "Keypad7", "Keypad8", "Keypad9", "KeypadDecimal", "KeypadDivide", "KeypadMultiply", "KeypadSubtract", "KeypadAdd", "KeypadEnter", "KeypadEqual", "MouseLeft", "MouseRight", "MouseMiddle", "MouseBack", "MouseForward", "GamepadSouth", "GamepadEast", "GamepadWest", "GamepadNorth", "GamepadLeftBumper", "GamepadRightBumper", "GamepadBack", "GamepadStart", "GamepadGuide", "GamepadLeftStick", "GamepadRightStick", "GamepadUp", "GamepadRight", "GamepadDown", "GamepadLeft", "GamepadLeftX", "GamepadLeftY", "GamepadRightX", "GamepadRightY", "GamepadLeftTrigger", "GamepadRightTrigger", "MouseX", "MouseY", "WheelX" or "WheelY" |  |
| `Scale` | number | -1 inverts it |
| `Part` | "X" or "Y" | For a vector: the axis that it is added to |
| `Direction` | "Both", "Positive" or "Negative" |  |
| `Player` | integer, 0 to 16 | 0 for all local players |
| `Id` | string |  |
| `Disabled` | boolean |  |

### RebindOptions

| Field | Type | |
|---|---|---|
| `Action` | string |  |
| `Binding` | string | The Id from Input.Bindings |
| `Player` | integer, at least 1 |  |
| `Device` | integer, at least 0 |  |
| `Timeout` | number, at least 0 | In seconds; 0 waits indefinitely |
| `AxisThreshold` | number, 0 to 1 |  |
| `ReleaseThreshold` | number, 0 to 1 |  |
| `KeyboardAndMouse` | boolean | A key can take the place of a mouse button, and the reverse |

### RebindResult

| Field | Type | |
|---|---|---|
| `Status` | string |  |
| `Error` | string |  |
| `Message` | string |  |
| `Control` | string |  |
| `Category` | string |  |
| `OtherAction` | string |  |
| `OtherBinding` | string |  |

### PhysicsOptions

Filters for a physics query.

| Field | Type | |
|---|---|---|
| `Layers` | list of string | Only colliders in one of these layers. Empty: all |
| `SeesTriggers` | boolean |  |
| `Except` | Entity | An entity to ignore, usually self.Entity |
| `Rotation` | Rotation | For a shape |

### Hit

The result of a physics query.

| Field | Type | |
|---|---|---|
| `Entity` | Entity | The entity with the RigidBody or the Character; if there is neither, the one with the Collider |
| `Part` | Entity | The entity with the Collider |
| `Position` | Vec3 | The position of the hit, in the world |
| `Normal` | Vec3 | The normal of the surface, toward the origin of the query |
| `Distance` | number in m |  |
| `Joint` | string | The joint of its skeleton, if it is a Ragdoll that is falling, or that stands and has a HitLayer: "Head". Otherwise it is empty |

### SoundOptions

How a sound is played, with the same settings as a SoundSource.

| Field | Type | |
|---|---|---|
| `Group` | string | One of the project's Audio.Groups |
| `Volume` | number, 0 to 16 |  |
| `Pitch` | number, 0.01 to 100 | 2 is twice as fast and one octave higher |
| `Loops` | boolean |  |
| `Near` | number, at least 0 m | Up to this distance it has its full volume |
| `Far` | number, at least 0 m | Beyond this distance it cannot be heard |
| `Falloff` | "Natural" or "Linear" |  |
| `FadeSeconds` | number, at least 0 s | How long it fades in |
| `Start` | number, at least 0 s | The position in the sound at which it starts |
| `Priority` | integer | Higher ones are kept when too many sounds are playing |

### GraphicsSettings

| Field | Type | |
|---|---|---|
| `RayTracedShadows` | boolean | Shadows are sharp where objects touch and get softer with distance. On graphics cards without ray tracing they stay as they are |
| `RayTracedReflections` | boolean | Smooth surfaces reflect what is around them, even what is outside the frame. On graphics cards without ray tracing they stay as they are |
| `CloudQuality` | "High" or "Low" | How finely thick clouds are drawn. Low takes about a third of the time, and their edges are softer |

### SessionOptions

How a game joins a session.

| Field | Type | |
|---|---|---|
| `Name` | string | The name that the others see. At most 64 bytes of it |
| `Max` | integer, 0 to 1000 | For a host: the maximum number of players, including the host. 0: as set in the project's Network settings |

### SessionMember

A player in the session.

| Field | Type | |
|---|---|---|
| `Id` | integer | The number of the peer. The host is 1 |
| `Name` | string | The name that they chose: it can be empty, or the same as another player's |

### MessageOptions

Who receives a message, and how.

| Field | Type | |
|---|---|---|
| `To` | integer | The number of a single peer. 0: all others |
| `Way` | "Reliable", "Unreliable" or "Newest" | "Reliable": always arrives once, in order. "Unreliable": arrives at once or never. "Newest": the same, but dropped if a newer message with the same name has already arrived: for values that are sent in every step, such as a position |

### Friend

A friend of the player in a service such as Steam.

| Field | Type | |
|---|---|---|
| `Id` | string | For Lobbies.Invite |
| `Name` | string | Their name in the service |
| `IsOnline` | boolean | Whether they would see an invitation now |
| `IsPlaying` | boolean | Whether they are playing this game |

## Components

The components of an entity are available by name, such as `entity.RigidBody`, or `nil` if it has none. All fields can be read and set, except those listed under "While the game is running" that do not say that they can be set.

### Animator

Animates the joints of a skeleton. The meshes below it that are bound to joints follow.

| Field | Type | |
|---|---|---|
| `Skeleton` | Skeleton |  |
| `Motions` | list of Motion | The animations it can play |
| `Playing` | string | The name of the current motion. Another name fades to that motion. Empty: the rest pose of its skeleton |
| `FadeSeconds` | number, at least 0 s | The duration of the fade from one motion to the next |
| `Speed` | number, at least 0 | The speed of everything it plays. 0 pauses it |
| `Start` | number, at least 0 s | The start time in the first motion, so that the characters of a crowd do not move in sync. Before the game starts, this pose is shown |
| `Graph` | AnimationGraph | Controls the animation by parameters, instead of Motions, Playing and FadeSeconds. Empty: those are used |
| `Parameters` | list of AnimatorParameter | The parameters of its Graph that differ from the graph's defaults. Meant to be changed while the game is running |

While the game is running:

| | |
|---|---|
| `animator:Play(motion: string)` | Plays one of its Motions from the start, even if it is already playing. |
| `animator:Set(parameter: string, value: any)` | Sets a parameter of its Animation Graph: a number, true or false, a Vec3 such as the WorldPosition that a Look At node follows, or for a Quat a Rotation such as the WorldRotation of the ground under a foot. |
| `animator:Fire(trigger: string)` | Activates a trigger of its Animation Graph. |
| `animator:Progress(motion: string): number?` | The progress of a motion, or of a state of its Animation Graph, from 0 to 1, or nil if it is not playing. |
| `animator:State(machine?: string): string?` | The name of the current state of a State Machine in its Animation Graph. Without a machine name, the first one is used. |

### Atmosphere

A sky for a place, a date and a time: sun, moon, stars, clouds and haze, and all of their light. It replaces a DirectionalLight and a Sky. A scene only needs one.

| Field | Type | |
|---|---|---|
| `Time` | number, 0 to 24 hours | The time of day, by the sun at that place: at 12 it is near its highest point |
| `Speed` | number, -1440 to 1440 min/s | How many minutes of the day pass in a second while the game is running. 0: the time stands still; 0.0167: real time |
| `Year` | integer, 1 to 9999 | The moon is accurate from 1900 to 2100 |
| `Month` | integer, 1 to 12 |  |
| `Day` | integer, 1 to 31 | The day of the month |
| `Latitude` | number, -90 to 90 degrees | The latitude of the place; negative: south of the equator. Together with the date it decides how high the sun rises and how long the day is |
| `North` | number in degrees | The direction of north, around the vertical axis, counterclockwise from above. 0: along -Z, so that the sun rises toward +X |
| `Air` | number, 0 to 8 | The density of clear air. More: a deeper blue and redder evenings |
| `Haze` | number, 0 to 30 | Dust and droplets. More: a pale horizon, a glow around the sun, and less visibility. 0.1: the air of high mountains; 1: a clear day with 60 km of visibility; 5: a hazy one, 16 km; 30: mist, 3 km. For fog increase Distance too: 30 and a Distance of 20 leave 150 m |
| `HazeColor` | Vec3, 0 to 1 | Linear |
| `HazeGlow` | number, 0 to 0.95 | How concentrated the glow is around the sun. 0: the haze is equally bright in all directions |
| `Ozone` | number, 0 to 8 | Keeps the sky above blue after sunset |
| `Distance` | number, 0 to 1000 | A multiplier for the air between the camera and distant objects. More makes a small landscape look large. The sky does not change |
| `GroundColor` | Vec3, 0 to 1 | Linear. The color of the ground outside the scene: visible below the horizon, and in the light from below |
| `SunIntensity` | number, at least 0 lux | The intensity of sunlight before it passes through the air. The sky, the moon and the night all depend on it |
| `SunSize` | number, 0.1 to 50 | Relative to its real size |
| `MoonIntensity` | number, 0 to 100 | The strength of moonlight, relative to its real strength in that phase |
| `MoonSize` | number, 0.1 to 50 | Relative to its real size |
| `MoonFollowsDate` | boolean | The moon has its real position and phase for that date. If not, MoonPhase and MoonBehind set them |
| `MoonPhase` | number, 0 to 1 | The phase of the moon. 0: new moon, 0.12: a thin crescent, 0.25: first quarter, 0.5: full moon, 0.75: last quarter, 1: new moon again |
| `MoonBehind` | number, 0 to 360 degrees | The angle between the sun and the moon. 0: next to the sun, visible by day; 90: visible in the evening; 180: opposite the sun, visible all night; 270: visible in the morning |
| `Stars` | number, 0 to 20 | The brightness of the stars. 0: none |
| `MilkyWay` | number, 0 to 20 | The brightness of the Milky Way. 0: none |
| `HighClouds` | number, 0 to 1 | Thin, high clouds: the share of the sky that they cover. They move with the time |
| `CloudCover` | number, 0 to 1 | Thick clouds: the share of the sky that they cover. They cast shadows. 0: none; 0.35: fair weather; 0.7: broken; 1: overcast |
| `CloudHeight` | number, 0 to 12000 m | The height of the bottom of thick clouds above the origin |
| `CloudThickness` | number, 100 to 12000 m | The height of the highest thick clouds, from bottom to top. It also decides their kind. 500: a flat layer; 1400: fair-weather clouds; 7000 and more: the towers of a storm |
| `CloudDensity` | number, 0 to 4 | How much light thick clouds block. Less makes them thin and soft |
| `CloudSize` | number, 0.25 to 4 | How wide thick clouds are and how far apart they stand, as a multiple of the usual size. Their height stays the same |
| `CloudPattern` | "Scattered", "Rows", "Waves", "Cells" or "Lenses" | How thick clouds are arranged. Rows: along the wind; Waves: across the wind; Cells: close together with thin gaps; Lenses: smooth ones, as over mountains, best with little CloudDetail. The towers of a storm ignore it |
| `CloudDetail` | number, 0 to 3 | How far the bumps of thick clouds stand out. 0: smooth |
| `CloudDetailSize` | number, 0.25 to 4 | The size of these bumps, as a multiple of the usual one |
| `CloudAnvil` | number, 0 to 1 | How far the tops of storm clouds spread out in the wind. 0: not at all. It needs a CloudThickness above 2500 |
| `MidCloudCover` | number, 0 to 1 | A second layer of thick clouds, usually thin and in the middle of the sky: the share of the sky that it covers. 0: none |
| `MidCloudHeight` | number, 0 to 12000 m | The height of its bottom above the origin |
| `MidCloudThickness` | number, 100 to 2500 m | The height of its highest clouds, from bottom to top |
| `MidCloudDensity` | number, 0 to 4 | How much light it blocks. 0.1: a veil that the sun shines through |
| `MidCloudSize` | number, 0.25 to 8 | How wide its clouds are, as a multiple of the usual size, about 500 m |
| `MidCloudPattern` | "Scattered", "Rows", "Waves", "Cells" or "Lenses" | How its clouds are arranged: the same choices as for CloudPattern |
| `MidCloudDetail` | number, 0 to 3 | How far its bumps stand out. 0: smooth |
| `WindSpeed` | number, 0 to 1000 m/s | How fast thick clouds move. It does not depend on Speed |
| `WindDirection` | number in degrees | Where the wind blows to, around the vertical axis, counterclockwise from above. 0: along -Z |
| `WindShear` | number, 0 to 2 | How far thick clouds lean in the wind: so many meters forward with each meter of height |
| `Color` | Vec3, at least 0 | Linear. All light from the sky is multiplied by it |
| `Adaptation` | number, 0 to 1 | How far the eye has adapted to the light at this time. 1: a moonlit night is dim but visible, so that PostProcessing does not need another Exposure for it, and lamps are brighter than the moon. 0: the real brightness, less than a hundred thousandth of the day |
| `CastsShadows` | boolean | Shadows from the sun, or from the moon at night |
| `ShadowSoftness` | number, 0 to 1 m | The blur of a shadow's edge |
| `ShadowDistance` | number, 1 to 10000 m | The maximum distance of shadows from the sky. Less makes the near ones sharper |
| `LightShafts` | number, 0 to 10 | How clearly the light of the sun and the moon is seen in the air: beams between shadows as far as ShadowDistance, and the shadows of thick clouds in the haze. 0: off; about 1 in the open, 5 to 10 in a room |

### Box

A rectangle on the screen, below an entity with a Canvas or in another Box. A child of a Stack is positioned by the Stack, which ignores its Anchor and Position.

| Field | Type | |
|---|---|---|
| `Anchor` | "TopLeft", "Top", "TopRight", "Left", "Middle", "Right", "BottomLeft", "Bottom", "BottomRight", "TopEdge", "MiddleRow", "BottomEdge", "LeftEdge", "MiddleColumn", "RightEdge" or "Everything" | The point or edge of its parent that it keeps to |
| `Position` | Vec2 | The offset of its own corner, edge or center with that name from the anchor, to the right and down. Ignored in a direction in which it is stretched |
| `Size` | Vec2, at least 0 | Ignored in a direction in which it is stretched, or that SizeToContent controls |
| `Left` | number | The distance to this edge |
| `Top` | number | The distance to this edge |
| `Right` | number | The distance to this edge |
| `Bottom` | number | The distance to this edge |
| `SizeToContent` | "Nothing", "Width", "Height" or "Both" | Whether it takes the size of its contents: its Text or its Stack |
| `Grow` | number, at least 0 | In a Stack: its share of the remaining space. Two with 1 get half each |
| `Rotation` | number in degrees | Clockwise, around its Pivot, including its contents |
| `Scale` | Vec2 | Around its Pivot, including its contents. Its place in a Stack stays the same |
| `Pivot` | Vec2 | The center of rotation and scaling: 0, 0 is the top left corner |
| `Opacity` | number, 0 to 1 | Includes its contents |
| `IsShown` | boolean | Includes its contents. A hidden Box takes up no space in a Stack and cannot be clicked |
| `Clips` | boolean | Its contents are cut off at its edges |
| `BlocksPointer` | boolean | Mouse input on it does not reach the game: for windows. Buttons always block the mouse |

### Button

Turns its Box into a button that can be clicked, or selected and pressed with the keyboard or a gamepad. Scripts on it and on the entities above it receive OnClick. It has no look of its own: that comes from its Image and its contents, such as a Text, which are multiplied by the colors here.

| Field | Type | |
|---|---|---|
| `IsEnabled` | boolean |  |
| `SelectedFirst` | boolean | In a Canvas that IsMenu: it is selected when the menu is opened with the keyboard or a gamepad. If there is none, the first button is used |
| `HighlightedColor` | Vec4, at least 0 | While the mouse is over it, or it is selected with the keyboard. Values above 1 make it brighter |
| `PressedColor` | Vec4, at least 0 | While it is held down |
| `DisabledColor` | Vec4, at least 0 | While it is not enabled |
| `HighlightedScale` | number, 0 to 10 | Its scale while it is selected |
| `PressedScale` | number, 0 to 10 | Its scale while it is held down |
| `HighlightedFrame` | integer, at least -1 | Another frame of its Image for this state. -1: the same |
| `PressedFrame` | integer, at least -1 |  |
| `DisabledFrame` | integer, at least -1 |  |
| `FadeSeconds` | number, 0 to 10 s | The duration of the transition from one state to another |

While the game is running:

| | |
|---|---|
| `button:WasClicked(): boolean` | Whether it was clicked since the last step, with the mouse, keyboard or a gamepad. |
| `button:IsHeld(): boolean` | Whether it is held down. |
| `button:IsChosen(): boolean` | Whether the mouse is over it or it is selected with the keyboard. |

### Camera

The game is shown through the camera with the highest Priority. It looks along -Z.

| Field | Type | |
|---|---|---|
| `Projection` | "Perspective" or "Orthographic" |  |
| `FieldOfView` | number, 1 to 170 degrees | The vertical angle, for a perspective camera |
| `Height` | number, at least 0.001 m | The visible height, for an orthographic camera |
| `PixelsPerMeter` | number, at least 0 | For pixel art, with an orthographic camera: the value of the images' Sheet. Height and position are then rounded so that each of their pixels covers whole pixels of the screen. 0: off |
| `Near` | number, at least 0.001 m | Nothing closer than this is visible |
| `DepthOfField` | number, 0 to 1 | How strongly everything nearer or farther than FocusDistance is blurred. At 1, a point far away becomes a disc with a radius of 4 % of the frame's height. 0: off |
| `FocusDistance` | number, at least 0.01 m | The distance from the camera at which everything is sharp |
| `FocusRange` | number, at least 0 m | The depth of the sharp area, half of it in front of FocusDistance and half behind it |
| `MotionBlur` | number, 0 to 1 | How strongly movement is blurred while the game is running: the exposure time as a fraction of 1/30 s. Movies use about 0.6. 0: off |
| `Priority` | integer |  |

### Canvas

The entities below this one are shown on the screen and not in the world: a menu, or a display of health and points. They need a Box.

| Field | Type | |
|---|---|---|
| `Size` | Vec2, 16 to 16384 | In its own units, which are used for everything below it. An area of this size always fits onto the screen; a screen of another shape shows more of it on two sides |
| `Color` | Vec4, at least 0 | Linear, with the opacity last. The background behind everything on it, over the whole screen |
| `Purpose` | "NotSet", "StartScreen", "MainMenu", "PauseMenu", "Settings", "Inventory", "Dialogue", "HeadsUpDisplay", "GameOver" or "Custom" | What it is used for. Interface.SetPurpose sets it together with the usual IsShown, IsMenu and Layer |
| `HasWholeSteps` | boolean | For pixel art: a unit is always a whole number of pixels. This can leave more space at the sides |
| `Layer` | integer | Higher ones are drawn over lower ones. In the same layer, later ones in the Outliner are drawn over earlier ones |
| `IsShown` | boolean |  |
| `IsMenu` | boolean | While it is shown, the mouse and the keys that select and press buttons (arrows, Tab, Enter, Space; D-pad, left stick and bottom face button of a gamepad) only control this menu, and not the game or Canvases below it. Other keys still reach the game, including Escape, unless it closes a menu that was opened by a link, or a Pause Menu |
| `Place` | Vec2, -10000000 to 10000000 | The position of its top left corner on the editor's Interface page, to the right and down, if it IsPlaced. It has no effect in the game |
| `IsPlaced` | boolean | False: the page places it to the right of the others |
| `Links` | list of CanvasLink | The Canvases that its buttons open. A link that leads back closes them again, and so do Esc and the right face button of a gamepad if they are menus. Interface.Link creates a complete link |

### CanvasFolder

Groups the Canvases below this entity on the editor's Interface page. It has no effect in the game.

| Field | Type | |
|---|---|---|
| `Color` | Vec3, at least 0 | Linear. The color of its frame on the page |

### Character

A character that is controlled by its Velocity: it walks, climbs steps, slides along walls, rides on moving ground and never falls over. Its shape is the Collider on the same entity, a Box, Sphere or Capsule. It does not need a RigidBody.

| Field | Type | |
|---|---|---|
| `Velocity` | Vec3 in m/s | The velocity relative to the ground it stands on. A script sets X to walk and, when it is on the ground, Y to jump; gravity and obstacles change it |
| `GravityScale` | number | 0: it floats |
| `MaxSlope` | number, 0 to 89 degrees | It slides down steeper slopes |
| `StepHeight` | number, at least 0 m | It climbs steps of up to this height without jumping |
| `Mass` | number, 0 to 1000000 kg | The weight on whatever it stands on |
| `Strength` | number, at least 0 N | The force with which it pushes bodies in its way. 0: it treats them like walls |

While the game is running:

| | |
|---|---|
| `character.FallsThrough: boolean` | While this is true, it falls through colliders that are IsOneWay. Can be set. |
| `character.IsOnGround: boolean` | Whether it is standing on ground that is not too steep. |
| `character.IsAtWall: boolean` | Whether something blocks it from the side. |
| `character.IsAtCeiling: boolean` | Whether something blocks it from above. |
| `character.GroundNormal: Vec3` | The normal of the surface under it, even if that is too steep to stand on. All 0 in the air. |
| `character.GroundVelocity: Vec3` | The velocity of the surface it stands on, in m/s. |
| `character.Ground: Entity?` | The entity it stands on, or nil. |

### Cloud

A single cloud, placed, rotated and scaled like any other entity. It casts a shadow, and a camera can fly through it. The clouds of the whole sky are in Atmosphere.

| Field | Type | |
|---|---|---|
| `Type` | "Cumulus", "Round", "Flat", "Storm" or "Lens" | Cumulus: a heap with a flat bottom; Round: round on all sides; Flat: a wide, low bank; Storm: a tower with a flat sheet on top, for a Size at least as high as wide; Lens: a smooth stack of plates |
| `Size` | Vec3, 0.01 to 100000 m | The size of the box that the cloud fills. A larger cloud looks the same from farther away, and a longer one has more bumps |
| `Density` | number, 0 to 10 | How much light the cloud blocks, whatever its Size. Less makes it thin and soft |
| `Detail` | number, 0 to 2 | How far the bumps of the cloud stand out. 0: it is smooth |
| `Color` | Vec3, 0 to 1 | Linear. Darker colors look like smoke |
| `Seed` | integer | Another number makes another cloud of the same type |

### Collider

Makes the entity solid. It belongs to the RigidBody on the same entity or on a parent; without one it is part of the static world. Collider.Fit fits it to the visible parts of the entity.

| Field | Type | |
|---|---|---|
| `Shape` | "Box", "Sphere", "Capsule", "Polygon", "Tiles", "Convex", "Mesh" or "Terrain" |  |
| `Center` | Vec3 in m | Relative to the entity |
| `Size` | Vec3, at least 0.001 m | The full size of a Box. A Polygon and Tiles only use Z, as their thickness. Z is ignored in a flat scene |
| `Radius` | number, at least 0.001 m |  |
| `Height` | number, at least 0.001 m | Along Y, including the round ends. Less than twice the Radius makes it a Sphere |
| `Points` | list of Vec2 in m | The corners in order, 3 to 32, which have to form a convex shape. For other shapes use several colliders on entities below the body |
| `Mesh` | Mesh | The mesh it is made from: a simple mesh can replace a detailed one. Null: the visible meshes of the entity and of all entities below it that have no Collider, RigidBody or Character of their own, so that one collider makes a whole model solid. Skinned meshes are left out |
| `Friction` | number, 0 to 10 | 0: like ice, 1: like rubber. For two objects in contact, the square root of the product is used |
| `Bounce` | number, 0 to 1 | 0: no bounce, 1: bounces back at the same speed. For two objects in contact, the larger value is used |
| `IsTrigger` | boolean | It does not block anything, and only reports the objects in it: for coins, doors and the ends of levels. A Mesh only reports what touches its triangles, not what is inside, and a Terrain cannot be a trigger |
| `IsOneWay` | boolean | It is only solid from above, in the direction of its Y: for platforms that can be jumped onto from below |
| `Layer` | string | One of the project's CollisionLayers, which define what collides with what. Empty: it collides with everything |

### Decal

Projects a material onto the surfaces in a box around the entity, along its -Z: dirt, cracks, blood, signs. It is visible on meshes and terrain, but not on transparent materials, sprites or particles.

| Field | Type | |
|---|---|---|
| `Material` | Material | The alpha of its color texture is the shape of the decal, whatever its Mode. The surface keeps its own bumps unless the material has a normal texture |
| `Size` | Vec3, at least 0.001 m | The size of the box: the width and height of the image, and the depth, half of it to each side |
| `Opacity` | number, 0 to 1 |  |
| `MaxAngle` | number, 0 to 180 degrees | The decal fades out on surfaces that are tilted away from it by more than this. 180: it is on all of them |
| `SortOrder` | integer | Higher ones are drawn over lower ones. With the same value, later ones in the Outliner are drawn over earlier ones |

### DirectionalLight

A sun: shines along -Z with the same strength everywhere.

| Field | Type | |
|---|---|---|
| `Color` | Vec3, at least 0 | Linear |
| `Intensity` | number, at least 0 lx | At 3.14 a white surface has the brightest white of a screen, with exposure 0 |
| `CastsShadows` | boolean |  |
| `ShadowSoftness` | number, 0 to 10 m | The blur of a shadow's edge, to each side |
| `ShadowDistance` | number, 1 to 10000 m | The maximum distance of shadows from the camera. Shorter distances make them sharper |
| `Size` | number, 0 to 90 degrees | Its width in the sky. The larger it is, the softer are shadows that are traced by rays (project setting Graphics) |
| `LightShafts` | number, 0 to 10 | How clearly its light is seen in the air, as beams between shadows, as far as ShadowDistance. 0: off; about 1 in the open, 5 to 10 in a room |

### EditableMesh

A mesh that was made in the editor's Modeling Mode. It is drawn by a MeshRenderer without a Mesh on the same entity.

| Field | Type | |
|---|---|---|
| `Content` | table | Can only be changed as a whole, preferably by the Mesh commands |

### Fog

Hides what is far away behind a color. A scene only needs one; a Volume can have its own.

| Field | Type | |
|---|---|---|
| `Color` | Vec3, at least 0 | Linear |
| `Intensity` | number, at least 0 | The brightness of the color, as that of a light |
| `Density` | number, 0 to 100 per meter | At 0.02, two thirds of the view are hidden after 50 m; twice as much hides it after half the distance |
| `StartDistance` | number, at least 0 m | There is no fog up to this distance from the camera |
| `Height` | number in m | In the world. Above it the fog gets thinner, by HeightFalloff |
| `HeightFalloff` | number, 0 to 100 per meter | How quickly the fog gets thinner above Height. 0: it is equally dense everywhere |
| `MaxOpacity` | number, 0 to 1 | The most that it hides, however far away it is |
| `SkyAffect` | number, 0 to 1 | How much of the fog is in front of the sky |

### GlobalIllumination

Light that bounces off walls and floors, in a box around the entity. Inside the box it replaces the light of the sky, which then only reaches places that it has a way to.

| Field | Type | |
|---|---|---|
| `Mode` | "RealTime" or "Baked" | RealTime: follows everything that moves, on graphics cards with ray tracing; other cards use Baked. Baked: does not change |
| `Size` | Vec3, 0.01 to 100000 m | The size of the box. It should include the surrounding walls |
| `Spacing` | number, 0.05 to 1000 m | The distance between two light probes. Walls thinner than a fifth of it let light through. A box has at most 16384 probes, which are placed further apart if necessary |
| `Intensity` | number, 0 to 100 | The strength of the bounced light. Only 1 is realistic |
| `Fade` | number, 0 to 100000 m | The distance from its four sides, but not its top and bottom, over which the light blends into that outside. For a box that ends on open ground, where its edge would be visible. 0 if it ends at walls |
| `Baked` | BakedLight | Created by GlobalIllumination.Bake |

### Image

Fills its Box: with a texture or one of its frames, or without a texture with a plain color, which makes panels, bars and buttons together with Radius, Border, Gradient and Shadow.

| Field | Type | |
|---|---|---|
| `IsFilled` | boolean | Whether its area is visible. If not, only its Border and its shadows are drawn |
| `Texture` | Texture | None: a plain area |
| `Frame` | integer, at least 0 | The frame's number in the texture's Sheet |
| `Fill` | "Stretched", "Sliced" or "Tiled" | How the frame is fitted if the Box has a different size |
| `PixelSize` | number, at least 0.01 | The size of a pixel of the texture where it is not stretched |
| `Color` | Vec4, at least 0 | Linear, with the opacity last. Multiplied by the texture |
| `Gradient` | "Plain", "Down", "Right" or "Outward" |  |
| `SecondColor` | Vec4, at least 0 | Linear, with the opacity last |
| `Radius` | number, at least 0 | The radius of its corners. More than half its height makes it round |
| `Border` | number, at least 0 | The width of the line along its edge |
| `BorderColor` | Vec4, at least 0 | Linear, with the opacity last |
| `BorderPlace` | "Inside", "Middle" or "Outside" |  |
| `Shadow` | number, at least 0 | The blur of its shadow, in units. 0: no shadow. With a bright color and no offset it is a glow |
| `ShadowOffset` | Vec2 | To the right and down |
| `ShadowSpread` | number | How much larger the shadow is on every side. Negative: smaller |
| `ShadowColor` | Vec4, at least 0 | Linear, with the opacity last |
| `InnerShadow` | number, at least 0 | The blur of an inner shadow along its edge, as if it were sunk in. 0: no inner shadow |
| `InnerShadowOffset` | Vec2 | To the right and down |
| `InnerShadowColor` | Vec4, at least 0 | Linear, with the opacity last |
| `FillAmount` | number, 0 to 1 | The visible part of it, from 0 to 1, while its shape stays the same: for health and loading bars |
| `FillOrigin` | "FromLeft", "FromRight", "FromTop", "FromBottom" or "Around" | The side where the visible part starts |

### InputField

Lets the player type into its Box. What is typed is the Text of the same entity, which it needs: that also gives the font and the alignment. Its background is the entity's Image. Scripts on it and on the entities above it receive OnTextChanged, and OnSubmit when Enter is pressed.

| Field | Type | |
|---|---|---|
| `Placeholder` | string | Shown while nothing has been entered |
| `ContentType` | "Text", "Integer", "Decimal", "Alphanumeric" or "Password" | Characters that do not fit are not accepted |
| `MaxLength` | integer, at least 0 | How many characters fit in. 0: no limit |
| `IsMultiline` | boolean | Long lines are wrapped, and Enter begins a new one. Ctrl+Enter submits |
| `IsReadOnly` | boolean | The text can be selected and copied, but not changed |
| `IsEnabled` | boolean |  |
| `SelectedFirst` | boolean | In a Canvas that IsMenu: it is selected when the menu is opened with the keyboard or a gamepad |
| `Padding` | Vec2, at least 0 | The space between the edges of the Box and the text: left and right, top and bottom |
| `PlaceholderColor` | Vec4, at least 0 | Linear, with the opacity last |
| `CaretColor` | Vec4, at least 0 | Linear, with the opacity last |
| `SelectionColor` | Vec4, at least 0 | Behind selected text |
| `HighlightedColor` | Vec4, at least 0 | While the mouse is over it. Values above 1 make it brighter |
| `DisabledColor` | Vec4, at least 0 | While it is not enabled |
| `FocusedBorderColor` | Vec4, at least 0 | The color of the Border of its Image while the player types in it |

While the game is running:

| | |
|---|---|
| `inputField:Focus(): boolean` | Lets the player type into it from now on, with all of its text selected. What was typed is in its Text: field.Text.Text. While somebody types, the keyboard does not reach the game. Returns false if it is not visible or not enabled. |
| `inputField:Unfocus()` | Ends the typing, if the player types into this one. The text stays as it is. |
| `inputField:IsFocused(): boolean` | Whether the player types into it. |
| `inputField:WasChanged(): boolean` | Whether the player has changed its text since the last step. |
| `inputField:WasSubmitted(): boolean` | Whether the player has pressed Enter in it since the last step: Ctrl+Enter if it IsMultiline. |

### Joint

Connects the RigidBody on this entity, or on its nearest parent, to another body or to the world. For several joints on one body, add them to entities below it. The positions of the two at the start of the game count as 0, so place them as they belong together. In a flat scene it works in the XY plane.

| Field | Type | |
|---|---|---|
| `Kind` | "Fixed", "Hinge", "Slider", "Ball" or "Distance" |  |
| `ConnectedBody` | Entity | What it is connected to: an entity with a RigidBody, or below one, or with only a Collider. Null: the world |
| `Position` | Vec3 in m | The position of the joint relative to its entity: at the edge of a door, in the center of a wheel |
| `Axis` | Vec3 | The axis that a Hinge rotates around or a Slider moves along, or the center of the cone of a Ball, relative to its entity. In a flat scene a Hinge always rotates around Z, counterclockwise, or clockwise if the Z of its Axis is negative |
| `ConnectedAnchor` | Vec3 in m | Its other end, relative to the ConnectedBody or, without one, in the world |
| `HasLimits` | boolean | It only moves between Min and Max |
| `Min` | number | In degrees, or in meters for a Slider and a Distance. 0 or less, for a Distance 0 or more |
| `Max` | number | In degrees, or in meters for a Slider and a Distance. For a Ball the maximum angle from its Axis. For a Distance 0 means the distance at the start of the game: a rope that is just taut |
| `Frequency` | number, 0 to 30 Hz | 0: its limits, or the length of a Distance, are hard. More: they are springs with this many oscillations per second. 1 is soft, 5 firm. A Slider with limits of 0 and 0 is the suspension of a wheel |
| `Damping` | number, 0 to 10 | The damping of that spring. 0: it oscillates forever, 1: it returns without oscillating |
| `Motor` | "Off", "Speed" or "Target" |  |
| `Speed` | number | In degrees/s, or in m/s for a Slider. Negative: the other direction. With a Target the maximum speed toward it; 0: as fast as possible |
| `Target` | number | In degrees, or in meters for a Slider. A script can change it to open a door or call an elevator |
| `Strength` | number, 0 to 1000000000 | The maximum strength of the motor, in N m, or in N for a Slider. Lifting needs more than 10 N for each kg |
| `BreakForce` | number, at least 0 N | The joint breaks when the force on it exceeds this. 0: never. Physics.Read returns the current force in a game |
| `BreakTorque` | number, at least 0 N m | The same for torque, which bends or twists it. 0: never |
| `EnableCollision` | boolean | True: the two collide with each other. False: they pass through each other, such as a door and its frame |

While the game is running:

| | |
|---|---|
| `joint.IsBroken: boolean` | Set it to true to release the joint. Set it back to false to connect the two again, in their current positions. Can be set. |
| `joint.Travel: number` | How far it has rotated or moved, in degrees or meters. For Distance: its length. |
| `joint.Force: number` | The force it holds with, in N. |
| `joint.Torque: number` | The torque it holds with, in N m. |

### JointAttachment

Attaches the entity to a joint of an Animator. This controls its Transform.

| Field | Type | |
|---|---|---|
| `Target` | Entity | The entity whose Animator has the joint. None: the nearest parent that has one |
| `Joint` | string | Its name in the skeleton |
| `SkipRotation` | boolean | Only the position is taken from the joint. Rotation and Scale stay those of its own Transform |

### MeshRenderer

Draws a mesh at the entity's position.

| Field | Type | |
|---|---|---|
| `Mesh` | Mesh | Without a mesh it draws the EditableMesh on the same entity, if there is one |
| `Materials` | list of Material | For the parts of the mesh in their order. Where one is null or missing, the mesh's own material is used |
| `CastsShadows` | boolean |  |
| `ReceivesDecals` | boolean | Whether decals are visible on it. Turn this off for objects that move through decals, such as characters |

### ParticleSource

Plays a particle effect at the entity's position: fire, smoke, sparks.

| Field | Type | |
|---|---|---|
| `Effect` | ParticleEffect |  |
| `IsPlaying` | boolean | In a scene: it plays from the start of the game. In a game: turning it on starts the effect, and turning it off stops new particles, while existing ones continue. When the whole effect is over, it turns itself off |
| `Speed` | number, 0 to 100 | The playback speed. 0 pauses it |
| `Start` | number, 0 to 60 s | The start time in the effect, so that a fire is already burning and several fires do not flicker in sync |
| `Seed` | integer | The seed for random values: the same number gives the same particles. 0: a different one for each entity |
| `Layer` | integer | Among sprites: a higher one is drawn over a lower one, regardless of their positions |
| `DestroyWhenFinished` | boolean | When the effect is over, the entity is removed with everything below it: for effects that are spawned by a script |
| `Parameters` | list of ParticleParameterValue | The parameters of its Effect that differ from the effect's defaults. Meant to be changed while the game is running |

While the game is running:

| | |
|---|---|
| `particleSource:Play()` | Plays it from the start, even if it is already playing. This removes its existing particles; setting IsPlaying keeps them. |
| `particleSource:Set(parameter: string, value: any)` | Sets a parameter of its effect, for this source alone: a number, a Vec3 or a Color. |
| `particleSource.Seconds: number` | How long it has been playing, in its own time. Negative: it has not started yet. |

### PhysicsRules

The physics settings of this scene. Only one is needed; without one, the gravity of the earth is used.

| Field | Type | |
|---|---|---|
| `Gravity` | Vec3 in m/s² | 0, 0, 0 for a top-down game |
| `IsFlat` | boolean | For a 2D game. Everything collides in the XY plane at Z = 0, regardless of its Z, and only rotates around Z |

### PointLight

Shines in all directions.

| Field | Type | |
|---|---|---|
| `Color` | Vec3, at least 0 | Linear |
| `Intensity` | number, at least 0 cd |  |
| `Range` | number, at least 0.01 m | The light fades to nothing at this distance |
| `CastsShadows` | boolean | Costs as much as six spot lights with shadows |
| `ShadowSoftness` | number, 0 to 10 m | The blur of a shadow's edge, to each side |
| `Size` | number, 0 to 100 m | Its width. The larger it is, the softer are shadows that are traced by rays (project setting Graphics) |
| `LightShafts` | number, 0 to 10 | How clearly its light is seen in the air, as beams between shadows. 0: off; about 1 is a lamp in mist |

### PostProcessing

How light is turned into the final image. A scene only needs one.

| Field | Type | |
|---|---|---|
| `Exposure` | number, -30 to 30 EV | Each step up is twice as bright. With AutoExposure: an offset to its result |
| `AutoExposure` | boolean | Adjusts to the brightness of the scene, as an eye does. The light of Fog does not count |
| `DarkestExposure` | number, -30 to 30 EV | The minimum for AutoExposure |
| `BrightestExposure` | number, -30 to 30 EV | The maximum for AutoExposure |
| `AdaptationSpeed` | number, 0.01 to 100 per second | How fast AutoExposure adjusts |
| `Tonemapper` | "Filmic", "Neutral" or "None" | How bright light is mapped to the range of a screen. Filmic: soft highlights and more contrast; Neutral: colors stay as they are; None: everything too bright is cut off |
| `Contrast` | number, 0.1 to 4 | The difference between dark and bright. Above 1 it is larger, below 1 smaller. Medium brightness stays as it is |
| `Shadows` | number, -1 to 1 | The dark end of the curve, its toe. Above 0 dark areas get brighter, below 0 darker |
| `Highlights` | number, -1 to 1 | The bright end of the curve, its shoulder. Above 0 bright areas get brighter; below 0 they get darker and show more detail |
| `Saturation` | number, 0 to 4 | How strong colors are. 0: black and white; 1: as they are |
| `Bloom` | number, 0 to 1 | A glow around bright areas |
| `Occlusion` | number, 0 to 1 | The strength of shading in corners and where objects touch. 0: none |
| `OcclusionRadius` | number, 0.01 to 20 m | The maximum distance between surfaces for this shading |
| `AntiAliasing` | boolean | Smooths jagged edges |

### Ragdoll

Lets a character fall down as a physical body. It belongs on the same entity as the Animator: while it IsOn, physics moves the joints of the skeleton, starting from their present pose and velocity. It finds the parts of the body and how far they bend by itself, and Ragdoll.Read returns them. The entity stays where it is. Meanwhile the nearest Character or RigidBody, on it or on a parent, does not move and is not solid.

| Field | Type | |
|---|---|---|
| `IsOn` | boolean | On: it falls. Off: the Animator moves it |
| `Mass` | number, 0.01 to 1000000 kg | The total mass, divided among its parts by their size. It is used when it starts to fall |
| `Friction` | number, 0 to 10 | 0 is as slippery as ice. The values of the two objects that touch are combined |
| `Damping` | number, 0 to 100 | Slows its parts down everywhere, like air. 0: not at all |
| `Stiffness` | number, 0 to 100 | How hard its joints are to bend. 0: limp. 1: they can just hold the weight of what is attached to them |
| `Layer` | string | One of the project's CollisionLayers, for all its parts. Empty: it collides with everything |
| `HitLayer` | string | One of the project's CollisionLayers, in which rays and shapes hit its parts even while it stands, where the Animator has them. So a shot knows whether it hit the head. They block nothing, and an object held in a hand is not part of them. Empty: only its Collider is hit |
| `Parts` | list of RagdollChange | The parts that differ from what was found. Changes take effect with the next fall or shot |

While the game is running:

| | |
|---|---|
| `ragdoll:Push(impulse: Vec3)` | Applies an impulse, in kg m/s, to the whole body: changes its velocity by impulse / Mass. Takes effect in the next physics step, and only while it IsOn. |
| `ragdoll:PushAt(impulse: Vec3, place: Vec3)` | Applies an impulse at a position in the world, such as the Position of a shot's Hit. The part there is pushed the most. |
| `ragdoll:PlaceOf(joint: string): Vec3` | The position of a joint of its skeleton in the world, even while it does not fall: for a camera that follows it. |
| `ragdoll.IsAsleep: boolean` | Whether it has come to rest. It then costs nothing until something touches it. |

### RigidBody

Lets physics move the entity, together with all Colliders on it and below it. In a flat scene it moves in the XY plane and only rotates around Z.

| Field | Type | |
|---|---|---|
| `Kind` | "Dynamic", "Kinematic" or "Static" |  |
| `Mass` | number, 0.001 to 1000000 kg |  |
| `GravityScale` | number | 0: it floats, negative: it rises |
| `Damping` | number, 0 to 100 | Slows down all movement, like air resistance. 0: none |
| `AngularDamping` | number, 0 to 100 | Slows down all rotation |
| `CanRotate` | boolean | False: it never rotates, whatever hits it |
| `ContinuousCollision` | boolean | For bullets: it also collides with objects that are thinner than the distance it moves in one step. Costs more |
| `Velocity` | Vec3 in m/s | The velocity at the start, and the current one in a game |
| `AngularVelocity` | Vec3 in degrees/s | The rotation around each axis of the world. In a flat scene only Z is used |

While the game is running:

| | |
|---|---|
| `rigidBody:Push(impulse: Vec3)` | Applies an impulse, in kg m/s: changes the velocity at once, by impulse / Mass. Takes effect in the next physics step. |
| `rigidBody:PushAt(impulse: Vec3, place: Vec3)` | Applies an impulse at a position in the world, which also makes the body rotate. |
| `rigidBody:Force(force: Vec3)` | Applies a force in newtons for one step. For a continuous force, such as an engine, call it in every FixedUpdate. |
| `rigidBody:ForceAt(force: Vec3, place: Vec3)` | Applies a force at a position in the world. |
| `rigidBody:Turn(impulse: Vec3)` | Applies an angular impulse around an axis, whose length is the strength, in kg m²/s. |
| `rigidBody.IsAsleep: boolean` | Whether it has come to rest. It then costs nothing until something touches it. |

### Scripts

What the entity does while the game is running.

| Field | Type | |
|---|---|---|
| `List` | list of ScriptUse | They are called in this order |

### Sky

The background behind everything, and the light that comes from it. A scene only needs one.

| Field | Type | |
|---|---|---|
| `Texture` | Texture | A panorama of the surroundings, twice as wide as high (.hdr). Without one the sky has a single color |
| `Color` | Vec3, at least 0 | Linear. The color of a sky without a texture |
| `Intensity` | number, at least 0 |  |
| `Rotation` | number in degrees | Around the vertical axis, counterclockwise from above |
| `IsVisible` | boolean | False: the sky only gives light and the background is black |

### SoundListener

The game is heard from here, facing along -Z. Only one is needed: if there are several, the first in the Outliner is used. Without one the game is heard from its camera.

### SoundSource

Plays a sound while the game is running, from the entity's position or everywhere.

| Field | Type | |
|---|---|---|
| `Sound` | Sound |  |
| `IsPlaying` | boolean | In a scene: it plays from the start of the game. In a game: turning it on plays the sound, turning it off stops it, and when the sound is over it turns itself off |
| `Loops` | boolean | Repeats without a gap |
| `Volume` | number, at least 0 | 1: the original volume. 0.5 is 6 dB quieter |
| `Pitch` | number, 0.05 to 16 | 2: twice as fast and one octave higher. 0.5: half as fast and one octave lower |
| `Group` | string | One of the project's Audio.Groups, which control its volume. Empty: only the overall volume |
| `IsInSpace` | boolean | True: it comes from the entity's position and gets quieter with distance. False: it is the same everywhere, for music, menus and games without positions |
| `Near` | number, at least 0.01 m | Up to this distance it has its full volume. Only if it IsInSpace |
| `Far` | number, at least 0.01 m | Beyond this distance it cannot be heard. Only if it IsInSpace |
| `Falloff` | "Natural" or "Linear" | How it gets quieter between Near and Far |
| `FadeSeconds` | number, at least 0 s | The duration of the fade when IsPlaying or the Sound is changed. 0: at once, without a click |
| `Start` | number, at least 0 s | The start time in the sound, so that several torches do not crackle in sync |
| `Priority` | integer | If there are more sounds than the project's Audio.MaxSounds, those with a lower priority are skipped first, then the quietest. Give music a higher one |

While the game is running:

| | |
|---|---|
| `soundSource:Play()` | Plays it from the start, even if it is already playing. |
| `soundSource.Seconds: number` | The current time in the sound. |

### Splines

Lines through knots, only visible in the editor. Meshes can be made from them, and a game can follow them.

| Field | Type | |
|---|---|---|
| `Lines` | list of Spline |  |

### SpotLight

Shines along -Z, in a cone.

| Field | Type | |
|---|---|---|
| `Color` | Vec3, at least 0 | Linear |
| `Intensity` | number, at least 0 cd |  |
| `Range` | number, at least 0.01 m | The light fades to nothing at this distance |
| `InnerAngle` | number, 0 to 89 degrees | From the center to where it starts to fade |
| `OuterAngle` | number, 0.1 to 89 degrees | From the center to where it has faded completely |
| `CastsShadows` | boolean |  |
| `ShadowSoftness` | number, 0 to 10 m | The blur of a shadow's edge, to each side |
| `Size` | number, 0 to 100 m | Its width. The larger it is, the softer are shadows that are traced by rays (project setting Graphics) |
| `LightShafts` | number, 0 to 10 | How clearly its light is seen in the air, as beams between shadows. 0: off; about 1 is a lamp in mist |

### SpriteAnimator

Plays the clips of the texture of the SpriteRenderer on the same entity, while the game is running.

| Field | Type | |
|---|---|---|
| `Playing` | string | The name of a clip in the texture's Sheet. Another name starts that clip. Empty: no animation |
| `Speed` | number, at least 0 | 1: the clip's Rate. 0 pauses it |
| `Start` | number, at least 0 s | The start time in the first clip, so that several torches do not flicker in sync |

While the game is running:

| | |
|---|---|
| `spriteAnimator:Play(clip: string)` | Plays a clip of its texture from the start, even if it is already playing. |
| `spriteAnimator.HasEnded: boolean` | Whether the clip has ended: only for clips that do not loop and have no clip to follow. |
| `spriteAnimator.Seconds: number` | The current time in the clip. |

### SpriteRenderer

Draws an image, or a frame of it, flat in the entity's XY plane. Its size and frames are set in the texture's Sheet.

| Field | Type | |
|---|---|---|
| `Texture` | Texture |  |
| `Frame` | integer, at least 0 | The frame's number in the texture's Sheet |
| `Color` | Vec4, at least 0 | Linear, with the opacity last. Multiplied by the image. Above 1 it glows, with PostProcessing.Bloom |
| `IsFlippedX` | boolean | Mirrors it horizontally at its pivot |
| `IsFlippedY` | boolean | Mirrors it vertically at its pivot |
| `Size` | Vec2, at least 0 m | Width and height. 0: the size that results from the frame's pixels |
| `Fill` | "Stretched", "Sliced" or "Tiled" | How the frame is fitted if Size is different |
| `Layer` | integer | Higher ones are drawn over lower ones, regardless of their distance. Meshes are in layer 0 |
| `SortsByHeight` | boolean | For top-down games: sprites that are lower in the view are drawn over higher ones. In its layer it is drawn over all sprites that do not sort by height |
| `IsLit` | boolean | Whether lights affect it. If not, it shows its colors unchanged |
| `Additive` | boolean | Makes the background brighter instead of covering it: for fire, beams and sparks |

### Stack

Arranges the Boxes directly below this one side by side or from top to bottom, in the order of the Outliner: for the buttons of a menu, or, with PerLine, for the slots of an inventory.

| Field | Type | |
|---|---|---|
| `Direction` | "Row" or "Column" |  |
| `Gap` | number | The space between them |
| `Padding` | Vec2 | The space between them and the edges: left and right, top and bottom |
| `Align` | "Start", "Middle", "End" or "Stretched" | Their alignment across the direction |
| `Distribute` | "Start", "Middle", "End" or "Apart" | Their distribution along the direction if there is space left over |
| `PerLine` | integer, 0 to 1000 | The number of items in a line. 0: all in one line |

### Terrain

A landscape with hills and valleys, painted with four layers. Its entity is at height 0, and at the center until Terrain.Resize adds more to one side than to the other. Terrain.Create creates one with its ground, Terrain.Sculpt and Terrain.Paint change it.

| Field | Type | |
|---|---|---|
| `TerrainData` | Terrain | The heights and painted layers: a .terrain file. Two terrains with the same file change together |
| `Spacing` | number, 0.05 to 100 m | The width of a cell. Smaller cells give finer detail on a smaller terrain |
| `Detail` | number, 0.75 to 4 | The distance up to which it is drawn in full detail. Twice as much costs about four times as much |
| `Layer1` | TerrainLayer | The layer that covers a new terrain everywhere |
| `Layer2` | TerrainLayer |  |
| `Layer3` | TerrainLayer |  |
| `Layer4` | TerrainLayer |  |

### Text

Writes a text into its Box, over its Image if it has one.

| Field | Type | |
|---|---|---|
| `Text` | string | Emojis are written like letters and keep their own colors: only the opacity of Color changes them |
| `Font` | Font | None: Inter, the built-in font |
| `Size` | number, 1 to 2000 | The font size |
| `Color` | Vec4, at least 0 | Linear, with the opacity last |
| `Align` | "Left", "Middle" or "Right" | The horizontal alignment of its lines |
| `Place` | "Top", "Middle" or "Bottom" | The vertical alignment in its Box if there is more space than it needs |
| `Wraps` | boolean | Whether a line that is longer than its Box is wrapped. An InputField wraps if it IsMultiline instead |
| `LineHeight` | number, 0.5 to 5 | The distance from one line to the next, relative to the font size |
| `Spacing` | number | The space between letters, in hundredths of the font size. Negative: closer together |
| `HasEvenDigits` | boolean | All digits have the same width: for changing numbers, so that nothing jumps |
| `Outline` | number, 0 to 100 | The width of the outline around the letters |
| `OutlineColor` | Vec4, at least 0 | Linear, with the opacity last |
| `ShadowOffset` | Vec2 | To the right and down. 0, 0: no shadow |
| `ShadowColor` | Vec4, at least 0 | Linear, with the opacity last |

### TileMap

Draws frames of a texture in a grid of cells: the ground and the walls of a level. TileMap.Write, Paint, Fill and FloodFill set them, TileMap.Read returns them.

| Field | Type | |
|---|---|---|
| `Texture` | Texture | Its Sheet defines the frames. Null: every tile is a plain square |
| `CellSize` | Vec2, at least 0 m | 0: the size that results from the pixels of the texture's first frame. Other frames are stretched |
| `Color` | Vec4, at least 0 | Linear, with the opacity last. Multiplied by the image. Above 1 it glows, with PostProcessing.Bloom |
| `Layer` | integer | Higher ones are drawn over lower ones, regardless of their distance. Meshes are in layer 0 |
| `IsLit` | boolean | Whether lights affect it. If not, it shows its colors unchanged |
| `IsVisible` | boolean | When hidden, a TileMap with a Collider is still solid |
| `Chunks` | list of TileChunk | Squares of cells, only those that are not empty, in the order of their Y and then X |

While the game is running:

| | |
|---|---|
| `tileMap:Get(x: integer, y: integer): integer?` | The frame number in a cell, from 0, or nil for an empty cell. Cell 0, 0 is directly above and to the right of the entity. |
| `tileMap:Put(x: integer, y: integer, tile?: any)` | Sets the tile of a cell: a frame number from 0, or the name of an auto tile of the texture's Sheet. nil empties it. The edges of neighboring auto tiles are updated, except when a number is set. |
| `tileMap:GetAutoTile(x: integer, y: integer): string?` | Returns the name of the auto tile that a cell belongs to, or nil. |
| `tileMap:CellAt(place: Vec3): integer, integer` | Returns the two numbers of the cell at a position in the world. |

### Transform

The position, rotation and scale of the entity, relative to its parent.

| Field | Type | |
|---|---|---|
| `Position` | Vec3 in m |  |
| `Rotation` | Rotation |  |
| `Scale` | Vec3 |  |

### Volume

A box in which the scene looks different. The Fog, PostProcessing and DirectionalLight on the entity and on those below it only apply while the camera is inside, and there they replace those of the scene.

| Field | Type | |
|---|---|---|
| `IsEverywhere` | boolean | Applies wherever the camera is. Size and BlendDistance do not matter then |
| `Size` | Vec3, 0 to 100000 m | The size of the box |
| `BlendDistance` | number, 0 to 100000 m | The distance from the box at which its effect begins. Inside it is complete |
| `Priority` | integer | Where volumes overlap, the one with the highest priority applies |

## Parts of components

Types used in a component, or in a list of one.

### Motion

| Field | Type | |
|---|---|---|
| `Name` | string | The name that Playing uses |
| `Clips` | list of MotionClip | One clip, or several to blend between, such as walking At 1.5 and running At 5. They are synchronized, so each has to be one cycle of the same movement |
| `Blend` | number | The position between the clips, by their At values: a speed, for example. Meant to be changed while the game is running |
| `Speed` | number, at least 0 | 1: the original speed of its clips |
| `Loops` | boolean |  |
| `Next` | string | The motion that follows when a motion that does not loop has ended. Empty: it holds its last pose |

### MotionClip

| Field | Type | |
|---|---|---|
| `Clip` | Animation |  |
| `At` | number | The value of the motion's Blend at which only this clip is played |

### AnimatorParameter

As in ["Speed", 1.4], for a Vec3 ["LookAtTarget", 0, 1.6, 2], or for a Quat its x, y, z and w: ["FootRotation", 0, 0.7071, 0, 0.7071].

| Field | Type | |
|---|---|---|
| `Name` | string | The name of a parameter of the graph |
| `Value` | number | For a switch or a trigger 1 for on and 0 for off. For a Vec3 or a Quat its X |
| `Y` | number | For a Vec3 or a Quat |
| `Z` | number | For a Vec3 or a Quat |
| `W` | number | For a Quat |

### CanvasLink

| Field | Type | |
|---|---|---|
| `To` | Entity | The Canvas that is opened |
| `By` | Entity | The item that opens it when it is clicked: something with a Button on the Canvas with this link. Null: nothing yet |
| `Opens` | "Replace" or "Overlay" |  |

### ParticleParameterValue

As in ["Rate", 40], for a vector ["Wind", 1, 0, 2], and for a color ["Tint", 1, 0.5, 0, 1].

| Field | Type | |
|---|---|---|
| `Name` | string | The name of a parameter of the effect |
| `X` | number | The value of a number, or the red of a color |
| `Y` | number | The green of a color |
| `Z` | number | The blue of a color |
| `W` | number | The opacity of a color |

### RagdollChange

A changed part of a Ragdoll. Ragdoll.SetPart writes these.

| Field | Type | |
|---|---|---|
| `Joint` | string | A joint of its skeleton |
| `Values` | any | The values of the part that differ from what was found, by their names in Ragdoll.Read: {"Radius": 0.06} |

### ScriptUse

| Field | Type | |
|---|---|---|
| `Script` | Script |  |
| `IsOn` | boolean | False: the script is not called |
| `Values` | list of ScriptValue | The values that differ from the script's defaults |

### ScriptValue

Set by Script.SetValues.

| Field | Type | |
|---|---|---|
| `Name` | string | The name of one of the script's Values |
| `Value` | any | Null for an entity or an asset |
| `Entity` | Entity |  |
| `Asset` | Asset |  |

### Spline

| Field | Type | |
|---|---|---|
| `Knots` | list of SplineKnot |  |
| `IsClosed` | boolean | Connects the last knot to the first |

### SplineKnot

| Field | Type | |
|---|---|---|
| `At` | Point |  |
| `In` | Point | The handle toward the previous knot, relative to the knot. 0, 0, 0: the line is straight there |
| `Out` | Point | The handle toward the next knot, relative to the knot |
| `Corner` | boolean | The line can have a corner here, even when the handles are recalculated to smooth it |

### Point

| Field | Type | |
|---|---|---|
| `X` | number in m |  |
| `Y` | number in m |  |
| `Z` | number in m |  |

### TerrainLayer

The look of the ground where this layer is painted.

| Field | Type | |
|---|---|---|
| `Material` | Material | It is projected onto the ground from above. Without one the layer has a single color. The material's Shader, Mode, IsUnlit and Emission are ignored |
| `Color` | Vec3, 0 to 1 | Used without a Material |
| `Roughness` | number, 0 to 1 | Used without a Material. 0: smooth like a mirror. 1: matte |
| `Size` | number, 0.01 to 10000 m | The size of one repetition of the Material's textures |
| `Friction` | number, 0 to 10 | For objects that stand or roll on it, if it has a Collider with the shape Terrain |

### TileChunk

| Field | Type | |
|---|---|---|
| `X` | integer, -100000 to 100000 |  |
| `Y` | integer, -100000 to 100000 |  |
| `Tiles` | list of integer, -1 to 134217727 | 16 rows of 16, from the bottom. -1: empty; otherwise the frame's number, plus 16777216 if it is flipped horizontally, 33554432 vertically and 67108864 if rotated by a quarter turn |

## Lua's standard library

These work as described in [Lua's manual](https://www.lua.org/manual/5.4/manual.html#6). Anything not listed here is not available, such as files, programs and system modules.

- `assert`, `error`, `getmetatable`, `ipairs`, `next`, `pairs`, `pcall`, `print`, `rawequal`, `rawget`, `rawlen`, `rawset`, `require`, `select`, `setmetatable`, `tonumber`, `tostring`, `type`, `xpcall`, `_VERSION`, `coroutine`, `math`, `string`, `table`, `utf8`
