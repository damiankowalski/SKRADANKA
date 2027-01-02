-- The duel's map as both ends know it: who stands in for the players, where they start, the main targets, the stashes, the
-- exits and the places small loot may lie, by the names the scene gives them (Tools/BuildDemoProject.py, build_duel_lab and build_duel_house).
local Bolt = require("Scripts/Pvp/Bolt")
local Doors = require("Scripts/Pvp/Doors")
local Lamp = require("Scripts/Pvp/Lamp")
local Light = require("Scripts/Pvp/Light")
local Locks = require("Scripts/Pvp/Locks")
local Move = require("Scripts/Pvp/Move")
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")

local World = {}
World.__index = World

World.NAMES = { guard = "Guard", thief = "Thief" }
World.TARGETS = { "the candelabrum", "the jewel box", "the ledger" } -- Target1 to Target3
World.ROOMS = { "Library", "Hall", "Treasury", "Kitchen", "Courtyard", "Guardroom", "Cellar", "Entry", "Chapel" } -- Room1 to Room9, unless a child's name says it
local ROOM = { 7.25, 5.25 } -- metres from a room's middle to its walls, unless its scale says how large it is

local function named(name)
    return scene.find(name) or error("the scene needs an entity called " .. name)
end

local function places(name, count)
    local list = {}
    for i = 1, count or math.huge do
        local entity = scene.find(name .. i)
        if not entity then
            if count then named(name .. i) end
            break
        end
        list[i] = { position = entity:get_position(), entity = entity }
    end
    return list
end

-- A start given by hand for tests: "x z yaw" (game values spawn_guard, spawn_thief).
local function given(role)
    local text = game.get("spawn_" .. role, nil)
    if type(text) ~= "string" then return nil end
    local x, z, yaw = text:match("^(%S+) (%S+) (%S+)$")
    x, z, yaw = tonumber(x), tonumber(z), tonumber(yaw)
    return x and z and yaw and Move.spawn(vec3(x, 0, z), yaw) or nil
end

