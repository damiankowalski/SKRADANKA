# Two players over the network

A prototype: one guard against one thief on a test map of nine rooms (`Scenes/DuelLab.pscene`), each player on his own client,
a server between them. The thief steals what was ordered and gets out; the guard has a sword. It has the round's rules and plain
sounds; light and shadow, hearing through doors, hiding the rival, a lobby and the manor itself are not in it yet.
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
trip (there and back, not one way), up to so many more each way, percent of datagrams lost each way.
`--round-time 120` makes the rounds shorter than eight minutes. `--role` is the role of the first round. Close a window to end.

Keys: WASD move, Shift run, Alt + Shift sprint, C crouch and up again, mouse look, left mouse the guard's sword or the
thief's blackjack; the thief: 1 2 3 and Enter for his order, E takes a thing or leaves by an exit, E held uses a stash. Esc lets
the mouse go and a click takes it back, - = [ ] and T set how he turns ("Turning"). The screen shows the keys.

A match runs in real time (delays only mean something against a clock), so a series takes as long as it plays;
`--jobs` runs several at once, three processes each. Records and the report go to `out/duel/<date-time>/`.

By hand it is three programs:

```sh
R="build/release/bin/PenumbraRuntime --project DemoProject --scene Scenes/DuelLab.pscene"
$R --headless --no-render --server 7788
$R --connect 127.0.0.1:7788 --role thief
$R --connect 127.0.0.1:7788 --role guard --headless --no-render --bot Scripts/Pvp/Bots/Player
```

The server listens on 127.0.0.1 only, so nobody outside this machine reaches it; `--bind <address>` changes that. Nothing is
encrypted and anyone who can reach the port can take a free role: not ready for the open internet.

## The rules

All numbers are in `Scripts/Pvp/Rules.lua`; they are first values to try. **(t)** marks what this prototype chose for itself.

| | Thief | Guard (15% faster) |
|---|---|---|
| Crouch / walk / run / sprint, m/s | 1.2 / 1.6 / 3.0 / 5.0 | 1.38 / 1.84 / 3.45 / 5.75 |
| View | turns to where the mouse points at 180 degrees a second | the same |

* **A match** is two rounds with the roles swapped. The thief first chooses two of the three main targets (20 s, then chance
  chooses **(t)**); both stand for 3 s **(t)**; then he has 8 minutes. A round ends when he dies, leaves by an exit, or the time is up.
* **The sword** (guard, left mouse): 1.2 m, within 60 degrees of where he looks **(t)**, nothing solid between. A touch does
  nothing. The first wound: a cry, the blade, 20 s of bleeding. The second: the same, and the thief is 15% slower to the end of the
  round. The third kills him. After a hit the guard stands for 1 s and the thief cannot be wounded. A miss is heard and halves
  **(t)** the guard's speed for 1 s. A second between blows **(t)**. Wounds do not heal, the marks (one a metre **(t)**) stay.
* **The blackjack** (thief, left mouse): 1.2 m **(t)**, within 60 degrees of where he looks **(t)**, from outside the 120 degrees in
  front of the guard: stunned for 8 s, he sees, hears and does nothing, then is proof against it for 10 s. From the front it does
  nothing and the thief goes at 40% **(t)** for 1 s. A second between blows **(t)**, no limit on uses.
* **Loot.** An ordered main target is worth 200, the third nothing; he carries one main target at a time and cannot put it down
  **(t)**. Small loot is always 400 together: 8 of 10, 6 of 20, 4 of 30, 2 of 40, on 20 places drawn from 34.
* **Stashes.** Two of the four are open, each for one use. E held for 3 s, standing, hands in everything he carries; let go or
  wounded **(t)**, he starts again. The guard sees the four places and is told nothing.
* **Leaving** (E at one of the two exits) banks what he carries, and 200 more when at least one ordered target is out or stashed. Dead
  or late he loses what he carries; what is stashed counts, without the 200.
* **The scores** of both rounds are shown when the match is over, not before. A tie goes to more ordered targets, then to the shorter
  time as the thief, else it is a draw. The next match begins after 20 s **(t)** in the roles then held **(t)**.
* **The screen** tells a player about himself only. A sign with the distance shows the thief the open stashes and the exits, the guard
  the four stashes, also through walls **(t)**.
* **Provisional, waiting for the owner's decision:** a blow is judged by where the other one was on the striker's screen when he
  pressed, at most 0.2 s back (`blow_rewind`). `--no-rewind` in every mode of `duel.py` (`--set blow_rewind=0` for the server)
  judges by where he is when the blow reaches the server. See "Blows and the delay".
* The players walk through each other **(t)**, and nobody jumps **(t)**. Sounds are the game's old ones (**(t)**: `Stage.lua`).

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
* **Blows** (`Server:judge`). Every input says which moment of the rival was on the screen when it was made. The server keeps
  both players' last places itself and looks that moment up, never further back than the rule; a client can pick the moment
  within those 0.2 s, nothing else. A moment before the round or in the future counts as the present.
