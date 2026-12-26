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

`--ping 120 --jitter 15 --loss 2` makes both players' lines worse on purpose, in every mode: milliseconds added to the round
trip, up to so many more each way, percent of datagrams lost each way. `--round-time 90` sets the round. Close a window to end.

Keys: WASD move, Shift run, Alt + Shift sprint, C crouch and up again, mouse look, left mouse the guard's grab, Esc lets the
mouse go and a click takes it back.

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
| View | turns at most 240 degrees a second, up and round together | the same |

* The guard catches with a grab (left mouse): the thief within 1.2 m, within 60 degrees of where the guard looks, nothing solid
  between them. Being near is not enough. A grab that misses costs 0.8 s before the next. One catch ends the round.
* The thief wins by staying free for the round (90 s). Both stand still for 2 s before it.
* The players walk through each other, and nobody jumps.

The angle, the pause after a miss, the length of the round, the countdown and walking through each other are placeholders of
this prototype, not decisions.

## How it works

* **The server decides** (`Scripts/Pvp/Server.lua`). It is the same runtime without a window, 60 ticks a second by the clock.
  Clients send keys and view angles, never positions. Each tick moves each player by exactly one input, so sending more or
  faster gains nothing; the turning limit is applied again on the server. An input that is not there in time is replaced by
  the last one for a quarter of a second, then the player stands. Snapshots go out 30 times a second.
* **One step, two places** (`Scripts/Pvp/Move.lua`, `character.simulate`, `PhysicsWorld::SimulateCharacter`). A tick of
  movement is computed from a state and an input alone, so the same code gives the same result on the server, on the client,
  and when it is played again.
* **Prediction** (`Scripts/Pvp/Client.lua`). A client moves its own character at once. When a snapshot shows the server got
  somewhere else, the client takes the server's state, plays the inputs sent since over it, and eases the picture there.
* **Interpolation.** The rival is drawn 0.1 s in the past, between two snapshots that have arrived.
* **The client's clock** runs up to 5% faster or slower so that its inputs reach the server just before their turn.
  Every packet repeats the last ten inputs, so a lost one rarely matters.
* **The connection** (`Penumbra/Net`): ENet over UDP. `NetRelay` is the bad line: a relay on this machine that delays and drops
  whole datagrams, below ENet, so everything suffers as on a real line.
* **Messages** (`Scripts/Pvp/Protocol.lua`) are checked for size and content before use; a connection that keeps sending
  nonsense is closed.

## The bots

`Scripts/Pvp/Bots/Chaser.lua` (the guard) and `Runner.lua` (the thief) press keys on a virtual keyboard, so speeds, turning and
the network bind them as they bind a person (`--bot <module>`). They always know where the other one is and never get tired or
surprised. They measure the network; **nothing about the game's balance follows from their results.**

## What the report says

* *Own position, client against server*: where a player's screen had him for an input, against where the server put him for
  the same input. Zero is the aim; it grows when inputs come too late.
* *Rival as drawn against where he was then*: the interpolation's error.
* *Rival as drawn is this old* and *against where he is now*: what the delay costs. This is why a guard can see the thief in
  reach and still miss: the server measures the grab where the two are now.

## Known limits

* The server tells each client where the other player is at all times. A stealth game has to keep back what a player could not
  see or hear, or a modified client shows it.
* No compensation for delay in the guard's grab: the server judges by its own present, which favours the thief.
* The server still opens a graphics device at the start (it draws nothing), and builds for Windows and macOS only.
