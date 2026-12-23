-- The leftovers cart (docs/research/MissionOne.md, "The way out"): a hiding place, and the way out of the manor. The
-- thief climbs in with F and lies under the scraps, out of everyone's sight; F again climbs out. A bell
-- (Scripts/World/CartBell.lua) has a calm guard come and push it along its route to the gate (Scripts/AI/Haul.lua). With
-- the thief in it the gate opens, the picture fades and the mission is over; without him the guard leaves it there.
--
-- * Climbing in under someone's eyes does not hide him: a guard who sees it comes and pulls him out (witnesses).
-- * A mission lets him in only once its other objectives are done; without a mission he may always hide.
-- * A guard called away (a noise, a body) lets go of it where it stands; once someone is calm again, he goes on.

local Mission = require("Scripts/Mission/Mission")

local Cart = {
    Properties = {
        label = "leftovers cart",
        route = "",           -- comma separated entity names it is pushed along; the last is at the gate
        gate = "",            -- the gate's leaves (Scripts/World/Gate.lua), comma separated
        push_speed = 1.0,
        grip = 1.72,          -- metres from the wheels back to where the one who pushes it stands
        call_delay = 7.0,     -- seconds before anyone stirs for the bell: time to walk from it and climb in
        call_reach = 60.0,    -- walking metres within which a guard comes for the bell
        eye = 1.22,           -- the height the thief looks out from, just over the scraps
        fade_time = 1.6,
    }
}

local LOOK_AHEAD = 1.3       -- metres: the cart steers for the point this far along its route
local GATE_REACH = 7.0       -- metres before the route's end where the gate starts to open
local CALL_EVERY = 1.0       -- seconds between looks for a free guard
local SEEN = 1.0             -- ai.visibility's stimulus from which an eye has made him out

local function flat(v) return vec3(v.x, 0, v.z) end