* **Who is told what** (`Server:send_snapshots`). The thief's order, open stashes, what he carries and his wounds are a part of the
  snapshot written for him alone; the guard's has no place for it and is the same to the byte whatever the thief does with it (a test
  compares them). That a thing is gone the guard's client learns when he has its place in view (25 m, 50 degrees either side, no wall
  between). The scores are sent once, after the last round; until then both ends of a round look alike in the messages.
* **What holds a player** (standing after a hit, slowed, stunned) comes as "until which tick", so the client predicts it from the
  moment it knows (`Move.how`). It learns of it a round trip late and is set back by
  what he walked meanwhile ("Blows and the delay").
* **The client's clock** runs up to 5% faster or slower so that its inputs reach the server just before their turn.
  Every packet repeats the last ten inputs, so a lost one rarely matters.
* **The connection** (`Penumbra/Net`): ENet over UDP. `NetRelay` is the bad line: a relay on this machine that delays and drops
  whole datagrams, below ENet, so everything suffers as on a real line.
* **Messages** (`Scripts/Pvp/Protocol.lua`) are checked for size and content before use; a connection that keeps sending
  nonsense is closed.

## Blows and the delay

Eight bot matches in each case (2026-12-27, release, an M1 Pro busy with other work), rounds of up to 8 minutes, blows judged by what
the striker saw. All 24 were played to the end.

| Added ping, jitter, loss | Round trip measured | Killed / got away | Sword blows without effect | Victim on the screen was old, median | Thief at a hit really was, median / most | Hits only the rewind made | Largest correction |
|---|---|---|---|---|---|---|---|
| 0 | 20 ms | 8 / 8 | 0 of 29 | 153 ms | 143 / 169 cm | 25 of 29 | 38 cm |
| 60, 10, 1% | 91 ms | 11 / 5 | 1 of 37 | 235 ms | 177 / 204 cm | 36 of 36 | 86 cm |
| 120, 15, 2% | 157 ms | 8 / 8 | 15 of 42 | 301 ms | 187 / 218 cm | 24 of 27 | 111 cm |

* The delay is the picture's (0.1 s of interpolation and the way from the server) and the blow's own way back. With 60 ms added it is
  already more than the 0.2 s allowed; with 120 ms the guard misses blows that looked good.
* The price is the thief's: he is hit from up to about 2.2 m, over a reach of 1.2 m.
* The bots strike the moment the other is in reach on their screen and never lead him; a person learns to.
* The corrections come after a blow: the striker walks on until he learns that he must stand, then is set back by that much.

## The bots

`Scripts/Pvp/Bots/Player.lua` plays whole matches: `Patrol.lua` as the guard, `Burglar.lua` as the thief. They press keys on a
virtual keyboard, so speeds, turning and the network bind them as they bind a person (`--bot <module>`), and they get the same
snapshots.

* The guard walks between the targets, stashes and exits, chases what he sees (50 degrees either side, walls in the way, all round
  within 2.5 m), strikes, and looks where he saw the thief last. *More than a person:* he judges distances exactly, overlooks
  nothing in view and knows the shortest way. *Less:* he does not follow blood, sounds, or empty places.
* The thief fetches the ordered targets, stashes one, leaves with the other, takes small loot near his way, runs from the guard
  and strikes when he comes upon his back. *More than a person:* he sees all round (not through walls), knows exactly which way the
  guard faces and who reaches a place first, and knows from the start where all the loot lies. *Less:* he does not sneak or hide.
* They were made to try the rules. **Nothing about the game's balance follows from their results.**

`Bots/Dummy.lua` is the other player in the drives: he stands and lets things happen.

## What the report says

* *Own position, client against server*: where a player's screen had him for an input, against where the server put him for
  the same input. It is off for a moment after a hit, a miss or a stun, which a client learns of late; else zero is the aim.
* *Rival as drawn against where he was then*: the interpolation's error.
* *Rival as drawn is this old* and *against where he is now*: what the delay costs.
* *When such a blow reached the server ... this old*: the same plus the blow's own way there.
* *At the hits ... really was*: what the one who was hit sees of a rewound blow. *Would have missed* counts the hits that only the
  rewind made.

## Known limits

* The server tells each client where the other player is and what he does (standing at a stash too) at all times, but for a stunned
  guard, and both where the small loot lies. A
  stealth game has to keep back what a player could not see or hear, or a modified client shows it: step 3.
* Nothing yet tries a round that runs its full eight minutes between bots: theirs end sooner. The end by time is tested with the clock nearly run out.
* The server still opens a graphics device at the start (it draws nothing), and builds for Windows and macOS only.
