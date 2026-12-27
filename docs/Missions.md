# Missions

A mission is a level (or several) plus a small Lua table that says what the thief must do there. The demo's menu offers
two: the vertical slice, `Scripts/Missions/Leftovers.lua`, over the tavern, the street and the mayor's manor
(`docs/research/VerticalSlice.md`), and `Scripts/Missions/Manor.lua` on `Scenes/Stealth.pscene`. The first mission's
blockout, `Scripts/Missions/Mission1.lua` on `Scenes/Mission1.pscene` (the whole route in grey boxes:
`docs/research/MissionOneBlockout.md`), is started by its scene. Everything is gameplay script; the engine only keeps values across scene
loads (`game.get` / `game.set`).

## Flow

1. **Menu** (`Scenes/Menu.pscene`, `Scripts/Menu.lua`, the project's start scene): the choice of mission
   (left/right, from its `missions` list), its briefing, the choice of difficulty (1/2/3 or up/down) and the
   objectives it brings. Enter stores the difficulty and the mission with `game.set` (the menu opens on the last
   one again) and loads the mission's scene.
2. **Mission** (`Scripts/MissionControl.lua` on an entity of the level): starts the mission at
   `game.get("difficulty", "Normal")`, shows the loot (top right) and the objectives (for a few seconds
   at the start, then on Tab), and counts what happens: knockouts, kills (finishing off someone knocked
   out turns the knockout into a kill), alarms raised and bodies found.
3. **The way out** (`Scripts/Goal.lua`): reaching it completes the mission once every other objective
   is done; otherwise the thief is told what is missing, unless its `remind` property is off (an exit on the
   way in, like the first mission's tunnel, which he walks through before he has done anything).
   The manor has a second one, the leftovers cart (`Scripts/World/Cart.lua`): the thief hides in it, a guard called by a
   bell pushes it out, and `Mission.try_escape` ends the mission at the gate.
   A mission with an `ending` (`picture`, `text`; with `known`, an item, also `known_text` for a thief who has it) shows
   it first: the picture over the whole window and how the story ends; Enter turns to the summary. The slice's: the last
   entry in the mayor's ledger is the thief's own client, told otherwise to one who read it at the desk (`LedgerRead`).
4. **Summary**: time, loot (and how many of the level's pieces), pickpockets, knockouts, kills, alarms,
   bodies found and the objectives. Enter goes back to the menu after a success, or tries again after a
   failure. A caught thief starts over with the same difficulty (it lives in the game values).

## A mission over several scenes

`Scripts/World/Passage.lua` (a door into another scene) carries the mission in progress: `Mission.carry(scene)` keeps
the loot, the items, the counts and the time in the game values `carried_*`, and the next scene's `MissionControl` takes
them up (`Mission.resume`). Each scene has its own `Mission` entity naming the same mission. What was taken from a scene
is there again if the thief comes back to it, so put loot only behind a passage that leads one way.

* A passage with `mission_only` is a shut door unless a mission runs.
* `MissionControl`'s `when_chosen`: the mission runs in this scene only when the menu chose it (`game.get("mission")`), so
  the place can also be visited without one. To start in the middle: `PenumbraRuntime --scene Scenes/Street.pscene --set
  mission=Scripts/Missions/Leftovers`.
* A failed or caught thief starts again at the start of the scene he is in, with what he had when he came there, or from
  his last checkpoint in it (below). The menu forgets what was carried (`Mission.forget`).

## Things to read

`Scripts/World/Readable.lua` on an entity: F holds it up, the thief stands, the world goes on. `text` has `|` between
paragraphs and `||` between pages, turned with A and D (or the arrows); `spread` shows an open book, two pages at a time.
With `item` it is also a thing to steal: F takes it from his hands, Esc leaves it. `known` names an item the mission gets
once the last page was before his eyes. The mayor's ledger and his client's letter in the library use all of it; the
playtester glances at an open book and takes it.

## Checkpoints

A scene may keep the thief's progress in it (`Scripts/Mission/Checkpoint.lua`): caught, he starts again from the last
checkpoint he reached there instead of from the scene's start.

* **Where**: `Scripts/World/Checkpoint.lua` on an entity: a box as large as its scale, or with `item` the moment the thief
  has that item. Each counts once. The scene's `MissionControl` names its own path in `scene`. The manor has three: the
  garden, inside the house (by any door) and the ledger; before them it is the crypt, where the scene starts.
* **When**: as soon as every guard and servant is calm and the thief stands free (not hidden, reading or picking a lock).
  Until then it waits, so nobody comes back into a chase. The HUD says which one was taken.
* **What**: the thief's place, bolt and stance; the loot, items, counts and time; everything gone from the scene; lights
  put out or lit; doors and locks; the cart; every guard and servant: the calm go on with their rounds from where they
  were, the fallen lie where they lay (a body on the thief's shoulders lies behind him), and a body someone has found is
  no news to him again (`ai.knows`, `ai.remember`). Bolts, moss and gas shot meanwhile and loose things pushed about are not kept.
* **A script's own state**: `checkpoint_save()` returns a table (booleans, numbers, strings, `vec3`, tables of them),
  `checkpoint_load(data)` gets it in the freshly loaded scene. A new kind of object that changes during play needs both.
* **After a failure** the summary offers Enter (the last checkpoint, else the scene's start) and, when there is more to go back
  over, R (the whole mission from its first scene). A guard who catches the thief fails the mission; where no mission runs,
  his `catch_scene` loads as before.
* The snapshot is a string in the game values (`checkpoint`, `checkpoint_label`, `checkpoint_scene`): it ends with the
  session, with a passage into another scene and with the menu. Saving to disk and anywhere is for later.

Checked by the `Checkpoints:` tests (`MissionOneTests.cpp`) and `Drives/Checkpoints.jsonl`.

## Definition

```lua
return {
    name = "The Ashcombe Manor",
    scene = "Scenes/Stealth.pscene",        -- loaded by the menu, reloaded to try again
    briefing = { "line", "line" },
    objectives = {
        { loot = { Normal = 300, Hard = 500, Expert = 700 } },              -- "Steal loot worth at least N"
        { item = "CellarKey", text = "...", difficulty = { "Hard", "Expert" } }, -- take a particular item
        { no_kill = { "Cook", "Servant" }, text = "...", difficulty = { "Hard" } }, -- by entity name
        { no_kill = "all", text = "Do not kill anyone", difficulty = { "Expert" } },
        { escape = true, text = "Escape through the gate" },
    },
}
```

Objectives without `difficulty` apply to all. Killing someone a `no_kill` objective protects fails the
mission at once.

## Loot

`Scripts/Loot.lua` on anything worth stealing, with `label`, `value`, `item` (an id for item
objectives) and `pickpocket`:

* On a table or a shelf it needs a collider: F (use) takes it when it is under the crosshair.
* On a belt (`pickpocket = true`, a child of the NPC, no collider) F takes it from **behind** an NPC who is
  calm (Unaware or merely Suspicious), or from anyone lying down. A guard who is investigating,
  searching or alarmed feels the hand: a Seen stimulus of strength 9.5 ("Theft") at the thief.

Scripts reach the mission through `require("Scripts/Mission/Mission")`: `Mission.current` (state,
loot, items, stats, objectives), `Mission.take(value, item, how)`, `Mission.try_escape()`,
`Mission.fail(reason)`, `Mission.over()`, `Mission.summary(mission)`, `Mission.has(item)` (a key taken
opens its own door: `Scripts/World/Door.lua`, property `key`).
