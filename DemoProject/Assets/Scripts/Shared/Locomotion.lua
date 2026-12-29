-- Which clip a character's legs play and how fast, the same in both games: from his stance, his gait ("walk", "run", "sprint")
-- and his speed over the ground. The run is the jog with a shorter stride (Run), the sprint the jog itself: never the library's
-- sprint (the owner, 2026-12-02).
local Clips = require("Scripts/AI/Clips")

local Locomotion = {}

local STILL = 0.2      -- m/s: slower he stands
local BLEND = 0.2      -- seconds from one clip to the next
local GAITS = { walk = "Walk", run = "Run", sprint = "Jog" }

-- how: { speed (m/s over the ground), grounded, crouched, gait, max_rate (the fastest a clip plays) }. A clip's rate follows the
-- speed (each clip's own in Scripts/AI/Clips.lua), clamped so that it never looks frantic or slow-motion.
function Locomotion.play(model, how)
    local moving = how.speed > STILL
    local clip = "Idle"
    if not how.grounded then
        clip = "Jump"
    elseif how.crouched then
        clip = moving and "Crouch_Walk" or "Crouch_Idle"
    elseif moving then
        clip = GAITS[how.gait] or "Walk"
    end
    anim.play(model, clip, BLEND, true)
    local ground = moving and Clips[clip].ground_speed or 0
    anim.set_speed(model, ground > 0 and math.max(0.5, math.min(how.speed / ground, how.max_rate)) or 1.0)
    return clip
end

return Locomotion
