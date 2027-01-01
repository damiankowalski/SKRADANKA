-- When a duellist's foot falls, on what and how loud, from where he is each time. The server asks for both players and tells
-- the other one what he hears; a client asks for its own player, who hears himself at once. They fall when the feet of his figure
-- do (Shared/Locomotion.lua): the same rhythm at the same speed, from the same foot.
local Locomotion = require("Scripts/Shared/Locomotion")
local Move = require("Scripts/Pvp/Move")
local Noises = require("Scripts/AI/Noises")
local Rules = require("Scripts/Pvp/Rules")

local Steps = {}
Steps.__index = Steps

local REST = 0.12            -- seconds he stands before he sets off anew, from the left foot
local LEAST, MOST = 0.35, 1.05 -- of a step: none is heard sooner after the last one, nor does he get further without one, however he stops and starts
local STILL, JUMP = 0.2, 12 -- m/s: slower he stands, faster he was put there

function Steps.new(entity, role) return setmetatable({ entity = entity, role = role, way = 0 }, Steps) end

function Steps:loudness_of(state)
    local material, modifier = Noises.surface_under(self.entity)
    return material, Noises.footsteps[Move.gait(self.role, self.speed or 0, Move.is_crouched(state))].loudness + modifier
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
        self.last, self.phase, self.gait = state.position, nil, nil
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
        self.stood = (self.stood or 0) + dt
        if self.stood > REST then self.phase, self.gait = nil, nil end
        return nil
    end
    self.speed = self.speed and self.speed + (speed - self.speed) * math.min(1, dt * 15) or speed
    self.stood, self.way = 0, self.way + way
    local clip = Locomotion.clip(Move.keep_gait(self, dt, self.role, speed, Move.is_crouched(state)))
    local cycle = Locomotion.cycle(clip, speed)
    local before = self.phase or Locomotion.start(clip)
    local phase = before + way / cycle
    self.phase = phase % 1
    local came_down, steps = phase // 0.5 > before // 0.5, self.way / cycle * 2
    if not (came_down and steps >= LEAST) and steps < MOST then return nil end
    self.way = 0
    local material, loudness = self:loudness_of(state)
    loudness = loudness + (self.role == "guard" and Rules.guard_noise or 0)
    if loudness <= 0 then return nil end
    return material, math.min(loudness, 10)
end

return Steps
