# Networking and Steam

**Steps N1 to N5 below are built**: messages and sessions, what a game, its scripts and its plugins do with them, and two ways to other
programs: UDP, with lobbies in the local network, and Steam. Two editors on one computer play with each other. **Nothing has gone from one
computer to another yet, nor through Steam itself**: that takes two of them (`Try it with two computers`, `Try it with Steam`). The
reasons are in `DECISIONS.md`, 220 to 246.

This page is about how bytes get from one player to another and how players find each other, for every kind of game. How a game stays the same
on both sides (rollback, one server that decides) comes on top and is not planned in detail here. The first game that needs it is
Triple Punch, a fighting game with rollback, two players and lobby codes.

## What it has to carry

| Kind of game | Who talks to whom | What it needs most | What lies on top |
|---|---|---|---|
| Fighting game | two, directly | small packets each step, at once, lost ones ignored | rollback |
| Action, cooperation | one player's game is the server, the others join it | many small states, some reliable events | milestone 11: one server decides |
| Many players | a server that nobody plays on | the same, more connections, no Steam client | the same |
| Strategy | all steps in common | reliable, in order | lockstep |
| Turns, cards | host and guests | reliable, infrequent, rejoining after a break | messages alone |

All five are connections that carry messages. So that is all the lowest layer knows. It never hears of an entity, an input or a turn.

## The parts

```
game code, Lua             rollback   replication (11)   lockstep   own messages
-------------------------------------------------------------------------------
NetworkSession             who is in it, handshake, versions, leaving, numbers
Transport                  |  LobbyService
connect, send, receive     |  show, find
-------------------------------------------------------------------------------
memory | UDP | Steam       |  local network | Steam
engine | engine | plugin   |  engine        | plugin
```

| | Where | |
|---|---|---|
| `PacketWriter`, `PacketReader` | `Network/Packet.h` | Bits, numbers, texts and values of described types as bytes, and back |
| `Transport` | `Network/Transport.h` | An interface: listen, connect, send, close, and what every kind of transport promises |
| `MemoryTransport` | `Network/MemoryTransport.h` | Several games in one process. Tests use it |
| `BadNetwork` | `Network/BadNetwork.h` | Wraps any other transport and adds delay, jitter, loss, duplicated and swapped messages, from a seed |
| `NetworkSession` | `Network/NetworkSession.h` | What a game deals with. The same whatever is below |
| `NetworkAccess` | `PluginApi/NetworkAccess.h` | What a game knows of its session, for plugins |
| `GameNetwork` | `Network/GameNetwork.h` | The same for the simulation it belongs to: settings, a bad connection, recordings |
| `TransportKind`, `OpenTransport` | `Network/TransportKinds.h` | Which kinds of transport there are, and the one for an address. Plugins add to them |
| `UdpTransport` | `Network/UdpTransport.h` | By address, for the local network and work without Steam. ENet is used here and in `UdpSocket.cpp`, nowhere else |
| `LobbyService` | `Network/LobbyService.h` | An interface: shows a session to others, and finds those of others |
| `LocalLobbies` | `Network/LocalLobbies.h` | Does that in the local network |
| Steam | `plugins/Steam` | A `Transport`, a `LobbyService` and the user's name |

`Transport` and `LobbyService` are separate because they are chosen separately: a game can find its players by a code in a Steam lobby, and a
server of one's own has an address and no lobby.

None of it asks a clock. `Update` and `Receive` are told how much time has gone by, so a test of a minute does not take a minute, and the
same seed gives the same losses.

### Packets

```cpp
PacketWriter packet;
packet.Ranged(health, 0, 100); // 7 bits
packet.Value(blow);            // a described struct
session.SendToAll(SendWay::Reliable, packet.Written());

PacketReader packet(event.Bytes);
const int64_t health = packet.Ranged(0, 100);
const Blow blow = packet.Value<Blow>();
if (const Result<void> good = packet.Finish(); !good)
	return good; // Use nothing of it.
```

Nothing in a packet says what is in it, so both sides read what was written in the same order. Whatever arrives may have been written
by somebody who wants to do harm: the reader never goes past the end, creates nothing that there are no bytes for, and refuses what a
field's limits, an enum or a struct's `Check` do not allow.

### Transport

- **Connections, not addresses.** One is connecting, connected or closed.
- **Messages, not streams.** One that was sent arrives whole or not at all.
- **Two ways to send**, `Reliable` and `Unreliable`, on 9 channels. Order is kept only within a channel, so a long reliable message
  does not hold up those on others.
