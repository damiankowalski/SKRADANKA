-- A bot's virtual keyboard and mouse: the functions of the input table that Scripts/Pvp/Controls.lua reads, and the two
-- things every bot does with them, turning the view and walking a path, and what it can see. A bot sets keys, never positions, so it is bound
-- by the same speeds and the same network as a person; it turns no faster than TURN (a person's mouse has no such limit).
local Doors = require("Scripts/Pvp/Doors")
local Locks = require("Scripts/Pvp/Locks")
local Move = require("Scripts/Pvp/Move")
local Rules = require("Scripts/Pvp/Rules")

local Keys = {}

local TURN = 180      -- degrees a second a bot turns its view at most
local SENSITIVITY = 0.12 -- degrees a count (Client.lua)
local CORNER = 0.35   -- metres: a path's corner counts as reached this close
local AT_DOOR = 1.5   -- metres: this near to a shut door on his way he opens it
local ROUND = 0.5     -- metres: how far from an open leaf's edge he goes round it
local CLEAR = 1.75    -- metres from a doorway: there its leaf passes him
local LOCKING = 200   -- ticks he gives himself to lock a door behind him
local BARRED = 90     -- ticks at a locked door till even one in a hurry picks it: there is no other way
local PICKING = 15    -- metres of another way that are as good as picking a lock
local SILL = 1.3      -- metres before and behind an open window: from there he runs at it, and there he is through
local CLIMBING = 4    -- metres of walking that a climb costs him
local CLIMB_TICKS = 150 -- he gives himself to get through
local HURRIED = 1000  -- and when he is in a hurry
local STUCK = 45      -- ticks of walking without getting anywhere before he tries another way

function Keys.flat(v) return vec3(v.x, 0, v.z) end

function Keys.yaw_to(from, to) return math.deg(math.atan(from.x - to.x, from.z - to.z)) end

-- Where to stand for a thing that stands on something: the nearest floor.
function Keys.floor(point) return nav.closest_point(vec3(point.x, 0, point.z), 2) or point end

-- Does he see the other one: within `half` degrees of where he looks and nothing solid between? 180 is all round, which the
-- camera behind his back nearly gives a person.
function Keys.sees(view, half)
    local rival = view.rival
    if not rival or rival.pose == "dead" then return false end
    local own = view.own
    if Keys.off(own, rival.position) > half then return false end
    return view.world:clear(own.position + vec3(0, 1.6, 0), rival.position + vec3(0, rival.height * 0.7, 0))
end

-- Can the rival be told from the dark: lit himself, or black before something bright, which the server sends him for from afar?
-- Near by he is always sent, and then only light shows him, as on a person's screen.
function Keys.shows(view)
    local rival, light = view.rival, view.world.light
    if not rival then return false end
    if light:brightness(rival.position, rival.height, view.world.entities[view.role == "guard" and "thief" or "guard"], Move.aside(rival)) > 1 then return true end
    return view.role == "guard" and rival.position:distance(view.own.position) > 4.5
end

-- About where a sound was made, as a person guesses: from its side, and the farther the fainter. usual: how loud such a thing is.
function Keys.guess(view, sound, usual)
    local far = math.max(1.5, math.min(14, 1.4 * 2 ^ ((usual - sound.muffling - sound.level) / 2)))
    return Keys.floor(view.own.position + Keys.flat(sound.direction) * far)
end

-- The clearest of the new sounds, but for the bell of a door he himself has just opened; nil: nothing.
local OWN_BELL = 60 -- ticks after he worked a door
function Keys.loudest(view, keys)
    local best = nil
    for _, sound in ipairs(view.heard) do
        local own = sound.name == "bell" and keys and view.tick - (keys.worked_at or -OWN_BELL) < OWN_BELL
        if not own and (not best or sound.level > best.level) then best = sound end
    end
    return best
end

-- Degrees between where somebody looks and a point.
function Keys.off(state, point)
    return math.abs(Rules.degrees(Rules.turn(state.yaw, Rules.units(Keys.yaw_to(state.position, point)) % Rules.UNITS)))
end

-- Does the way from a to b cross the way from c to d, on the floor?
local function crosses(a, b, c, d)
    local function side(p, q, r) return (q.x - p.x) * (r.z - p.z) - (q.z - p.z) * (r.x - p.x) end
    return side(a, b, c) * side(a, b, d) < 0 and side(c, d, a) * side(c, d, b) < 0
end

-- The way from one place to another, round the doors he knows to be locked where that is at most `longer` metres farther; else the
-- shortest. Points to walk to, one after the other, and how long it is, a locked door on it reckoned as `longer` metres. That is the same measure
-- wherever he stands: with two of them he would turn round and round between two ways.
local function way(view, from, to, longer)
    local world, path = view.world, nav.path(from, to)
    local points = path and path.points or { to }
    local know, barred = view.knows, {}
    for i = 1, #world.doors.list do if Locks.known(know, i) then barred[#barred + 1] = world.doors.list[i] end end
    local function length(list)
        local sum, at = 0, from
        for _, point in ipairs(list) do sum, at = sum + at:distance(point), point end
        return sum
    end
    if view.role == "guard" or #barred == 0 then return points, length(points) end
    local function meets(list)
        local at = from
        for _, point in ipairs(list) do
            for _, door in ipairs(barred) do if crosses(at, point, door.hinge, door.hinge + door.along * door.width) then return true end end
            at = point
        end
        return false
    end
    if not meets(points) then return points, length(points) end
    local picking = length(points) + longer
    -- From doorway to doorway through the rooms, the barred ones left out (Dijkstra's, over a dozen of them).
    local nodes = { { at = from, rooms = { world:room_of(from) }, far = 0 }, { at = to, rooms = { world:room_of(to) }, far = math.huge } }
    for _, doorway in ipairs(world.doorways) do
        local shut, floor = false, vec3(doorway.position.x, 0, doorway.position.z)
        for _, door in ipairs(barred) do shut = shut or Keys.flat(door.centre - floor):length() < 0.5 end
        local across = Keys.flat(doorway.entity:forward())
        if not shut then nodes[#nodes + 1] = { at = floor, rooms = { world:room_of(floor + across), world:room_of(floor - across) }, far = math.huge } end
    end
    local function joined(a, b)
        for _, x in ipairs(a.rooms) do for _, y in ipairs(b.rooms) do if x == y then return true end end end
        return false
    end
    while true do
        local best = nil
        for _, node in ipairs(nodes) do if not node.done and node.far < (best and best.far or math.huge) then best = node end end
        if not best or best == nodes[2] then break end
        best.done = true
        for _, node in ipairs(nodes) do
            local far = best.far + best.at:distance(node.at)
            if not node.done and far < node.far and joined(best, node) then node.far, node.before = far, best end
        end
    end
    if nodes[2].far == math.huge then return points, picking end
    local stops, node = {}, nodes[2]
    while node ~= nodes[1] do
        table.insert(stops, 1, node.at)
        node = node.before
    end
    local round, at = {}, from
    for _, stop in ipairs(stops) do
        local leg = nav.path(at, stop)
        for _, point in ipairs(leg and leg.points or { stop }) do round[#round + 1] = point end
        at = stop
    end
    if length(round) <= picking then return round, length(round) end
    return points, picking
end

-- The open window that shortens the way from one place to another the most: how long the way is then, the points to walk to first, and the
-- window ({ before, behind }; nil: on foot all the way, or no way at all). measure(from, to): how long a way on foot is, and its points.
local function climb(world, from, to, measure)
    local least, points = measure(from, to)
    local best = nil
    for _, window in ipairs(world.casements) do
        local across = Keys.flat(window.entity:forward()) * SILL
        if (from - window.position):dot(across) > 0 then across = across * -1 end
        local a, b = window.position - across, window.position + across
        if not least or from:distance(a) + CLIMBING + b:distance(to) < least then
            local there, first = measure(from, a)
            local on = there and (not least or there + CLIMBING < least) and measure(b, to)
            if on and (not least or there + CLIMBING + on < least) then least, points, best = there + CLIMBING + on, first, { before = a, behind = b } end
        end
    end
    return least, points, best
end

-- How far it is for a bot, its windows reckoned with and no locks; nil: no way.
function Keys.distance(world, from, to) return (climb(world, from, to, nav.distance)) end

-- The bot's own random numbers (xorshift32), apart from math.random.
function Keys.random(seed)
    local state = (math.floor(seed) * 2654435761 + 1) % 4294967296
    if state == 0 then state = 0x9E3779B9 end
    return function()
        state = state ~ ((state << 13) & 0xFFFFFFFF)
        state = state ~ (state >> 17)
        state = state ~ ((state << 5) & 0xFFFFFFFF)
        return state / 4294967296
    end
end

function Keys.new(seed)
    local keys = { held = {}, pressed = {}, dx = 0, dy = 0, clicked = false, aims = false, random = Keys.random(seed) }
    function keys.key(name) return keys.held[name] == true end
    function keys.key_pressed(name)
        local was = keys.pressed[name] == true
        keys.pressed[name] = nil
        return was
    end
    function keys.mouse_button(name) return name == "Right" and keys.aims end
    function keys.mouse_pressed(name)
        if name ~= "Left" then return false end
        local was = keys.clicked
        keys.clicked = false
        return was
    end
    function keys.mouse_delta()
        local dx, dy = keys.dx, keys.dy
        keys.dx, keys.dy = 0, 0
        return dx, dy
    end

    -- Moves the mouse towards a yaw, for a tick; returns how far off the view was (degrees).
    function keys.look(view, yaw)
        local off = Rules.degrees(Rules.turn(view.own.yaw, Rules.units(yaw) % Rules.UNITS))
        local most = TURN * Rules.TICK
        keys.dx = -math.max(-most, math.min(most, off)) / SENSITIVITY
        return math.abs(off)
    end

    -- The same up and down, towards a pitch in degrees.
    function keys.tilt(view, pitch)
        local off = pitch - Rules.degrees(view.own.pitch)
        local most = TURN * Rules.TICK
        keys.dy = -math.max(-most, math.min(most, off)) / SENSITIVITY
        return math.abs(off)
    end

    -- Holds the keys to go straight towards a point whatever way the view faces. sprint: true, or "run", or "crouch".
    function keys.go(view, point, sprint)
        local off = Rules.degrees(Rules.turn(view.own.yaw, Rules.units(Keys.yaw_to(view.own.position, point)) % Rules.UNITS))
        keys.held = { LeftShift = sprint == true or sprint == "run", LeftAlt = sprint == true }
        keys.crouch(view, sprint == "crouch")
        if math.abs(off) < 67.5 then keys.held.W = true end
        if math.abs(off) > 112.5 then keys.held.S = true end
        if off > 22.5 and off < 157.5 then keys.held.A = true end
        if off < -22.5 and off > -157.5 then keys.held.D = true end
    end
    function keys.press(name) keys.pressed[name] = true end
    -- Walks to a point by the shortest way, looking along it; true once there.
    function keys.walk(view, point, sprint)
        if Keys.flat(point - view.own.position):length() < CORNER then
            keys.stand()
            return true
        end
        if keys.at_lock(view) then return false end
        keys.hurries = sprint == true -- no time for a lock
        if keys.through(view) then return false end
        local corner = keys.past_doors(view, keys.corner(view, point, 60))
        if keys.picks then
            keys.picks = nil
            keys.held = { F = not view.own.spent } -- the press that found it locked is let go of first
            return false
        end
        corner = keys.unstick(view, corner)
        keys.look(view, Keys.yaw_to(view.own.position, corner))
        keys.go(view, corner, sprint)
        return false
    end
    -- At a window on his way: he runs at it and jumps, till he is behind it. True: he is at it.
    function keys.through(view)
        local window, position = keys.window, view.own.position
        if not window then return false end
        local across = Keys.flat(window.behind - window.before):normalized()
        if not window.till then
            if Keys.flat(window.before - position):length() > CORNER then return false end
            window.till = view.tick + CLIMB_TICKS
        end
        local past = (position - window.behind):dot(across)
        if past > -0.3 or view.tick > window.till then
            if past <= -0.3 then keys.no_window = view.tick + 20 * CLIMB_TICKS end -- it does not work: round by the doors
            keys.window, keys.path, keys.was = nil, nil, nil
            return false
        end
        local middle = (window.before + window.behind) * 0.5
        local ahead = (middle - position):dot(across)
        local point = ahead > 0 and middle + across * 0.2 or window.behind + across
        keys.look(view, Keys.yaw_to(position, point))
        keys.go(view, point, "run")
        if view.own.grounded ~= false and ahead > 0 and ahead < SILL - 0.2 and view.own.height > 1.45 then keys.press("Space") end
        return true
    end
    -- Would F work a door here, and not what he is after? Then he has to go nearer to that.
    function keys.door_wins(view) return view.world:door_first(view.own.position, view.role, view.knows) ~= nil end
    -- The guard's key once he has shut a door behind him: he waits until it has fallen shut, and turns it. keys.locks: nil, he locks again
    -- what he unlocked; "all", he locks every door he passes. True: he is at it.
    function keys.at_lock(view)
        if view.role ~= "guard" then return false end
        local position, know = view.own.position, view.knows
        keys.key_wait = (keys.key_wait or 0) - 1
        if view.own.turn then
            keys.stand()
            return true
        end
        if keys.locks == "all" and not keys.to_lock and not keys.opened then
            local i = view.world:door_for(position, know.doors)
            local door = i and view.world.doors.list[i]
            local next = keys.path and keys.path[keys.path_index]
            if i and Locks.shut(know.doors, i) and not Locks.known(know, i)
                and not (next and crosses(position, next + (next - position) * 0.05, door.hinge, door.hinge + door.along * door.width)) then
                keys.to_lock, keys.lock_until = i, view.tick + LOCKING
            end
        end
        local i = keys.to_lock
        if not i then return false end
        local door = view.world.doors.list[i]
        local offset = Keys.flat(position - door.centre)
        if view.tick > keys.lock_until or Locks.known(know, i) or offset:length() > 3 then
            keys.to_lock = nil
            return false
        end
        keys.stand()
        if not Locks.shut(know.doors, i) then
            if offset:length() < CLEAR then keys.go(view, position + door.facing * (offset:dot(door.facing) > 0 and 1 or -1), false) end -- out of the leaf's way
        elseif view.world:door_for(position, know.doors) ~= i then
            keys.go(view, door.centre, false)
        elseif keys.key_wait <= 0 then
            keys.press("R")
            keys.key_wait = 60
        end
        return true
    end
    -- The doors on his way to a corner: a shut one he opens (F; the thief picks it once he knows it is locked: keys.picks), round the leaf of an open one he goes. Behind him he shuts the one he
    -- opened, unless somebody he would rather watch is in sight. Returns where to go now.
    function keys.past_doors(view, corner)
        local position, doors = view.own.position, view.world.doors
        keys.door_wait = (keys.door_wait or 0) - 1
        local function press(i)
            if keys.door_wait > 0 or view.world:door_first(position, view.role, view.knows) ~= i then return false end
            keys.press("F")
            keys.door_wait, keys.worked_at = 25, view.tick
            return true
        end
        for i, door in ipairs(doors.list) do
            local offset = Keys.flat(position - door.centre)
            if offset:length() < 3.5 then
                local swing, target = Doors.at(view.doors, i)
                local jamb = door.hinge + door.along * door.width
                local through = crosses(position, corner + (corner - position) * 0.05, door.hinge, jamb)
                if through and target == 0 and offset:length() < AT_DOOR then
                    local locked = Locks.known(view.knows, i)
                    if locked and view.role == "thief" then
                        if view.tick - (keys.barred_at or -math.huge) > BARRED then keys.barred_since = view.tick end
                        keys.barred_at = view.tick
                        keys.picks = (not keys.hurries or view.tick - keys.barred_since > BARRED) and view.world:door_first(position, view.role, view.knows) == i
                        keys.opened, keys.opened_side = i, offset:dot(door.facing) > 0
                    elseif press(i) then
                        keys.opened, keys.opened_side, keys.unlocked = i, offset:dot(door.facing) > 0, locked
                    end
                elseif keys.opened == i and not through and target ~= 0 and (offset:dot(door.facing) > 0) ~= keys.opened_side
                    and offset:length() > 1.0 and (view.role == "thief" or not Keys.sees(view, 180)) then
                    if press(i) then
                        keys.opened = nil
                        if view.role == "guard" and (keys.locks == "all" or keys.unlocked) then keys.to_lock, keys.lock_until = i, view.tick + LOCKING end
                    end
                elseif swing ~= 0 then
                    local tip = doors:tip(i, swing)
                    local out = (tip - door.hinge):normalized()
                    if crosses(position, corner, door.hinge, tip + out * (ROUND - 0.1)) then return tip + out * ROUND end
                end
            elseif keys.opened == i and offset:length() > 3 then
                keys.opened = nil -- too late
            end
        end
        return corner
    end

    -- He walks and gets nowhere (a leaf against the other one, a corner): a few steps some other way, then a new path.
    function keys.unstick(view, corner)
        local position = view.own.position
        if not keys.was or keys.was:distance(position) > 0.25 then keys.was, keys.was_tick = position, view.tick end
        if keys.aside then
            if view.tick < keys.aside_until then return keys.aside end
            keys.aside, keys.path, keys.was = nil, nil, nil
        elseif view.tick - (keys.was_tick or view.tick) > STUCK and view.tick - keys.was_tick < 4 * STUCK then
            local angle = keys.random() * 2 * math.pi
            keys.aside, keys.aside_until = position + vec3(math.sin(angle), 0, math.cos(angle)) * 1.5, view.tick + 25
            keys.stuck = (keys.stuck or 0) + 1
            return keys.aside
        elseif view.tick - (keys.was_tick or view.tick) >= 4 * STUCK then
            keys.was = nil -- he stood somewhere meanwhile, on purpose
        end
        return corner
    end
    function keys.stand() keys.held = {} end
    -- C pressed when he is not yet as he should be (not again before the server had the time to answer).
    function keys.crouch(view, down)
        keys.crouch_wait = (keys.crouch_wait or 0) - 1
        if (view.own.height < 1.45) ~= down and keys.crouch_wait <= 0 then
            keys.press("C")
            keys.crouch_wait = 40
        end
    end

    -- The next corner on the way to a point (looked up again only every so often).
    function keys.corner(view, point, refresh)
        local position = view.own.position
        local locks = view.knows and view.knows.locks or 0
        if not keys.path or keys.path_age >= refresh or keys.path_to:distance(point) > 3 or keys.path_locks ~= locks then
            local function measure(from, to)
                local points, long = way(view, from, to, keys.hurries and HURRIED or PICKING)
                return long, points
            end
            if view.tick > (keys.no_window or -math.huge) then
                local _, points, window = climb(view.world, position, point, measure)
                keys.path, keys.window = points, window
            else
                keys.window, keys.path = nil, select(2, measure(position, point))
            end
            keys.path_locks = locks
            keys.path_age, keys.path_to, keys.path_index = 0, point, 1
        end
        keys.path_age = keys.path_age + 1
        while keys.path_index < #keys.path and Keys.flat(keys.path[keys.path_index] - position):length() < CORNER do
            keys.path_index = keys.path_index + 1
        end
        return keys.path[keys.path_index]
    end
    return keys
end

return Keys
