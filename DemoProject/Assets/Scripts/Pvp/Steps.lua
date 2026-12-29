-- When a duellist's foot falls, on what and how loud, from where he is each time. The server asks for both players and tells
-- the other one what he hears; a client asks for its own player, who hears himself at once.
local Move = require("Scripts/Pvp/Move")
local Noises = require("Scripts/AI/Noises")
local Rules = require("Scripts/Pvp/Rules")

local Steps = {}
Steps.__index = Steps

local STRIDE = { crouch = 0.7, walk = 0.8, run = 1.05, sprint = 1.4 } -- metres
local STILL, JUMP = 0.2, 12 -- m/s: slower he stands, faster he was put there

function Steps.new(entity, role) return setmetatable({ entity = entity, role = role, way = 0 }, Steps) end

local function gait_of(state, speed, role)
    if Move.is_crouched(state) then return "crouch" end
    if role == "guard" then speed = speed / Rules.guard_factor end
    return speed > (Rules.run_speed + Rules.sprint_speed) / 2 and "sprint" or speed > (Rules.walk_speed + Rules.run_speed) / 2 and "run" or "walk"
end

function Steps:loudness_of(state)
    local material, modifier = Noises.surface_under(self.entity)
    return material, Noises.footsteps[gait_of(state, self.speed or 0, self.role)].loudness + modifier
end

-- He is back on the ground: loud by how fast he fell, as in the game for one, and never less than the step he would have made
-- there, so that nobody is quieter for hopping instead of running.
function Steps:land(state, fall_speed)
    local loudness, material = Noises.landing_loudness(self.entity, fall_speed)
    if not material then return nil end
    self.way = 0
    if (self.speed or 0) > STILL then loudness = math.max(loudness, select(2, self:loudness_of(state))) end
    loudness = loudness + (self.role == "guard" and Rules.guard_noise or 0)
    if loudness <= 0 then return nil end
    return material, math.min(loudness, 10)
end

-- dt seconds later he is in this state. Returns the floor's material and the loudness when a foot has fallen.
function Steps:update(state, dt)
    if state.grounded == false then
        self.falling = math.max(self.falling or 0, -state.fall)
        self.last = state.position
        return nil
    elseif self.falling then
        local fall_speed = self.falling
        self.falling, self.last = nil, state.position
        local material, loudness = self:land(state, fall_speed)
        if material then return material, loudness end
    end
    local last = self.last or state.position
    self.last = state.position
    local moved = state.position - last
    local way = vec3(moved.x, 0, moved.z):length()
    local speed = dt > 0 and way / dt or 0
    if speed < STILL or speed > JUMP then
        if speed > JUMP then self.way = 0 end
        return nil
    end
    self.speed = self.speed and self.speed + (speed - self.speed) * math.min(1, dt * 15) or speed
    self.way = self.way + way
    if self.way < STRIDE[gait_of(state, self.speed, self.role)] then return nil end
    self.way = 0
    local material, loudness = self:loudness_of(state)
    loudness = loudness + (self.role == "guard" and Rules.guard_noise or 0)
    if loudness <= 0 then return nil end
    return material, math.min(loudness, 10)
end

return Steps