- **An address is a text**: `memory:a`, `udp:192.168.0.5:7777`, `steam:7656119...`. Lobbies give them out, and no game interprets
  one.
- What was sent reliably before `Close` still arrives. That is how the other side learns the reason. `Transport.h` has the whole list of
  promises, and `CheckContract` in `tests/Unit/TransportContract.h` holds each transport to it. A new one goes through the same.

`BadNetwork` only affects what is sent through it, so for a bad connection in both directions both sides need one. A reliable message that
is lost is sent again: it comes later, and what is behind it on its channel waits.

### NetworkSession

One is the host, the others are connected to it. For two players that is a direct connection. Everybody connected to everybody (four
players with rollback) is a second arrangement that can come later.

- **Every step** begins with `Receive`, which gives what has happened: somebody `Joined`, `Left`, sent a `Message`, or the session `Ended`.
  It ends with `Flush`. The first to join is oneself.
- **Whoever joins** is asked for the game's id, its version, and a number for its data. Whoever does not match is refused with a reason for
  the program and a text for people, before the game is notified.
- **A `PeerId`** counts from 1, the host, and is never given again. It comes from the connection, never from what a message claims. What one
  guest sends to another goes through the host.
- **Three ways to send**: `Reliable`, `Unreliable`, and `Newest`, which drops what is older than something that has arrived already. Eight
  channels. There is no order between two of them: a last reliable message on one may even be missed by the other guests when
  its sender leaves right after it.
- **Limits**: 64 KB a message, 500 messages and 256 KB a second from each guest, 8 members. All can be set. A guest who exceeds them is
  removed; ten seconds' worth may arrive at once, because a bad connection does that. A guest does not hold the host to them, but can leave.
- **Whoever falls silent** is considered gone after 15 seconds. The time in which this program itself stood still is not counted.
- **The ping** is measured by the session, so it is the same on every transport and includes how long both sides take to check for messages.
- When the host leaves, the session ends. Handing it to another player is not planned.

### By address: UDP

`udp:` reaches another computer whose address is known, or the same one. ENet does the work.

| Address | |
|---|---|
| `udp:192.168.0.5:7777` | Where to join. `Network.Address()` of the host gives it |
| `udp:192.168.0.5` | The same, at the port that the project says |
| `udp:` | To host, for everybody, at the project's port |
| `udp:7777`, `udp:0` | To host at another port, or at any that is free |
| `udp:127.0.0.1:7777` | To host for this computer alone |

- **Nothing is encrypted**, and there is no way around a router: whoever hosts for the open internet has to open the port there. It is for the
  local network, for work without Steam, and for servers whose port can be reached. IPv4 only.
- **The first time a game hosts, Windows may ask** whether it may be reached through the firewall. Until somebody with the right to do so says yes,
  others in the network cannot reach it. On the same computer it works without.
- A program that does not host lets nobody in: a call to its port is not answered, and after 5 seconds the caller learns that nobody answers.
- A game can host again right after the last match at the same port, while the old session still says goodbye.
- At most 4 MB wait for a slow connection. Beyond that a reliable message ends the connection, because a gap would be worse; an unreliable
  one is dropped.

### Lobbies

A lobby shows a session to others. It has the session's address, the host's name, how many are in it and how many there can be, and texts of
the game's own. A **code** is one of those texts: `code = "K7QX2M"`, with a search for it. So "tell your friend these six letters", a public list
and "quick match" are the same thing with other texts.

```lua
function Match:Invite()
	local problem = Network.Host("udp:", { Name = "Ann", Most = 2 })
	self.Code = Lobbies.MakeCode()
	if problem == "" then problem = Lobbies.Open("local", { code = self.Code }) end
	return problem                                              -- a text for the player, empty when all is well
end
function Match:Visit(code) return Lobbies.Find("local", { code = code }) end
function Match:OnLobbies(lobbies, problem)                      -- after about a second
	if lobbies[1] then Network.Join(lobbies[1].Address, { Name = "Ben" }) end
end
```

- **The session says who is in it**, not the lobby. A lobby is only a notice: only a host can have one, it updates its count by itself, and it
  is gone with the session. `Lobbies.Close` takes it down when the match starts; nobody has to leave for that.
- **Only the same `Game` and `Version`** of the project find each other, so games in one network do not mix.
- **Texts**: 16 at most, 32 bytes for a key, 128 for a text, 700 for all together. Numbers become texts.
- **What is found was written by others**, like a message. A session can be full or gone when somebody joins it; `OnSessionEnd` says so.

