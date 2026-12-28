-- What a client shows of the map beside the two players: the things still there to be taken, blood on the ground, and
-- the sounds of what happens. It knows only what the server told this player.
local Protocol = require("Scripts/Pvp/Protocol")

local Stage = {}
Stage.__index = Stage

local MODELS = { [10] = "plate", [20] = "goblet", [30] = "snuffbox", [40] = "purse" }
local BLOOD = { HalfExtents = vec3(0.22, 0.12, 0.22), Color = vec3(0.16, 0.004, 0.004), Strength = 0.95, Softness = 0.8, Breakup = 0.6, NoiseScale = 0.12, Wetness = 0.5 }
-- Sounds that were there already, until the game has its own.
local SOUNDS = {
    hit = { { "Audio/Knife.wav", 1.0 }, { "Audio/Mumble.wav", 1.0 } },
    miss = { { "Audio/Bow.wav", 0.7 } },
    stun = { { "Audio/Thud.wav", 1.0 }, { "Audio/Mumble.wav", 0.6 } },
    blocked = { { "Audio/Clang.wav", 0.7 } },
    douse = { { "Audio/Hiss.wav", 0.35 } },
    light = { { "Audio/Click.wav", 0.6 } },
    switch = { { "Audio/Click.wav", 0.8 } },
    smash = { { "Audio/Clang.wav", 1.0 } }, -- no breaking glass yet
}

function Stage.new(world) return setmetatable({ world = world, loot = {}, blood = {}, shown = {} }, Stage) end

local function clear(list)
    for _, entity in ipairs(list) do scene.destroy(entity) end
end

-- A new round: its small loot, everything back, the ground clean.
function Stage:layout(loot)
    clear(self.loot)
    clear(self.blood)
    self.loot, self.blood, self.shown = {}, {}, {}
    for i, thing in ipairs(loot) do
        local spot = self.world.spots[thing.spot]
        local entity = scene.create("Loot")
        if spot then entity:set_position(spot.position) end
        entity:add("Mesh", { Mesh = "Models/Props/loot/loot_" .. (MODELS[thing.value] or "goblet") .. ".glb", CastShadows = false })
        self.loot[i] = entity
    end
end

function Stage:event(event, client)
    if event.name == "layout" then return self:layout(client.loot) end
    if event.name == "blood" then
        local mark = scene.create("Blood")
        mark:set_position(event.position)
        mark:set_rotation(vec3(0, (#self.blood * 137) % 360, 0))
        mark:add("Decal", BLOOD)
        self.blood[#self.blood + 1] = mark
        return
    end
    for _, sound in ipairs(SOUNDS[event.name] or {}) do audio.play_at(sound[1], event.position + vec3(0, 1.2, 0), sound[2]) end
end

function Stage:update(client)
    for _, event in ipairs(client.events) do self:event(event, client) end
    if client.snapshot then
        self.world.light:set(client.snapshot.lights)
        self.world.light:smash(client.snapshot.broken)
    end
    local gone = client.snapshot and client.snapshot.gone or 0
    for i = 1, Protocol.TARGETS + #self.loot do
        local there = gone & 1 << (i - 1) == 0
        if self.shown[i] ~= there then
            self.shown[i] = there
            local entity = i <= Protocol.TARGETS and self.world.targets[i].entity or self.loot[i - Protocol.TARGETS]
            entity:set("Mesh", { Visible = there })
        end
    end
end

return Stage
