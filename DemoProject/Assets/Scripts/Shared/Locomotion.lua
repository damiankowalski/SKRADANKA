-- How a character's legs and trunk move, the same for the thief, the watch and both duellists: from his stance, his gait and
-- his velocity it picks the clip, the rhythm of his steps and their length, plants his feet and leans him into it. A picture
-- only: nothing here moves him, and nothing that decides (guards, blows) reads it, but for the length of a duellist's steps
-- (Locomotion.cycle), by which the server of the duel reckons when they are heard (Scripts/Pvp/Steps.lua).
local Clips = require("Scripts/AI/Clips")

local Locomotion = {}
Locomotion.__index = Locomotion

local STILL = 0.2       -- m/s: slower he stands
local BLEND = 0.2       -- seconds from one clip to the next
-- The run is the jog made calmer (Run), the sprint the jog itself: never the library's sprint (the owner, 2026-12-02), which
-- only the watch's chase uses.
local GAITS = { walk = "Walk", run = "Run", sprint = "Jog" }
local RUNNING = { Run = true, Jog = true, Sprint = true }

-- Steps a minute at a speed (m/s), as people take them: walking 1.0 m/s 101, 1.32 m/s 118, 1.87 m/s 141; running 3.49 m/s 157,
-- 5.17 m/s 176 (Dorn et al. 2012). In between and beyond on straight lines. The rest of the speed is the length of the steps.
local WALKING = { { 0.2, 60 }, { 0.5, 76 }, { 1.0, 101 }, { 1.32, 118 }, { 1.87, 141 }, { 2.5, 158 } }
local RUNNERS = { { 1.5, 143 }, { 2.0, 148 }, { 3.49, 157 }, { 5.17, 176 }, { 6.0, 186 } }
local SHORTEST, LONGEST = 0.5, 1.2 -- the strides against the clip's own; beyond, the rhythm gives way instead of the feet sliding

-- The lean: into what speeds him up, back when he brakes, into the turn. His speed changes at once (Player.lua, Move.lua); what
-- he leans by is that change spread over a moment, as a body would take it.
local SPREAD = 0.14                     -- seconds
local LEAN = 0.5                        -- of the angle that would balance him
local FORWARD, BACK, SIDE = 12, 8, 8    -- degrees at most
local CATCH_UP = 0.15                   -- at most this much quicker or slower than his own rhythm, to step on what is heard
local ALONG = 0.8                       -- cosine: going further off the way he faces than that (side steps while he aims) the feet are not planted

