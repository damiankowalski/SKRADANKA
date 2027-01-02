# Two players over the network

A prototype: one guard against one thief on a test map of nine rooms (`Scenes/DuelLab.pscene`) or in a house with its garden
(`Scenes/DuelHouse.pscene`, "The house"), each player on his own client,
a server between them. The thief steals what was ordered and gets out; the guard has a sword. It has the round's rules, light and
shadow, sound, and a rival who is told of only where he can be seen; a lobby and the manor itself are not in it yet.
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
`--with-shop` plays the two that begin in the shop (`DuelShop<Role>.jsonl`).

`--ping 120 --jitter 15 --loss 2` makes both players' lines worse on purpose, in every mode: milliseconds added to the round
trip (there and back, not one way), up to so many more each way, percent of datagrams lost each way.
The house is played in; `--map lab` is the first map, and what `drive` uses unless told `--map house`.
`--round-time 120` makes the rounds shorter than eight minutes. `--role` is the role of the first round. Close a window to end.
`--port` asks for a port; when an old server still holds it, a free one is taken and named.

Keys: WASD move, Shift run, Alt + Shift sprint, C crouch and up again, mouse look, left mouse the guard's sword or the
thief's blackjack; the guard: left mouse also sets his lamp down, F takes it up,
F held fills it where there is oil, G puts it out and, held, lights it, R locks or unlocks a shut door; the thief: F held picks a lock, G throws the flash grenade, T a water bomb, B held bandages a wound (the guard: B held hangs a bell on a shut door or takes it down again, T held fits a stronger lock; "The shop"), right mouse holds the crossbow up and left mouse then shoots, 1 2 3 and Enter
for his order, F takes a thing or leaves by an exit, F held uses a stash. Esc lets
the mouse go and a click takes it back. The screen shows the keys.