function World.new()
    local world = setmetatable({ entities = {}, spawns = {} }, World)
    for _, role in ipairs(Protocol.ROLES) do
        world.entities[role] = named(World.NAMES[role])
        local spawn = named("Spawn" .. World.NAMES[role])
        local f = spawn:forward()
        world.spawns[role] = given(role) or Move.spawn(spawn:get_position(), math.deg(math.atan(-f.x, -f.z)))
    end
    world.targets = places("Target", Protocol.TARGETS)
    world.stashes = places("Stash", Protocol.STASHES)
    world.exits = places("Exit")
    world.spots = places("LootSpot")
    world.casements = places("Casement") -- open windows, which a jump takes one through; the bots alone need to know of them
    world.rooms = places("Room")
    for i, room in ipairs(world.rooms) do
        local name, size = room.entity:children()[1], room.entity:get_scale()
        room.name = name and name:get_name() or World.ROOMS[i] or error("Room" .. i .. " has no name")
        room.half = size.x > 1 and { size.x / 2, size.z / 2 } or ROOM
    end
    world.loot_groups = {} -- { places, take }: of so many of the places for loot, one after the other, so many have some
    for i, group in ipairs(places("LootGroup")) do
        local scale = group.entity:get_scale()
        world.loot_groups[i] = { places = math.floor(scale.x + 0.5), take = math.floor(scale.y + 0.5) }
    end
    world.hum = {}
    for i, hum in ipairs(places("Hum")) do world.hum[i] = { position = hum.position, reach = hum.entity:get_scale().x / 2 } end
    Move.ducts = {}
    for i, duct in ipairs(places("Duct")) do
        local half = duct.entity:get_scale() * 0.5
        Move.ducts[i] = { from = duct.position - half, to = duct.position + half }
    end
    world.doorways = places("Doorway")
    world.windows = {} -- the middles of the panes, which show the night, and the way along them
    for i, window in ipairs(places("Window")) do world.windows[i] = { position = window.position, along = window.entity:right() } end
    if #world.exits == 0 or #world.spots < Protocol.LOOT or #world.spots > 255 then
        error("the scene needs an exit and " .. Protocol.LOOT .. " to 255 places for loot")
    end
    world.doors = Doors.new()
    Protocol.for_map(#world.doors.list)
    world.light = Light.new(world.doors)
    world.fuel = places("Fuel") -- where the guard fills his lamp
    world.lamp = Lamp.new(world.light)
    return world
end

-- Is there nothing solid from one point to another? The players themselves never count, nor the thing asked about.
function World:clear(from, to, thing)
    local passing = nil
    for _ = 1, 4 do
        local offset = to - from
        if offset:length() < 0.01 then return true end
        local hit = physics.raycast(from, offset:normalized(), offset:length(), passing)
        if not hit then return true end
        if thing and (hit.entity == thing or hit.entity:parent() == thing) then return true end -- a prop's collider is its child
        if hit.entity ~= self.entities.guard and hit.entity ~= self.entities.thief then return false end
        passing = hit.entity -- go on from there, through him
        from = hit.point
    end
    return true
end

-- Can somebody standing at a position use a thing at a place (of World.new): near enough, and nothing solid in between?
function World:reaches(position, place)
    local offset = place.position - position
    if vec3(offset.x, 0, offset.z):length() > Rules.use_reach or math.abs(offset.y) > 2 then return false end
    return self:clear(position + vec3(0, 1.2, 0), place.position + vec3(0, 0.35, 0), place.entity)
end

-- The door he can work where he stands, the way he knows them: the nearest, by its doorway or by its leaf. And how far away.
function World:door_for(position, state)
    local best, nearest = nil, math.huge
    for i, door in ipairs(self.doors.list) do
        local offset = door.centre - position
        if Light.flat(offset):length() < Rules.door_reach + door.width and math.abs(offset.y) <= 2 then
            local leaf = (door.hinge + self.doors:tip(i, (Doors.at(state, i)))) * 0.5
            for _, point in ipairs({ door.centre, leaf }) do
                local distance = Light.flat(point - position):length()
                if distance < nearest and distance <= Rules.door_reach
                    and self:clear(position + vec3(0, 1.2, 0), point + vec3(0, 1.2, 0), door.panel) then
                    best, nearest = i, distance
                end
            end
        end
    end
    return best, nearest
end

-- The door that F would work: one that is nearer than anything else F does there. know: { doors, locks (Locks.lua), lights, broken, gone, loot,
-- private (the thief's), lamp (the guard's lamp: { at (where it stands, its foot; nil: in his hand), lit, fuel (0 to 1, the guard's
-- alone) }; nil: he knows of none) }, as he knows them; both ends ask, and must agree.
function World:door_first(position, role, know)
    local i, distance = self:door_for(position, know.doors)
    if not i then return nil end
    local function nearer(place) return place and Light.flat(place.position - position):length() < distance end
    local _, _, light = self:light_for(position, role, know.lights, know.broken, know.lamp)
    if light and light < distance then return nil end
    if role == "guard" and nearer(self:lamp_near(position, know.lamp) and { position = know.lamp.at }) then return nil end
    if role == "thief" and know.private then
        local private = know.private
        local thing = self:thing_for(position, know.gone, know.loot, private.carried)
        if thing and nearer(thing <= Protocol.TARGETS and self.targets[thing] or self.spots[know.loot[thing - Protocol.TARGETS].spot]) then return nil end
        local stash, exit = self:stash_for(position, private), self:exit_for(position)
        if nearer(stash and self.stashes[stash]) or nearer(exit and self.exits[exit]) then return nil end
    end
    return i
end

-- How far the guard's lamp is that stands within reach; nil: none does.
function World:lamp_near(position, lamp)
    if not lamp or not lamp.at or not self:reaches(position, { position = lamp.at }) then return nil end
    return Light.flat(lamp.at - position):length()
end

-- Would F take up the guard's standing lamp: it is nearer than a door or a light there?
function World:lamp_first(position, know)
    local distance = self:lamp_near(position, know.lamp)
    if not distance then return false end
    local _, _, light = self:light_for(position, "guard", know.lights, know.broken)
    local _, door = self:door_for(position, know.doors)
    return not (light and light < distance) and not (door and door <= distance)
end

-- Is there a flame that water can put out on a bolt's way, by the lights as the scene has them? Where the bolt meets it.
function World:flame_on_way(from, to)
    local best, nearest = nil, math.huge
    local function try(flame)
        local at = Bolt.nearest(from, to, flame)
        if at:distance(flame) <= Rules.bolt_touch and at:distance(from) < nearest then best, nearest = at, at:distance(from) end
    end
    for i, one in ipairs(self.light.list) do
        if not one.switch and not one.high and self.light:lit(i) then try(one.source:get_position()) end
    end
    if Rules.bolt_lamp and self.lamp.level > 0 then try(self.lamp.at) end
    return best
end

-- The place with oil that he stands at; nil: none.
function World:fuel_for(position)
    for i, place in ipairs(self.fuel) do
        if self:reaches(position, place) then return i end
    end
    return nil
end

-- The stash the thief may use where he stands; nil: none, or nothing to put there. Both ends ask, and must agree: he stands
-- still while he uses it (Move.how).
function World:stash_for(position, private)
    if not private or (private.carried == 0 and private.loot == 0) then return nil end
    for i, stash in ipairs(self.stashes) do
        local bit = 1 << (i - 1)
        if private.open & bit ~= 0 and private.used & bit == 0 and self:reaches(position, stash) then return i end
    end
    return nil
end

-- What F does to a light where he stands, by the lights as he knows them: "torch" and which (held: the thief puts a burning one
-- out, the guard lights one that is out), "lamp" (held: the thief puts out the guard's, which stands there and burns) or "switch" and
-- which (pressed: a lamp off or on). Nil: nothing. And how far away.
function World:light_for(position, role, lights, broken, lamp)
    local best, kind, nearest = nil, nil, math.huge
    for i, light in ipairs(self.light.list) do
        local bit = 1 << (i - 1)
        local usable = light.switch and broken & bit == 0 or not light.switch and (lights & bit ~= 0) == (role == "thief")
        if usable and not light.high then
            local place = { position = light.switch and light.switch_position - vec3(0, 0.35, 0) or self.light:flame(i, 0.95) - vec3(0, 0.35, 0),
                entity = light.switch or light.entity }
            local distance = Light.flat(place.position - position):length()
            if distance < nearest and distance <= Rules.use_reach and self:reaches(position, place) then
                best, kind, nearest = i, light.switch and "switch" or "torch", distance
            end
        end
    end
    local near = role == "thief" and lamp and lamp.lit and self:lamp_near(position, lamp)
    if near and near < nearest then return "lamp", 0, near end
    return kind, best, nearest
end

-- What he does with F or G held, standing still: "pick" (the thief at a door he knows to be locked), "stash", "torch", "lamp", "fuel" (the guard fills his lamp) or "flint" (G: he lights
-- it), "bandage" (B: the thief has a wound), "bell" and "brace" (B and T: the guard at a shut door that has none yet), "unhang" (B: he takes a bell down again), and which. know: as for door_first; hands: his (Hands.lua). Both ends ask, and must agree (Move.how).
local ENOUGH = 0.98 -- of the oil: no more goes in
function World:held_for(position, role, buttons, know, hands)
    local lamp = role == "guard" and know.lamp
    if buttons & Protocol.USE ~= 0 then
        local door = role == "thief" and (know.locks or 0) ~= 0 and self:door_first(position, role, know)
        if door and Locks.known(know, door) then return "pick", door end
        local stash = role == "thief" and self:stash_for(position, know.private)
        if stash then return "stash", stash end
        local fuel = lamp and hands and hands.lamp and lamp.fuel < ENOUGH and self:fuel_for(position)
        if fuel then return "fuel", fuel end
        local kind, i = self:light_for(position, role, know.lights, know.broken, know.lamp)
        if kind == "torch" or kind == "lamp" then return kind, i end
    end
    if lamp and buttons & Protocol.LAMP ~= 0 and not hands.spent and not lamp.lit and lamp.fuel > 0
        and (hands.lamp or self:lamp_near(position, lamp)) then return "flint", 0 end
    local gear, item = buttons & Protocol.GEAR ~= 0, buttons & Protocol.ITEM ~= 0
    if not hands or not gear and not item then return nil end
    if role == "thief" then return gear and (hands.bandages or 0) > 0 and know.private and know.private.wounds > 0 and "bandage" or nil, 0 end
    gear = gear and not hands.fitted -- B has just hung one or taken it down: let go of it first
    local door = (gear or item and (hands.braces or 0) > 0) and self:door_for(position, know.doors)
    if not door or not Locks.shut(know.doors, door) then return nil end
    if gear and (know.bells or 0) & Locks.bit(door) ~= 0 then return "unhang", door end
    if gear and (hands.bells or 0) > 0 then return "bell", door end
    if item and (hands.braces or 0) > 0 and (know.strong or 0) & Locks.bit(door) == 0 then return "brace", door end
    return nil
end

-- The nearest thing he can take, of what is still there: a number of the `gone` mask, the main targets first. With a main
-- target in his arms he takes no second.
function World:thing_for(position, gone, loot, carried)
    local best, nearest = nil, math.huge
    for i = 1, Protocol.TARGETS + #loot do
        local place = i <= Protocol.TARGETS and self.targets[i] or self.spots[loot[i - Protocol.TARGETS].spot]
        if place and gone & 1 << (i - 1) == 0 and (i > Protocol.TARGETS or carried == 0) then
            local distance = place.position:distance(position)
            if distance < nearest and self:reaches(position, place) then best, nearest = i, distance end
        end
    end
    return best
end

-- Is a listener beside a machine that drowns soft sounds?
function World:hums(position)
    for _, hum in ipairs(self.hum) do
        if Light.flat(hum.position - position):length() < hum.reach then return true end
    end
    return false
end

-- Which room a point is in: the smallest whose walls are round it (two of its edges meet at a doorway; then either), else the nearest.
function World:room_of(position)
    local best, nearest, least = nil, math.huge, math.huge
    for i, room in ipairs(self.rooms) do
        local offset = room.position - position
        local far = math.max(math.abs(offset.x) / room.half[1], math.abs(offset.z) / room.half[2])
        local area = far <= 1 and room.half[1] * room.half[2] or math.huge
        if area < least or area == least and far < nearest then best, nearest, least = i, far, area end
    end
    return best
end

function World:room_at(position) return self.rooms[self:room_of(position)].name end

function World:exit_for(position)
    for i, exit in ipairs(self.exits) do
        if self:reaches(position, exit) then return i end
    end
    return nil
end

return World