local function at(curve, speed)
    if speed <= curve[1][1] then return curve[1][2] end
    for i = 2, #curve do
        local a, b = curve[i - 1], curve[i]
        if speed <= b[1] then return a[2] + (b[2] - a[2]) * (speed - a[1]) / (b[1] - a[1]) end
    end
    return curve[#curve][2]
end

function Locomotion.cadence(clip, speed)
    return at(RUNNING[clip] and RUNNERS or WALKING, speed)
end

-- A gait clip's playback rate and stride for a speed: a foot on the ground moves back at exactly that speed.
function Locomotion.fit(clip, speed)
    local gait = Clips[clip]
    local steps = Locomotion.cadence(clip, speed) / 60             -- a second
    local stride = speed / (gait.ground_speed * gait.duration * steps / 2) -- two steps a cycle
    stride = math.max(SHORTEST, math.min(LONGEST, stride))
    return speed / (gait.ground_speed * stride), stride
end

-- The clip of a gait: "walk", "run", "sprint" or "crouch".
function Locomotion.clip(gait) return gait == "crouch" and "Crouch_Walk" or GAITS[gait] or "Walk" end

-- How far he goes in a clip's whole cycle, two steps, at a speed.
function Locomotion.cycle(clip, speed)
    local _, stride = Locomotion.fit(clip, math.max(speed, STILL))
    return Clips[clip].ground_speed * stride * Clips[clip].duration
end

-- Where in a gait's cycle he sets off from standing: on his left foot, in the middle of its time on the ground. The right one
-- comes down at 0.5, the left one at 0.
function Locomotion.start(clip) return Clips[clip].contact / 2 end

-- model: the entity with the Animator.
function Locomotion.new(model)
    return setmetatable({ model = model, smooth = vec3(0, 0, 0) }, Locomotion)
end

-- A step of his was heard just now: over the next one or two the nearest foot is brought to come down on the sound, by quicker and
-- shorter steps or slower and longer ones, so that it slides no more than before.
function Locomotion:heard()
    local gait = self.clip and Clips[self.clip]
    if not gait or gait.ground_speed <= 0 or not anim.is_playing(self.model, self.clip) then return end
    self.ahead = (anim.phase(self.model) * 2 + 0.5) % 1 - 0.5
end

-- How much quicker than his own rhythm he steps in this frame; 1 unless a sound was off his feet.
function Locomotion:hurry(rate, gait)
    if not self.ahead then return 1 end
    local hurry = 1 - math.max(-CATCH_UP, math.min(CATCH_UP, self.ahead))
    self.ahead = self.ahead + (hurry - 1) * rate * time.delta() / gait.duration * 2
    if math.abs(self.ahead) < 0.01 then self.ahead = nil end
    return hurry
end

-- One clip for this frame, called every frame he moves by himself. velocity: his (vec3, m/s); forward: the way he faces.
-- blend: seconds from the clip before (default BLEND); planted: his feet stand, or step over, while the rest of him moves.
function Locomotion:move(clip, velocity, forward, blend, planted)
    local flat = vec3(velocity.x, 0, velocity.z)
    local speed = flat:length()
    local gait = Clips[clip] and Clips[clip].ground_speed > 0 and Clips[clip]
    if clip ~= self.clip or not anim.is_playing(self.model, clip) then
        local from = nil
        if gait then
            -- From a gait the feet go on in step; from standing the left one is the one he stands on.
            local before = self.clip and Clips[self.clip]
            local going = before and before.ground_speed > 0 and anim.is_playing(self.model, self.clip)
            from = going and "in_step" or gait.contact / 2
        end
        if planted then anim.play(self.model, clip, blend or BLEND, true, from, true) else anim.play(self.model, clip, blend or BLEND, true, from) end
        self.clip = clip
        if not (from == "in_step") then self.ahead = nil end
    end

    if gait then
        local rate, stride = Locomotion.fit(clip, math.max(speed, STILL))
        local hurry = self:hurry(rate, gait)
        rate, stride = rate * hurry, stride / hurry
        local along = speed > 0 and flat:dot(forward) / speed or 1
        anim.set_speed(self.model, along < -ALONG and -rate or rate) -- backwards: the same steps the other way round
        anim.set_stride(self.model, stride, math.abs(along) > ALONG and gait.contact or 0)
    else
        anim.set_speed(self.model, 1.0)
    end

    local dt = time.delta()
    if dt <= 0 then return end
    local change = (flat - self.smooth) * (1 / SPREAD)
    self.smooth = self.smooth + (flat - self.smooth) * (1 - math.exp(-dt / SPREAD))
    local right = vec3(-forward.z, 0, forward.x)
    local function degrees(push) return math.deg(math.atan(push / 9.81)) * LEAN end
    anim.set_lean(self.model, math.max(-BACK, math.min(FORWARD, degrees(change:dot(forward)))),
        math.max(-SIDE, math.min(SIDE, degrees(change:dot(right)))))
end

-- From his stance and gait. how: { velocity, forward, grounded, crouched (he is, or is on his way down), gait ("walk", "run",
-- "sprint"), stance (seconds until he is down or up: his body takes as long) }.
function Locomotion:play(how)
    local moving = vec3(how.velocity.x, 0, how.velocity.z):length() > STILL
    local clip = "Idle"
    if not how.grounded then
        clip = "Jump"
    elseif how.crouched then
        clip = moving and "Crouch_Walk" or "Crouch_Idle"
    elseif moving then
        clip = GAITS[how.gait] or "Walk"
    end
    local changes = how.grounded and how.crouched ~= self.crouched
    self.crouched = how.crouched
    self:move(clip, how.velocity, how.forward, math.max(BLEND, how.stance or 0), changes and not moving)
    return clip
end

return Locomotion