A match runs in real time (delays only mean something against a clock), so a series takes as long as it plays;
`--jobs` runs several at once, three processes each. `--set` gives values to all of it, in every mode: `lamp=0` a guard without a lamp, `bolts=0`
a thief without bolts, `locks=0` no door locked at first (or any number of the map's doors), `bot_guard=camp`, `bot_guard=lock` and `bot_thief=snuff` the one-sided tactics of "The bots". Records and the report go to `out/duel/<date-time>/`.

By hand it is three programs:

```sh
R="build/release/bin/PenumbraRuntime --project DemoProject --scene Scenes/DuelLab.pscene"
$R --headless --no-render --server 7788
$R --connect 127.0.0.1:7788 --role thief
$R --connect 127.0.0.1:7788 --role guard --headless --no-render --bot Scripts/Pvp/Bots/Player
```

The server listens on 127.0.0.1 only, so nobody outside this machine reaches it; `--bind <address>` changes that, and then asks for a
match code ("On the internet"). Nothing is encrypted yet.

`duel.py rejoin` plays a match with a code in which a stranger without it is refused, and the thief's program is killed in the middle
of a round and started again.

## The rules

All numbers are in `Scripts/Pvp/Rules.lua`; they are first values to try. **(t)** marks what this prototype chose for itself.

| | Thief | Guard (15% faster) |
|---|---|---|
| Crouch / walk / run / sprint, m/s | 1.2 / 1.6 / 3.0 / 5.0 | 1.38 / 1.84 / 3.45 / 5.75 |
| Down into a crouch / up again, s | 0.4 / 0.5 **(t)** | the same |
| View | follows the mouse at once | the same |

* **A match** is two rounds with the roles swapped. The thief first chooses two of the three main targets (20 s, then chance
  chooses **(t)**); both stand for 3 s **(t)**; then he has 8 minutes. A round ends when he dies, leaves by an exit, or the time is up.
  In test play nobody waits (the owner, 2026-12-31): chance draws the two targets, the screen names them, and both play at once (once both have bought, "The shop"), in both
  rounds; the result stays for 2 s. `duel.py` starts its servers so; `--choose` lets the thief choose, within the 20 s, and `--timed` gives
  all the waits back (`choose` and `timed` on the server, `timed` on unless told otherwise: for matches online).
* **The shop** (`Shop.lua`; numbers and prices in `Rules.lua`, all **(t)**). Before each round both buy for 100 coins; what is left is lost, nothing is kept, and neither is
  told what the other one has. It ends as soon as both press Enter (the bots at once) and after 45 s at most; who chose nothing by then gets the first ready set. Number keys take a thing,
  5 and 6 a ready set, Backspace puts all back. `--no-shop` leaves it out: then the thief has four bolts and one flash grenade, the guard nothing. The thief knows his targets when he buys.
  * Thief: **water bolt** 10; **water bomb** 20 (T: thrown like the grenade, bursts on what it meets, and puts out every flame within 2 m, the guard's lamp too); **bandage** 20, two at
    most (B held for 4 s, standing: one wound less, no more blood, and under two wounds his speed again); **flash grenade** 30.
  * Guard: **bell** 15 (B held for 1.5 s at a shut door: it rings, 8 of 10, whenever anybody opens that door, himself too; seen from both sides, within 6 m; B held as long at a door with one takes it down and it is his again, which the thief learns when he sees the door); **stronger lock** 25 (T held
    for 2 s at a shut door: locks it, and takes 8 s to pick instead of 4; the thief learns what it is by trying it); **helmet** 40, one (the first blow from behind rings on it and does nothing, and it is gone; he wears it, and is bareheaded without: whoever sees him sees it).
  * Free and always theirs: sword, keys, flint and oil lamp; blackjack, pick and crossbow.
  * The bandage is heard as it is wound, 1.5 (about 2 m), at once and every 1.3 s. Not in it: a bell in an open archway.
* **The sword** (guard, left mouse): 1.2 m, within 60 degrees of where he looks **(t)**, nothing solid between. A touch does
  nothing. The first wound: a cry, the blade, 20 s of bleeding. The second: the same, and the thief is 15% slower to the end of the
  round. The third kills him. After a hit the guard stands for 1 s and the thief cannot be wounded. A miss is heard and halves
  **(t)** the guard's speed for 1 s. A second between blows **(t)**. Wounds heal only with a bandage, the marks (one a metre **(t)**) stay.
* **The blackjack** (thief, left mouse): 1.2 m **(t)**, within 60 degrees of where he looks **(t)**, from outside the 120 degrees in
  front of the guard: stunned for 8 s, he sees, hears and does nothing, then is proof against it for 10 s. From the front it does
  nothing and the thief goes at 40% **(t)** for 1 s. A second between blows **(t)**, no limit on uses.
* **Light.** Seven torches, five electric lamps, three fires in hearths, six candles or clusters of them and the hall's chandelier; what they do not reach,
  straight or off the walls, is black. The fires and the candles stay (the owner, 2026-12-31); `fires = false` in `Rules.lua` still turns them
  all off, on both ends. The chandelier hangs too high for anybody to put out. F held for 2 s beside a torch, a fire or a candle: the thief puts it out
  (noise 1 of 10), the guard lights it again (noise 3 **(t)**), as often as they like. F at a wall switch turns its lamp off or on, for
  both **(t)** (noise 2). The thief's blackjack smashes a lamp within 1.4 m **(t)** for the rest of the round (noise 9); the guard's
  sword does not **(t)**. A new round starts with everything lit.
* **Hands** (the owner, 2027-01-01: light takes a hand; `Hands.lua`). The guard starts each round with a lit oil lamp in his hand, and while he holds it,
  lit or not, he has no sword: left mouse sets it down at his feet, half a second in which he stands, heard (3 of 10); it stays there, burning
  its oil and lighting the place, and F takes it up (2). Stunned, it comes to stand beside him. What each has in his hands is shown by the model, never by text.
* **The guard's lamp** (`Lamp.lua`) burns for 90 s. G puts it out at once (1), and G held lights it with the flint in 2 s (3). Empty, it is filled in 3 s, standing
  still, F held (3), at one of three kegs with a lantern on them: kitchen, guardroom and entry, none within 8 m of a target **(t)**. In the last 15 s it
  dims and flickers. Only the guard sees how much is left, as a bar of oil; under half, signs show him the kegs **(t)**. Its light is the server's: it shows the thief, feeds
  his gauge and gives the guard away. The thief puts out a standing lamp with F held for 2 s, never one in a hand. The guard learns of it when he sees it.
* **The flash grenade** (thief; `Flash.lua`, all **(t)**): G throws it the way he looks, as many as he bought, or one a round without the shop (`flashes`). It bounces off what it
  meets and goes off after 1 s. Whoever is within 12 m of it with a clear line to it, no wall, shut door or furniture between, and has it within 60 degrees of
  where he looks sees only white for 2 s and has his picture back after 3, the thief himself too; turned away he has 0.6 s of glare. Sound goes on, and it is
  heard over much of the house (9.5). The server decides, and sends one who sees nothing neither the rival nor any change of a light, a door or a lamp. Nobody is told whether the other one
  is blind. The guard sees it coming when it is before him and can turn away.
* **The crossbow** (thief; `Bolt.lua`): right mouse holds it up, and then he walks at most and has no blackjack; left mouse shoots. Water bolts only, no weapon of his wounds.
  As many as he bought, or four a round without the shop, 2.5 s between two, 32 m/s and a slight fall as in the game for one; spent is spent. The water puts out flames within 0.6 m **(t)**: torches,
  hearths, candles. Not electric lamps, and not the chandelier: it is one light, and the guard could never light it again **(t)**. On the guard it is a wet splash and nothing
  else, but it puts his lamp out, in his hand or standing (`bolt_lamp`, a proposal behind one switch). Shot 3, splash 3.5, loading 1 **(t)**. The server decides the flight; the shooter sees his bolt at once.
* **The gauge** (thief): a coil in a glass bulb in a brass case, dim red in the half-dark, then orange, then yellow-white, and the light fills the
  glass and the whole inside of the case. It warms up in a twentieth of a second and cools in a tenth. Its scale is logarithmic, from the black to
  40 times it (one place in twenty has more). Out, he is drawn exactly black on any screen: a dark shape at most, against something lighter. It
  never says whether anybody looks. The number is the server's own (`Light:falls_on`), reckoned where his screen has him; the one thing it
  leaves out is the shadow of a guard he may not know of. Its 16 pictures are drawn in Blender by `Tools/HudGen/light_gauge.py`, all our own work.
* **Loot.** An ordered main target is worth 200, the third nothing; he carries one main target at a time and cannot put it down
  **(t)**. Small loot is always 400 together: 8 of 10, 6 of 20, 4 of 30, 2 of 40, on 20 places drawn from 34.
* **Stashes.** Two of the four are open, each for one use. F held for 3 s, standing, hands in everything he carries; let go or
  wounded **(t)**, he starts again. The guard sees the four places and is told nothing.
* **Leaving** (F at one of the two exits) banks what he carries, and 200 more when at least one ordered target is out or stashed. Dead
  or late he loses what he carries; what is stashed counts, without the 200.
* **The scores** of both rounds are shown when the match is over, not before. A tie goes to more ordered targets, then to the shorter
  time as the thief, else it is a draw. The next match begins after 20 s **(t)** in the roles then held **(t)**.
* **The screen** tells a player about himself only. A sign with the distance shows the thief the open stashes and the exits, the guard
  the four stashes, also through walls **(t)**.
* **Provisional, waiting for the owner's decision:** a blow is judged by where the other one was on the striker's screen when he
  pressed, at most 0.2 s back (`blow_rewind`). `--no-rewind` in every mode of `duel.py` (`--set blow_rewind=0` for the server)
  judges by where he is when the blow reaches the server. See "Blows and the delay".
* **Leaning** (Q / E held, for both): standing still on the ground, as in the game for one. The server knows the lean: his eyes are where his
  head is, and what he shows is seen there, lit there and struck there (at 0.7 of the head's way out **(t)**). His own blows still come
  from where he stands, so leaning never lengthens an arm.
* **Jumping** (Space, for both): 4.5 m/s up, about a metre, from the ground only; as in the game for one. Not while he stands after a hit,
  is without his senses, or has F held at something; slowed, he goes half as far. In the air F does nothing, a sword reaches him, and he bleeds
  only once down. A landing makes 1 of noise for every m/s he fell and never less than the step he would have made (the guard 1 more), so
  hopping is no quieter than running. Tables (0.8 m) can be jumped on; the covers are 2.2 m, higher than a jump from a table.
* **Doors** (F, for both; `Doors.lua`): six of the twelve doorways have one, every room keeps an open way in, all are shut when a round begins, and
  some are locked (below). The leaf is the main game's: it opens away from whoever opens it, in 0.6 s, and creaks (3) and falls shut (4) as there.
  Shut, it stops bodies, blows, eyes and light, and muffles sound. It pushes nobody: it waits while somebody stands in its way, so a door
  can be held shut, or open, with one's body **(t)**. For 0.3 s after one player worked it the other one's press does nothing **(t)**.
  F works a door when that is nearer than anything else F does there; F held on after it does nothing more.
* **Locks** (`Locks.lua`; numbers in `Rules.lua`, all **(t)**): three of the six doors are locked when a round begins, drawn for the match and the same in both
  rounds. The guard has the keys: F at a locked door turns the key for 0.5 s, standing, and opens it; R locks or unlocks a shut one in the same time,
  whichever it is, also with the lamp in his hand. The thief has one pick, which never breaks: F held for 4 s, standing, opens the lock and the door; let go of, or at a wound, it is begun again.
  The key is heard (3: 4 m in the open, less than half of that through the door), and so is each of five pins (3).
* **Who knows of a lock.** The guard knows which doors are locked when a round begins. The thief learns it by trying a door (2), and nobody is told what the other one did: a door that was
  picked stays unlocked till the guard locks it, and he finds that out when his key meets no bolt (a click, 2, in place of the key's sound). No alarm.
* **No lock can close the map.** Every room keeps an open way in, so with all six locked every target, stash and exit can be reached without a door; a test goes through all 64
  sets. Each target's room has one open way and one with a door, so a guard who locks that door knows which way the thief comes.
* The players walk through each other **(t)**.

## The house

The second map (`build_duel_house` in `Tools/BuildDemoProject.py`; the walls by PropGen's `duel_house` and `duel_house_stone`): thirteen rooms
round a courtyard open to the sky, 44 by 32 m, in a walled garden of 92 by 64 m with a greenhouse, a stable, hedges and clipped yews. The rules are those
above; the map brings its own numbers, which `World.new` reads from the scene:

* **Ways.** 18 doors and 6 open archways; half of the doors, nine, are locked at first (`locks` is a part of the map's doors). Five windows stand
  open (dining room, library, office, wardrobe, bedroom): both climb in with a jump. Into the vault leads a low duct for the thief alone, who must crouch and goes at half his speed
  (`Duct1`, `Move.in_duct`). Every room has two ways or more, each target's room three or more, one of them a hole no lock closes.
* **Sound.** The courtyard's gravel (1.5 more) and the vault's metal (2.5 more) are loud, the east gallery's boards creak (1.5 more), the west gallery has a carpet. Whoever stands within 5 m of the
  boiler hears nothing that reaches him at 2.5 or less (`Hum1`, `Rules.hum`).
* **Light.** 15 torches, 6 electric lamps, 3 fires, and the moon over the garden, which nobody puts out. Hedges, yews and the house throw long shadows.
  Of the ways between targets, stashes and exits 38% are black for who walks upright, 46% for who crouches; indoors 54%. The night sky gives the garden and the courtyard (no room indoors) a little light of its own,
  by which one finds his way and stays black.
* **Loot.** The candelabrum lies in the vault, the jewel box in the bedroom, the ledger in the office. Small loot has 60 places: 8 of 24 in the western half of the house are used, 8 of 24 in
  the eastern, 4 of 12 in the garden (`LootGroup1`..), 400 together as ever. The stashes are in the garden's corners, 15 s or more of running from any target.
* **The ways out.** A gate in the western half of the south wall and a wicket in the middle of the east one, behind a tall hedge; neither within 10 s of running from a stash, and nobody sees both from one place. By the windows too it is
  32 m to the gate and 72 to the wicket from the candelabrum, 36 and 38 from the jewel box, 57 and 36 from the ledger. Gravel leads to both, and is heard.
* **The guard's ways.** Corner to corner, from the greenhouse to the stable, is 14 s at a sprint (5.75 m/s), straight through the house. From a room in the middle of the order he is at a target in 5 s, from the
  farthest in 10 to 11, from the garden's corners in 8 to 18. A thief who is heard at a target is out of the room in 1 to 2.5 s, but 10 to 14 s of sprinting from a stash: the guard seldom finds him at the
  target and has time to meet him on his way. From no place in the garden are two targets seen.

**Bots on it, with the shop** (2027-01-02, 24 matches, 48 rounds in each row; the same seeds in the last two). Not one round ran out of time, every match was played to its end.

| | Killed | Got away | Length, mean | Score, mean | Blows the helmet turned |
|---|---|---|---|---|---|
| the guard buys nothing | 19 | 29 | 119 s | 510 | |
| two bells and a stronger lock | 16 | 32 | 117 s | 556 | |
| the same and the helmet | 14 | 34 | 116 s | 582 | 10 |
| either ready set by chance | 23 | 25 | 117 s | 430 | 10 |
| the same, 120 ms | 20 | 28 | 126 s | 463 | 8 |

* The helmet all but ends stunning (3 in 48 rounds instead of 17) and does not kill: its price stays 40. What the guard buys makes no difference these numbers can tell from chance.
* Those rounds were played before the bots could climb through windows and with the exits elsewhere: the gate at x 46 of the south wall, the wicket at x 30 of the north one. 132 of 148 thieves left by the gate, and the stash in the
  north-east was used 6 times of 182: a bot walked 98 m to it from the office where the window makes it 35.

**The ways out, moved** (the same night; 24 matches, 48 rounds each, the same seeds, the sets by chance, no delay):

| | Killed | Got away | By the gate | By the other | North-east stash |
|---|---|---|---|---|---|
| bots without windows, exits as they were | 23 | 25 | 21 | 4 | 0 of 33 |
| bots with windows, exits as they were | 10 | 38 | 32 | 6 | 9 of 43 |
| the wicket in the east wall | 8 | 39 | 34 | 5 | 12 of 44 |
| and the gate farther west, as it is now | 14 | 34 | 18 | 16 | 10 of 39 |

* The thief leaves by what is nearest to his last target, so moving the wicket alone did nothing: the gate was the nearest to the vault and the bedroom wherever the wicket stood. Now the bedroom is as near to either, and there the guard decides.
* In the third row one round ran out of time: a bot went to and fro between a window and a locked door, which it measured in two ways (`way` and `climb` in `Keys.lua` reckon alike now).
* **Most out of balance now: windows favour the thief.** With the same seeds he is killed in 14 rounds of 48, and was in 23 before the bots climbed. To be seen with people first.

These are checked by the tests "The house: ..." in `NetTests.cpp`; `Scene.DuelDrive.house` climbs in by a window, walks the house and takes the candelabrum through the duct.

## The server alone

`PenumbraServer` (`PenumbraServer/src/ServerMain.cpp`) runs a match as `PenumbraRuntime --server <port> --headless --no-render` does, with the same simulation and the same scripts, but asks for
no graphics card: the runtime opens one even when it draws nothing. `Tools/BuildServer.sh` builds it by itself (`PENUMBRA_SERVER_ONLY`): without GLFW, NVRHI, Vulkan, ImGui's code and the shader
compiler, so nothing but CMake, Ninja and a C++ compiler is needed. It listens on 127.0.0.1 unless told otherwise (`--bind`), and SIGTERM ends it in order.

    PenumbraServer --project DemoProject --scene Scenes/DuelHouse.pscene --server 7788 --set shop=1

* **Measured on the owner's Mac** (2027-01-02): a program of 9 MB, 320 MB of memory, 2 to 3% of one core while it waits, a start in 4 s. Of the project it reads 52 files, 49 MB: the scene, the scripts, the two
  characters, and textures, from which it knows how bright a wall is.
* **Linux**: built and run on x86_64 (Ubuntu 24.04, GCC 13.3, commit e398eb3 with two small corrections that are in since). Two bots' matches of two in the house with the shop ended without a problem, the bots being
  Linux clients too: own position off 0.0 cm in the median and at 95%, 28.8 cm at worst, 0.23% of the ticks disagree. At commit 05fb0a5 `duel.py rejoin`
  did there what it should: a wrong code refused, the thief's program killed and back after 7 s, the match played to its end, the code in no log; an open address without a code is refused. 270 MB of memory and about 4% of a core while it waits. **A Mac client (arm64) against a Linux server (x86_64) is still untried**: whether the two processors
  reckon a step to the same 1/4096 m, or the client is put right by a hair, often. The processor has to have AVX2, which Jolt is built for.
* `duel.py match --server-program <PenumbraServer>` plays the bots' matches on it; the test `Scene.DuelServer` does so in every build.

## On the internet

What the server has for it. It has run on one machine only, and nothing of it is installed anywhere.

* **The match's code.** The server and both players are started with the same one, 8 to 64 signs without spaces: `--code <text>`, `--code-file <file>` or the environment variable `PENUMBRA_MATCH_CODE` (others on a
  machine can read a command line, so for a server the file). Who gives another one reads "The match code is wrong"; after five wrong ones from an address it has to wait for a minute. The code is in no log, and a server
  that other machines can reach does not start without one. A good one is made by `openssl rand -hex 12`. **Until the line is encrypted whoever can listen on it can read the code**, so never one that is used for anything else.
* **Strangers' packets** (`Net/NetGate.h`, `NetLimits`; used by both programs' `--server`). Every datagram is looked at before ENet sees it. Who asks for a connection: twice a second from one address, 40 times from all
  together, 16 at once half-way in, for 3 s; he gets one answer for each question and never a longer one, so the server cannot be used to flood somebody whose address he puts on it (ENet by itself repeats its answer).
  Anything else has to come from a connected address. A connected peer: 240 datagrams and 48 kB a second, twice that at once; the rest is thrown away; over 600 messages a second the connection is closed, as after 20 that make no sense
  and after 5 s without a hello. At most 4 connections from an address. Strangers get one line of the log in ten seconds, with their number.
* **Not solved by it:** a flood that fills the machine's line, or so many made-up addresses that an honest player's question is lost among them, now and then or for as long as it lasts. Who plays already is not touched by the second.
* **A player whose connection is gone** (nothing heard for 5 s, or his program ended) has 45 s **(t)** to come back, all his absences of a match together. Meanwhile everything stands still for both, clock, oil, stun and all, and both are
  told why; when he is back there are 3 s to find oneself. His game tries by itself; a game started anew is let in too, in the role he had. Until the 5 s are over his character stands there and can be struck.
  If he does not come, the match ends and is the other one's, with the rounds played so far.
* **After a match** the next one begins by itself while both are there, else the server waits for two others. `--set matches=20` ends the program in order after so many (exit code 0), for a supervisor that starts it fresh;
  then `wait_time=0` too, or it gives up after 30 s without players.
* **The log** goes to the terminal and with `--log <file>` to a file, which becomes `<file>.1` at 5 MB (`--log-megabytes`): never more than twice that. `--playtest-out` grows without a limit: for tests only.
* **Started by systemd:** `docs/examples/penumbra-duel.service`, an example that `systemd-analyze` accepts and that has not been run.
* **Tests:** `Unit.Net` (the gate, answers no longer than questions, damaged datagrams in every state of a connection, nonsense from a player in every phase, code, coming back) and `Scene.DuelRejoin`.

### Encryption: a proposal, not built

| | What it is | For | Against |
|---|---|---|---|
| **DTLS 1.2 with Mbed TLS** (proposed) | TLS for datagrams, the code as its shared key (ECDHE-PSK) | a standard with its own protection against repeated datagrams and made-up addresses; no certificates; nothing for the players to install | one more library; a few dozen bytes more a datagram |
| WireGuard round it | a private network between the machines, the server listens on its address only | nothing to write; can be used at once | each player has to install it and be given a key |
| GameNetworkingSockets | Valve's network library, encrypted by itself | everything in one | takes ENet's place, so all of `Net/` anew; brings more libraries |
| libsodium | good building blocks | small | how they are put together would be our own protocol: no |

How: an end of DTLS in front of ENet on each side, a small relay in the program as `NetRelay` is now, so that neither ENet nor the scripts change; ENet's largest datagram goes down to about 1200 bytes. The code would no longer be sent but
prove both ends to each other. Somebody who pretends to be the server could then try codes at home, so it has to be a long random one, made by the server and not thought up. **Size: medium**: the library in the build on three systems,
the relay, tests (wrong code, lost and repeated datagrams, coming back from another address), and the measurements of delay again. Until then, for playing with a friend, WireGuard is the sound way.

## The mouse

* **As in the game for one** (the owner, 2026-12-28: two versions with a limited speed of turning felt wrong). `Client:look` reckons like
  `Player:update_look`: `input.mouse_delta`, 0.12 degrees a count, down to -70 and up to 45 degrees, every frame, the same for both
  roles. No limit, no easing, no settings of its own. A test gives both the same moves and compares every frame to the last digit.
* The client sends where he looks, and the server takes it as it comes: it is the player's own business. So the view is never
  corrected; the server's word on where he stands moves only the body. Movement and blows use the direction in whole numbers
  (65536 to a turn).
* Without his senses a player's view stays; put at a start he looks as the start says.
* **No jump** when the pointer is locked or let go, or the window comes back to the front: GLFW moves the pointer then, by up to hundreds
  of counts, so the first move after it is taken as a new place, not a way (`Input::ForgetMousePosition`; the game for one has it too).
* Bots turn at 180 degrees a second at most (`Bots/Keys.lua`, TURN). Nothing stops a person, or a modified client, from spinning
  faster; a rule against that would be a decision of its own.

## Shared code

What is meant to behave the same in both games is one script in `Scripts/Shared`, used by `Scripts/Player.lua` and by `Scripts/Pvp`. Rules, numbers
of the balance and the network stay apart.

* `ShoulderCamera.lua`: the camera behind the shoulder.
* `Lean.lua`: how far a head gets out round a corner; `Silhouette.lua`: the outline others see, lower when he crouches, aside when he leans.
* `Stance.lua`: going down and up, 0.4 s and 0.5 s **(t)**, with a soft start and end and turned back from where he is. One height for
  everything: the camera, the outline others see, the light on him, his body's blend (feet planted, `anim.play`'s `planted`) and, in the duel, his
  body on the server and in the prediction. So half way down he is half way down for an eye and a blade too.
* `Locomotion.lua`: which clip the legs play, in what rhythm and with how long a stride, feet planted, and how the trunk leans (the watch
  of the game for one walks by it too, `AI/Actor.lua`). A picture only: the server has no figure, and takes from it
  the length of a step alone (when it is heard). **What the body does is no part of the rules**: blows, what the other is told and how dark he is are reckoned
  from where he stands, his height (crouched or not) and Q / E, on an outline that stands upright. The trunk's lean into a start (at most 12 degrees: the head
  about 15 cm ahead), a stop or a turn (8 degrees: 10 cm) lasts a fraction of a second and is not in it.
* `Scripts/LightGem.lua` draws the light gauge of both, each in its own style; how much light means how much glow stays apart.
* `DoorLeaf.lua`: how a door's leaf swings. `Scripts/World/Door.lua` keeps the game for one's keys and household.
* `Lock.lua`: where on a door a lock is picked and the bar that stands there. `Scripts/World/Lockpick.lua` keeps the game for one's letters.

Whoever moves code there, or changes it, runs `python3 Tools/Playtest/same.py --against <commit>`: it plays recorded input in the game for one with
the scripts of that commit and with today's, and compares every frame to the last digit (the thief, the camera, doors, clips, sounds, the HUD).

### What the two games share, and what waits for the owner

Nothing of this is on `main` yet: the game for one gets it when this branch is merged. Whoever adds something new to either game adds a line here, and says in the
report: goes to single player: yes, no, or to be decided.

| What | Where | In the game for one |
|---|---|---|
| Camera, leaning, outline | `Shared/ShoulderCamera.lua`, `Lean.lua`, `Silhouette.lua` | shared |
| Going into a crouch and up over 0.4 s and 0.5 s, feet planted | `Shared/Stance.lua`, `Locomotion.lua`, `Animation/Stride.h` | shared (it took 0.2 s: guards see his outline shrink as much later) |
| Which clip the legs play; the new motion (rhythm, planted feet, the trunk's lean) | `Shared/Locomotion.lua`, `Animation/Stride.h` | shared |
| How a door's leaf swings; how loud a landing and a step are; the sounds' files | `Shared/DoorLeaf.lua`, `AI/Noises.lua` | shared |
| Footsteps heard when the foot falls | `Pvp/Steps.lua`, `Locomotion:heard` | **to be decided** (changes how often guards hear) |
| The light gauge as a glowing bulb | `LightGem.lua`, style `BRIGHT` | **to be decided** (it draws `PLAIN`) |
| Light through the doorways, straight and off the walls | `BounceLight.cpp`, `Room.Open` | duel only (off; inside one room it has its own) |
| The soft dark, characters black in it | `Environment.BlackFloor`, `Mesh.Blackness`, `Pvp/Light.lua` | duel only (off) |
| Haze, furniture, props of the nine rooms | `DUEL_*` in `Tools/BuildDemoProject.py`, PropGen's `duel` | duel only (its maps have their own) |
| The house and its garden | `build_duel_house`, PropGen's `duel_house`, `duel_house_stone` | duel only |
| A machine's hum that drowns soft steps, a duct only the thief fits into | `Pvp/Server.lua`, `Pvp/Move.lua` | **to be decided** (its guards hear through everything alike) |
| Putting out and lighting fires and candles by hand | `Pvp/Light.lua` | duel only |
| Where a shot is aimed from, `ShoulderCamera.aim` | `Shared/ShoulderCamera.lua` | shared (the camera used it already) |
| The guard's lamp that burns oil and takes a hand; kegs of oil | `Pvp/Hands.lua`, `Pvp/Lamp.lua` | **to be decided** (its guards' lanterns never run out) |
| The thief's four water bolts and a walk while aiming | `Pvp/Hands.lua`, `Pvp/Bolt.lua` | duel only (it has its own crossbow and shop) |
| A shop before each round, 100 coins | `Pvp/Shop.lua` | duel only (it has its own, between missions, with its own things) |
| Bells on doors, stronger locks, a guard's helmet, the thief's bandage and thrown water bomb | `Pvp/Server.lua`, `Shop.lua` | **to be decided**, one by one |
| The flash grenade | `Pvp/Flash.lua`, `Hands.lua` | **to be decided** (it has none; its guards would need to be blinded by it) |
| Where a door's lock is picked, the bar that stands there, six pins | `Shared/Lock.lua` | shared |
| Picking by holding F for four seconds | `Pvp/Locks.lua` | duel only (it has six letters to press; **to be decided** whether the duel gets them) |
| A guard who locks doors, a door tried before it is known to be locked, a picked lock as a trace | `Pvp/Locks.lua` | **to be decided** (its prompt says at once that a door is locked, its guards lock none) |
| A match's code, limits for strangers, coming back into a match, `NetSession::Reconnect` | `Net/`, `Pvp/Server.lua` | duel only |
| A log file with a limit, `Log::Init` | `Core/Log.cpp` | shared code, off unless asked for |
| Hearing over the network, the guard's louder boots, doors over the network, rules, bots | `Pvp/` | duel only |

## How it works

* **The server decides** (`Scripts/Pvp/Server.lua`). It is the same runtime without a window, 60 ticks a second by the clock.
  Clients send keys and view angles, never positions. Each tick moves each player by exactly one input, so sending more or
  faster gains nothing. An input that is not there in time is replaced by
  the last one for a quarter of a second, then the player stands. What was pressed in an input that came too late, or was
  passed over after a stall, goes with the next one: a stutter costs steps, never a click. Snapshots go out 30 times a
  second.
* **One step, two places** (`Scripts/Pvp/Move.lua`, `character.simulate`, `PhysicsWorld::SimulateCharacter`). A tick of
  movement is computed from a state and an input alone, so the same code gives the same result on the server, on the client,
  and when it is played again.
* **Prediction** (`Scripts/Pvp/Client.lua`). A client moves its own character at once. When a snapshot shows the server got
  somewhere else, the client takes the server's state, plays the inputs sent since over it, and eases the picture there.
  Places are kept on a grid of 1/4096 m (`Move.lua`): a millionth of a metre between the two ends became centimetres at a wall's corner.
* **Hands** are predicted and replayed like the movement (`Hands.step`, from a state and an input alone): a lamp set down or a bolt shot is on his own screen in
  that frame. Oil and flames are the server's. The thief is told of the lamp only when he could see it or what it lights, and never how much oil is in it; the guard is never told of the bolts left.
  A bolt in the air is sent to the guard when he could see it. His own shot and splash the thief hears from his own client.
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
  Every packet repeats the last ten inputs, so a lost one rarely matters. A frame longer than 0.1 s is played as 0.1 s
  (`Application::Run`) while the server goes on: the client passes over the rest at once, instead of being late until it is told.
  Another program that keeps the graphics card busy makes such frames (measured on the owner's Mac on 2026-12-28 while pictures
  were being generated: 120 a minute, the game waiting for the card).
* **Doors.** The server owns them (`Server:step_doors`, before the two move in a tick). How they stand is a byte for each door in whole ticks of
  swing, so the client opens his door in the tick he presses F and plays it over again like his own steps. A player is told that a door moved
  when he could see the doorway or the leaf, a few steps ahead (`Sight:notices_door`, whatever the light), when he worked it, or within 3 m, where he
  may walk into it; until then it stands for him as he last knew it. What he hears of it is a sound like any other.
* **Locks.** The server has the true ones; a snapshot has those its player knows of, a bit each, and the thief's is the same to the byte whatever is locked (a test compares
  them). The guard's key is predicted like his hands, by what he knows. The thief's shut door is not: his client waits for the server's word (one round trip, and up to two ticks), for were the leaf
  to swing and fall back it would show him what is behind a locked one. He stands from the moment the picking begins on his own screen.
* **A player whose count of inputs ran far ahead** after a stall is taken up again where he is, instead of standing for good.
* **The connection** (`Penumbra/Net`): ENet over UDP. `NetRelay` is the bad line: a relay on this machine that delays and drops
  whole datagrams, below ENet, so everything suffers as on a real line.
* **Messages** (`Scripts/Pvp/Protocol.lua`) are checked for size and content before use; a connection that keeps sending
  nonsense is closed.

## Light, and who sees whom

* **The view is the character's**, as in the game for one: the same fog of war (docs/FogOfWar.md) with its default settings, on each client for his
  own character only. What walls, furniture and pillars hide from his eyes is grey, and the rival is not drawn there; crouching lowers the eye.
  It only darkens, so black stays black. The server does not reckon with it: it sends the rival all round, so that turning shows him at once,
  and a test holds that whoever the view shows in the light is sent.
* **Doors and light.** How the light off the walls changes with each door open is traced at the start, before a word goes over the network (about 0.15 s a door), and blended in as the leaf
  swings, on both ends. Light that needs two doors open one behind the other comes only straight, not off the walls.
* **What changed shows when he sees it**: a thing gone or lying about, blood, a light put out, lit or smashed stays as he last saw it till his
  character's eye falls on it, though the message came before.
* **The rooms** wear the manor's and the tavern's walls, floors, beams, doors and furniture (PropGen's `duel` and `duel_stone`). What is drawn collides
  with nothing: plain boxes do. What stands along the walls (`DUEL_ALONG` in `Tools/BuildDemoProject.py`: a hearth, bookcases, a wardrobe, casks,
  benches) and in the middle (`DUEL_ISLANDS`: a feast table, display cases, a fountain, a still, pews) has a box of its own; the generator refuses a piece that stands in a doorway, before a target, a stash, an exit, a switch or a
  lamp, or leaves less than 0.95 m between it and a table or a cover. Chairs and stools (`DUEL_CHAIRS`) stop a player too; what lies on the laid
  table does not, and looks like none of the loot.
* **Every room is its own**: from 2.8 m high (cellar) to 4.2 m (chapel; `HEIGHTS` in PropGen's `duel`), with its own walls and beams and one thing
  to know it by: the globe, the laid table under the chandelier, the display cases, the kitchen's hearth, the fountain, the swords on the wall, the
  still, the fireplace by the entry, the sarcophagus.
* **The moon** comes in at seven of the eleven windows (`DUEL_MOON`), a cold spot light with a shadow map, as over the manor's floors. It is
  light like any other to the gauge, the blackness, the bots and the server, and nobody can put it out: with every flame and bulb out, 94% of the
  floor is black. The library's is the weakest, since it stands by a target. Every pane shows the night sky, so whoever passes one stands out
  before it, and the server sends him then (`Sight:before_a_light`), if the pane itself can be seen from there.
* **Light comes off the walls.** The nine rooms are `Room`s with `Bounce` 0.6 and `Open` (docs/Rendering.md, "Open rooms"): a lamp
  lights the next room through the doorway, straight and bounced, and takes all of it along when it goes out. The server reckons with the same
  light the clients draw.
* **A character in the dark is black.** Where even the brightest thing on him (his eyes and skin), with a flame at its highest, would be
  darker than 0.06 in the picture (`UNSEEN` in `Light.lua`), all his meshes are drawn as exact 0 (`Mesh.Blackness`), fading in up to twice
  that light; the gauge and who sees whom use the same number. The rooms keep the dim light they have in the game for one:
  `Environment.BlackFloor` is 0.004 here, which only makes unlit places exactly 0. The owner keeps it so (2026-12-31). Until 2026-12-30 it was 0.05 for the whole picture: that hid
  a thief from a brightened monitor altogether, but cut the rooms into hard black patches. The price: with the monitor turned up, a black
  shape can be made out against a dim wall. The server takes that into account (the contrast below), the gauge does not.
* **The lights** have one true state, on the server. A player's client is told of a change once his character could see the light or floor
  it falls on, up to 2.5 m before, so where both can see a light they see the same; a torch put out at the other end of the map
  is not in the messages, since it would say where the thief has been.
* **The rival** is in a snapshot only when the character could see him (`Sight.lua`): a free line from the eyes, or half a metre to
  either side, or where he will be in 0.25 s, to any part of the other one. The thief must also stand out: lit, or dark before
  something lit (the engine's contrast model, docs/Perception.md, with a threshold of 0.04 where its guards need 0.1). Within 4 m a free
  line is enough, within 2 m nothing is asked. He stays in the messages 0.3 s after he was last to be seen. Where in doubt, he is sent.
* **Blood** is told of when it lies in light, in view and within 25 m. **Sounds**: below.
* **Blows** do not depend on any of this: the server keeps both players' places itself.

**How bright it all is** is one number: `exposure` in `Rules.lua`, 0.8 since 2026-12-31 (1.4 before; the owner wanted it somewhat darker, towards the
game for one, and tunes it for balance once people play online). It is the camera's exposure on both ends, and the picture, the blackness, the gauge,
the server and the bots all go by it. The table (`python3` measurements over 21 ways and the whole floor):

| `exposure` | the shortest ways in the black | floor in the black | black or half-dark ways |
|---|---|---|---|
| 1.4 | 24% | 20% | 45% |
| **0.8** | **32%** (5 to 79% each) | **32%** | **56%** |
| 0.65 | 38% | 39% | 63% |

(1.4 and 0.65 measured without the last six lights of the list.) On the darkest sensible ways (a lit metre counting as four) he is in the light for 371 m of 1001 m,
all 21 together; it was 629 of 983. Around each target 18 to 20 of 22 places are black.

**Haze**: a thin fog everywhere, a little more of it in the moon's shafts and before the hearths (`DUEL_HAZE`, `DUEL_SHAFTS`, `DUEL_SMOKE` in
`Tools/BuildDemoProject.py`). It has no light of its own, so black stays black; it only shows where a lamp lights it. The server's contrast
model looks through the same fog (docs/Fog.md). Checked in pictures on 2026-12-31: 40 pairs of places with a free line where the guard is not
sent the thief; drawn anyway, he does not stand out in any of them beyond a faint shape at the threshold in one.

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

## What is heard

The server decides what each player hears (`Server:sound`), by the hearing the game's guards have (`ai.hear`, docs/Perception.md), the
same for both. A sound of loudness 0 to 10 loses 2 levels each time the way doubles; a wall takes 4 more, a closed wooden door 2.5, a corner 1, whichever way in is the louder. A player is sent **which sound, how loud it reaches him, how muffled, and the direction it
comes from**: where nothing is between, its own; otherwise that of the last opening on the way to him, also when more of it comes
through the wall. He is never sent where it was made, nor sounds that do not reach him. The level does say about how far it is, as it does to an ear.

* **Footsteps** (`Steps.lua`) by floor and gait, loudness as in the game for one (`Scripts/AI/Noises.lua`: crouching 1, walking 3, running 5,
  sprinting 6; carpet -2, moss -3, grass -1, wood +0.5, metal +2.5), the guard's 1 louder **(t)**. Crouching on a carpet, a thief makes no
  sound. The map has eight patches of such floors **(t)**. **A step is heard when the foot is seen to fall**:
  the server reckons with the same length of steps as the picture (`Locomotion.cycle`; about 0.65 m crouched, 0.74 walking, 1.17 running, 1.7 sprinting for the
  thief; 0.7 / 0.8 / 1.05 / 1.4 m before 2027-01-01) from the same foot, loudness and reach as before. What is left of a difference (a turn, a lost packet) the
  figure makes good over its next steps by stepping a little quicker and shorter, or slower and longer (`Locomotion:heard`). The rival's steps are played when
  the picture has come to them, 0.1 s behind, seen or not. Whoever stops after every half step is heard as often for his way as one who walks on.
* Taking a thing 1, a stash 3 **(t)**; hit 8, miss 5, stun 5, blow from the front 7; lights: "The rules".
* **One's own steps** hide 0.3 of their loudness from everything else for 0.4 s **(t)**: who listens stands still. They are played by his own
  client at once and never sent.
* A stunned guard hears nothing.
* The client (`Stage.lua`) plays a sound a metre from the ears in the direction it was told, 2.2 levels to half the volume **(t)**, and
  muffled ones without their high tones (`audio.play_at`'s `low_pass`). No echo of rooms yet.

Sounds the game does not have, played with others meanwhile: a cry of pain (a mumble), the swing of a blade (a bow), flint (a click), breaking
glass (a vial), a lamp's switch (a click). The rest is generated by `Tools/BuildDemoProject.py` or from `Audio/Generated` (`Tools/AudioGen`).

## The bots

`Scripts/Pvp/Bots/Player.lua` plays whole matches: `Patrol.lua` as the guard, `Burglar.lua` as the thief. They press keys on a
virtual keyboard, so speeds and the network bind them as they bind a person (`--bot <module>`), and they get the same
snapshots.

* The guard walks between the targets, stashes and exits, chases what he sees (50 degrees either side, walls in the way, all round
  within 2.5 m), strikes, and looks where he saw the thief last. *More than a person:* he judges distances exactly, overlooks
  nothing in view and knows the shortest way. He runs to what he hears (as far off as he can guess from side and loudness), to blood
  he has found, and lights dark torches within 9 m. *Less:* he does not reason: not from an empty place, nor where a trail of sounds leads.
* The thief fetches the ordered targets, stashes one, leaves with the other, takes small loot near his way, runs from the guard
  and strikes when he comes upon his back. *More than a person:* he sees all round (not through walls), knows exactly which way the
  guard faces and who reaches a place first, and knows from the start where all the loot lies. He walks softly after a sound, crouches in
  the dark when steps are close, and puts out a torch beside what he is after. *Less:* he smashes no lamps, uses no switches, and chooses
  no route for its shade or floor. He makes for the nearest exit, but one with the guard near it, as far as he has seen or heard that one in the last half minute, counts as up to 30 m farther (`Burglar.exit`).
* With the lamp: he carries it lit, sets it down 3.2 m from the thief, fetches it when nothing calls him elsewhere, lights it when it is out and fills it under 30%.
  With the crossbow: the thief shoots the flame beside what he is after when he has a line of 2.5 to 11 m, and from the dark the guard's lamp, at most every 7 s; a standing lamp near his way he puts out by hand.
* With the locks: the guard unlocks what is in his way and locks it again behind him, and leaves the others as they are. The thief picks a lock on his way, unless he knows another
  that is at most 15 m longer or somebody is after him: then he goes round.
* In the shop each takes one of the two ready sets by chance, or always the same (`bot_guard_buys=1`, `bot_thief_buys=2`; `bot_guard_buys=3`: the second set without its helmet). The guard hangs his bells on the shut doors he comes by and keeps the stronger lock
  for one near a target; the thief bandages himself when he has heard nothing for a second. A torch beside what he is after he puts out with a bolt, or, when none is ready, with a water bomb from 2 to 6 m.
* Three tactics that would spoil the game were they too good can be tried (`--set`): `bot_guard=camp`, a guard who stays by one target, `bot_guard=lock`, a guard who locks every door he passes, and `bot_thief=snuff`, a thief who
  first puts out every flame he can get at.
* Both open the doors in their way, go round open leaves, and shut a door behind them when nobody is in sight (the thief also as he flees). The guard
  looks behind a door that stands otherwise than he knew. Both climb through an open window where that shortens the way by more than 4 m (`Casement1`.. in the scene, `Keys.through`); else they do not jump, and they never lean.
  The thief's bot does not know the duct.
* Neither uses a rival who is only sent: near by he must be lit (`Keys.shows`), as on a person's screen.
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

* A door moves on the screen now, the rival is shown 0.1 s back: walking through right behind a leaf he can seem to touch it.
* The rival is sent whichever way the character looks, since a mouse turns the view faster than the network answers: a modified client
  could show somebody behind its player's back, and a thief in the dark within 4 m. Both are told where the small loot lies.
* Nothing yet tries a round that runs its full eight minutes between bots: theirs end sooner. The end by time is tested with the clock nearly run out.
* The bounced light is traced once, at the start, against what stands still: the two players do not stop or colour it, and it is coarse (a probe
  a metre), so its edges are soft blots rather than shapes.
* `PenumbraRuntime --server` opens a graphics device at the start though it draws nothing; `PenumbraServer` does not.
