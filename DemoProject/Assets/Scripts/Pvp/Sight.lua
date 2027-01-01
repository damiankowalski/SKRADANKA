-- What a player's character could see, for the server to decide what he is told (docs/Multiplayer.md, "Who sees whom"). From
-- the character, not from the camera behind him, and all round, since a mouse turns the view faster than the network answers.
-- Where in doubt he is told: a rival whom a person could see must never be missing from the picture.
local Doors = require("Scripts/Pvp/Doors")
local Move = require("Scripts/Pvp/Move")
local Rules = require("Scripts/Pvp/Rules")
local Silhouette = require("Scripts/Shared/Silhouette")

local Sight = {}
Sight.__index = Sight

local CLOSE = 2            -- metres: a rival this near is always told of
local NEAR = 4             -- metres: and this near whatever the light, with nothing solid between
local AHEAD = 0.25         -- seconds: where both will be when the news is on the screen
local ASIDE, BROAD = 0.5, 0.35 -- metres: the eyes' way to either side (the camera's shoulder), and half a body with a margin
local CONTRAST = 0.04      -- of the engine's model; its own guards need 0.1 at the least
local HOLD = 0.3           -- seconds he is told of after he was last to be seen
local STEP_IN = 2.5        -- metres: a light's change is told this far before it can be seen
local PANE = 0.95          -- metres from a window's middle to its corner
local FAST = 12            -- m/s: nobody walks that; he was put somewhere else

function Sight.new(world)
    local self = setmetatable({ world = world, light = world.light, until_tick = { guard = 0, thief = 0 } }, Sight)
    -- The engine's own contrast check, with an eye that looks everywhere and never tires.
    local guard, thief = world.entities.guard, world.entities.thief
    if not guard:has("Perception") then
        guard:add("Perception", { ViewDistance = 60, FieldOfView = 359, FocusFieldOfView = 359, PeripheralContrast = 1, ContrastMin = CONTRAST,
            DarkSensitivity = 0, GlareSensitivity = 0 })
    end
    if not thief:has("Perception") then thief:add("Perception", {}) end -- his ears
    if not thief:has("PerceptionTarget") then thief:add("PerceptionTarget", {}) end
    return self
end

local eye_of = Move.eye

local function ahead_of(player)
    local v = player.velocity
    return v and v:length() < FAST and v * AHEAD or vec3(0, 0, 0)
end

