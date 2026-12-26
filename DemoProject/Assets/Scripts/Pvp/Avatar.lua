-- How a duellist looks on a client's screen: his model turned and animated after a shown state (Client.lua). Nothing here
-- is a part of the rules, and the server has no use for it.
local Clips = require("Scripts/AI/Clips")
local Rules = require("Scripts/Pvp/Rules")

local Avatar = {}
Avatar.__index = Avatar

local BODY_TURN = 720    -- degrees a second the body turns after its feet
local MAX_RATE = 1.9     -- the fastest a clip plays (the guard's sprint is faster than the thief's)
local CATCH_TIME = 0.6   -- seconds the grab is shown

function Avatar.new(entity)
    local self = setmetatable({ entity = entity, speed = 0, busy = 0 }, Avatar)
    for _, child in ipairs(entity:children()) do
        if child:get_name() == "Model" then self.model = child end
    end
    return self
end

function Avatar:show(visible)
    if self.visible == visible then return end
    self.visible = visible
    local function set(entity)
        if entity:has("Mesh") then entity:set("Mesh", { Visible = visible }) end
        for _, child in ipairs(entity:children()) do set(child) end
    end
    set(self.entity)
end

function Avatar:grab()
    if not self.model then return end
    anim.play(self.model, "Catch", 0.08, false)
    anim.set_speed(self.model, 1.4)
    self.busy = CATCH_TIME
end

function Avatar:update(dt, shown)
    local last = self.last or shown.position
    self.last = shown.position
    local step = vec3(shown.position.x - last.x, 0, shown.position.z - last.z)
    local speed = dt > 0 and step:length() / dt or 0
    if speed > 12 then speed = 0 end -- put somewhere else, not walked there
    self.speed = self.speed + (speed - self.speed) * math.min(dt * 15, 1)
    self.entity:set_position(shown.position)

    -- The feet point where he goes, or where he looks when he stands.
    local wanted = shown.yaw
    if speed > 0.3 then wanted = Rules.units(math.deg(math.atan(-step.x, -step.z))) end
    self.yaw = self.yaw or wanted
    local turn, most = Rules.degrees(Rules.turn(math.floor(self.yaw), math.floor(wanted))), BODY_TURN * dt
    self.yaw = (self.yaw + Rules.units(math.max(-most, math.min(most, turn)))) % Rules.UNITS
    self.entity:set_rotation(vec3(0, Rules.degrees(self.yaw), 0))

    if not self.model then return end
    self.busy = math.max(self.busy - dt, 0)
    if self.busy > 0 then return end
    local clip = "Idle"
    if shown.height < (Rules.stand_height + Rules.crouch_height) / 2 then
        clip = self.speed > 0.2 and "Crouch_Walk" or "Crouch_Idle"
    elseif self.speed > 4.2 then
        clip = "Jog"
    elseif self.speed > 2.3 then
        clip = "Run"
    elseif self.speed > 0.2 then
        clip = "Walk"
    end
    anim.play(self.model, clip, 0.2, true)
    local ground = Clips[clip].ground_speed
    anim.set_speed(self.model, ground > 0 and math.max(0.5, math.min(self.speed / ground, MAX_RATE)) or 1)
end

return Avatar
