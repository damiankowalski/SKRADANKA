# Lua scripting API

Gameplay is written in Lua 5.4. Bindings: `Penumbra/src/Penumbra/Scripting/ScriptBindings.cpp`.
Every function below is exercised by `DemoProject/Assets/Scripts/Tests/FeatureTest.lua`.

## Script shape

```lua
local Door = { Properties = { speed = 2.0, open = false } } -- defaults, overridable per entity
function Door:on_create() end                    -- after the scene (or the entity) appears
function Door:on_update(dt) end                  -- every frame
function Door:on_destroy() end
function Door:on_collision(other) end            -- physics contact began (other: Entity)
function Door:on_stim(stim, intensity, source) end
function Door:on_stim_event(name) end            -- from a ScriptEvent stim action
return Door
```

`self.entity` is the owning entity. Errors are logged and disable only the failing instance.
`require("Scripts/Util")` loads `<Assets>/Scripts/Util.lua`. `io`/`os` are not available.

## Types

**vec3** — `vec3(x,y,z)`, `vec3(s)`, `vec3()`; fields `x y z`; `+ - * /`, unary `-`, `==`, `tostring`;
`:length() :normalized() :dot(v) :cross(v) :distance(v) :lerp(v,t)`.

**Entity** — `.id`, `:valid()`, `:get_name()/:set_name(s)`, `:get_position()/:set_position(v)` (world),
`:get_local_position()/:set_local_position(v)`, `:get_rotation()/:set_rotation(deg)`, `:get_scale()/:set_scale(v)`,
`:forward() :right() :up()`, `:look_at(target, yawOnly?)`, `:has(c) :get(c) :set(c, table) :add(c, table?) :remove(c)`
(any component by name, e.g. `e:set("PointLight", {Intensity = 5})`; `get` includes runtime state such as
`Perception.Suspicion`), `:parent() :children() :set_parent(e|nil)`, `:destroy()`, `:script()` (other script's instance).

## Modules

| Module | Functions |
|---|---|
| `scene` | `create(name?)`, `find(name)`, `get(id)`, `entities_with(component)`, `instantiate(prefab, pos?, rotDeg?)`, `destroy(e)`, `load(path)`, `quit(code?)`, `count()` |
| `input` | `key(name)`, `key_pressed(name)`, `key_released(name)`, `mouse_button(btn)`, `mouse_pressed(btn)`, `mouse_position()`, `mouse_delta()`, `scroll()`, `set_cursor_locked(bool)` — keys: `"A".."Z"`, `"0".."9"`, `"F1".."F12"`, `Space`, `Escape`, `Enter`, `LeftShift`, ...; buttons `Left/Right/Middle` |
| `physics` | `raycast(origin, dir, max, ignore?)` → `{entity, point, normal, distance}` or nil, `spherecast(origin, dir, radius, max, ignore?)`: the same for a swept sphere (a thick ray; distance is how far its centre travelled, 0 when it starts touching; sensors are skipped), `overlap_sphere(c, r)`, `ragdoll_start(e)` → bool (hands a Ragdoll body to physics from its pose), `ragdoll_stop(e)` (back to the animation, e.g. to carry it), `ragdoll_active(e)`, `ragdoll_impulse(e, impulse, point)` (on the nearest part; `e:set_position` on a limp body moves it whole, in the pose it lay in), `add_impulse(e,v)`, `add_force(e,v)`, `set_velocity(e,v)`, `get_velocity(e)`, `radial_impulse(c,r,s)`, `get_gravity()`, `set_gravity(v)` |
| `character` | `move(e, velocity)`, `jump(e, speed)`, `is_grounded(e)`, `get_velocity(e)`, `simulate(e, position, fall, height, velocity, wanted_height, jump_speed?)` → position, fall, height, grounded (one 60 Hz step from an explicit state, for networked players: the same arguments give the same result; from the first call on the physics step leaves `e` alone, and `e`'s transform is yours to set; [Multiplayer.md](Multiplayer.md)) |
| `bounce` | Light off the walls of open rooms ([Rendering.md](Rendering.md)) when something still moves, such as a door: `add_state(centre, radius)` → number or nil: traces again what passes within the sphere, with the world as it stands now, and keeps the difference; `set_state(state, weight)` → bool: how much of it holds, 0 to 1 |
| `net` | The connection of `PenumbraRuntime --server` / `--connect` ([Multiplayer.md](Multiplayer.md)): `mode()` → `"server"`, `"client"` or nil, `poll()` → list of `{type = "connected"/"disconnected"/"message", peer, data?}` since the last call (call it every frame), `send(peer, bytes, reliable?)` → sent? (up to 1024 bytes; a client's server is peer 1; `string.pack` makes the bytes), `flush()` (send now), `disconnect(peer)`, `stats()` → `{rtt, bytes_sent, bytes_received, datagrams_sent, datagrams_received}` or nil, `clock()` → seconds on a clock all processes of this machine share. What arrives is untrusted: check it before use |
| `audio` | `play(e)`, `stop(e)`, `is_playing(e)`, `play_at(clip, pos, volume?, noise_loudness? 0-10, low_pass?)` (`low_pass`: above 0, only what is below about so many Hz is heard, as behind a wall) |
| `ai` | `state(e)` (`Unaware/Suspicious/Investigating/Searching/Alarmed`), `reaction(e)` → `{state, strength, time_left, kind, cause, position?}` (kind `Heard/Seen/Reported/None`), `notify(e, pos, strength, cause?)` → taken?, `explain_away(strength, cause, {center?, radius?, spread?}?)` → guards who put what they heard down to it, `calm(e)`, `knock_out(e, dead?)` → was up?, `damage(e, amount)` → health left (0 = dead), `vital_state(e)` (`Awake/Unconscious/Dead`), `shout(e, loudness?)` → NPCs who took the news, `knows(npc, body)` (has he already found this body, or seen this arrow: each is news to him once) and `remember(npc, body)` (it is no news to him from now on: a checkpoint's bodies), `alertness(e)`, `suspicion(e)`, `set_suspicion(e,v)`, `last_stimulus(e)`, `visibility(guard, target)` (all perception factors; the fog on the sight line: `fog_transmittance`, `fog_glow_front`, `fog_glow_behind`; the target's own shading as it counts: `self_contrast`; what gets through leaves: `foliage_transmittance`), `luminance(pos, ignore?)` (`ignore`: an entity that casts no shadow on the point), `lamp_luminance(lamp, pos)` (what one lamp, the entity with the PointLight, adds to it when it burns, on or off now), `emit_noise(pos, loudness 0-10, source?, cause?)`, `hearing(guard, pos, loudness)` → level reaching him, `hear(guard, pos, loudness, source?)` → `{ level, direction, muffling }` (`direction`: a unit vector from his ear to the sound, or to the last opening it came through; `muffling`: levels lost to walls, doors and corners), `noise_range(loudness)` → metres (docs/Perception.md) |
| `fog` | Fog of war (`FogOfWar.md`), answers from the last finished frame: `active()` → is there fog (a viewer with an enabled FogOfWar, not switched off for testing), `can_see(pos or entity)` → does the player see it now (in his cone or circle and nothing solid in between; an entity: any of its silhouette points or points up its height; true without fog), `coverage(pos)` → 0-1, how much the point lies in his cone or circle and range (walls ignored), `hidden(e)` → is it left out of the picture (a character out of sight, or a part of one). Errors outside play. |
| `nav` | `move_to(e, pos, speed?)` → path found? (walks a CharacterController along the navmesh; adds a NavAgent), `stop(e)`, `status(e)` (`Idle/Moving/Arrived/Failed/Stuck`), `remaining(e)`, `path(from, to)` → `{points, length, complete}` or nil, `distance(from, to)` → walking distance or nil, `closest_point(pos, radius?)`, `random_point(center, radius)` (reachable, deterministic), `rebuild()`, `polygon_count()`. `character.move` on a moving agent takes it back from navigation. |
| `stim` | `emit(name, pos, radius, intensity, source?)`, `send(e, name, intensity, source?)`, `set_lights(e, enabled)` |
| `anim` | `play(e, clip, fade?, loop?, from?, planted?)` (crossfades over `fade` s, default the Animator's `BlendDuration`; `from`: the part of its length it begins at, 0-1, or `"in_step"`: the same part of the cycle as the clip before it, through the whole crossfade (a walk into a run); replaying the current clip only restarts a finished one-shot; unknown clips error; another clip puts the stride and the lean back; `planted` true: while it fades in, the feet stay where they stand and step over one after the other instead of sliding), `set_speed(e, rate)`, `set_stride(e, scale, contact?)` (the feet's way against the clip's; `contact`: the part of the cycle each foot is down, the left from the clip's start, the right from its middle: meanwhile it stays where it stands in the world), `set_lean(e, forward, side)` (degrees, the trunk; side: to his right). Characters use `Scripts/Shared/Locomotion.lua`, which sets all three. `is_playing(e, clip?)`, `phase(e)` → how far into its clip it is, 0-1, `clips(e)` → names. `e` needs an Animator (on the entity with the Mesh). Bones (any node of `e`'s mesh, Animator or not): `bones(e)` → names, `bone_transform(e, bone)` → world position, rotation (Euler degrees) in the current pose, `attach(prop, e, bone, offset?, rotDeg?)` (prop becomes `e`'s child on that bone, BoneAttachment; offset and rotation from the bone; unknown bones error), `detach(prop)` (a root again, where it is now: give it a body to drop it). Layers (one clip over one bone's subtree, the rest of the body plays `Clip`): `set_layer(e, clip, bone, weight?, speed?)` (fades in over `BlendDuration`; `speed` 0 holds the clip's first frame; unknown clips or bones error), `clear_layer(e)` (fades it out), `layer_weight(e)` → how much of it shows now (0-1). |
| `mesh` | Material variants (glTF `KHR_materials_variants`: one file, several colourings; `e` needs a Mesh): `variants(e)` → the file's variant names (empty when it has none), `set_variant(e, name?)` (`""` or nil: the file's own materials; unknown names error), `variant(e)` → the current one (`Mesh.Variant`). Shapes (glTF morph targets: a face's jaw, nose, cheeks; skinned meshes): `shapes(e)` → the file's shape names, `set_shape(e, name, weight)` (0 takes it off; unknown names error), `shape(e, name)` → its weight (0 when not set; `Mesh.Shapes`). |
| `ui` | `text(x, y, text, scale?, {r,g,b,a}?)` (UTF-8, Polish letters included; the HUD font is Roboto drawn from a distance field, sharp at any size; a capital is 7 × `scale` tall, its top at `y`), `text_width(text, scale?)` (in logical pixels: the font is proportional), `rect(x, y, w, h, color?)`, `image(path, x, y, w?, h?, color?, {u0,v0,u1,v1}?)` → true (a texture asset as a picture: a menu's background, an icon, a sheet of paper; without `w`/`h` at its own size in logical pixels; the colour multiplies it, its alpha fades it; the uv rectangle draws a part of it; false and nothing drawn when the file cannot be loaded) and `image_size(path)` → w, h (nil when missing): rectangles and pictures share one layer drawn in the script's order, text is drawn above them, `width()`, `height()`, `mouse()` → x, y (the cursor in the same logical pixels, for clickable panels; in the runtime, where the viewport fills the window), `mark(name, x, y, w, h)` (names a widget's rectangle for this frame, draws nothing: a test drive clicks it by name, `Automation.md`), `world_to_screen(pos)` → x, y (nil behind the camera), `scale()`: the pixel HUD works in logical pixels of a 1080-line screen; taller viewports (a Retina Mac, 4K) scale it up by `scale()` = height / 1080 (never below 1), so `width()` × `height()` is the logical size; `world_rect(center, w, h, color?)` and `world_text(center, text, height?, color?)`: hanging in the scene, facing the camera, sizes in metres (letter height, default 0.05), depth tested so walls and characters in front hide them |
| `time` | `delta()`, `elapsed()`, `frame()` |
| `game` | `get(key, default?)`, `set(key, value)` (boolean, number, string, vec3; `nil` erases), `clear()` — values kept across `scene.load` (the chosen difficulty, a score); a new play session starts empty, `PenumbraRuntime --set difficulty=Hard,score=0` seeds them |
| `log` | `trace/info/warn/error(...)`, `print(...)` |
| `test` | `check(cond, msg?)`, `equal(a, b, msg?)`, `near(a, b, eps?, msg?)`, `complete()`, `failures()` |
| `playtest` | `enabled()`, `record(table)`: one JSON line (keys sorted) to the host's sink, `PenumbraRuntime --playtest-out <file>`; without one `enabled()` is false and `record` does nothing (the agent playtester, [Playtest.md](Playtest.md)) |

Freshly spawned entities get physics bodies in the same frame's physics step: set velocities on the next frame
(see `Player.lua`, `pending_arrow`).

`math.random` is seeded from the scene's random seed when the game starts (fixed in tests and headless
runs, new for every interactive scene load, `PenumbraRuntime --seed N` to replay one), so scripted
randomness is reproducible.