-- Is there a free line between the two, now or in a moment, from either shoulder to either side of the other one?
function Sight:line(from, to)
    local world, eye, offset = self.world, eye_of(from.state), to.state.position - from.state.position
    local flat = vec3(offset.x, 0, offset.z)
    local side = flat:length() > 0.01 and vec3(-flat.z, 0, flat.x):normalized() or vec3(1, 0, 0)
    local eyes = { eye }
    for _, way in ipairs({ ahead_of(from), side * ASIDE, side * -ASIDE }) do
        if way:length() > 0.05 and world:clear(eye, eye + way) then eyes[#eyes + 1] = eye + way end
    end
    local height, there, lean = to.state.height, { to.state.position }, Move.aside(to.state)
    local ahead = ahead_of(to)
    if ahead:length() > 0.05 and world:clear(to.state.position + vec3(0, 1, 0), to.state.position + ahead + vec3(0, 1, 0)) then
        there[2] = to.state.position + ahead
    end
    for _, from_eye in ipairs(eyes) do
        for _, at in ipairs(there) do
            for _, up in ipairs({ height * 0.6, height - 0.1, 0.3 }) do
                for _, aside in ipairs({ 0, BROAD, -BROAD }) do
                    if world:clear(from_eye, at + vec3(0, up, 0) + lean * (up / height) + side * aside) then return true end
                end
            end
        end
    end
    return false
end

-- Is any of a window's pane to be seen from there, its middle or its sides? The wall is solid behind it.
function Sight:pane(eye, window)
    for _, aside in ipairs({ 0, 0.5, -0.5 }) do
        if self.world:clear(eye, window.position + window.along * aside) then return true end
    end
    return false
end

-- Does he stand between the eye and a flame or a bulb that burns, or a window with the night sky in it? The engine's check
-- knows only the wall behind him.
function Sight:before_a_light(from, to)
    local eye = eye_of(from.state)
    local middle = to.state.position + vec3(0, to.state.height / 2, 0) + Move.aside(to.state) / 2
    local function before(at, wide)
        local way = at - eye
        local length = way:length()
        local along = length > 0.01 and (middle - eye):dot(way) / length or 0
        return along > 0 and along < length and (eye + way * (along / length)):distance(middle) < wide
    end
    for i = 1, #self.light.list do
        if self.light:lit(i) and before(self.light:flame(i, 1.5), 1.2) then return true end
    end
    local lamp = self.world.lamp
    if lamp.level > 0 and before(lamp.at, 0.9) then return true end
    for _, window in ipairs(self.world.windows) do
        if before(window.position, 1.2 + PANE) and self:pane(eye, window) then return true end
    end
    return false
end

-- The thief's outline for the engine's contrast check: lower when he crouches, aside when he leans.
function Sight:outline(state)
    local thief = self.world.entities.thief
    thief:set_rotation(vec3(0, Rules.degrees(state.yaw), 0)) -- its points are in his own axes
    local key = string.format("%.3f %.3f", state.height, state.lean or 0)
    if key == self.outlined then return end
    self.outlined = key
    thief:set("PerceptionTarget", { SilhouettePoints = Silhouette.points(state.height, Rules.stand_height, state.lean or 0) })
end

-- May he be told where the rival is? The thief also has to stand out: lit himself, or dark before something lit.
function Sight:sees(role, from, to, tick)
    local distance = from.state.position:distance(to.state.position)
    local seen = distance <= CLOSE
    if role == "guard" then self:outline(to.state) end
    if not seen and self:line(from, to) then
        seen = role == "thief" or distance <= NEAR
            or self.light:brightness(to.state.position, to.state.height, self.world.entities.thief, Move.aside(to.state)) > 1
            or self:before_a_light(from, to)
            or ai.visibility(self.world.entities.guard, self.world.entities.thief).contrast > CONTRAST
    end
    if seen then self.until_tick[role] = tick + Rules.ticks(HOLD) end
    return seen or tick < self.until_tick[role]
end

-- Nobody has seen anybody yet: a new round.
function Sight:forget() self.until_tick = { guard = 0, thief = 0 } end

-- An eye, and where it could be a few steps from here.
function Sight:steps_from(eye)
    local eyes = { eye }
    for k = 0, 7 do
        local to = eye + vec3(math.sin(k * math.pi / 4), 0, math.cos(k * math.pi / 4)) * STEP_IN
        if self.world:clear(eye, to) then eyes[#eyes + 1] = to end
    end
    return eyes
end

-- Can he see, or could he a few steps from here, whether a light burns: the light itself, or what it falls on?
function Sight:notices(player, i)
    local light = self.light.list[i]
    for _, from in ipairs(self:steps_from(eye_of(player.state))) do
        if self.world:clear(from, self.light:flame(i, 1.7), light.entity) then return true end
        for _, at in ipairs(self.light:places(i)) do
            if self.world:clear(from, at) then return true end
        end
    end
    return false
end

-- The same for the guard's lamp, which goes about: its flame, or what it falls on now. One that is out: the thing itself.
function Sight:notices_lamp(player)
    local lamp = self.world.lamp
    for _, from in ipairs(self:steps_from(eye_of(player.state))) do
        if self.world:clear(from, lamp.at) then return true end
        for _, at in ipairs(lamp:places(self.world)) do
            if self.world:clear(from, at) then return true end
        end
    end
    return false
end

-- Could he see, or a few steps from here, that a door stands otherwise than he knows? Looked for at the doorway, at the leaf
-- where it is and where he thinks it is, whatever the light: where in doubt he is told.
function Sight:notices_door(player, i, state, known)
    local doors, eye = self.world.doors, Move.eye(player.state)
    local door = doors.list[i]
    local eyes, points = self:steps_from(eye), { door.centre }
    for _, swing in ipairs({ (Doors.at(state, i)), (Doors.at(known, i)) }) do
        local tip = doors:tip(i, swing)
        points[#points + 1], points[#points + 2] = tip, (door.hinge + tip) * 0.5
    end
    for _, from in ipairs(eyes) do
        for _, point in ipairs(points) do
            for _, up in ipairs({ 0.4, 1.2, 2.0 }) do
                if self.world:clear(from, point + vec3(0, up, 0), door.panel) then return true end
            end
        end
    end
    return false
end

-- Can he see a mark on the floor: near enough, nothing between, and light on it or beside it (somebody may stand over it)?
function Sight:finds(player, mark, far)
    local eye = eye_of(player.state)
    if mark:distance(eye) >= far or not self.world:clear(eye, mark + vec3(0, 0.05, 0)) then return false end
    for _, aside in ipairs({ vec3(0, 0, 0), vec3(0.4, 0, 0), vec3(-0.4, 0, 0), vec3(0, 0, 0.4), vec3(0, 0, -0.4) }) do
        if self.light:brightness(mark + aside, 0.1) > 1 then return true end
    end
    return false
end

return Sight
