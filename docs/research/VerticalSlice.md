# The vertical slice

Status: **approved by the owner on 2026-12-22** ("akceptuje plan"). The first mission (`MissionOne.md`) made shorter, so
that a player can go through one stretch of the finished game from the menu to the summary: every place on the way with
its final look, the mechanics it needs, its sound. The full mission (the city, the church, the vineyard, the manor's
other rooms) follows it.

**Tavern -> street -> catacombs -> the mayor's manor -> away in the leftovers cart.**

## Packages, one PR each, in this order

| # | Package | Size | State |
|---|---|---|---|
| 1 | The finished tavern and street in the mission, the shorter route | M | done |
| 2 | The leftovers cart: hiding in it, the bell, a guard who hauls it out, the ending; keys | M | next |
| 3 | Checkpoints | S-M | |
| 4 | The catacombs' final look | M | |
| 5 | The manor's kitchen, dining hall, hall and yard | M | |
| 6 | The library and the story's end | S-M | |
| 7 | Sound, and music that follows the danger (the owner judges it) | S-M | |
| 8 | Polish: playtester series, the frame budget on Windows, the menu, the debugging HUD hidden | S-M | |

* **Story**: the last entry in the mayor's ledger is the thief's own client (package 6).
* **Weapons**: no new ones; the crossbow's five bolts, the blackjack and the lockpicks are enough for the slice.
* **Models**: a proof of concept of Kimodo with package 2, of voices after package 6 (`AITools.md`). Each download is
  asked for separately.
* **Set aside until after the slice**: occlusion culling and reflections in puddles (roadmap 17e), level layouts proposed
  by a script (M: it varies patrols, lamps and loot, the bot plays each; needs a generator of scene variants and the
  playtester's maps from above; some routes kept out of the search to check the result; the owner decides).

## Package 1: three scenes, one mission

The mission is `Scripts/Missions/Leftovers.lua`, the first in the menu. Its places are scenes of their own, because each
has its own environment (light, fog, grading) and frame budget:

| Scene | What it is | Leads on by |
|---|---|---|
| `Tavern.pscene` | the finished tavern; the start | its door |
| `Street.pscene` | the finished street, neutral ground | the sexton's door at the north end: an iron cross, a red votive lamp and candles mark it, his notice beside it hints at the tunnel |
| `MayorsManor.pscene` | the blockout's catacombs and manor in grey boxes; the tunnel comes up in the garden, 12 m from the garden door | the tunnel, until the cart (package 2) |

The tavern and the street stay places of their own too: without the mission chosen in the menu they have no objectives,
and the sexton's door is shut. How the mission travels between scenes: `docs/Missions.md`, "A mission over several
scenes". A caught thief starts again at the start of the scene he is in, with what he had when he came there.

The blockout (`Mission1.pscene`) stays as it was, for the full mission, its tests and the stress test; it is no longer in
the menu.

Playtest (`Playtest/MayorsManor/BackStairs`, 20 seeds, M1 Pro, release): 20/20 through unseen, 4:15 from the crypt's door
back into the tunnel (the blockout's whole route: 9:27). The closest call: the maid registers the thief (B 1.8, no
reaction) while he takes the ledger. The bot does not play the tavern and the street: nobody there is against him; the
drive `Drives/Slice.jsonl` goes from the menu through both down to the crypt and looks at the garden.
