-- The duel's doors as both ends know them (docs/Multiplayer.md, "Doors"). The leaf is the one of the game for one
-- (Scripts/Shared/DoorLeaf.lua), the locks are Locks.lua's, and nobody opens them but the two players.
--
-- How all of them stand is one string, a byte for each: how far it has swung, in ticks (-FULL..FULL, 0 shut), and where it is
-- going (-1, 0, 1). Whole numbers, so that the server and the client that replays its inputs come to the same. The functions
-- take such a string and give the next one, and keep nothing; only `pose` touches the world.
local DoorLeaf = require("Scripts/Shared/DoorLeaf")
local Noises = require("Scripts/AI/Noises")
local Rules = require("Scripts/Pvp/Rules")

local Doors = {}
Doors.__index = Doors

local STEP = DoorLeaf.SWING_SPEED * Rules.TICK              -- degrees a tick
local FULL = math.ceil(DoorLeaf.OPEN_ANGLE / STEP)          -- ticks from shut to open
local BODY = 0.3 + 0.04 + 0.03 -- metres: a player's radius, half the leaf's thickness and a gap, so that a leaf never pushes anybody
local STAGES = 8               -- the bounced light follows a swinging leaf in so many steps
local GLOW_REACH = 1.8         -- metres from the doorway's middle: what passes there goes another way when the leaf moves

Doors.MOST = 32 -- as many bits has the number that says which are locked
Doors.OPEN_NOISE, Doors.SHUT_NOISE = Noises.sounds.DoorOpen.loudness, Noises.sounds.DoorShut.loudness

local function encode(swing, target) return string.char((swing + FULL) * 3 + target + 1) end

-- How far door i has swung, in ticks, and where it goes.
function Doors.at(state, i)
    local byte = state:byte(i)
    return byte // 3 - FULL, byte % 3 - 1
end

function Doors.valid(state)
    for i = 1, #state do if state:byte(i) // 3 > 2 * FULL then return false end end
    return true
end

function Doors.shut(count) return encode(0, 0):rep(count) end

local function put(state, i, swing, target) return state:sub(1, i - 1) .. encode(swing, target) .. state:sub(i + 1) end

function Doors.copy(state, from, i) return state:sub(1, i - 1) .. from:sub(i, i) .. state:sub(i + 1) end

-- Degrees of a swing in ticks, which may be between two.
function Doors.angle(swing) return math.max(-DoorLeaf.OPEN_ANGLE, math.min(DoorLeaf.OPEN_ANGLE, swing * STEP)) end

function Doors.new()
    local self = setmetatable({ list = {}, states = 0 }, Doors)
    for i = 1, Doors.MOST do
        local entity = scene.find("Door" .. i)
        if not entity then break end
        local panel, lock = nil, nil
        for _, child in ipairs(entity:children()) do
            if child:get_name() == "Panel" then panel = child end
            if child:get_name() == "Lock" then lock = child:get_position() end
        end
        if not panel then error("Door" .. i .. " has no panel") end
        local width = panel:get_scale().x + 0.02 -- as Tools/BuildDemoProject.py makes it
        local leaf = DoorLeaf.new(entity, width, DoorLeaf.OPEN_ANGLE, DoorLeaf.SWING_SPEED)
        self.list[i] = { entity = entity, panel = panel, leaf = leaf, lock = lock or leaf:center() + vec3(0, 1, 0), width = width, hinge = entity:get_position(), centre = leaf:center(),
            along = leaf:along(), facing = leaf:facing(), swing = 0 }
    end
    self.all_shut = Doors.shut(#self.list)
    return self
end

-- Where the leaf's far edge is, on the floor, for a swing in ticks.
function Doors:tip(i, swing)
    local door, angle = self.list[i], math.rad(Doors.angle(swing))
    return door.hinge + (door.along * math.cos(angle) + door.facing * math.sin(angle)) * door.width
end

-- How far somebody's middle is from the leaf, on the floor.
function Doors:gap(i, swing, position)
    local from = self.list[i].hinge
    local way, offset = self:tip(i, swing) - from, vec3(position.x - from.x, 0, position.z - from.z)
    local part = math.max(0, math.min(1, offset:dot(way) / way:dot(way)))
    return (offset - way * part):length()
end

-- Somebody at a position works door i: an open one shuts, a shut one opens away from him. One caught on its way shut opens again.
function Doors:work(state, i, position)
    local swing, target = Doors.at(state, i)
    if target ~= 0 then return put(state, i, swing, 0) end
    if swing ~= 0 then return put(state, i, swing, swing > 0 and 1 or -1) end
    return put(state, i, 0, self.list[i].leaf:away_from(position))
end

-- A tick later. A leaf waits for whoever is in its way (bodies: the players' positions). Second: the doors that fell shut now.
function Doors:step(state, bodies)
    if state == self.all_shut then return state, nil end
    local fell = nil
    for i = 1, #self.list do
        local swing, target = Doors.at(state, i)
        local way = target * FULL - swing
        if way ~= 0 then
            local next_swing, free = swing + (way > 0 and 1 or -1), true
            for _, body in ipairs(bodies) do
                local gap = self:gap(i, next_swing, body)
                if gap < BODY and gap < self:gap(i, swing, body) then free = false end
            end
            if free then
                state = put(state, i, next_swing, target)
                if next_swing == 0 then fell = fell or {} fell[#fell + 1] = i end
            end
        end
    end
    return state, fell
end

-- Turns a leaf, and its body with it at once: nothing is ever carried or thrown by it.
local function turn(door, swing)
    if door.swing == swing then return end
    door.swing = swing
    door.leaf:show(Doors.angle(swing))
    door.panel:set_rotation(vec3(0, 0, 0))
end

-- The world as a state says. later, part: a state after it, and how much of the way there (for the picture).
function Doors:pose(state, later, part)
    for i, door in ipairs(self.list) do
        local swing = Doors.at(state, i)
        turn(door, later and swing + (Doors.at(later, i) - swing) * part or swing)
    end
end

-- Traces how the light off the walls changes with one door more open; true once all are done.
function Doors:prepare()
    if self.states >= #self.list then return true end
    self.states = self.states + 1
    local door = self.list[self.states]
    local was = {}
    for i, other in ipairs(self.list) do was[i] = other.swing turn(other, 0) end
    turn(door, FULL)
    door.glow = bounce.add_state(door.centre + vec3(0, 1.1, 0), GLOW_REACH)
    for i, other in ipairs(self.list) do turn(other, was[i]) end
    return false
end

-- Lets as much light through as the leaves do now.
function Doors:light()
    for _, door in ipairs(self.list) do
        local stage = math.floor(math.abs(door.swing) / FULL * STAGES + 0.5)
        if door.glow and door.stage ~= stage then
            door.stage = stage
            bounce.set_state(door.glow, stage / STAGES)
        end
    end
end

-- Does something with every door open, and puts them back.
function Doors:while_open(what)
    while not self:prepare() do end
    local was = {}
    for i, door in ipairs(self.list) do was[i] = door.swing turn(door, FULL) end
    self:light()
    local result = what()
    for i, door in ipairs(self.list) do turn(door, was[i]) end
    self:light()
    return result
end

return Doors
