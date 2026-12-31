# Flint and steel, and guards who notice a glow

Status: **approved by the owner** (2026-12-30; the idea 2026-12-25). Step 6 of "The crypt's look
everywhere" in the Roadmap. Estimate: two PRs, S-M then M.

## The idea

The dark passages stay dark. The thief gets a light of his own: a key strikes a spark that shows a few metres for a
moment, and gives him away while it lasts.

## What guards do today (measured, 2026-12-30)

A trial scene, headless: a dark stone corridor with a corner at its end, a guard with the default `Perception` looking
down it, a point light (range 5 m) at the thief's hand for 1.5 s.

| The thief | Light's intensity | The gem | The guard |
|---|---|---|---|
| in view, 4 / 8 / 14 m, no light | 0 | 0.00 | nothing (stimulus 0.13-0.14, he needs 1) |
| in view, 4 / 8 / 14 m | 2, 4 and 6 | 0.63 / 0.75 / 0.82 | full alarm (10 of 10) at every distance |
| round the corner, 2.5 / 4 / 6 m in | 2, 4 and 6 | the same | nothing |
| round the corner, 4 m in, burning for 12 s | 6 | 0.82 | nothing |

So the Roadmap's guess holds. A guard weighs only targets (the thief, bodies, arrows); a wall lighting up in front of
him only changes what his eyes are used to. With the thief 2.5 m round the corner a third of the light's rays land where
the guard sees them, at 4 m a tenth, at 6 m hardly any: the light itself says how far it gives the thief away.

## PR 1: the flint (S-M)

* **R** strikes. The light flares at once and dies away over 1.5 s; the next strike 2.5 s after the last. Unlimited.
  Not while aiming, carrying a body, busy with a lock or hidden.
* A warm `PointLight` in his hand, intensity 4, range 5 m, no shadow map at Medium if the measurement below says so.
  The guards see by the same light, so nothing new is needed for one who has the thief in view.
* A quiet click, loudness 2 (as a light switch, about 3 m).
* The hand comes up with a layer over his legs, from a clip he has; the flint and the steel are a small PropGen prop.
* The sound: the switch's click first; a real flint from AudioGen for the owner to choose in package 7.
* Tests: the gem rises and falls with it, a guard in view notices, the pause holds, no strike with full hands. A drive
  through the dark link passage.

### As built (PR 1, 2026-12-30)

`Scripts/Flint.lua` holds the numbers. He holds the flint up in the **right** hand (the watchmen's lantern arm over
whatever his legs do), so aiming, a swing of the blackjack, a body or a lock puts it out. The
prop is one brass striker for one hand (`Tools/PropGen/families/flint.py`: a flint on a steel wheel, a wick), made at the
first strike. Striking turns him towards the view: with his back to where the player looks, his own body kept the light
off it. The noise is `Flint` (2).

In the real passage of the catacombs, the watchman's lantern out, his back to a candle, how he stands matters more than
how far. The trial above had the light beside him; in the game he holds it before him:

| He strikes with | 4 m | 10 m | 14 m |
|---|---|---|---|
| his face to the guard | alarm | alarm | alarm |
| his side | alarm | alarm | alarm |
| his back (his body hides the flame) | nothing | suspicious (3) | nothing |

From behind he is a dark figure, and the walls shining all round him count for nothing: the same gap as round the
corner, and PR 2 closes both.

**The picture's time.** GPU ms on the owner's M1 Pro, windowed at 1600 x 900, the flame held at its flare. Other programs
drew at times, so these are the level the undisturbed readings agree on:

| | no flint | with its shadow map | without |
|---|---|---|---|
| Medium (limit 12), the crypt | 9.6 | 10.7 | 9.9 |
| Medium, the tunnel | 10.2 | 11.6 | 10.4 |
| High (limit 23), the crypt | 12.9 | 14.3 | 13.2 |

It fits, so the shadow map stays: the light keeps to the passage and his body throws a shadow. On High the tunnel was never
undisturbed; its best readings with the shadow were 20. The last 5 m before the tunnel's mouth take about 13 on Medium
without the flint (PR 144), so a strike there goes further over, for a second and a half.

## PR 2: guards notice a glow (M)

* A light can be marked as **out of place** (a new component on the light). Only those are looked for: the lamps, the
  candles and the watchmen's lanterns are not, so they cannot raise a false alarm.
* While such a light burns, the engine sends a fixed set of rays from it, finds the surfaces it lights and asks which of
  them a guard sees (view, walls, leaves, fog) and whether they stand out from what was there before, by the contrast
  threshold his eyes have at that moment. No light out of place, no cost.
* What he gets is the **lit place he saw, not the thief**: strength 4 to 5 by how much he saw, so he walks over and looks
  round, and does not raise the alarm. In a hall lit by lamps a spark hardly shows, and he takes no notice.
* Servants run for the bell from anything that makes them look. For a glow they only stop and stare.
* A bark of its own ("Was that a light?"), an entry in the debug overlays, the playtester's log.
* Tests: the four rows of the first table, his back to the guard, a lit room, a lamp that belongs there, a wall and leaves between, a guard
  facing away, the same answer for the same seed.

### As built (PR 2, 2026-12-31)

`StrayLight` marks the light, `Perception.GlowAlarm` (5; servants 3, from `Servant.lua`) is how strongly an NPC takes it;
the rules are in `docs/Perception.md`, "A glow round the corner".

* **The trial corridor**, struck round the corner: 2.5 m in strength 5, 4 m in 4.3, 6 m in nothing. In an evenly bright one
  (its walls about as bright as the flint makes them) 4 m in is nothing.
* **The catacombs' passage, his back to the guard**: he comes to look, where he saw nothing or was only suspicious before.
* **The catacombs' crossing**, a real corner lit by candles: 2 m in shows, 3 m in is lost in their light. The live watchman
  says "Who's got a light there?", walks to the lit wall, looks round for some 15 s and goes on with his round.
* **The hall**: the lamps leave dim corners, and a spark there does stand out. Of 77 places tried in and round the hall
  with the light itself out of sight, 7 were noticed; in the catacombs 3 of 62.
* **512 rays, not 48 or 128**: few rays missed small bright corners, and with them a guard who should have noticed.
* **The playtester**, 20 seeds a route on both manor routes (the bot never strikes): 20/20 and 0 detected, the same times and
  margins as before.
* **The cost**: none until a stray light burns; then up to about 1.7 ms of the processor in one frame every 0.1 s (M1 Pro,
  the manor), for the second and a half it burns. Working out the light only where somebody can see halved it.

## Risks and what is measured

* **The picture's time**: one more light in the crypt, where Medium's limit is 12 ms and the crypt takes 9.9, the tunnel
  10.3 since PR 144. To be measured with and without its shadow map in PR 1; the graphics card was busy for this brief.
  Without a shadow map the light passes thin walls in the picture, though not for the guards.
* **Hiding**: nothing changes until R is pressed. The playtester's 20 seeds a route before and after, both PRs.
* **Too strong or too weak**: how long, how far and how often are numbers in the player's script, for the owner to tune.

## For the owner (all four agreed, 2026-12-30)

1. R as the key.
2. In a guard's view one spark is a full alarm, at 14 m too (as built: unless his back hides the flame). Proposed: keep it. The flint is for places nobody looks at.
3. Round the corner he comes to look (4-5) and does not raise the alarm.
4. The flint first, then the guards' sense, so the light can be tried early.
