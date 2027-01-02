-- What a client shows of the map beside the two players: the things still there to be taken, blood on the ground, and
-- the sounds of what happens. It knows only what the server told this player, and shows him a change (a thing gone, blood, a light
-- out) when his character's eye falls on it (Scripts/Pvp/Duel.lua, the fog of war), not the moment it is told.
local Bolt = require("Scripts/Pvp/Bolt")
local Flash = require("Scripts/Pvp/Flash")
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
    lampDown = { { "Audio/Footstep_Metal.wav", 0.9 } },                -- a tin foot on stone
    lampUp = { { "Audio/Footstep_Metal.wav", 0.5 } },
    lampOut = { { "Audio/Hiss.wav", 0.5 } },
    flint = { { "Audio/Click.wav", 0.8 } },
    pour = { { "Audio/Generated/Impact_Water_01.wav", 0.35 } },        -- no oil pouring yet
    shot = { { Noises.sounds.Bow.clip, 1.0 } },
    splash = { { Noises.bursts.Water, 1.0 } },
    throw = { { "Audio/Bow.wav", 0.4 } },                              -- no swing of an arm yet
    flash = { { "Audio/Explosion.wav", 1.0 } },
    bell = { { "Audio/Bell.wav", 1.0 } },
    hang = { { "Audio/Click.wav", 0.8 } },                             -- no bell on a hook yet
    brace = { { Noises.sounds.Unlock.clip, 1.0 }, { "Audio/Footstep_Metal.wav", 0.6 } },
    bandage = { { "Audio/Footstep_Soft.wav", 0.8 } },                  -- no cloth yet
    reload = { { Noises.sounds.Reload.clip, 1.0 } },
    pick = { { Noises.sounds.Pick.clip, 0.8 } },
    key = { { Noises.sounds.Unlock.clip, 1.0 } },
    keyLoose = { { Noises.sounds.PickSlip.clip, 1.0 } },               -- no key without a bolt yet
    locked = { { "Audio/Generated/Impact_Wood_01.wav", 0.35 } },       -- a leaf that gives a little and holds
}
local GLARE, GLARE_LAST = 1200, 0.35 -- of a grenade: its light at first, seconds
local DROPS, DROPS_LAST = 9, 0.45 -- of a bolt's water: how many, seconds
for name, noise in pairs({ doorOpen = Noises.sounds.DoorOpen, doorShut = Noises.sounds.DoorShut }) do SOUNDS[name] = { { noise.clip, 1.0 } } end
for material, clips in pairs(Noises.footstep_clips) do SOUNDS["step" .. material] = { { clips, 1.0 } } end

-- How loud what is heard at a level plays (0 to 1), and what a wall or a corner leaves of it (Hz; 0: all).
local function volume(level) return math.min(1, 2 ^ ((level - 8) / 2.2)) end
local function low_pass(muffling) return muffling > 0.1 and 8000 * 2 ^ -muffling or 0 end

function Stage.new(world) return setmetatable({ world = world, flights = {}, drops = {}, grenades = {}, glares = {}, bells = {}, loot = {}, blood = {}, unseen = {}, shown = {} }, Stage) end

local function clear(list)
    for _, entity in ipairs(list) do scene.destroy(entity) end
end

-- A new round: its small loot, everything back, the ground clean.
function Stage:layout(loot)
    clear(self.loot)
    clear(self.blood)
    self.loot, self.blood, self.unseen, self.shown, self.fresh = {}, {}, {}, {}, true
    for i, thing in ipairs(loot) do
        local spot = self.world.spots[thing.spot]
        local entity = scene.create("Loot")
        if spot then entity:set_position(spot.position) end
        entity:add("Mesh", { Mesh = "Models/Props/loot/loot_" .. (MODELS[thing.value] or "goblet") .. ".glb", CastShadows = false, Visible = false })
        self.loot[i] = entity
    end
end

