# Two players over the network

A prototype: one guard against one thief on a flat test yard (`Scenes/DuelLab.pscene`), each player on his own client, a
server between them. Step 1 is only moving, chasing and catching; there is no light, sound, loot, stashes or fighting in it.
The game for one is untouched by it.

## Playing and testing on one computer

From the repository root, with a release build (`Tools/Build.sh release`):

```sh
python3 Tools/Playtest/duel.py play --role thief     # you in a window against a bot (or --role guard)
python3 Tools/Playtest/duel.py both                  # two windows side by side, both yours: click one to play it
python3 Tools/Playtest/duel.py match --seeds 10      # bots against bots without windows, and a report
```

`duel.py drive --role thief|guard` plays that player's window from a script (`DemoProject/Drives/Duel<Role>.jsonl`), checks
what happens and saves pictures to `out/duel/drive/`; CTest runs both without a window (`Scene.DuelDrive.*`).

`--ping 120 --jitter 15 --loss 2` makes both players' lines worse on purpose, in every mode: milliseconds added to the round
trip (there and back, not one way), up to so many more each way, percent of datagrams lost each way. `--round-time 90` sets the round. Close a window to end.

Keys: WASD move, Shift run, Alt + Shift sprint, C crouch and up again, mouse look, left mouse the guard's grab, Esc lets the
mouse go and a click takes it back, - = [ ] and T set how he turns ("Turning").

A match runs in real time (delays only mean something against a clock), so a series takes as long as it plays;
`--jobs` runs several at once, three processes each. Records and the report go to `out/duel/<date-time>/`.

By hand it is three programs:

```sh
R="build/release/bin/PenumbraRuntime --project DemoProject --scene Scenes/DuelLab.pscene"
$R --headless --no-render --server 7788
$R --connect 127.0.0.1:7788 --role thief
$R --connect 127.0.0.1:7788 --role guard --headless --no-render --bot Scripts/Pvp/Bots/Chaser
```

The server listens on 127.0.0.1 only, so nobody outside this machine reaches it; `--bind <address>` changes that. Nothing is
encrypted and anyone who can reach the port can take a free role: not ready for the open internet.

## The rules so far

All numbers are in `Scripts/Pvp/Rules.lua`.

| | Thief | Guard (15% faster) |
|---|---|---|
| Crouch / walk / run / sprint, m/s | 1.2 / 1.6 / 3.0 / 5.0 | 1.38 / 1.84 / 3.45 / 5.75 |
| View | turns to where the mouse points at 180 degrees a second | the same |

* The guard catches with a grab (left mouse): the thief within 1.2 m, within 60 degrees of where the guard looks, nothing solid
  between them. Being near is not enough. A grab that misses costs 0.8 s before the next. One catch ends the round.
* **Provisional, waiting for the owner's decision:** the grab is judged by where the thief was on the guard's screen when he
  pressed, at most 0.2 s back (`catch_rewind`). `--no-rewind` in every mode of `duel.py` (`--set catch_rewind=0` for the
  server) judges by where the thief is when the grab reaches the server. See "The grab and the delay".
* The thief wins by staying free for the round (90 s). Both stand still for 2 s before it.
* The players walk through each other, and nobody jumps.

The angle, the pause after a miss, the length of the round, the countdown and walking through each other are placeholders of
this prototype, not decisions.

## Turning

* **One speed.** The mouse moves the direction a player wants to look in; the view and the body turn there at 180 degrees a second,
  as a turret does: no easing in or out, the same for both roles, every mouse and every hand (`Move.look`, `Rules.turn_speed`). Half
  a turn takes a second. Up and down follow the same rule, both together at that one speed: a slanted swipe goes straight to where it
  points. A move slower than that is followed within the tick (1/60 s), so aiming feels direct.
* **What the hand is ahead by waits** (`Look.lua`), at most half a turn, so one swipe turns him right round, never the long way.
  Key T makes it 45 degrees instead (the view stops soon after the hand). A gold mark shows where the view is going while it is
  more than 4 degrees behind, at the edge of the screen when that is out of the picture.
* **The other way stops it.** Two degrees of the hand against the turn (about a millimetre) drop what waits and the view starts back.
  Less than that, or a tremble that comes and goes, does not.
* **Keys.** - and = change the speed, 15 degrees a second at a time from 90 to 360, for both players at once, as the server is the one
  that turns them. It takes that only where it was started with `turn_free` (`duel.py play`, `both`, `drive`); a match keeps the
  server's (`--turn-speed`, game value `turn_speed`) and the screen says so. [ and ] change how far the hand goes for a full turn (20 cm
  by default, for a mouse of 800 counts to the inch), not how fast he turns. `out/duel/turning.txt` remembers the choices.
