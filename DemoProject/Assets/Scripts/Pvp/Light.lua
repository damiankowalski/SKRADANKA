-- The duel's lights as both ends know them: the torches and the electric lamps with their switches, by the names the scene
-- gives them (Tools/BuildDemoProject.py, build_duel_lab), and how much of their light falls on somebody.
local Light = {}
Light.__index = Light

Light.MOST = 16 -- as many fit in the masks of a snapshot

-- What counts as black is what the screen shows as black: Environment.BlackFloor, for the brightest thing on a player (skin,
-- brass) and a flame at its highest. So whoever stands where Light:on is 0 is drawn as exactly 0, whoever looks.
local BRIGHTEST = 0.7   -- albedo
local NEUTRAL = 0.5     -- the albedo ai.luminance reckons with (PerceptionSystem)
local FLICKER = 1.2
local FULL = 250        -- times the floor: as much light as the gauge shows, about two metres from a lamp

-- How far it shines: the range of the point light somewhere below it.
function Light.reach(entity)
    if entity:has("PointLight") then return entity:get("PointLight").Range end
    for _, child in ipairs(entity:children()) do
        local reach = Light.reach(child)
        if reach > 0 then return reach end
    end
    return 0
end

function Light.new()
    local self = setmetatable({ list = {}, on = 0, broken = 0 }, Light)
    for _, kind in ipairs({ "Torch", "Lamp" }) do
        for i = 1, Light.MOST do
            local entity = scene.find(kind .. i)
            if not entity then break end
            local switch = kind == "Lamp" and (scene.find("Switch" .. i) or error("the scene needs an entity called Switch" .. i)) or nil
            self.list[#self.list + 1] = { kind = kind:lower(), entity = entity, position = entity:get_position(),
                switch = switch, switch_position = switch and switch:get_position(), reach = Light.reach(entity) }
        end
    end
    if #self.list > Light.MOST then error("the scene has more than " .. Light.MOST .. " lights") end
    self.all = (1 << #self.list) - 1
    self.on = self.all
    local environment = scene.find("Environment")
    local look = environment and environment:get("Environment") or {}
    self.floor = look.BlackFloor or 0
    self.exposure = look.Exposure or 1
    return self
end

function Light.flat(v) return vec3(v.x, 0, v.z) end

function Light:lit(i, mask) return (mask or self.on) & 1 << (i - 1) ~= 0 end

-- Makes the scene's lights what the mask says.
function Light:set(mask)
    mask = mask & self.all
    for i, light in ipairs(self.list) do
        if self:lit(i, mask) ~= self:lit(i) then stim.set_lights(light.entity, self:lit(i, mask)) end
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
-- who: his entity, which does not stand in its own light.
function Light:brightness(position, height, who)
    if self.floor <= 0 then return math.huge end
    local most = 0
    for _, share in ipairs({ 0.1, 0.5, 0.95 }) do
        most = math.max(most, ai.luminance(position + vec3(0, height * share, 0), who))
    end
    return most * BRIGHTEST / NEUTRAL * FLICKER * self.exposure / self.floor
end

-- The same for the gauge: 0 where he is black, up to 1, as the eye counts (each step so many times more light).
function Light:falls_on(position, height, who)
    local times = self:brightness(position, height, who)
    if times <= 1 then return 0 end
    return math.min(1, 0.08 + 0.92 * math.log(times) / math.log(FULL))
end

return Light