function Stage:event(event, client)
    if event.name == "layout" then return self:layout(client.loot) end
    if event.name == "splash" and event.position then return self:splash(event.position) end
    if event.bolt then self:fly(event.bolt, event.name == "shot") end
    if event.grenade then return self:throw(event.grenade, event.own) end
    if event.name == "flash" and event.position then return self:glare(event.position) end
    if event.name == "bolt" then return end
    if event.name == "blood" then
        self.unseen[#self.unseen + 1] = event.position
        return
    end
    self:play(event.name, event.level, event.direction, event.muffling)
    if event.name:sub(1, 4) == "step" then self:stepped(Protocol.OTHER[client.role]) end
end

-- A step of one of the two is heard now: whoever draws him is told (Duel.lua).
function Stage:stepped(role)
    if self.on_step then self.on_step(role) end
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
    if not material then return end
    self:stepped(client.role)
    if not client:is_asleep() then self:play("step" .. material, loudness - 1, vec3(0, -1, 0), 0) end
end

-- A bolt in the air; own: he shot it himself, and sees and hears it burst without waiting for the server.
function Stage:fly(bolt, own)
    local entity = scene.create("Bolt")
    entity:set_scale(vec3(0.022, 0.022, 0.5))
    entity:add("Mesh", { Mesh = "builtin:cube", CastShadows = false })
    entity:add("Material", { BaseColor = { 0.3, 0.3, 0.3, 1 }, Roughness = 0.7 })
    entity:set_position(bolt.at)
    self.flights[#self.flights + 1] = { bolt = bolt, entity = entity, own = own, pending = 0 }
end

-- A flash grenade on its way, and its light when it goes off, which the server tells of; or a water bomb, which its thrower sees and
-- hears burst without waiting for the server, as his bolts.
function Stage:throw(flash, own)
    local entity = scene.create("Grenade")
    entity:set_scale(vec3(0.09))
    entity:add("Mesh", { Mesh = "builtin:sphere", CastShadows = false })
    entity:add("Material", flash.water and { BaseColor = { 0.35, 0.5, 0.65, 1 }, Roughness = 0.1 }
        or { BaseColor = { 0.25, 0.2, 0.15, 1 }, Roughness = 0.5, EmissiveColor = { 1, 0.5, 0.15 }, EmissiveIntensity = 2.2 })
    entity:set_position(flash.at)
    self.grenades[#self.grenades + 1] = { flash = flash, entity = entity, own = own, pending = 0 }
end

function Stage:glare(at)
    local entity = scene.create("Glare")
    entity:set_position(at + vec3(0, Flash.OVER + 0.2, 0))
    entity:add("PointLight", { Color = { 1, 0.97, 0.9 }, Intensity = GLARE, Range = Rules.flash_range * 1.5, CastShadows = false })
    self.glares[#self.glares + 1] = { entity = entity, age = 0 }
end

function Stage:move_grenades(dt)
    for k = #self.grenades, 1, -1 do
        local one = self.grenades[k]
        one.pending = one.pending + dt
        local done = false
        while one.pending >= Rules.TICK and not done do
            one.pending = one.pending - Rules.TICK
            done = Flash.step(one.flash)
        end
        if done then
            if one.own and one.flash.water then self:own_splash(one.flash.at) end
            scene.destroy(one.entity)
            table.remove(self.grenades, k)
        else
            one.entity:set_position(one.flash.at)
        end
    end
    for k = #self.glares, 1, -1 do
        local one = self.glares[k]
        one.age = one.age + dt
        if one.age > GLARE_LAST then
            scene.destroy(one.entity)
            table.remove(self.glares, k)
        else
            one.entity:set("PointLight", { Intensity = GLARE * (1 - one.age / GLARE_LAST) ^ 2 })
        end
    end
end

function Stage:splash(at)
    for k = 1, DROPS do
        local entity = scene.create("Drop")
        entity:set_position(at)
        entity:set_scale(vec3(0.035))
        entity:add("Mesh", { Mesh = "builtin:sphere", CastShadows = false })
        entity:add("Material", { BaseColor = { 0.45, 0.6, 0.75, 1 }, Roughness = 0.1 })
        local angle = k * 2.4
        self.drops[#self.drops + 1] = { entity = entity, at = at, age = 0, way = vec3(math.sin(angle) * 1.3, 0.6 + k % 3 * 0.7, math.cos(angle) * 1.3) }
    end
end

-- His own water bursts: seen and heard at once.
function Stage:own_splash(at)
    self:splash(at)
    local way = at - scene.find("Camera"):get_position()
    self:play("splash", Rules.noise.splash - math.max(0, math.log(math.max(way:length(), 1)) * 0.8), way:normalized(), 0)
end

-- A bell on each door that he knows to have one: on the leaf's upper corner, to be seen from both sides.
function Stage:show_bells(client)
    local doors = self.world.doors
    for i, door in ipairs(doors.list) do
        local there = (client.snapshot.bells or 0) & 1 << (i - 1) ~= 0
        local bell = self.bells[i]
        if there and not bell then
            bell = scene.create("Bell")
            bell:set_scale(vec3(0.14))
            bell:add("Mesh", { Mesh = "builtin:sphere" })
            bell:add("Material", { BaseColor = { 0.8, 0.58, 0.22, 1 }, Metallic = 0.9, Roughness = 0.3 })
            self.bells[i] = bell
        elseif bell and not there then
            scene.destroy(bell)
            self.bells[i] = nil
        end
        if there then bell:set_position(door.hinge + (doors:tip(i, door.swing) - door.hinge) * 0.8 + vec3(0, 1.85, 0)) end
    end
end

function Stage:move_bolts(dt)
    for k = #self.flights, 1, -1 do
        local flight = self.flights[k]
        flight.pending = flight.pending + dt
        while flight and flight.pending >= Rules.TICK do
            flight.pending = flight.pending - Rules.TICK
            local burst = Bolt.step(flight.bolt, function(from, to) return self.world:flame_on_way(from, to) end)
            if burst then
                scene.destroy(flight.entity)
                table.remove(self.flights, k)
                if flight.own then self:own_splash(burst) end
                flight = nil
            else
                flight.entity:set_position(flight.bolt.at)
                flight.entity:look_at(flight.bolt.at + flight.bolt.velocity)
            end
        end
    end
    for k = #self.drops, 1, -1 do
        local drop = self.drops[k]
        drop.age = drop.age + dt
        if drop.age > DROPS_LAST then
            scene.destroy(drop.entity)
            table.remove(self.drops, k)
        else
            drop.entity:set_position(drop.at + drop.way * drop.age - vec3(0, 4.9 * drop.age * drop.age, 0))
        end
    end
end

-- The blood he has come to see.
function Stage:mark_blood(client)
    for k = #self.unseen, 1, -1 do
        local position = self.unseen[k]
        if fog.can_see(position + vec3(0, 0.05, 0)) then
            table.remove(self.unseen, k)
            local mark = scene.create("Blood")
            mark:set_position(position)
            mark:set_rotation(vec3(0, (#self.blood * 137) % 360, 0))
            mark:add("Decal", BLOOD)
            self.blood[#self.blood + 1] = mark
            client.blood = position
        end
    end
end

-- Does his eye fall on a light, or on something it lights, himself too?
function Stage:sees_light(client, i)
    local light = self.world.light
    if fog.can_see(light:flame(i, 1.7)) then return true end
    if client.state and light:alone(i, client.state.position + vec3(0, 1, 0)) > 1 then return true end
    for _, at in ipairs(light:places(i)) do
        if fog.can_see(at) then return true end
    end
    return false
end

function Stage:show_lights(client)
    local light, told = self.world.light, client.snapshot
    local mask, broken = light.on, light.broken
    for i = 1, #light.list do
        local bit = 1 << (i - 1)
        if ((mask ~ told.lights) | (broken ~ told.broken)) & bit ~= 0 and (self.fresh or self:sees_light(client, i)) then
            mask, broken = mask & ~bit | told.lights & bit, broken & ~bit | told.broken & bit
        end
    end
    light:set(mask)
    light:smash(broken)
end

-- What lies where he has not looked yet is not there for him; what he has seen stays until he sees that it is gone.
function Stage:show_loot(client)
    for i = 1, Protocol.TARGETS + #self.loot do
        local there = client.snapshot.gone & 1 << (i - 1) == 0
        if self.shown[i] ~= there then
            local entity = i <= Protocol.TARGETS and self.world.targets[i].entity or self.loot[i - Protocol.TARGETS]
            local seen = fog.can_see(entity:get_position() + vec3(0, 0.12, 0))
            if seen then self.shown[i] = there end
            if seen or self.shown[i] == nil then entity:set("Mesh", { Visible = seen and there }) end
        end
    end
end

function Stage:update(client)
    for _, event in ipairs(client.events) do self:event(event, client) end
    if not client.snapshot then return end
    self:move_bolts(client.clock - (self.moved_at or client.clock))
    self:move_grenades(client.clock - (self.moved_at or client.clock))
    self.moved_at = client.clock
    self:show_lights(client)
    self:show_loot(client)
    self:show_bells(client)
    self:mark_blood(client)
    self.fresh = false
end

return Stage
