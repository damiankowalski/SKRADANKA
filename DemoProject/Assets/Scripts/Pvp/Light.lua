-- The duel's lights as both ends know them: the torches, the electric lamps with their switches, the fires in the hearths and
-- the candles, by the names the scene gives them (Tools/BuildDemoProject.py, build_duel_lab), and how much of their light falls on somebody.
local Rules = require("Scripts/Pvp/Rules")

local Light = {}
Light.__index = Light

Light.MOST = 24 -- as many fit in the mask of a snapshot; the lamps, which can be smashed, are among the first 16

-- Somebody is black where even the brightest thing on him (his skin is 0.3, the whites of his eyes 0.45), with a flame at its
-- highest, would be darker than this in the picture (after Exposure). There every screen draws him as exactly black
-- (Light:blackness), the gauge is out, and he can only be made out against something lighter. The rooms keep their dim light.
local UNSEEN = 0.06
local BRIGHTEST = 0.45  -- albedo
local NEUTRAL = 0.5     -- the albedo ai.luminance reckons with (PerceptionSystem)
local FLICKER = 1.2
local SPILL = 11        -- metres: how far from a light it is looked for
local SHOWN = 0.035     -- of the picture's brightness: less light than that on the floor or a wall nobody misses
local SHOWS = 2         -- times that
local SAMPLES = 28      -- places that show whether a light burns
local REACH = 2.2       -- metres: a flame higher than that (the hall's chandelier) nobody puts out or lights
local FULL = 40         -- times the floor: as much light as the gauge shows. One place in twenty on the map has more; half have under 3

-- The point light somewhere below it.
function Light.source(entity)
    if entity:has("PointLight") then return entity end
    for _, child in ipairs(entity:children()) do
        local source = Light.source(child)
        if source then return source end
    end
    return nil
end

-- doors: Doors.lua's, which let light through or not.
function Light.new(doors)
    local self = setmetatable({ list = {}, on = 0, broken = 0, doors = doors }, Light)
    for _, kind in ipairs({ "Torch", "Lamp", "Fire", "Candle" }) do
        for i = 1, Light.MOST do
            local entity = scene.find(kind .. i)
            if not entity then break end
            local switch = kind == "Lamp" and (scene.find("Switch" .. i) or error("the scene needs an entity called Switch" .. i)) or nil
            local source = Light.source(entity) or error(kind .. i .. " has no light")
            local hearth = kind == "Fire" or kind == "Candle"
            local glow = hearth and source:get_position() or nil
            if hearth and not Rules.fires then -- the one switch for them all: cold, and no light of the game's
                stim.set_lights(entity, false)
                if entity:has("AudioSource") then audio.stop(entity) end
            else
                self.list[#self.list + 1] = { kind = kind:lower(), entity = entity, position = entity:get_position(), source = source,
                    switch = switch, switch_position = switch and switch:get_position(), glow = glow, high = glow and glow.y > REACH or false,
                    sound = entity:has("AudioSource") }
            end
        end
    end
    if #self.list > Light.MOST then error("the scene has more than " .. Light.MOST .. " lights") end
    self.all = (1 << #self.list) - 1
    self.on = self.all
    local environment = scene.find("Environment")
    if environment then environment:set("Environment", { Exposure = Rules.exposure }) end
    self.floor = UNSEEN
    self.exposure = Rules.exposure
    return self
end

function Light.flat(v) return vec3(v.x, 0, v.z) end

-- Where it burns: a hearth's and a candle's own height; a torch's or a lamp's by how far up it is asked for.
function Light:flame(i, up) return self.list[i].glow or self.list[i].position + vec3(0, up, 0) end

function Light:lit(i, mask) return (mask or self.on) & 1 << (i - 1) ~= 0 end

-- Makes the scene's lights what the mask says.
function Light:set(mask)
    mask = mask & self.all
    for i, light in ipairs(self.list) do
        local lit = self:lit(i, mask)
        if lit ~= self:lit(i) then
            stim.set_lights(light.entity, lit)
            if light.sound then audio[lit and "play" or "stop"](light.entity) end
        end
    end
    self.on = mask
end

-- Makes the smashed lamps look it: no bulb.
function Light:smash(broken)
    if broken == self.broken then return end
    self.broken = broken
    for i, light in ipairs(self.list) do
        for _, child in ipairs(light.switch and light.entity:children() or {}) do
            if child:get_name() == "Bulb" then child:set("Mesh", { Visible = broken & 1 << (i - 1) == 0 }) end
        end
    end
end

-- How bright the brightest part of somebody at a position can be on a screen, in times the black floor: below 1 he is black.
-- who: his entity, which does not stand in its own light; aside: where his head leans to (Move.aside).
function Light:brightness(position, height, who, aside)
    if self.floor <= 0 then return math.huge end
    local most = 0
    for _, share in ipairs({ 0.1, 0.5, 0.95 }) do
        most = math.max(most, ai.luminance(position + vec3(0, height * share, 0) + (aside and aside * share or vec3(0, 0, 0)), who))
    end
    return most * BRIGHTEST / NEUTRAL * FLICKER * self.exposure / self.floor
end

-- How bright one light alone, burning, can make something at a point, in times SHOWN: below 1 nobody sees it there.
function Light:alone(i, position)
    if self.floor <= 0 then return math.huge end
    return ai.lamp_luminance(self.list[i].source, position) * BRIGHTEST / NEUTRAL * FLICKER * self.exposure / SHOWN
end

-- The same for the guard's lamp as it burns now (Lamp.lua), which is none of the list.
function Light:lamp_alone(lamp, position)
    if self.floor <= 0 then return math.huge end
    return ai.lamp_luminance(lamp, position) * BRIGHTEST / NEUTRAL * self.exposure / SHOWN
end

-- The flames that water can put out, burning now, within `near` of a point, with nothing solid between: { which, ... }. Not the
-- electric lamps, and not the chandelier: all its candles are one light, and nobody could light them again.
function Light:flames_by(point, near, world)
    local found = {}
    for i, light in ipairs(self.list) do
        if not light.switch and not light.high and self:lit(i) then
            local at = light.source:get_position()
            if at:distance(point) <= near and world:clear(point, at, light.entity) then found[#found + 1] = i end
        end
    end
    return found
end

-- Places that show whether a light burns, spread over all it reaches, straight or off the walls: a hand above the floor and at
-- a man's chest. With every door open: what a shut one keeps from him now, he cannot see from here either.
function Light:places(i)
    self.lit_places = self.lit_places or {}
    if not self.lit_places[i] then
        self.lit_places[i] = self.doors and self.doors:while_open(function() return self:find_places(i) end) or self:find_places(i)
    end
    return self.lit_places[i]
end

function Light:find_places(i)
    local all, spread, from = {}, {}, self.list[i].position
    for x = -SPILL, SPILL, 1 do
        for z = -SPILL, SPILL, 1 do
            for _, y in ipairs({ 0.1, 1.2 }) do
                local at = from + vec3(x, y, z)
                if self:alone(i, at) > SHOWS then all[#all + 1] = at end
            end
        end
    end
    local gaps = {}
    for k = 1, #all do gaps[k] = math.huge end
    while #spread < SAMPLES and #spread < #all do -- each the farthest from those already chosen
        local best = 1
        for k = 2, #all do if gaps[k] > gaps[best] then best = k end end
        local chosen = all[best]
        spread[#spread + 1] = chosen
        for k, at in ipairs(all) do gaps[k] = math.min(gaps[k], at:distance(chosen)) end
    end
    return spread
end

-- Finds them for one light more: a light a frame before the match, not all at once in it.
function Light:prepare()
    if self.doors and not self.doors:prepare() then return end
    self.prepared = self.prepared or 0
    if self.prepared < #self.list then
        self.prepared = self.prepared + 1
        self:places(self.prepared)
    end
end

-- How black he is drawn (Mesh.Blackness): 1 where he is black, 0 from twice that light on.
function Light:blackness(position, height, who, aside)
    local t = math.min(math.max(self:brightness(position, height, who, aside) - 1, 0), 1)
    return 1 - t * t * (3 - 2 * t)
end

-- The same for the gauge: 0 where he is black, up to 1, as the eye counts (each step so many times more light).
function Light:falls_on(position, height, who, aside)
    local times = self:brightness(position, height, who, aside)
    if times <= 1 then return 0 end
    return math.min(1, 0.08 + 0.92 * math.log(times) / math.log(FULL))
end

return Light