`"local"` is the local network and this computer (`LocalLobbies`). Nobody keeps a list there: whoever searches asks everybody, at the ports 47623 to
47630, and each host that has a lobby answers. So a computer can have eight at a time. A question may get lost, so it is sent three times, and
the result comes after one second. Networks that isolate their computers from each other, as guest networks often do, let none through: then
the address has to be typed in. `"steam"` comes with the plugin for Steam (below). A plugin adds others with `AddLobbyService`.

### Friends and invitations

A service that knows people, as Steam does, can do more. The same script works with one that does not: its answers are empty.

```lua
function Menu:PlayOnSteam()                                     -- when the player clicks "Steam", not before
	return Lobbies.Connect("steam")                             -- a text for the player: Steam is not running
end
function Menu:AskEverybody()
	for _, friend in ipairs(Lobbies.Friends("steam")) do
		if friend.IsPlaying then Lobbies.Invite("steam", friend.Id) end   -- into the lobby that is open
	end
end
function Menu:OnInvited(lobby)                                  -- they said yes, in Steam
	Network.Join(lobby.Address, { Name = Lobbies.MyName("steam") })
end
```

- **`Connect` shows the player as playing** to all their friends, so a game calls it only when somebody wants it. `Open` and `Find` connect too.
- **Only the host can invite**, because the invitation is to the lobby that is open. Steam takes a moment to make it; until then `Invite`
  says so.
- **`OnInvited` comes at any time**, also in the middle of another match. Then the game leaves first and joins in `OnSessionEnd`. It
  comes once, to every script of the scene that is shown.
- Names and friends are input like everything from outside, and are recorded (239).
- An agent does the same with `Network.ConnectLobbies`, `Network.ReadFriends` and `Network.Invite`. `Network.SimulateInvite` tells
  a game that an invitation was accepted, without any Steam.

## In a game

- **The network belongs to the `Simulation`**, like the sound. So it survives `World.Load`, and ends when the game ends, which tells the
  others. Two simulations in one test each have their own.
- **What arrives is input.** `NetworkReceive` takes it in at the beginning of a step, before `FixedUpdate`. Whatever a game asks about its
  session, who is in it or how far away they are, has the same answer during the whole step. The step itself never asks a clock or a
  socket.
- **What is sent leaves at the end of the step**, with `NetworkSend`, not when a buffer is full. At 60 steps a second waiting would cost
  more time than the transmission.
- **Both continue behind a Pause Menu**, or the others would consider this player gone. A game that is paused in the editor takes no steps at
  all: after 15 seconds the others do consider it gone.

### In Lua

```lua
local Match = {}

function Match:Create()
	self.Aims = {}
	if Network.State() == "Running" then return end                    -- it goes on in the next scene
	local problem = Network.Host("udp:", { Name = "Ann", Most = 2 })   -- or Network.Join(address, { Name = "Ben" })
	if problem ~= "" then self.Entity.Label.Text = problem end         -- the port is taken, for the player to read
end

function Match:OnSessionStart() end                -- this player is in
function Match:OnPeerJoined(peer)                  -- so is somebody else
	Network.Send("Picked", { Fighter = "Charge" }) -- to all others, reliable
end
function Match:OnMessage(peer, name, values)
	if name == "Aim" then self.Aims[peer] = values.At end
end
function Match:FixedUpdate()
	Network.Send("Aim", { At = self.Entity.WorldPosition }, { Way = "Newest" })
end
function Match:OnPeerLeft(peer, reason, text) end
function Match:OnSessionEnd(reason, text) end      -- also when Join came to nothing

return Match
```

`LUA_API.md` has all of `Network` and `Lobbies`. What it does not say:

- **These callbacks come to every script**, before `FixedUpdate`, in the order in which it happened, and behind a Pause Menu too.
- **A message carries** numbers, texts, true and false, vectors, rotations, lists and tables with names. It refuses entities: they are different
  for each player until replication (11) says which is which. Send a `Name`, or a number of your own. For an asset send the `Path`.
  Nor can a script send its `self`, only a table made for it.
- **It is an error in the script** to send what cannot be sent; that stops it. That nobody is there is no error: `Send` gives false.
- **`Newest` applies to each name separately**: a late "Aim" is dropped after a newer "Aim", not after a newer "Shot".
- **What others send is never trusted.** What no script can have written is left out, and the log says so once for each peer. But a message
  can say anything a script *can* write. A host that decides something has to check whether `values.At` is there and makes sense: a script
  that calculates with nil stops.

