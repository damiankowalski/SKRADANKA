# Package 7: sound

Status: **approved by the owner without the music** (2026-12-31: "no music for now; music that changes with the guards'
state I do not like"). Step 7 of "The crypt's look everywhere" in the
Roadmap. Two PRs, M then S-M.

## What is heard today (checked in the scenes and scripts, 2026-12-31)

| Place | Now | Missing |
|---|---|---|
| The street | nothing playing of its own, only the thief and lines spoken | night wind, water dripping after the rain, the tavern heard through its door |
| The tavern | music (8 tracks), the guests' murmur, the hearth | the change of track cut in without a fade |
| The catacombs | one 4 s synthetic wind through the whole manor scene, underground too | a low draught, drops of water, candles close by |
| The garden and the yard | the same wind | real wind, leaves |
| The manor's rooms | the same wind | quiet rooms, the hall's fireplace, the kitchen's hearth, wind behind the windows |

* **Guards and servants walk in silence.** `Noises.footstep` is called by the player's script only. In a game about
  hiding, the one sound that tells where a guard is does not exist: the largest gap found.
* **Walls do not muffle what the player hears.** The guards' hearing knows walls and ways round them
  (`docs/Perception.md`); the player's ears get distance only.
* **Speech is a synthetic hum** ("Mumble", "Alert") under the subtitle.
* **Synthetic placeholders** still heard in the mission: a body or a blackjack (Thud), metal (Clang), the bell, coins,
  a click for the flint, the picks and the light switches, being caught (Alarm), the end (Win), paper (a soft step).
* **Unused and accepted by the owner**: 4 winds, 4 rains and 4 more hearths from AudioGen.
* **Nine crossbow sounds may not ship** (ElevenLabs, Free plan: non-commercial). Their terms (ElevenCreative Terms,
  2026-12-18, Exhibit 4) also forbid offering the clips as isolated files, on any plan as far as they say. This
  repository is public, so a paid plan would not settle it.
* **Size**: the tracked sounds take 240 MB, nearly all of it long loops in WAV.

## What the engine lacks

| Lack | Why it matters | Size |
|---|---|---|
| Fades, and a volume that can change while a sound plays | places cannot blend | S |
| Groups (effects, ambience, music, speech) with a volume each | the player's settings | S |
| Loading off the frame | a one-minute track stops the game for about 45 ms (measured, M1 Pro), three frames | S |
| Muffling through walls | a guard next door sounds as if in the room | S-M |
| Echo by place (crypt against library) | nice, not needed now | M, not in this package |

## PR 1: the world is heard (M), the engine and what is already accepted

* Fades, groups, loading off the frame, muffling (quieter and duller behind walls, by the way the guards' hearing goes).
* **Steps of guards and servants**, by the floor, from the accepted clips; walking and running differ.
* Ambience for each place, blended at the doors: the accepted winds, the hall's and the kitchen's hearths.
* Volumes for music, effects and ambience in the menu, remembered.
* Long loops stay in WAV: rewriting them as FLAC would halve them and add the halves to the repository's history. New
  ones may be FLAC (the engine reads it).

### As built (PR 1, 2026-12-31)

* **Walls**: the player's ears use the guards' path (`PerceptionSystem::ListenerSoundLoss`): straight, through doors, or
  round by the navmesh. A wall takes three quarters of the volume and everything above some 500 Hz; round an open corner
  a little of both. Characters are never in the way, nor is what the sound is made on.
* **Steps** of guards, servants and the street's watchman, by the distance they cover (0.75 m walking, 1.15 m running)
  and the floor. They tell the guards nothing and never touch the scene's random numbers.
* **Places** (`Scripts/World/Ambience.lua`, `slice_sounds`): the wind in the garden and the yard 0.3, indoors 0.05; a low
  draught in the catacombs; the fireplace and the kitchen's hearth, heard next door through the wall; in the street the
  wind and the tavern's murmur behind its front.
* **Volumes**: [S] on the title screen, kept in the user's settings; headless runs neither read nor write them.
* **Loading**: files above 1 MB are read as they play (the start of a one-minute track: 4 ms, 45 before); short ones are
  decoded once a scene.
* **The playtester**, 20 seeds a route on both manor routes: 20/20 and 0 detected, the same times and margins as before.

## PR 2: new effects (S-M), each after the owner's ear

* The nine crossbow sounds, the flint, and the placeholders above; drops of water, leaves, a candle.
* Made with Stable Audio 3 Medium (installed). It did the crossbow badly before (the owner, 2026-12-02); what fails
  again comes from recordings in the public domain (CC0), found one by one, each with its source and licence in its
  provenance file, downloaded only with the owner's word.
* The nine old files leave the game and the repository's current state. They stay in its history.
* A trial of short wordless voices (a "hm?", a startled breath) for the hum. If they are poor, the hum stays until
  voices (AudioGen C), which are not in this package.

## Music: not now

Proposed was music that follows the danger (silent when calm, rising when a guard searches). **The owner turned it down**
(2026-12-31): do not propose it again. The tavern keeps the music it has, as it is.

## What does not change

* No loudness the guards hear changes. Guards' steps and ambience are silent to them. So the playtester's 20 seeds
  on both routes must come out the same, and that is the test.
* The frame limits stay. Sound's own time is measured (`systems_ms`).

## How it is checked

Tests for fades, groups, muffling and steps; a drive through every place that checks what plays there; the playtester
before and after; the owner listens to the clips in the listening room and then in the game. The agent cannot hear, so
the balance of volumes is the owner's to judge.

## Decided by the owner (2026-12-31)

1. **The player hears the steps of guards**: yes. It makes the game easier to read, so it is a change of rules.
2. **Music**: none for now (above).
3. **The crossbow**: own clips first, CC0 recordings where they fail; no paid plan.
4. **Voices**: only the wordless trial now, words later as a package of its own.
