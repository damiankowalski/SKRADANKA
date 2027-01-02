-- The noise table: how loud things are on the 0-10 scale guards hear (docs/Perception.md).
--
--   loudness  carries   example
--      1       ~2 m     sneaking on stone
--      3       ~4 m     walking, a quiet crack
--      5       ~8 m     running on stone
--      7      ~16 m     running on a metal grate
--      9      ~32 m     a metal bucket dropped on cobbles
--     10      ~45 m     an explosion
--
-- A guard reacts in proportion to what reaches him (after distance, walls and paths around
-- them): below 4 he stops and looks, 4-6 he walks over, 7-8 he searches the area, 9-10 he
-- raises the alarm; the reaction lasts 90 s * (strength / 10)^2. Every value here is a knob.

local Noises = {}

-- Footsteps on a neutral floor; the Surface.NoiseModifier of the floor underneath is added
-- (carpet -2, grass -1, moss -3, wood +0.5, metal grate +2.5; gravel 0 for now, its own sound).
Noises.footsteps = {
    crouch = { loudness = 1.0, interval = 0.6, volume = 0.12 },
    walk = { loudness = 3.0, interval = 0.5, volume = 0.35 },
    run = { loudness = 5.0, interval = 0.35, volume = 0.7 },
    sprint = { loudness = 6.0, interval = 0.28, volume = 0.8 },
}

-- Landing after a jump or a fall: loudness per m/s of falling speed (a 1.3 m drop is ~5 m/s).
Noises.fall = { per_speed = 1.0, minimum_speed = 3.0, volume = 0.6 }

-- The soft step (Tools/AudioGen footstep_soft, the owner accepted all seven on 2026-12-01).
local SOFT_STEPS = {}
for i = 1, 7 do SOFT_STEPS[i] = string.format("Audio/Generated/Footstep_Soft_%02d.wav", i) end

-- Footstep clips by floor material (anything else uses the stone step). A clip anywhere in this file may be a
-- list of variants (generated ones: Audio/Generated, Tools/AudioGen): each play picks one of them.
Noises.footstep_clips = {
    Stone = { "Audio/Generated/Footstep_01.wav", "Audio/Generated/Footstep_02.wav", "Audio/Generated/Footstep_03.wav",
        "Audio/Generated/Footstep_04.wav", "Audio/Generated/Footstep_05.wav" },
    Gravel = { "Audio/Generated/Footstep_Gravel_01.wav", "Audio/Generated/Footstep_Gravel_02.wav" },
    Metal = { "Audio/Generated/Footstep_Metal_01.wav", "Audio/Generated/Footstep_Metal_02.wav",
        "Audio/Generated/Footstep_Metal_03.wav" },
    Wood = { "Audio/Generated/Footstep_Wood_01.wav", "Audio/Generated/Footstep_Wood_02.wav",
        "Audio/Generated/Footstep_Wood_03.wav", "Audio/Generated/Footstep_Wood_04.wav" },
    -- Carpet, grass and moss share one soft step; each floor's NoiseModifier sets its volume (above).
    Carpet = SOFT_STEPS,
    Grass = SOFT_STEPS,
    Moss = SOFT_STEPS,
}

