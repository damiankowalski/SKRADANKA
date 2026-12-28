-- What a player's character could see, for the server to decide what he is told (docs/Multiplayer.md, "Who sees whom"). From
-- the character, not from the camera behind him, and all round, since a mouse turns the view faster than the network answers.
-- Where in doubt he is told: a rival whom a person could see must never be missing from the picture.
local Rules = require("Scripts/Pvp/Rules")

local Sight = {}
Sight.__index = Sight

local CLOSE = 2            -- metres: a rival this near is always told of
local NEAR = 4             -- metres: and this near whatever the light, with nothing solid between
local AHEAD = 0.25         -- seconds: where both will be when the news is on the screen
local ASIDE, BROAD = 0.5, 0.35 -- metres: the eyes' way to either side (the camera's shoulder), and half a body with a margin
local CONTRAST = 0.04      -- of the engine's model; its own guards need 0.1 at the least
local HOLD = 0.3           -- seconds he is told of after he was last to be seen
local STEP_IN = 2.5        -- metres: a light's change is told this far before it can be seen
local SAMPLES = 16         -- places on a light's floor that show whether it burns
local FAST = 12            -- m/s: nobody walks that; he was put somewhere else

function Sight.new(world)
    local self = setmetatable({ world = world, light = world.light, lit_floor = {}, until_tick = { guard = 0, thief = 0 } }, Sight)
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

local function eye_of(state) return state.position + vec3(0, state.height - 0.15, 0) end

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
    local height, there = to.state.height, { to.state.position }
    local ahead = ahead_of(to)
    if ahead:length() > 0.05 and world:clear(to.state.position + vec3(0, 1, 0), to.state.position + ahead + vec3(0, 1, 0)) then
        there[2] = to.state.position + ahead
    end
    for _, from_eye in ipairs(eyes) do
        for _, at in ipairs(there) do
            for _, up in ipairs({ height * 0.6, height - 0.1, 0.3 }) do
                for _, aside in ipairs({ 0, BROAD, -BROAD }) do
                    if world:clear(from_eye, at + vec3(0, up, 0) + side * aside) then return true end
                end
            end
        end
    end
    return false
end

-- Does he stand between the eye and a flame or a bulb that burns? The engine's check knows only the wall behind it.
function Sight:before_a_light(from, to)
    local eye = eye_of(from.state)
    local middle = to.state.position + vec3(0, to.state.height / 2, 0)
    for i, light in ipairs(self.light.list) do
        if self.light:lit(i) then
            local way = light.position + vec3(0, 1.5, 0) - eye
            local length = way:length()
            local along = length > 0.01 and (middle - eye):dot(way) / length or 0
            if along > 0 and along < length and (eye + way * (along / length)):distance(middle) < 1.2 then return true end
        end
    end
    return false
end

-- May he be told where the rival is? The thief also has to stand out: lit himself, or dark before something lit.
function Sight:sees(role, from, to, tick)
    local distance = from.state.position:distance(to.state.position)
    local seen = distance <= CLOSE
    if not seen and self:line(from, to) then
        seen = role == "thief" or distance <= NEAR
            or self.light:brightness(to.state.position, to.state.height, self.world.entities.thief) > 1
            or self:before_a_light(from, to)
            or ai.visibility(self.world.entities.guard, self.world.entities.thief).contrast > CONTRAST
    end
    if seen then self.until_tick[role] = tick + Rules.ticks(HOLD) end
    return seen or tick < self.until_tick[role]
end

-- Nobody has seen anybody yet: a new round.
function Sight:forget() self.until_tick = { guard = 0, thief = 0 } end

-- Places on the floor that a light reaches, spread out.
function Sight:floor_of(i)
    if self.lit_floor[i] then return self.lit_floor[i] end
    local light, all, spread = self.light.list[i], {}, {}
    local source, reach = light.position + vec3(0, 1.6, 0), light.reach
    for x = -reach, reach do
        for z = -reach, reach do
            local at = light.position + vec3(x, 0.1, z)
            if vec3(x, 0, z):length() < reach * 0.9 and self.world:clear(source, at, light.entity) then all[#all + 1] = at end
        end
    end
    while #spread < SAMPLES and #all > 0 do -- each the farthest from those already chosen
        local best, most = 1, -1
        for k, at in ipairs(all) do
            local nearest = math.huge
            for _, other in ipairs(spread) do nearest = math.min(nearest, at:distance(other)) end
            if nearest > most then best, most = k, nearest end
        end
        spread[#spread + 1] = table.remove(all, best)
    end
    self.lit_floor[i] = spread
    return spread
end

-- Can he see, or could he a few steps from here, whether a light burns: the light itself, or floor it falls on?
function Sight:notices(player, i)
    local light, eye = self.light.list[i], eye_of(player.state)
    local eyes = { eye }
    for k = 0, 7 do
        local to = eye + vec3(math.sin(k * math.pi / 4), 0, math.cos(k * math.pi / 4)) * STEP_IN
        if self.world:clear(eye, to) then eyes[#eyes + 1] = to end
    end
    for _, from in ipairs(eyes) do
        if self.world:clear(from, light.position + vec3(0, 1.7, 0), light.entity) then return true end
        for _, at in ipairs(self:floor_of(i)) do
            if self.world:clear(from, at) then return true end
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
