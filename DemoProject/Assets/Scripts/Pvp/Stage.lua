-- What a client shows of the map beside the two players: the things still there to be taken, blood on the ground, and
-- the sounds of what happens. It knows only what the server told this player.
local Noises = require("Scripts/AI/Noises")
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")
local Steps = require("Scripts/Pvp/Steps")

local Stage = {}
Stage.__index = Stage

local MODELS = { [10] = "plate", [20] = "goblet", [30] = "snuffbox", [40] = "purse" }
local BLOOD = { HalfExtents = vec3(0.22, 0.12, 0.22), Color = vec3(0.16, 0.004, 0.004), Strength = 0.95, Softness = 0.8, Breakup = 0.6, NoiseScale = 0.12, Wetness = 0.5 }
-- What each sound of the server is played with: files the game has already, and how loud beside a footstep.
local SOUNDS = {
    hit = { { "Audio/Knife.wav", 1.0 }, { "Audio/Mumble.wav", 1.0 } }, -- no cry of pain yet
    miss = { { "Audio/Bow.wav", 0.7 } },                               -- no swing of a blade yet
    stun = { { "Audio/Thud.wav", 1.0 }, { "Audio/Mumble.wav", 0.6 } },
    blocked = { { "Audio/Clang.wav", 0.7 } },
    douse = { { "Audio/Hiss.wav", 0.8 } },
    light = { { "Audio/Click.wav", 0.8 } },                            -- no flint yet
    switch = { { "Audio/Click.wav", 1.0 } },
    smash = { { "Audio/Generated/Impact_Water_01.wav", 1.0 } },        -- the vial's glass, no lamp yet
    take = { { "Audio/Footstep_Soft.wav", 0.8 } },
    stash = { { "Audio/Coins.wav", 0.8 } },
}
for material, clips in pairs(Noises.footstep_clips) do SOUNDS["step" .. material] = { { clips, 1.0 } } end

-- How loud what is heard at a level plays (0 to 1), and what a wall or a corner leaves of it (Hz; 0: all).
local function volume(level) return math.min(1, 2 ^ ((level - 8) / 2.2)) end
local function low_pass(muffling) return muffling > 0.1 and 8000 * 2 ^ -muffling or 0 end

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
    self:play(event.name, event.level, event.direction, event.muffling)
end

-- Heard from a side: played a metre from the ears on the screen, so that only the level says how loud it is.
function Stage:play(name, level, direction, muffling)
    local ears = scene.find("Camera"):get_position()
    for _, sound in ipairs(SOUNDS[name] or {}) do
        audio.play_at(Noises.clip(sound[1]), ears + direction, volume(level) * sound[2], 0, low_pass(muffling))
    end
end

-- His own steps, at once: reckoned from his ticks, as the server does, however many frames there are to one.
function Stage:walk(client)
    if client.role ~= self.role then
        self.role, self.seq, self.steps = client.role, client.seq, Steps.new(self.world.entities[client.role], client.role)
    end
    local dt = (client.seq - self.seq) * Rules.TICK
    if dt <= 0 then return end
    self.seq = client.seq
    if client.snapshot.phase ~= "playing" or not client.state then return end
    local material, loudness = self.steps:update(client.state, dt)
    if material and not client:is_asleep() then self:play("step" .. material, loudness - 1, vec3(0, -1, 0), 0) end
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
