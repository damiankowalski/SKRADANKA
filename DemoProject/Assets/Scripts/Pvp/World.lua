-- The duel's map as both ends know it: who stands in for the players, where they start, the main targets, the stashes, the
-- exits and the places small loot may lie, by the names the scene gives them (Tools/BuildDemoProject.py, build_duel_lab).
local Doors = require("Scripts/Pvp/Doors")
local Light = require("Scripts/Pvp/Light")
local Move = require("Scripts/Pvp/Move")
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")

local World = {}
World.__index = World

World.NAMES = { guard = "Guard", thief = "Thief" }
World.TARGETS = { "the candelabrum", "the jewel box", "the ledger" } -- Target1 to Target3
World.ROOMS = { "Library", "Hall", "Treasury", "Kitchen", "Courtyard", "Guardroom", "Cellar", "Entry", "Chapel" } -- Room1 to Room9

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
    world.rooms = places("Room", #World.ROOMS)
    for i, room in ipairs(world.rooms) do room.name = World.ROOMS[i] end
    world.doorways = places("Doorway")
    world.windows = {} -- the middles of the panes, which show the night, and the way along them
    for i, window in ipairs(places("Window")) do world.windows[i] = { position = window.position, along = window.entity:right() } end
    if #world.exits == 0 or #world.spots < Protocol.LOOT or #world.spots > 255 then
        error("the scene needs an exit and " .. Protocol.LOOT .. " to 255 places for loot")
    end
    world.doors = Doors.new()
    if #world.doors.list ~= Protocol.DOORS then error("the scene needs Door1 to Door" .. Protocol.DOORS) end
    world.light = Light.new(world.doors)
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

-- The door that F would work: one that is nearer than anything else F does there. know: { doors, lights, broken, gone, loot,
-- private (the thief's) }, as he knows them; both ends ask, and must agree.
function World:door_first(position, role, know)
    local i, distance = self:door_for(position, know.doors)
    if not i then return nil end
    local function nearer(place) return place and Light.flat(place.position - position):length() < distance end
    local _, _, light = self:light_for(position, role, know.lights, know.broken)
    if light and light < distance then return nil end
    if role == "thief" and know.private then
        local private = know.private
        local thing = self:thing_for(position, know.gone, know.loot, private.carried)
        if thing and nearer(thing <= Protocol.TARGETS and self.targets[thing] or self.spots[know.loot[thing - Protocol.TARGETS].spot]) then return nil end
        local stash, exit = self:stash_for(position, private), self:exit_for(position)
        if nearer(stash and self.stashes[stash]) or nearer(exit and self.exits[exit]) then return nil end
    end
    return i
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
-- out, the guard lights one that is out) or "switch" and which (pressed: a lamp off or on). Nil: nothing.
function World:light_for(position, role, lights, broken)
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
    return kind, best, nearest
end

-- What he does with F held, standing still: "stash" or "torch", and which. Both ends ask, and must agree (Move.how).
function World:held_for(position, role, lights, broken, private)
    local stash = role == "thief" and self:stash_for(position, private)
    if stash then return "stash", stash end
    local kind, i = self:light_for(position, role, lights, broken)
    if kind == "torch" then return kind, i end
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

-- The name of the room a point is in: the nearest one's.
function World:room_at(position)
    local best, nearest = nil, math.huge
    for _, room in ipairs(self.rooms) do
        local distance = room.position:distance(position)
        if distance < nearest then best, nearest = room.name, distance end
    end
    return best
end

function World:exit_for(position)
    for i, exit in ipairs(self.exits) do
        if self:reaches(position, exit) then return i end
    end
    return nil
end

return World
