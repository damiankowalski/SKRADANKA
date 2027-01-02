-- Feature test scene: exercises every engine system and every function of the Lua API.
-- Run headless:  PenumbraRuntime --project DemoProject --scene Scenes/FeatureTest.pscene
--                 --headless --warp --fixed-timestep 0.0166667 --exit-on-test
-- Every new Lua API function must be called here (see AGENTS.md).

local H = require("Scripts/Tests/Helpers")

local FeatureTest = { Properties = { label = "feature-test", factor = 2.0, flag = true, offset = vec3(1, 2, 3) } }

local function run(self)
    H.wait(0) -- start on the second frame so frame counters are non-zero
    -- ---------------------------------------------------------------- properties, log, time
    test.equal(self.label, "feature-test", "string property")
    test.near(self.factor, 3.0, 1e-6, "number property overridden by the scene")
    test.check(self.flag == true, "boolean property")
    test.check(self.offset == vec3(1, 2, 3), "vec3 property")
    log.trace("trace"); log.info("info", 1, true); log.warn("warn"); print("print")
    test.check(time.delta() > 0, "time.delta")
    test.check(time.frame() >= 1, "time.frame")
    local start = time.elapsed()

    -- ---------------------------------------------------------------- vec3
    local a, b = vec3(1, 2, 3), vec3(4, 5, 6)
    test.check(a + b == vec3(5, 7, 9) and b - a == vec3(3, 3, 3), "vec3 add/sub")
    test.check(a * 2 == vec3(2, 4, 6) and 2 * a == vec3(2, 4, 6) and a * b == vec3(4, 10, 18), "vec3 mul")
    test.check(b / 2 == vec3(2, 2.5, 3) and -a == vec3(-1, -2, -3), "vec3 div/neg")
    test.near(vec3(3, 4, 0):length(), 5, 1e-5, "length")
    test.near(vec3(0, 0, 9):normalized().z, 1, 1e-5, "normalized")
    test.near(a:dot(b), 32, 1e-5, "dot")
    test.check(vec3(1, 0, 0):cross(vec3(0, 1, 0)) == vec3(0, 0, 1), "cross")
    test.near(a:distance(b), math.sqrt(27), 1e-4, "distance")
    test.check(a:lerp(b, 0.5) == vec3(2.5, 3.5, 4.5), "lerp")
    test.check(tostring(a):find("vec3") ~= nil, "tostring")
    test.check(vec3().x == 0 and vec3(7).y == 7, "constructors")

    -- ---------------------------------------------------------------- scene and entities
    local e = scene.create("Temp")
    test.check(e:valid() and e:get_name() == "Temp", "scene.create")
    e:set_name("Temp2")
    test.equal(scene.find("Temp2").id, e.id, "set_name/find")
    test.check(scene.get(e.id) == e, "scene.get")
    test.check(scene.find("NoSuchEntity") == nil, "find missing")
    e:set_position(vec3(1, 2, 3))
    test.check(e:get_position() == vec3(1, 2, 3), "world position")
    e:set_local_position(vec3(4, 5, 6))
    test.check(e:get_local_position() == vec3(4, 5, 6), "local position")
    e:set_rotation(vec3(0, 90, 0))
    test.near(e:get_rotation().y, 90, 1e-3, "rotation")
    test.near(e:forward().x, -1, 1e-4, "forward")
    test.near(e:right().z, -1, 1e-4, "right")
    test.near(e:up().y, 1, 1e-4, "up")
    e:set_scale(vec3(2, 2, 2))
    test.check(e:get_scale() == vec3(2, 2, 2), "scale")
    e:look_at(vec3(4, 5, 0), true)
    test.near(e:forward().z, -1, 1e-4, "look_at yaw only")

    e:add("PointLight", { Intensity = 3 })
    test.check(e:has("PointLight"), "add/has")
    test.near(e:get("PointLight").Intensity, 3, 1e-6, "get")
    e:set("PointLight", { Range = 2 })
    test.near(e:get("PointLight").Range, 2, 1e-6, "set merges")
    test.near(e:get("PointLight").Intensity, 3, 1e-6, "set keeps other fields")
    e:remove("PointLight")
    test.check(not e:has("PointLight"), "remove")
    test.check(e:get("SpotLight") == nil, "get missing component")
    test.check(not pcall(function() e:add("NoSuchComponent") end), "unknown component errors")
    -- A material's texture tiling: two-number fields go in and out as {u, v}.
    e:add("Material", { UVScale = { 4, 3 }, UVOffset = { 0.5, 0 } })
    test.near(e:get("Material").UVScale[1], 4, 1e-6, "Material UVScale")
    test.near(e:get("Material").UVScale[2], 3, 1e-6, "Material UVScale v")
    test.near(e:get("Material").UVOffset[1], 0.5, 1e-6, "Material UVOffset")
    e:set("Material", { AlphaCutoff = 0.4, DoubleSided = true })
    test.near(e:get("Material").AlphaCutoff, 0.4, 1e-6, "Material AlphaCutoff")
    test.check(e:get("Material").DoubleSided == true, "Material DoubleSided")
    e:remove("Material")
    -- Leaves thin a guard's sight (docs/Perception.md, "Foliage"): a body's SightDensity, 1 a wall by default.
    e:add("RigidBody", { IsTrigger = true, SightDensity = 0.6 })
    test.near(e:get("RigidBody").SightDensity, 0.6, 1e-6, "RigidBody SightDensity")
    e:remove("RigidBody")

    local child = scene.create("TempChild")
    child:set_parent(e)
    test.check(child:parent() == e and #e:children() == 1, "hierarchy")
    child:set_parent(nil)
    test.check(child:parent() == nil, "unparent")
    test.check(#scene.entities_with("Perception") == 1, "entities_with")
    local count = scene.count()
    e:destroy()
    scene.destroy(child)
    H.wait(0)
    test.check(not e:valid() and scene.count() == count - 2, "destroy")
    test.check(not pcall(function() return e:get_position() end), "destroyed handle errors")

    -- Game values kept across scene loads.
    test.equal(game.get("difficulty", "Normal"), "Normal", "game.get default")
    game.set("difficulty", "Hard")
    game.set("score", 120)
    test.equal(game.get("difficulty"), "Hard", "game.set / game.get")
    test.near(game.get("score"), 120, 1e-9, "game numbers")
    game.set("score", nil)
    test.check(game.get("score") == nil, "game.set nil erases")
    test.check(not pcall(function() game.set("bad", {}) end), "game.set refuses tables")
    game.clear()
    test.check(game.get("difficulty") == nil, "game.clear")

    -- Cross-script access.
    test.equal(scene.find("Runner"):script().label, "feature-test", "Entity:script")

    -- ---------------------------------------------------------------- input
    test.check(input.key("W") == false and input.key_pressed("W") == false and input.key_released("W") == false, "keys")
    test.check(input.mouse_button("Left") == false and input.mouse_pressed("Right") == false, "mouse buttons")
    local mx, my = input.mouse_position()
    local dx, dy = input.mouse_delta()
    test.check(type(mx) == "number" and type(dy) == "number" and type(input.scroll()) == "number", "mouse")
    input.set_cursor_locked(false)
    test.check(not pcall(input.key, "NotAKey"), "bad key errors")

    -- ---------------------------------------------------------------- physics
    local crate = scene.find("Crate")
    local hit = physics.raycast(vec3(0, 10, 8), vec3(0, -1, 0), 20)
    test.check(hit ~= nil and hit.entity:get_name() == "Ground", "raycast")
    test.near(hit.normal.y, 1, 1e-3, "raycast normal")
    test.check(physics.raycast(vec3(0, 10, 8), vec3(0, -1, 0), 20, hit.entity) == nil, "raycast ignore")
    test.check(#physics.overlap_sphere(vec3(0, 0, 8), 1) >= 1, "overlap_sphere")
    local swept = physics.spherecast(vec3(0, 10, 8), vec3(0, -1, 0), 0.3, 20)
    test.check(swept ~= nil and swept.distance < hit.distance, "spherecast stops a radius short of the ray")
    test.check(physics.get_gravity().y < 0, "gravity")
    physics.set_gravity(vec3(0, -9.81, 0))
    physics.set_velocity(crate, vec3(0, 6, 0))
    test.near(physics.get_velocity(crate).y, 6, 1e-3, "velocity")
    physics.add_impulse(crate, vec3(5, 0, 0))
    physics.add_force(crate, vec3(0, 0, 1))
    physics.radial_impulse(vec3(0, 0, 0), 0.1, 1)
    H.wait(0.5)
    test.check(crate:get_position().x > 4.05, "impulse moved the crate")

    -- ---------------------------------------------------------------- character
    local player = scene.find("Player")
    test.check(character.is_grounded(player), "character grounded")
    local before = player:get_position()
    character.move(player, vec3(2, 0, 0))
    H.wait(0.5)
    character.move(player, vec3(0, 0, 0))
    test.check(player:get_position().x > before.x + 0.5, "character.move")
    test.check(type(character.get_velocity(player).x) == "number", "character velocity")
    character.jump(player, 4)
    H.wait(0.15)
    test.check(not character.is_grounded(player), "character.jump")
    H.wait(1.0)

    -- ---------------------------------------------------------------- skeletal animation
    local model = nil
    for _, child in ipairs(player:children()) do
        if child:get_name() == "Model" then model = child end
    end
    test.check(model ~= nil and model:has("Animator"), "player model is animated")
    local names = {}
    for _, name in ipairs(anim.clips(model)) do names[name] = true end
    test.check(names["Idle"] and names["Crouch_Walk"] and names["Look_Around"], "anim.clips")
    test.check(anim.is_playing(model, "Idle"), "anim.is_playing")
    anim.play(model, "Crouch_Walk", 0.1)
    test.check(anim.is_playing(model, "Crouch_Walk") and not anim.is_playing(model, "Idle"), "anim.play")
    anim.set_speed(model, 2)
    H.wait(0.3)
    local animator = model:get("Animator")
    test.equal(animator.CurrentClip, "Crouch_Walk", "animator switched clips")
    test.check(animator.Speed == 2 and animator.Time > 0.3, "anim.set_speed")
    anim.play(model, "Crouch_Idle", 0.1, true, 0, true) -- the feet planted while it fades
    test.check(anim.is_playing(model, "Crouch_Idle"), "anim.play planted")
    anim.play(model, "Walk", 0.1, true, 0.5)
    anim.set_stride(model, 1.2, 0.4)
    anim.set_lean(model, 8, -3)
    animator = model:get("Animator")
    test.near(animator.Stride, 1.2, 1e-4, "anim.set_stride")
    test.near(animator.StrideContact, 0.4, 1e-4, "anim.set_stride: contact")
    test.check(animator.LeanForward == 8 and animator.LeanSide == -3, "anim.set_lean")
    test.check(anim.phase(model) >= 0 and anim.phase(model) <= 1, "anim.phase")
    test.check(not pcall(anim.play, model, "Run", 0.1, true, "sideways"), "anim.play: unknown starts error")
    anim.play(model, "Run", 0.1, true, "in_step")
    test.check(model:get("Animator").Stride == 1, "another clip puts the stride back")
    anim.play(model, "Shoot", 0, false)
    H.wait(3.0)
    test.check(not anim.is_playing(model), "one-shot clips finish")
    test.check(not pcall(anim.play, model, "NoSuchClip"), "unknown clips error")
    anim.play(model, "Idle", 0.2, true)
    anim.set_speed(model, 1)

    -- bones: a prop in the thief's right hand follows it, and lets go where it is
    local bones = {}
    for _, name in ipairs(anim.bones(model)) do bones[name] = true end
    test.check(bones["hand_r"] and bones["Head"], "anim.bones")
    local hand = anim.bone_transform(model, "hand_r")
    test.check(hand:distance(player:get_position()) < 1.5, "anim.bone_transform")
    local prop = scene.create("HandProp")
    anim.attach(prop, model, "hand_r", vec3(0, 0.05, 0))
    test.check(prop:has("BoneAttachment") and prop:get("BoneAttachment").Bone == "hand_r", "anim.attach")
    test.check(prop:get_position():distance(hand) < 0.1, "attached props sit on the bone")
    test.check(not pcall(anim.attach, prop, model, "NoSuchBone"), "unknown bones error")
    local held = prop:get_position()
    anim.detach(prop)
    test.check(prop:parent() == nil and not prop:has("BoneAttachment"), "anim.detach")
    test.check(prop:get_position():distance(held) < 1e-3, "detached props stay where they were")
    prop:destroy()

    -- layers: the right arm holds the lantern up over the idle, fades in and back out
    anim.set_layer(model, "Idle_Lantern", "clavicle_r", 1.0, 1.0)
    test.check(model:get("Animator").LayerClip == "Idle_Lantern", "anim.set_layer")
    H.wait(0.6)
    test.check(anim.layer_weight(model) > 0.9, "anim.layer_weight: the layer fades in")
    test.check(not pcall(anim.set_layer, model, "NoSuchClip", "clavicle_r"), "unknown layer clips error")
    test.check(not pcall(anim.set_layer, model, "Idle_Lantern", "NoSuchBone"), "unknown layer bones error")
    anim.clear_layer(model)
    H.wait(0.6)
    test.check(anim.layer_weight(model) < 0.05, "anim.clear_layer: the layer fades out")

    -- material variants: the guard's file (Male.glb) has other colourings, the thief's none
    test.equal(#mesh.variants(model), 0, "mesh.variants: the thief has one look")
    local guard_model = nil
    for _, child in ipairs(scene.find("Guard"):children()) do
        if child:get_name() == "Model" then guard_model = child end
    end
    local colourings = mesh.variants(guard_model)
    test.check(#colourings >= 1 and colourings[1] == "Red", "mesh.variants")
    mesh.set_variant(guard_model, "Red")
    test.equal(mesh.variant(guard_model), "Red", "mesh.set_variant")
    test.equal(guard_model:get("Mesh").Variant, "Red", "the variant is the Mesh component's")
    test.check(not pcall(mesh.set_variant, guard_model, "NoSuchVariant"), "unknown variants error")
    mesh.set_variant(guard_model, nil)
    test.equal(mesh.variant(guard_model), "", "mesh.set_variant(nil): the file's own colours")

    -- face shapes (morph targets): the thief's file and the guard's carry the same nine and the stout body
    local shape_names = {}
    for _, name in ipairs(mesh.shapes(model)) do shape_names[name] = true end
    local guard_shapes = {}
    for _, name in ipairs(mesh.shapes(guard_model)) do guard_shapes[name] = true end
    test.check(shape_names["Jaw_Wide"] and shape_names["Nose_Big"] and guard_shapes["Body_Stout"]
        and shape_names["Body_Stout"] and #mesh.shapes(guard_model) == #mesh.shapes(model), "mesh.shapes")
    mesh.set_shape(model, "Nose_Big", 0.7)
    test.near(mesh.shape(model, "Nose_Big"), 0.7, 1e-6, "mesh.set_shape / mesh.shape")
    test.equal(model:get("Mesh").Shapes[1].Name, "Nose_Big", "the weights are the Mesh component's Shapes")
    test.check(not pcall(mesh.set_shape, model, "NoSuchShape", 1), "unknown shapes error")
    mesh.set_shape(model, "Nose_Big", 0)
    test.equal(#model:get("Mesh").Shapes, 0, "weight 0 takes a shape off")

    -- ---------------------------------------------------------------- audio
    local speaker = scene.find("Speaker")
    test.check(audio.play(speaker), "audio.play")
    test.check(audio.is_playing(speaker), "audio.is_playing")
    audio.stop(speaker)
    test.check(not audio.is_playing(speaker), "audio.stop")
    test.check(audio.play_at("Audio/Bow.wav", vec3(0, 1, 0), 0.5), "audio.play_at")
    test.check(audio.play_at("Audio/Bow.wav", vec3(0, 1, 0), 0.5, 0, 600), "audio.play_at, muffled")

    -- ---------------------------------------------------------------- AI perception
    local guard = scene.find("Guard")
    -- Until now a curtain hid the player; drop it and start from a calm guard.
    scene.find("Curtain"):destroy()
    H.wait(0) -- destruction (and the physics body) goes away at the end of the frame
    ai.calm(guard)
    test.equal(ai.state(guard), "Unaware", "guard starts unaware")
    test.check(ai.luminance(vec3(0, 1, 0)) >= 0, "ai.luminance")
    local heard = ai.hear(guard, guard:get_position() + vec3(2, 0, 0), 6)
    test.near(heard.level, ai.hearing(guard, guard:get_position() + vec3(2, 0, 0), 6), 1e-3, "ai.hear: the level is ai.hearing's")
    test.check(heard.direction.x > 0.5 and heard.muffling >= 0, "ai.hear: from that side")
    local test_lamp = scene.create("LoneLamp")
    test_lamp:set_position(vec3(60, 2, 60))
    test_lamp:add("PointLight", { Range = 5, Enabled = false })
    test.check(ai.lamp_luminance(test_lamp, vec3(61, 1, 60)) > 0 and ai.lamp_luminance(test_lamp, vec3(70, 1, 60)) == 0, "ai.lamp_luminance: as far as the lamp shines, on or off")
    scene.destroy(test_lamp)
    test.check(ai.luminance(vec3(0, 1, 0), guard) >= ai.luminance(vec3(0, 1, 0)), "ai.luminance: whoever is left out casts no shadow")
    -- A room (Room) bounds the lamp standing in it, for the guards as for the picture: light inside, none beyond.
    local room_lamp = scene.create("RoomLamp")
    room_lamp:set_position(vec3(40, 1.5, 40))
    room_lamp:add("PointLight", { Intensity = 50, Range = 8, CastShadows = false, Flicker = 0 })
    H.wait(0)
    local inside_open, beyond_open = ai.luminance(vec3(41, 0.5, 40)), ai.luminance(vec3(43, 0.5, 40))
    local room = scene.create("LampRoom")
    room:set_position(vec3(40, 1.5, 40))
    room:add("Room", { HalfExtents = vec3(2, 1.5, 2), SkyLight = 1 })
    H.wait(0)
    test.near(ai.luminance(vec3(41, 0.5, 40)), inside_open, 1e-4, "Room: its lamp lights inside it as before")
    test.check(ai.luminance(vec3(43, 0.5, 40)) < beyond_open, "Room: its lamp lights nothing beyond it")
    -- Inside a room only its share of the sky's ambient light (SkyLight): a windowless one keeps it all out.
    room_lamp:destroy()
    H.wait(0)
    local sky_inside, sky_outside = ai.luminance(vec3(41, 0.5, 40)), ai.luminance(vec3(43, 0.5, 40))
    room:set("Room", { SkyLight = 0 })
    H.wait(0)
    test.check(ai.luminance(vec3(41, 0.5, 40)) < sky_inside, "Room: SkyLight 0 keeps the sky's light out")
    test.near(ai.luminance(vec3(43, 0.5, 40)), sky_outside, 1e-6, "Room: the sky's light outside it unchanged")
    room:destroy()
    -- A decal (soot, a stain) is a component like any other: added, read back, switched off.
    local stain = scene.create("Stain")
    stain:set_position(vec3(40, 0, 40))
    stain:add("Decal", { HalfExtents = vec3(1, 0.1, 1), Color = vec3(0.03, 0.02, 0.01), Strength = 0.6, Wetness = 0.4, Puddles = 0.5 })
    test.near(stain:get("Decal").Strength, 0.6, 1e-6, "Decal: added and read back")
    stain:set("Decal", { Enabled = false })
    test.check(not stain:get("Decal").Enabled, "Decal: switched off")
    test.near(stain:get("Decal").Puddles, 0.5, 1e-6, "Decal: puddles read back")
    stain:destroy()
    -- A look volume (the picture's contrast and glow in one place) and a small flame's light.
    local look = scene.create("Look")
    look:add("LookVolume", { HalfExtents = vec3(2, 1, 2), Contrast = 1.2, Vignette = 0.3 })
    test.near(look:get("LookVolume").Contrast, 1.2, 1e-6, "LookVolume: added and read back")
    look:add("PointLight", { SourceRadius = 0.35 })
    test.near(look:get("PointLight").SourceRadius, 0.35, 1e-6, "PointLight: SourceRadius read back")
    look:destroy()
    local seen = ai.visibility(guard, player)
    test.equal(seen.total_points, 7, "visibility table")
    test.check(seen.visible_fraction > 0, "player in view")
    -- The player stands in front of the bright doorway: the guard must notice the silhouette.
    H.wait(2.0)
    test.check(ai.suspicion(guard) > 0.3, "silhouette against the doorway is noticed")
    test.check(ai.last_stimulus(guard) ~= nil, "ai.last_stimulus")
    local reaction = ai.reaction(guard)
    test.check(reaction.state ~= "Unaware" and reaction.kind == "Seen" and reaction.strength > 3, "ai.reaction after a sighting")
    ai.set_suspicion(guard, 0)
    test.near(ai.suspicion(guard), 0, 1e-6, "ai.set_suspicion")
    ai.calm(guard)
    test.equal(ai.state(guard), "Unaware", "ai.calm")
    -- A bank of fog (FogVolume) between them: the guard sees through the same fog the player sees.
    local clear_air = ai.visibility(guard, player)
    local bank = scene.create("FogBank")
    bank:set_position(vec3(0, 1.2, -3))
    bank:add("FogVolume", { HalfExtents = vec3(2, 2, 1), Density = 2.0, EdgeFade = 0.1 })
    local in_fog = ai.visibility(guard, player)
    test.check(in_fog.fog_transmittance < clear_air.fog_transmittance * 0.1, "a fog volume hides the silhouette")
    test.check(in_fog.contrast < clear_air.contrast * 0.5, "the fog bank washes out his contrast")
    test.check(in_fog.fog_glow_front > 0 and in_fog.fog_glow_behind >= 0, "ai.visibility: the fog's glow on the sight line")
    test.check(clear_air.self_contrast >= 0 and clear_air.self_contrast <= 1, "ai.visibility: the target's own shading")
    bank:destroy()
    H.wait(0)
    -- A walk-through hedge (a trigger with a SightDensity) thins him to what gets through its leaves.
    test.near(clear_air.foliage_transmittance, 1, 1e-6, "ai.visibility: no leaves in the way")
    local hedge = scene.create("Hedge")
    hedge:set_position(vec3(0, 1.2, -3))
    hedge:add("BoxCollider", { HalfExtents = vec3(2, 2, 0.3) })
    hedge:add("RigidBody", { IsTrigger = true, SightDensity = 0.5 })
    H.wait(0)
    test.near(ai.visibility(guard, player).foliage_transmittance, 0.5, 1e-3, "ai.visibility: a hedge lets half of him through")
    hedge:destroy()
    H.wait(0)
    -- Smoke between them hides the silhouette.
    scene.instantiate("Prefabs/Smoke.pprefab", vec3(0, 1.5, -3))
    H.wait(1.0)
    ai.calm(guard)
    H.wait(1.0)
    test.check(ai.suspicion(guard) < 0.3, "smoke blocks the silhouette")
    ai.calm(guard)
    ai.emit_noise(guard:get_position() + vec3(0, 1.6, -2), 6, player, "Crash")
    H.wait(0.1)
    test.equal(ai.reaction(guard).cause, "Crash", "noise is heard")
    test.check(ai.reaction(guard).strength > 4, "loud noise close by")
    test.near(ai.noise_range(6), 11.2, 0.01, "ai.noise_range")
    test.check(ai.hearing(guard, guard:get_position() + vec3(0, 1.65, -1.4), 5) > 4.9, "ai.hearing")
    test.check(ai.notify(guard, vec3(3, 0, 3), 9.5, "Shout"), "ai.notify")
    test.equal(ai.state(guard), "Alarmed", "a strong report alarms")
    test.check(ai.alertness(guard) > 0.9, "ai.alertness after an alarm")
    ai.calm(guard)
    ai.notify(guard, vec3(3, 0, 3), 5, "Creak")
    local excused = ai.explain_away(7, "Thunder", { spread = 0 })
    test.check(#excused == 1 and excused[1] == guard and ai.state(guard) == "Unaware", "ai.explain_away")
    test.equal(#ai.explain_away(7, "Thunder", { center = vec3(0, 0, 0), radius = 5 }), 0, "nothing left to explain")

    -- ---------------------------------------------------------------- navigation
    test.check(nav.polygon_count() > 0, "nav.polygon_count (baked)")
    local path = nav.path(vec3(-6, 0, 6), vec3(6, 0, 6))
    test.check(path ~= nil and path.complete and #path.points >= 2, "nav.path")
    test.near(nav.distance(vec3(-6, 0, 6), vec3(6, 0, 6)), path.length, 1e-4, "nav.distance")
    test.check(nav.closest_point(vec3(-6, 3, 6), 4) ~= nil, "nav.closest_point")
    test.check(nav.closest_point(vec3(0, 50, 0)) == nil, "nav.closest_point off the mesh")
    local spot = nav.random_point(vec3(-6, 0, 6), 3)
    test.check(spot ~= nil and spot:distance(vec3(-6, spot.y, 6)) <= 3.01, "nav.random_point")
    test.check(nav.move_to(guard, vec3(-3, 0, 4), 3.0), "nav.move_to")
    test.equal(nav.status(guard), "Moving", "nav.status moving")
    test.check(nav.remaining(guard) > 1, "nav.remaining")
    H.wait(4.0)
    test.equal(nav.status(guard), "Arrived", "guard walked there")
    test.check(guard:get_position():distance(vec3(-3, guard:get_position().y, 4)) < 0.6, "guard at the destination")
    nav.move_to(guard, vec3(0, 0, 0))
    nav.stop(guard)
    test.equal(nav.status(guard), "Idle", "nav.stop")
    test.check(nav.rebuild(), "nav.rebuild")

    -- ---------------------------------------------------------------- surfaces and impact noise
    local bucket = scene.find("Bucket")
    test.equal(bucket:get("Surface").Material, "Metal", "Surface component")
    ai.calm(guard)
    physics.set_velocity(bucket, vec3(0, 6, 0)) -- toss it up; the landing is the noise
    H.wait(1.6)
    test.equal(ai.reaction(guard).cause, "Impact.Metal", "a dropped bucket is heard")

    -- ---------------------------------------------------------------- takedowns, shouts, subtitles
    local sx, sy = ui.world_to_screen(guard:get_position() + vec3(0, 2, 0))
    test.check(sx ~= nil and sy ~= nil, "ui.world_to_screen (guard in view)")
    test.check(ui.world_to_screen(scene.find("Camera"):get_position() - scene.find("Camera"):forward() * 5) == nil,
        "ui.world_to_screen behind the camera")
    test.equal(ai.vital_state(guard), "Awake", "ai.vital_state")
    test.equal(type(ai.shout(guard, 8)), "table", "ai.shout")
    test.near(ai.damage(guard, 30), 70, 1e-4, "ai.damage")
    test.check(ai.knock_out(guard), "ai.knock_out")
    test.equal(ai.vital_state(guard), "Unconscious", "knocked out")
    test.check(not ai.knock_out(guard, true), "already down")
    test.equal(guard:get("PerceptionTarget").Kind, "Body", "a knocked-out guard is a body")
    test.check(physics.ragdoll_active(guard), "a knocked-out guard goes limp (ragdoll)")
    test.check(not ai.knows(guard, scene.find("Player")), "ai.knows")
    ai.remember(guard, scene.find("Player"))
    test.check(ai.knows(guard, scene.find("Player")), "ai.remember")
    physics.ragdoll_impulse(guard, vec3(0, 0, -5), guard:get_position() + vec3(0, 1, 0))
    physics.ragdoll_stop(guard)
    test.check(not physics.ragdoll_active(guard), "physics.ragdoll_stop")
    test.check(physics.ragdoll_start(guard), "physics.ragdoll_start")

    -- ---------------------------------------------------------------- stims (Act/React)
    local torch = scene.find("Torch")
    local flame = nil
    for _, child in ipairs(torch:children()) do
        if child:get_name() == "Flame" then flame = child end
    end
    test.check(flame ~= nil, "torch has a flame")
    test.check(flame:get("PointLight").Enabled, "torch lit")
    stim.send(torch, "Water", 1.0)
    H.wait(0.1)
    test.check(not flame:get("PointLight").Enabled, "water extinguishes")
    test.check(not flame:get("Flame").Enabled, "water puts out the visible flame too")
    stim.emit("Fire", torch:get_position(), 1.0, 1.0)
    H.wait(0.1)
    test.check(flame:get("PointLight").Enabled, "fire re-ignites")
    stim.set_lights(torch, false)
    test.check(not flame:get("PointLight").Enabled, "stim.set_lights")
    local fireArrow = scene.instantiate("Prefabs/FireArrow.pprefab", vec3(10, 0.5, 0), vec3(0, 0, 0))
    H.wait(0)
    physics.set_velocity(fireArrow, vec3(0, 0, -30))
    H.wait(1.0)
    test.check(scene.find("PowderKeg") == nil, "fire arrow detonates the powder keg")
    stim.send(self.entity, "Fire", 0.5)
    test.check(self.stims["Fire"] ~= nil, "on_stim callback")

    -- ---------------------------------------------------------------- fog of war
    test.check(not fog.active(), "no fog without a FogOfWar component")
    player:add("FogOfWar")
    H.wait(0.5) -- longer than MemoryTime: whoever is out of sight is hidden by now
    test.check(fog.active(), "fog.active")
    local here = player:get_position()
    local look = scene.find("Camera"):forward()
    local ahead = vec3(look.x, 0, look.z):normalized()
    test.near(fog.coverage(here + vec3(0, 0, 0.5)), 1, 1e-3, "fog.coverage: the circle around him")
    test.near(fog.coverage(here + ahead * 5), 1, 1e-3, "fog.coverage: ahead, where the camera looks")
    -- The view is the camera's frame (FogOfWar.ConeFromCamera): behind the camera is out of it.
    local camera_at = scene.find("Camera"):get_position()
    local behind = vec3(camera_at.x, here.y, camera_at.z) - ahead * 5
    test.near(fog.coverage(behind), 0, 1e-3, "fog.coverage: behind the camera")
    test.check(fog.can_see(player), "fog.can_see: himself")
    test.check(not fog.can_see(behind + vec3(0, 1, 0)), "fog.can_see: not behind the camera")
    test.equal(fog.hidden(guard), not fog.can_see(guard), "fog.hidden: out of sight is out of the picture")
    local upright = player:get("FogOfWar").Eye
    player:set("FogOfWar", { Lean = 0.5 }) -- leaning (Q/E): the eye moves right of where the camera looks
    H.wait(0)
    local right = vec3(-ahead.z, 0, ahead.x)
    test.near((player:get("FogOfWar").Eye - upright):dot(right), 0.5, 1e-3, "FogOfWar.Lean moves the eye sideways")
    player:set("FogOfWar", { Lean = 0 })
    player:remove("FogOfWar")
    H.wait(0)
    test.check(not fog.active(), "no fog once the component is gone")

    -- ---------------------------------------------------------------- ui
    ui.text(10, 10, "Feature test", 2, { 1, 1, 1, 1 })
    -- World-space HUD (depth tested; covered by docs/ScriptingAPI.md): a bar and a label in the scene.
    ui.world_rect(vec3(0, 2.5, 0), 0.5, 0.06, { 0.2, 0.9, 0.3, 0.9 })
    ui.world_text(vec3(0, 2.4, 0), "WASD", 0.08, { 1, 1, 1, 1 })
    ui.rect(0, 0, 10, 10)
    -- A picture on the HUD (any texture asset), at its own size or stretched, part of it, faded.
    local picture = "Textures/Planks/planks_1000_preview.png"
    local picture_w, picture_h = ui.image_size(picture)
    test.check(picture_w ~= nil and picture_w > 0 and picture_h > 0, "ui.image_size")
    test.check(ui.image_size("Textures/NoSuchPicture.png") == nil, "ui.image_size of a missing file")
    test.check(ui.image(picture, 20, 40, 64, 64), "ui.image")
    test.check(ui.image(picture, 90, 40, 32, 32, { 1, 1, 1, 0.5 }, { 0, 0, 0.5, 0.5 }), "ui.image part, faded")
    test.check(not ui.image("Textures/NoSuchPicture.png", 0, 0), "ui.image of a missing file draws nothing")
    test.check(ui.width() > 0 and ui.height() > 0, "ui size")
    test.check(ui.scale() >= 1, "ui.scale")
    local mouse_x, mouse_y = ui.mouse()
    test.check(type(mouse_x) == "number" and type(mouse_y) == "number", "ui.mouse")
    ui.mark("FeatureTestButton", 10, 10, 40, 20)
    test.check(ui.text_width("WWW", 2) > ui.text_width("iii", 2) and ui.text_width("", 2) == 0, "ui.text_width")

    -- The agent playtester's record: without --playtest-out there is no sink and nothing is written.
    test.equal(playtest.enabled(), false, "playtest.enabled without a sink")
    test.equal(playtest.record({ type = "check", t = 0.5 }), false, "playtest.record without a sink")

    -- ---------------------------------------------------------------- net: no connection here, so nothing to say
    test.check(net.mode() == nil, "net.mode without a connection")
    test.equal(#net.poll(), 0, "net.poll without a connection")
    test.equal(net.send(1, "hello", true), false, "net.send without a connection")
    test.check(net.stats() == nil, "net.stats without a connection")
    net.flush()
    net.disconnect(1)
    local clock = net.clock()
    test.check(net.clock() >= clock, "net.clock")
    test.equal(net.reconnect(), false, "net.reconnect without a connection")
    test.check(#net.token() == 16 and net.token() ~= net.token(), "net.token")
    -- A character moved from an explicit state (networked players): walks a tick, and the same again exactly.
    local walker = scene.create("Walker")
    walker:add("CharacterController", {})
    local walker_at = vec3(15, 0.02, 15)
    local p1, fall, height, grounded = character.simulate(walker, walker_at, 0, 1.8, vec3(3, 0, 0), 1.8)
    local p2 = character.simulate(walker, walker_at, 0, 1.8, vec3(3, 0, 0), 1.8)
    test.near(p1.x, 15.05, 0.005, "character.simulate walks")
    test.check(p1 == p2 and type(fall) == "number" and height > 1.7 and type(grounded) == "boolean", "character.simulate again")
    test.check(not bounce.set_state(99, 1), "bounce.set_state knows no such state")
    test.check(bounce.add_state(vec3(0, 1, 0), 1) == nil, "bounce.add_state needs open rooms")
    for _ = 1, 30 do p1, fall, height, grounded = character.simulate(walker, p1, fall, 1.8, vec3(0, 0, 0), 1.8) end -- down to the floor
    test.check(grounded, "character.simulate lands")
    local _, up = character.simulate(walker, p1, fall, 1.8, vec3(0, 0, 0), 1.8, 4.5)
    test.check(up > 4 and character.simulate(walker, p1, fall, 1.8, vec3(0, 0, 0), 1.8).y < 0.1, "character.simulate jumps when asked to")
    walker:destroy()

    -- ---------------------------------------------------------------- lifecycle, collisions
    test.check(self.created, "on_create ran")
    test.check(self.updates > 10, "on_update runs every frame")
    test.check(scene.find("Bouncer"):script().collisions > 0, "on_collision callback")
    test.check(time.elapsed() > start, "time advances")
    test.check(test.failures() == 0, "no failures so far")
    test.complete()
end

function FeatureTest:on_create()
    self.created = true
    self.updates = 0
    self.stims = {}
    self.sequence = H.sequence(function() run(self) end)
end

function FeatureTest:on_stim(name, intensity, source)
    self.stims[name] = intensity
end

function FeatureTest:on_update(dt)
    self.updates = self.updates + 1
    self.sequence(dt)
end

function FeatureTest:on_destroy()
    log.info("feature test runner destroyed")
end

return FeatureTest
