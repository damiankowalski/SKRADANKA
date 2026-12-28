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

-- dt seconds later he is in this state. Returns the floor's material and the loudness when a foot has fallen.
function Steps:update(state, dt)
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
    local gait = gait_of(state, self.speed, self.role)
    if self.way < STRIDE[gait] then return nil end
    self.way = 0
    local material, modifier = Noises.surface_under(self.entity)
    local loudness = Noises.footsteps[gait].loudness + modifier + (self.role == "guard" and Rules.guard_noise or 0)
    if loudness <= 0 then return nil end
    return material, math.min(loudness, 10)
end

return Steps