local function entities(list)
    local found = {}
    for name in string.gmatch(list, "[^,%s]+") do
        local entity = scene.find(name)
        if entity then found[#found + 1] = entity else log.warn("Cart: '" .. name .. "' not found") end
    end
    return found
end

function Cart:on_create()
    self.is_cart = true
    self.rider = nil       -- the hidden thief's script
    self.called = false    -- the bell rang and it is not out yet
    self.hauler = nil      -- the guard's script who sees to it
    self.witnesses = {}    -- entity id -> true: guards who saw him climb in
    self.fade = 0
    self.gone = false
    self.look_for_guard = 0
    self.points = { self.entity:get_position() }
    for _, waypoint in ipairs(entities(self.route)) do self.points[#self.points + 1] = waypoint:get_position() end
    self.gates = entities(self.gate)
    self.leg = 2           -- the route's point it is heading for
    self.use_prompt = "hide in the " .. self.label
end

-- ------------------------------------------------------------------ the thief in it

-- Who has made the thief out right now.
local function watching(thief)
    local eyes = {}
    for _, npc in ipairs(scene.entities_with("Perception")) do
        if npc ~= thief and ai.vital_state(npc) == "Awake" and ai.visibility(npc, thief).stimulus >= SEEN then eyes[#eyes + 1] = npc end
    end
    return eyes
end

function Cart:tell(text)
    self.notice, self.notice_timer = text, 4
end

function Cart:on_use(user)
    if self.rider or self.gone then return end
    local thief = user:script()
    if thief.carrying then return end
    local mission = Mission.active()
    local missing = mission and Mission.missing(mission) or {}
    if #missing > 0 then
        self:tell("I still need to: " .. table.concat(missing, "; "))
        return
    end
    self.witnesses = {}
    for _, npc in ipairs(watching(user)) do
        self.witnesses[npc.id] = true
        ai.notify(npc, self.entity:get_position(), 10, "Hiding")
    end
    self.rider = thief
    self.notice = nil
    self.use_prompt = nil
    thief:hide(self)
end

-- The thief climbed out (Player:unhide).
function Cart:left()
    self.rider = nil
    self.use_prompt = "hide in the " .. self.label
    self:open_gate(false)
end

-- Does this guard know who lies in it?
function Cart:gave_away_to(npc) return self.rider ~= nil and self.witnesses[npc.id] == true end

-- Where the thief looks out from, and where he can climb out to (the nearest free side), or nil.
function Cart:eye_point() return self.entity:get_position() + vec3(0, self.eye, 0) end

function Cart:way_out()
    local at, side = self.entity:get_position(), self.entity:right()
    for _, offset in ipairs({ side * 1.2, side * -1.2, self.entity:forward() * 1.7 }) do
        local spot = nav.closest_point(at + offset, 0.6)
        if spot and flat(spot - at):length() > 0.95 then return spot end
    end
    return nil
end

-- ------------------------------------------------------------------ the guard who pushes it

-- The bell: someone will come for it. False when it is already being seen to (or gone).
function Cart:call()
    if self.called or self.gone then return false end
    self.called = true
    self.look_for_guard = self.call_delay
    return true
end

function Cart:standing_point() return self.entity:get_position() - self.entity:forward() * self.grip end

-- The nearest guard who is up, calm and not busy with something else.
function Cart:find_hauler()
    local best, best_distance = nil, self.call_reach
    for _, npc in ipairs(scene.entities_with("Perception")) do
        local guard = npc:has("Script") and npc:script() or nil
        if guard and guard.hauls and not guard.haul_job and ai.vital_state(npc) == "Awake" and ai.state(npc) == "Unaware" then
            local distance = nav.distance(npc:get_position(), self:standing_point())
            if distance and distance < best_distance then best, best_distance = guard, distance end
        end
    end
    return best
end

function Cart:open_gate(open)
    for _, leaf in ipairs(self.gates) do
        local gate = leaf:script()
        if gate then gate:swing(open) end
    end
end

function Cart:left_to_go()
    local at, total = self.entity:get_position(), 0
    for i = self.leg, #self.points do
        total = total + flat(self.points[i] - at):length()
        at = self.points[i]
    end
    return total
end

-- The point `ahead` metres on along the route.
function Cart:route_ahead(ahead)
    local at = self.entity:get_position()
    for i = self.leg, #self.points do
        local step = flat(self.points[i] - at)
        local length = step:length()
        if length >= ahead then return at + step * (ahead / length) end
        ahead = ahead - length
        at = self.points[i]
    end
    return at
end

-- One frame's push. Returns true once it stands at the route's end.
function Cart:push(dt)
    local at = self.entity:get_position()
    while self.leg < #self.points and flat(self.points[self.leg] - at):length() < 0.6 do self.leg = self.leg + 1 end
    local left = self:left_to_go()
    if left < 0.15 then return true end
    if self.rider and left < GATE_REACH then self:open_gate(true) end
    local to = flat(self:route_ahead(LOOK_AHEAD) - at)
    local forward = flat(self.entity:forward()):normalized()
    if to:length() > 0.05 then
        forward = (forward + (to:normalized() - forward) * math.min(dt * 1.6, 1)):normalized()
    end
    local next_at = at + forward * math.min(self.push_speed * dt, left)
    self.entity:set_position(vec3(next_at.x, at.y, next_at.z))
    self.entity:look_at(vec3(next_at.x, at.y, next_at.z) + forward, true)
    return false
end

-- At the gate: out with the thief, or it is left there for the next ring of the bell.
function Cart:arrived()
    self.called = false
    self.hauler = nil
    if self.rider then self.gone = true end
end

function Cart:on_update(dt)
    if self.notice then
        self.notice_timer = self.notice_timer - dt
        ui.text((ui.width() - ui.text_width(self.notice, 2)) / 2, ui.height() / 2 + 90, self.notice, 2, { 1, 0.85, 0.6, 1 })
        if self.notice_timer <= 0 then self.notice = nil end
    end
    if self.called and not self.hauler then
        self.look_for_guard = self.look_for_guard - dt
        if self.look_for_guard <= 0 then
            self.look_for_guard = CALL_EVERY
            self.hauler = self:find_hauler()
            if self.hauler then self.hauler.haul_job = { cart = self, phase = "go" } end
        end
    elseif self.hauler and (not self.hauler.entity:valid() or ai.vital_state(self.hauler.entity) ~= "Awake") then
        self.hauler = nil -- struck down on the way: the next one comes
    end
    -- Out of the gate: the picture fades while it still rolls, then the mission is done.
    local leaving = self.gone or (self.rider and self.hauler and self.hauler.haul_job.phase == "push" and self:left_to_go() < self.fade_time * self.push_speed)
    self.fade = math.max(0, math.min(1, self.fade + (leaving and dt or -dt) / self.fade_time))
    if self.fade > 0 then ui.rect(0, 0, ui.width(), ui.height(), { 0, 0, 0, self.fade }) end
    if self.gone and self.fade >= 1 and not self.escaped then
        self.escaped = true
        if Mission.active() then Mission.try_escape() end
        audio.play_at("Audio/Win.wav", self.entity:get_position(), 0.8)
        log.info("Out through the gate in the cart")
    end
end

-- Its part of a checkpoint (Scripts/Mission/Checkpoint.lua): where it stands on its way, and whether the bell rang for it.
function Cart:checkpoint_save()
    return { position = self.entity:get_position(), facing = flat(self.entity:forward()), leg = self.leg, called = self.called }
end

function Cart:checkpoint_load(data)
    self.entity:set_position(data.position)
    self.entity:look_at(data.position + data.facing, true)
    self.leg, self.called = data.leg, data.called
end

return Cart