### In C++

`PluginStep::Network` is a `NetworkAccess`, for the same session. A rollback in a game's plugin sends through it, while scripts use
it for the menus.

```cpp
step.Network.SendValue(NetworkAccess::All, SendWay::Newest, Tide{seconds}); // a described struct, or bytes with Send
for (const SessionEvent& event : step.Network.Arrived())
	if (NetworkAccess::Holds<Tide>(event))
		if (const Result<Tide> tide = NetworkAccess::ReadValue<Tide>(event))
			Follow(*tide);
```

- `OpenLobby`, `FindLobbies` and `MakeCode` are what `Lobbies` is for scripts. `FoundLobbies` has the answer, in one step only. A game has one
  lobby and one search at a time, whoever asked for it.
- Channel 0 belongs to scripts, 1 to 7 to plugins. If two plugins of a game send, each needs channels of its own.
- `Newest` applies to the whole channel here.
- The system that reads says `.After = "NetworkReceive"`, or it gets everything a step late.

### Recorded and played again

`NetworkOptions::Record` notes with the number of the step what arrived, what the session looked like, and which lobbies were found. A
simulation that gets this as `Replay` does the same again, without any network (67). It is there for tests and for what comes on top, in
memory only: nothing writes it to a file, and keys are not in it. A recording of a whole game needs both, and comes when something asks for
it. If the game does not do what it did then, the session ends and the log says that the recording no longer matches.

### In the editor