-- Named one-off noises: Noises.emit("Bucket", position, source).
Noises.sounds = {
    Crack = { loudness = 3, clip = "Audio/Footstep_Wood.wav", volume = 0.4 }, -- a twig, a creaking board
    Knife = { loudness = 5, clip = "Audio/Knife.wav", volume = 0.8 },         -- a knife dropped on a stone floor
    Pot = { loudness = 6, clip = "Audio/Clang.wav", volume = 0.7 },           -- a pot banged on the stove
    Blackjack = { loudness = 3, clip = "Audio/Thud.wav", volume = 0.7 },      -- a blackjack on a helmet
    Rustle = { loudness = 1.5, clip = "Audio/Footstep_Soft.wav", volume = 0.5 }, -- lifting a body
    BodyDrop = { loudness = 2.5, clip = "Audio/Thud.wav", volume = 0.5 },     -- putting a body down
    Bell = { loudness = 10, clip = "Audio/Bell.wav", volume = 1.0 },          -- the alarm bell
    Bow = { loudness = 3, clip = "Audio/Generated/Crossbow_Shot_01.wav", volume = 0.6 },             -- a crossbow shot, the same for every bolt
    Reload = { loudness = 1, clip = "Audio/Generated/Crossbow_Reload_01.wav", volume = 0.4 },       -- the crossbow's string caught again
    Switch = { loudness = 2, clip = "Audio/Click.wav", volume = 0.5 },        -- a light switch flipped
    Flint = { loudness = 2, clip = "Audio/Click.wav", volume = 0.5 },         -- the thief's flint and steel struck (about 3 m)
    Moss = { loudness = 1, clip = "Audio/Generated/Impact_Moss_01.wav", volume = 0.7 }, -- a moss arrow bursting (the owner: 40% louder)
    DoorOpen = { loudness = 3, volume = 0.6, clip = {                          -- hinges creaking
        "Audio/Generated/Door_01.wav", "Audio/Generated/Door_02.wav", "Audio/Generated/Door_03.wav" } },
    DoorShut = { loudness = 4, volume = 0.6, clip = {                          -- a door falling shut
        "Audio/Generated/Door_Shut_01.wav", "Audio/Generated/Door_Shut_02.wav", "Audio/Generated/Door_Shut_03.wav",
        "Audio/Generated/Door_Shut_04.wav", "Audio/Generated/Door_Shut_05.wav" } },
    Unlock = { loudness = 2, clip = "Audio/Generated/Iron_Bolt_01.wav", volume = 0.6 }, -- a key turned, the bolt drawn
    Pick = { loudness = 1, clip = "Audio/Click.wav", volume = 0.2 },          -- a pin set while picking
    PickSlip = { loudness = 2, clip = "Audio/Click.wav", volume = 0.5 },      -- the pick slipping: a wrong key
    Shout = { loudness = 8 },
    Bucket = { loudness = 9, clip = "Audio/Clang.wav", volume = 1.0 },
    Explosion = { loudness = 10, clip = "Audio/Explosion.wav", volume = 1.0 },
}

