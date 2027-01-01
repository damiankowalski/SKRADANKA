-- How a duellist looks on a client's screen: his model turned and animated after a shown state (Client.lua). Nothing here
-- is a part of the rules, and the server has no use for it.
local Lean = require("Scripts/Shared/Lean")
local Locomotion = require("Scripts/Shared/Locomotion")
local Move = require("Scripts/Pvp/Move")
local Props = require("Scripts/AI/Props")

local Avatar = {}
Avatar.__index = Avatar

local FOLLOW = 40        -- per second: how fast his legs take up a new speed, which he has at once
local BODY_TURN = 720    -- degrees a second the model turns at most; a picture only, the view and the blows do not wait for it
local STRIKES = { guard = { clip = "Sword_Attack", rate = 1.8, time = 0.8 }, thief = { clip = "Takedown", rate = 1.2, time = 0.7 } }
local POSES = { -- what he does instead of standing and walking; dead and stunned are played once and held
    dead = { clip = "Death", rate = 1.3, loop = false },
    stunned = { clip = "Fixing_Kneeling", rate = 0.4, loop = true },
    stashing = { clip = "Interact", rate = 1, loop = true },
}

function Avatar.new(entity, role)
    local self = setmetatable({ entity = entity, role = role, velocity = vec3(0, 0, 0), busy = 0, pose = "normal" }, Avatar)
    for _, child in ipairs(entity:children()) do
        if child:get_name() == "Model" then self.model = child end
    end
    self.legs = self.model and Locomotion.new(self.model)
    if self.model then -- the model's own yaw under the entity, for the lean's tilt on top of it (as Scripts/Player.lua)
        local f, e = self.model:forward(), entity:forward()
        self.model_yaw = math.deg(math.atan(-f.x, -f.z)) - math.deg(math.atan(-e.x, -e.z))
    end
    if self.model and role == "guard" then
        local sheathed = Props.find(self.model, "Sword")
        if sheathed then Props.show(sheathed, false) end
        Props.hang(self.model, "sword", "hand_r", "DrawnSword"):set_parent(self.model)
    elseif self.model then
        local blackjack = Props.find(self.model, "Blackjack")
        if blackjack then Props.move(blackjack, self.model, "hand_r") end
    end
    return self
end

-- How far the dark takes him (Light:blackness), all of him alike.
function Avatar:darken(blackness)
    blackness = math.floor(blackness * 50 + 0.5) / 50
    if self.blackness == blackness then return end
    self.blackness = blackness
    local function set(entity)
        if entity:has("Mesh") then entity:set("Mesh", { Blackness = blackness }) end
        for _, child in ipairs(entity:children()) do set(child) end
    end
    set(self.entity)
end

function Avatar:show(visible)
    if self.visible == visible then return end
    self.visible = visible
    local function set(entity)
        -- The scabbard stays hidden while the sword is drawn.
        if entity:has("Mesh") then entity:set("Mesh", { Visible = visible and not (self.role == "guard" and entity:get_name() == "Sword") }) end
        for _, child in ipairs(entity:children()) do set(child) end
    end
    set(self.entity)
end

function Avatar:strike()
    if not self.model then return end
    local strike = STRIKES[self.role]
    anim.play(self.model, strike.clip, 0.08, false)
    anim.set_speed(self.model, strike.rate)
    self.busy = strike.time
end

-- yaw: where he looks, in degrees.
function Avatar:update(dt, shown, yaw, pose)
    if self.blows and shown.blows ~= self.blows and shown.blows ~= 0 then self:strike() end
    self.blows = shown.blows
    local last = self.last or shown.position
    self.last = shown.position
    local step = vec3(shown.position.x - last.x, 0, shown.position.z - last.z)
    local speed = dt > 0 and step:length() / dt or 0
    if speed > 12 then speed = 0 end -- put somewhere else, not walked there
    local velocity = speed > 0 and step * (1 / dt) or vec3(0, 0, 0)
    self.velocity = self.velocity + (velocity - self.velocity) * math.min(dt * FOLLOW, 1)
    self.entity:set_position(shown.position)

    -- The feet point where he goes, or where he looks when he stands.
    if pose ~= "dead" then
        local wanted = yaw
        if speed > 0.3 and self.busy <= 0 and (shown.lean or 0) == 0 then wanted = math.deg(math.atan(-step.x, -step.z)) end
        self.yaw = self.yaw or wanted
        local off, most = (wanted - self.yaw + 180) % 360 - 180, BODY_TURN * dt
        self.yaw = self.yaw + math.max(-most, math.min(most, off))
        self.entity:set_rotation(vec3(0, self.yaw, 0))
    end

    if not self.model then return end
    local lean = pose == "normal" and shown.lean or 0
    if lean ~= self.lean then
        self.lean = lean
        self.model:set_rotation(vec3(0, self.model_yaw, -Lean.tilt(lean, shown.height)))
    end
    local held = POSES[pose]
    if held then
        if self.pose ~= pose then
            anim.play(self.model, held.clip, 0.15, held.loop)
            anim.set_speed(self.model, held.rate)
        end
        self.pose, self.busy = pose, 0
        return
    end
    self.pose = "normal"
    self.busy = math.max(self.busy - dt, 0)
    if self.busy > 0 then return end
    local crouched = Move.is_crouched(shown)
    local pace = self.velocity:length()
    if pace < 0.2 then self.gait = nil else Move.keep_gait(self, dt, self.role, pace, crouched) end
    self.legs:play({ velocity = self.velocity, forward = self.entity:forward(), grounded = shown.grounded ~= false,
        crouched = crouched, gait = self.gait })
end

-- A step of his is heard now: his feet keep to it.
function Avatar:step_heard()
    if self.legs and self.busy <= 0 and self.pose == "normal" then self.legs:heard() end
end

return Avatar