- **Project Settings, page Network**: `Game`, the name under which games know each other (without one the project's), `Version`, to be raised when
  an older one would no longer understand this one, `MostMembers`, and `Port`, for addresses that name none. 7777 by default; 0 is any that is
  free, which is enough when others come by a lobby.
- **Network Emulation**, in the menu beside Play: delay, jitter and loss for all that is sent from this editor, also while a game runs.
  It is kept for the user, not in the project. An exported game has none of it.
- **Automation**: `Network.Host`, `Join` and `Leave` do for a running game what its scripts could; the scripts are notified in the next step.
  `Network.OpenLobby`, `CloseLobby` and `FindLobbies` are the same for lobbies. `Network.Read` gives state, members, ping, loss and bytes, the
  lobby and what was found, and `Network.SetConditions` sets the bad network.
- **Alone on one computer**: start the editor twice, each with a copy of the project, or with the same one while only one of them changes it.
  One hosts at `udp:`, the other joins `udp:127.0.0.1` or finds it by a lobby. `memory:anything` reaches games in the same program only, and is
  for tests.

### In an exported game

- What the editor has is there: all of the above, and the plugins of the project with what they need (`EXPORT.md`). The bad network is not.
- **A lobby service may be connected at the start** (`PluginLobbies::ConnectsAtStart`), before there is a window. Steam is: whoever starts the
  game wants to play it, and can be invited from the first moment. If Steam is not there the log says why, and the game starts all the same.
  A script sees by `Lobbies.MyName` that it is connected; calling `Lobbies.Connect` too does no harm.
- **A game that others may be waiting for continues while its window is minimized.** Any other waits then. "Others" are a session, or a lobby
  service that was asked for anything.
- **A game that is only tried out has no network**: `--check`, `--replay` and `--hidden` tell its scripts "the game is only tried out, without
  other players". `--with-others` gives the last two the network that a player has, and a recording is played in real time then. So two
  exported games play a match in `UnitTests.Programs`.

### Try it with two computers

Both have to be in one network, with the same project, or the same exported game. Neither the way from one to the other nor what Windows
asks has been tried.

1. On one, play, and host from a script, or let an agent call `Network.Host` with `udp:` and `Network.OpenLobby` with a code. Say yes when Windows
   asks.
2. On the other, search for the code. If nothing is found, join the address that `Network.Read` shows on the first: that tells whether only
   the search gets lost or everything.

## Steam

A plugin, `engine.steam`, in `plugins/Steam`. It adds one kind of address: `steam:` and a player's Steam ID.

### Build it

- **The Steamworks SDK does not go into this repository.** Valve's agreement allows copying it "locally" and passing on only
  `redistributable_bin`, together with a game. This repository is public. The plugin was written for version 1.65.
- `cmake --preset windows -DSTEAMWORKS_SDK=<the folder with public and redistributable_bin>`, once. Without it, and on GitHub, all but
  the plugin is built, and what lies above Valve's functions is tested all the same.
- The plugin is then in `Plugins` beside the editor, where the editor finds it by itself. `Plugin.Use` or the project's settings add it to
  a project. **App ID** is a setting of the project. Until there is one of its own it is 480, Valve's example.

### How it works

| File | |
|---|---|
| `SteamPort.h` | What is asked of Steam, without any of Valve's code |
| `SteamClient.cpp` | Everything that can go wrong: who connects to whom, what comes late, why it ended. Tested against `tests/Unit/FakeSteam.h` |
| `SteamLobbies.cpp` | The lobby service: what a lobby says of a game, friends, invitations. Tested the same way |
| `SteamSdk.cpp` | The same with Valve's functions. As little as possible, because no test sees it |
| `Plugin.cpp`, `Talk.cpp` | The plugin, and a program to try it out |

- **`ISteamNetworkingSockets`, not `ISteamNetworkingMessages`** as in the Godot game. Messages is built on Sockets, and hides the
  connection: nobody is told when one is made or ended by the other side. Both use Valve's relays, so players do not see each other's
  address unless somebody allows it in their Steam settings.
- A channel is one of Steam's *lanes*. What is reliable stays in order within one, and does not wait for the others.
- **Steam starts when a transport is first opened**, not when the plugin is loaded: otherwise it would show whoever only opens the
  editor as playing. It ends with the plugin. It may continue to show the user as playing until the program ends.
- **One account is one address.** So only one session at a time can host in a program, and two players on one computer need another way.
- A session that no longer lets others in keeps listening behind the scenes, and turns away whoever comes. Otherwise Steam would disconnect
  all who joined that way.
- **Without Steam**, opening fails and says what to do. When the user closes Steam, all connections are reported as closed. Once it is
  running again, the next transport that is opened starts it.
- What Steam says about the end of a connection becomes a sentence for players (`DescribeEnd`). What the *other side* wrote is not shown.
- **The overlay** wants Steam to be started before the graphics device is made. An exported game does it in that order; whether the overlay
  appears has not been tested yet. The editor makes its device first, and does not need the overlay.
- **A lobby on Steam is a notice too** (234). Only the host is in it, and guests never enter it: they read its texts and join the session whose
  address is there. So nothing on Steam can disagree with the session.
- **480's lobbies are shared with every other developer.** Each says which game and version it is for, and each search asks for that. What is
  found is checked like a packet: an address that is none of Steam's, or texts that are too long, are left out.
- **Lobbies are found worldwide**, 50 at most, the nearest first. Steam refuses when somebody asks too often; the game gets that as a problem.
- **When Steam removes a lobby**, or does not make one, the plugin asks again every 10 seconds as long as the game has it open, and says so
  in the log.
- **An invitation reaches only a game that is running** and has connected. Otherwise Steam starts the program of the App ID, which for 480 is
  Spacewar. An exported game that has an App ID of its own is started with `+connect_lobby` and the lobby's number, and goes there: `OnInvited`
  comes in one of its first steps.
- Not built until a game needs them: achievements, cloud saves, rich presence, tickets that prove who somebody is, servers without a
  player.

### Try it with Steam

It takes **two computers with two accounts**, both signed in to Steam. Friends see "Spacewar" as being played meanwhile: that is the
name of 480.

1. `cmake --build --preset windows-release --target SteamTalk`
2. Copy the folder `build/windows/bin/SteamTalk/Release` to the other computer. It needs Microsoft's Visual C++ runtime.
3. On one: `SteamTalk host`. It writes the address of whoever is signed in.
4. On the other: `SteamTalk join steam:7656119...`

For 30 seconds both send 60 small messages a second, reliable and not, and a large one each second. Each writes ping, loss and what has
arrived, and at the end whether it works. `SteamTalk alone` does the same without Steam, to see that the program itself is not at fault.

What only this can show: that Steam starts at all, that lanes keep their order, how long the first connection takes (a session waits 10
seconds, SteamTalk 30), that the goodbye still arrives when a program ends, and what Steam says when somebody pulls the cable. Still open
after it: whether Steam can be started several times in one program, as `Plugin.Reload` does.

`SteamTalk` knows nothing of lobbies. For those it takes a game: host at `steam:`, open a lobby on `"steam"`, invite. What only that can show: that
Valve makes and finds the lobby, how long it takes, that the invitation arrives and comes back as `OnInvited`.

**Without a second account**, `tests/Plugins/LocalSteam` is the whole plugin except `SteamSdk.cpp`: programs on this computer are each other's
friends, and say yes to every invitation at once. `LOCAL_STEAM=47700:Ann editor --plugins build/windows/LocalSteam`, and another as `47700:Ben`.
It is built with the tests and needs no SDK.

## Steps

Each is finished, with its tests, before the next.

| # | What | Finished when |
|---|---|---|
| **N1**, done | Bytes, `Transport`, `MemoryTransport`, `BadNetwork`, `NetworkSession` | Four sessions in one process keep every reliable message in order with 200 ms delay, 20 % loss and swapped packets, the same each time from the same seed. A million damaged packets crash nothing, also under AddressSanitizer |
| **N2**, built | `Plugin::Update`, `AddTransport`; Steam starts, connects by a Steam ID | **Two computers with two accounts** exchange messages through the relay. **Not tried yet**; the user does it later. All else is done |
| **N3**, done | In the game: `Simulation`, Lua, `NetworkAccess`, settings, automation | Two scripts in two simulations play a small match, survive a change of scene, and one that is recorded plays again without a network |
| **N4**, done | `UdpTransport`, `LocalLobbies`, a port in the project's settings | Two editor processes on one computer find each other by a code and play that match. It needs no Steam and runs with the tests |
| **N5**, built | `AddLobbyService`; Steam lobbies, codes, friends, invitations | The same match, the same scripts, with `"steam"` for `"local"`: done with the stand-in. **Not tried yet** with Steam |
| *then* | Rollback as a module of its own | See below |

What N2 and N5 do with Steam cannot be tested by a machine: it needs Steam running and two people or two computers. The rest runs against a
stand-in for Steam's functions: a guest who leaves in the middle, news that comes late, lobbies that fail.

## What this says about rollback

Not planned here, but two things in Triple Punch's `rollback_session.gd` are worth changing when it is ported rather than copying:

- **An input that is lost four times in a row is lost for good.** Each goes out in four packets and is never asked for again. The other
  side then keeps its guess, right or wrong, and from there on no checksum is compared, because that waits for a sequence without gaps. So
  nobody notices. Better: send all inputs that the other side has not confirmed.
- **Nobody waits for anybody.** A game that runs ahead by more than the 40 steps it can roll back skips the correction, and if
  its guess was wrong the two games differ from then on. It has to slow down or stop before that.

Both were read in the code, not seen in a match. `BadNetwork` can show them in a test.

## Tests

`UnitTests.GameNetwork` has games with scripts: two play a match over a bad connection through a change of scene, twice the same from the same seeds.
Each is recorded and played again alone, and its world is the same to the letter at the end. A hundred thousand damaged messages stop no
script. `tests/Projects/Features` uses every function, with a second game beside it. `UnitTests.Plugins` has a plugin that gives everybody in a
session the same waves.

`UnitTests.Packets`, `UnitTests.Network` and `UnitTests.NetworkDamage`. Four players talk with 200 ms delay, 50 ms jitter, 20 % loss, and
duplicated and swapped messages, from nine seeds; one is played twice and is the same to the letter. A million damaged packets: half of them
to the reader, a quarter to a host with one guest, a quarter to guests.

`UnitTests.Udp` holds the transport to the contract over real sockets, and throws damaged packets at it. `UnitTests.Lobbies` has several hosts and
who looks for them, strangers who answer with nonsense, and texts that are too long. In `UnitTests.Programs` two real editors find each
other by a code and play a match through a change of scene. **No test is heard outside this computer**: the test programs set
`ENGINE_ONLY_THIS_COMPUTER`, which their children inherit. With it nothing but 127.0.0.1 is opened, called or asked, so Windows never asks anything
either.

The two editors do the same through the Steam plugin with `LocalSteam` in Steam's place, and one invites the other.

`UnitTests.Steam` runs what lies above Valve's functions, including lobbies and invitations. The stand-in writes down whatever Steam would
not allow, and every connection that was not closed. `UnitTests.Plugins` has a plugin that brings a transport and a lobby service, and one
in which both throw in each of their functions. **No test can start the real Steam**: `SteamSdk.cpp` refuses while `ENGINE_ONLY_THIS_COMPUTER` is set.

If a game needs servers on the open internet for players without Steam, ENet has to be looked at again, because it encrypts nothing. The
interface stays the same then.