-- Bolts (the owner, 2026-12-02): one shot for every bolt (Noises.sounds.Bow); the plain bolt sounds like what it
-- strikes (arrow_clips by the struck Surface's Material, stone for anything else hard), a special bolt like its glass
-- vial bursting, wherever it lands (bursts). Sounds from ElevenLabs (Tools/AudioGen/eleven.py), chosen by the owner.
Noises.arrow_clips = {
    Metal = "Audio/Generated/Impact_Metal_01.wav",
    Wood = "Audio/Generated/Impact_Wood_01.wav",
    Stone = "Audio/Generated/Impact_Stone_01.wav",
}
Noises.bursts = {
    Water = "Audio/Generated/Impact_Water_01.wav",
    Fire = "Audio/Generated/Impact_Fire_01.wav",
    Gas = "Audio/Generated/Impact_Gas_01.wav",
    Moss = "Audio/Generated/Impact_Moss_01.wav",
}

local function clamp(value, low, high) return math.max(low, math.min(high, value)) end

-- One clip out of a clip or a list of variants (the scene's seeded math.random picks; a single clip draws nothing).
-- The last one picked is kept in Noises.last_clip (the audio lab shows which variant played).
function Noises.clip(clip)
    local picked = clip
    if type(clip) == "table" then picked = #clip <= 1 and clip[1] or clip[math.random(#clip)] end
    Noises.last_clip = picked
    return picked
end

-- Material and noise modifier of the floor under an entity ("Stone", 0 without a Surface).
function Noises.surface_under(entity)
    local hit = physics.raycast(entity:get_position() + vec3(0, 0.3, 0), vec3(0, -1, 0), 1.0, entity)
    if hit and hit.entity and hit.entity:has("Surface") then
        local surface = hit.entity:get("Surface")
        return surface.Material, surface.NoiseModifier
    end
    return "Stone", 0
end

-- One footstep of the given gait ("crouch", "walk", "run", "sprint"); returns its loudness and material.
function Noises.footstep(entity, gait)
    local step = Noises.footsteps[gait] or Noises.footsteps.walk
    local material, modifier = Noises.surface_under(entity)
    local loudness = clamp(step.loudness + modifier, 0, 10)
    local feet = entity:get_position()
    if loudness > 0 then ai.emit_noise(feet, loudness, entity, "Footstep." .. material) end
    -- What the player hears follows what the guards hear.
    local volume = step.volume * clamp(1 + modifier * 0.25, 0.2, 2.0)
    audio.play_at(Noises.clip(Noises.footstep_clips[material] or Noises.footstep_clips.Stone), feet, volume)
    return loudness, material
end

-- One step of somebody of the household, for the player's ears only: the guards know each other's steps, so nothing is
-- told to them. `picks` is the walker's own row of numbers for the variants (never the scene's math.random: the steps
-- the player hears must not change what the guards do).
Noises.others_steps = {
    walk = { stride = 0.75, volume = 0.45 },
    run = { stride = 1.15, volume = 0.85, speed = 2.6 }, -- from this speed (m/s) he runs
}

function Noises.others_step(entity, running, picks)
    local step = running and Noises.others_steps.run or Noises.others_steps.walk
    local material, modifier = Noises.surface_under(entity)
    local clips = Noises.footstep_clips[material] or Noises.footstep_clips.Stone
    picks.state = (picks.state * 1103515245 + 12345) % 2147483648
    local index = 1 + (picks.state // 65536) % #clips
    if index == picks.last then index = 1 + index % #clips end
    picks.last = index
    audio.play_at(clips[index], entity:get_position(), step.volume * clamp(1 + modifier * 0.25, 0.2, 2.0))
    return material
end

-- Landing with the given downward speed (m/s); returns the loudness (0 for soft landings).
function Noises.landing(entity, fall_speed)
    if fall_speed < Noises.fall.minimum_speed then return 0 end
    local material, modifier = Noises.surface_under(entity)
    local loudness = clamp(fall_speed * Noises.fall.per_speed + modifier, 0, 10)
    local feet = entity:get_position()
    ai.emit_noise(feet, loudness, entity, "Landing." .. material)
    audio.play_at(Noises.clip(Noises.footstep_clips[material] or Noises.footstep_clips.Stone), feet, Noises.fall.volume)
    return loudness
end

-- An arrow striking something: base loudness plus the struck surface's modifier (the surface of
-- the object hit, or of its parent). `clip`: a special bolt's own sound instead of the surface's. Returns the loudness.
Noises.arrow = { loudness = 3.5, clip = "Audio/Footstep_Wood.wav", volume = 0.6 }

function Noises.arrow_impact(position, struck, source, clip)
    local material, modifier = "Stone", 0
    local entity = struck
    while entity do
        if entity:has("Surface") then
            local surface = entity:get("Surface")
            material, modifier = surface.Material, surface.NoiseModifier
            break
        end
        entity = entity:parent()
    end
    local loudness = clamp(Noises.arrow.loudness + modifier, 0, 10)
    if loudness > 0 then ai.emit_noise(position, loudness, source, "Arrow." .. material) end
    -- Soft floors (carpet, grass, moss) muffle the bolt into their own soft step; hard ones have a strike of their own.
    clip = clip or Noises.arrow_clips[material] or Noises.footstep_clips[material] or Noises.arrow_clips.Stone
    audio.play_at(Noises.clip(clip), position, Noises.arrow.volume)
    return loudness
end

-- A named noise from Noises.sounds; returns its loudness (errors on unknown names). `clip` plays instead of the
-- sound's own (a door in the audio lab that always plays one variant); the loudness stays the sound's.
function Noises.emit(name, position, source, clip)
    local sound = Noises.sounds[name]
    if not sound then error("unknown noise '" .. tostring(name) .. "'") end
    ai.emit_noise(position, sound.loudness, source, name)
    clip = clip or sound.clip
    if clip then audio.play_at(Noises.clip(clip), position, sound.volume or 1.0) end
    return sound.loudness
end

-- The same sound with nothing for the guards to hear: the household's own doors and chores.
function Noises.sound(name, position, clip)
    local sound = Noises.sounds[name]
    if not sound then error("unknown noise '" .. tostring(name) .. "'") end
    clip = clip or sound.clip
    if clip then audio.play_at(Noises.clip(clip), position, sound.volume or 1.0) end
    return sound.loudness
end

return Noises
