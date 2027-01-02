-- The guard's oil lamp as both ends know it: where it is in his hand and where it comes to stand, how brightly it burns, and its
-- one light in the scene, which the server's eyes and the picture both reckon with. What he carries is drawn by Avatar.lua.
-- The model is the lantern of the game for one (Scripts/AI/Props.lua); its light goes all round, since it stands on the floor too.
local Props = require("Scripts/AI/Props")
local Rules = require("Scripts/Pvp/Rules")

local Lamp = {}
Lamp.__index = Lamp

local TALL = 0.262                  -- metres: the model hangs so far down from its ring
local WICK = 0.13                   -- metres: the flame over the foot
local AHEAD, ASIDE, UP = 0.38, 0.26, 0.95 -- metres: the flame in the hand of one who stands up
local BEFORE = { 0.55, 0.4, 0.25 }  -- metres in front of him: where he sets it down, the first that is free
local LOW = 0.3                     -- metres: who stands higher than that sets it down at his own feet
local DIMMEST = 0.35                -- of its light, with the last drop
local WAYS, STEEP = 16, { 0, -0.35, 0.3 } -- where its light is looked for
local SHOWS = 2                     -- times what nobody misses (Light:alone)

-- a light and a lantern to stand on the floor.
function Lamp.new(light)
    local self = setmetatable({ light = light, level = 0 }, Lamp)
    self.entity = scene.create("GuardLamp")
    self.entity:set_position(vec3(0, 30, 0)) -- over every roof till a round begins: no light stands in a wall or a floor
    self.entity:add("PointLight", { Color = { 1, 0.76, 0.46 }, Intensity = 0, Range = Rules.lamp_range, CastShadows = true,
        SourceRadius = 0.35, Enabled = false })
    self.model = scene.create("GuardLampModel")
    self.model:add("Mesh", { Mesh = Props.meshes.lantern, CastShadows = false, Visible = false })
    return self
end

local function axes(yaw)
    local angle = math.rad(Rules.degrees(yaw))
    return vec3(-math.sin(angle), 0, -math.cos(angle)), vec3(math.cos(angle), 0, -math.sin(angle))
end

-- The flame of the lamp somebody in a state holds; never on the other side of a wall.
function Lamp.held(world, state)
    local forward, right = axes(state.yaw)
    local middle = state.position + vec3(0, UP * state.height / Rules.stand_height, 0)
    for _, share in ipairs({ 1, 0.6, 0.3 }) do
        local at = middle + (forward * AHEAD + right * ASIDE) * share
        if world:clear(middle, at + (at - middle) * 0.15) then return at end
    end
    return middle
end

function Lamp.flame(foot) return foot + vec3(0, WICK, 0) end

-- Where he sets it down. On a grid, so that both ends have it alike after the trip (Move.lua).
local function on_grid(x) return math.floor(x * 4096 + 0.5) / 4096 end
function Lamp.down(world, state)
    local at, forward = state.position, axes(state.yaw)
    if at.y < LOW then
        for _, far in ipairs(BEFORE) do
            local there = at + forward * far
            local up = vec3(0, 0.3, 0)
            if world:clear(at + up, there + forward * 0.12 + up) then
                at = there
                break
            end
        end
    end
    return vec3(on_grid(at.x), on_grid(at.y), on_grid(at.z))
end

-- How brightly it burns (0 to 1) with so many ticks of oil left.
function Lamp.burns(fuel, tick)
    if fuel <= 0 then return 0 end
    local left = fuel / Rules.ticks(Rules.lamp_low)
    if left >= 1 then return 1 end
    local flutter = math.abs(math.sin(tick * 0.31) * math.sin(tick * 0.117)) * (1 - left * 0.5)
    return (DIMMEST + (1 - DIMMEST) * left) * (1 - 0.55 * flutter)
end

-- Makes the scene's lamp what is said: where its flame is (nil: nobody knows of one), how brightly it burns, and where its foot
-- stands (nil: it is in a hand, and drawn there).
function Lamp:set(at, level, foot)
    self.at, self.level, self.foot, self.rays = at, at and level or 0, foot, nil
    if at then self.entity:set_position(at) end
    local lit = self.level > 0
    if lit ~= self.lit or lit and self.level ~= self.shown then
        self.lit, self.shown = lit, self.level
        self.entity:set("PointLight", { Enabled = lit, Intensity = Rules.lamp_light * self.level })
    end
    if foot then self.model:set_position(foot + vec3(0, TALL, 0)) end
    local stands = foot ~= nil
    if stands ~= self.stands then
        self.stands = stands
        self.model:set("Mesh", { Visible = stands })
    end
    if stands and self.mesh_lit ~= lit then
        self.mesh_lit = lit
        Lamp.dress(self.model, lit)
    end
end

-- A lantern's panes glow, or not.
function Lamp.dress(model, lit) model:set("Mesh", { Mesh = lit and Props.meshes.lantern or "Models/Props/lantern/lantern_cold.glb" }) end

-- Places its light falls on now, brightly enough to be noticed: a little before whatever it meets, all round.
function Lamp:places(world)
    if self.rays then return self.rays end
    local rays = {}
    self.rays = rays
    if self.level <= 0 then return rays end
    local range = Rules.lamp_range
    for i = 0, WAYS - 1 do
        local angle = i * 2 * math.pi / WAYS
        for _, steep in ipairs(STEEP) do
            local way = vec3(math.sin(angle), steep, math.cos(angle)):normalized()
            local hit = physics.raycast(self.at, way, range)
            local far = (hit and hit.distance or range) - 0.1
            for _, share in ipairs({ 1, 0.5 }) do
                local at = self.at + way * math.max(0.05, far * share)
                if self.light:lamp_alone(self.entity, at) > SHOWS then rays[#rays + 1] = at end
            end
        end
    end
    return rays
end

return Lamp