* **The mouse's own counts.** The system's pointer speed and acceleration do not come in: raw input on Windows, the event's
  unaccelerated counts on macOS (`Core/RawMouse`, Lua `input.mouse_motion`). A device that reports none (some trackpads) is
  used at the system's speed, and the screen says so. When the mouse is let go, the log says how far it went by both measures.
* The client sends the wanted direction, the server turns the view by the same step, so no client can turn faster. Changing the speed
  while playing may cost a small correction, as the inputs on their way were predicted at the old one.

## How it works

* **The server decides** (`Scripts/Pvp/Server.lua`). It is the same runtime without a window, 60 ticks a second by the clock.
  Clients send keys and view angles, never positions. Each tick moves each player by exactly one input, so sending more or
  faster gains nothing; the view turns at the server's speed. An input that is not there in time is replaced by
  the last one for a quarter of a second, then the player stands. Snapshots go out 30 times a second.
* **One step, two places** (`Scripts/Pvp/Move.lua`, `character.simulate`, `PhysicsWorld::SimulateCharacter`). A tick of
  movement is computed from a state and an input alone, so the same code gives the same result on the server, on the client,
  and when it is played again.
* **Prediction** (`Scripts/Pvp/Client.lua`). A client moves its own character at once. When a snapshot shows the server got
  somewhere else, the client takes the server's state, plays the inputs sent since over it, and eases the picture there.
* **Interpolation.** The rival is drawn 0.1 s in the past, between two snapshots that have arrived.
* **The grab** (`Server:try_catch`). Every input says which moment of the rival was on the screen when it was made. The server
  keeps the thief's last places itself and looks that moment up, never further back than the rule; a client can pick the
  moment within those 0.2 s, nothing else. A moment before the round or in the future counts as the present.
* **The client's clock** runs up to 5% faster or slower so that its inputs reach the server just before their turn.
  Every packet repeats the last ten inputs, so a lost one rarely matters.
* **The connection** (`Penumbra/Net`): ENet over UDP. `NetRelay` is the bad line: a relay on this machine that delays and drops
  whole datagrams, below ENet, so everything suffers as on a real line.
* **Messages** (`Scripts/Pvp/Protocol.lua`) are checked for size and content before use; a connection that keeps sending
  nonsense is closed.

## The grab and the delay

Bots, 12 matches in each case, 90 s rounds, an M1 Pro (2026-12-27). Ping is the round trip added on purpose; about 20 ms of the
programs' own frames come on top. All 60 matches were played to the end.

| Ping, jitter, loss | Judged by | Caught / escaped | Grabs that missed | Thief on the screen was old, median | Thief at the catch, median / most |
|---|---|---|---|---|---|
| 0 | what the guard saw | 12 / 0 | 0 of 12 | 154 ms | 161 / 173 cm |
| 60 ms, 10 ms | what the guard saw | 12 / 0 | 0 of 12 | 232 ms | 197 / 207 cm |
| 60 ms, 10 ms | the present | 12 / 0 | 18 of 30 (60%) | 232 ms | 113 / 118 cm |
| 120 ms, 15 ms, 2% | what the guard saw | 12 / 0 | 10 of 22 (45%) | 299 ms | 146 / 209 cm |
| 120 ms, 15 ms, 2% | the present | 8 / 4 | 418 of 426 (98%) | 299 ms | 117 / 119 cm |

* The delay is the picture's (0.1 s of interpolation and the way from the server) and the grab's own way back. From a ping of
  about 60 ms it is more than the 0.2 s allowed, so part of it stays: at 120 ms the guard still misses grabs that looked good.
* The price is the thief's: he is caught while he is up to about 2 m away, over a reach of 1.2 m. At a sprint 0.2 s is 1 m.
* The bots grab the moment the thief is in reach on their screen and never lead him; a person learns to. The numbers show the
  delay, not the game's balance.

## The bots

`Scripts/Pvp/Bots/Chaser.lua` (the guard) and `Runner.lua` (the thief) press keys on a virtual keyboard, so speeds, turning and
the network bind them as they bind a person (`--bot <module>`). They always know where the other one is and never get tired or
surprised. They measure the network; **nothing about the game's balance follows from their results.**

## What the report says

* *Own position, client against server*: where a player's screen had him for an input, against where the server put him for
  the same input. Zero is the aim; it grows when inputs come too late.
* *Rival as drawn against where he was then*: the interpolation's error.
* *Rival as drawn is this old* and *against where he is now*: what the delay costs.
* *When a grab reached the server, the thief on the guard's screen was this old*: the same plus the grab's own way there.
* *At the catch the thief really was ... from the guard*: what the thief sees of a rewound catch. *Would have missed* counts the
  catches that only the rewind made.

## Known limits

* The server tells each client where the other player is at all times. A stealth game has to keep back what a player could not
  see or hear, or a modified client shows it.
* The server still opens a graphics device at the start (it draws nothing), and builds for Windows and macOS only.
