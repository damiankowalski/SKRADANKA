-- A bot's virtual keyboard and mouse: the functions of the input table that Scripts/Pvp/Controls.lua reads, and the two
-- things every bot does with them, turning the view and walking a path, and what it can see. A bot sets keys, never positions, so it is bound
-- by the same speeds and the same network as a person; it turns no faster than TURN (a person's mouse has no such limit).
local Doors = require("Scripts/Pvp/Doors")
local Move = require("Scripts/Pvp/Move")
local Rules = require("Scripts/Pvp/Rules")

local Keys = {}

local TURN = 180      -- degrees a second a bot turns its view at most
local SENSITIVITY = 0.12 -- degrees a count (Client.lua)
local CORNER = 0.35   -- metres: a path's corner counts as reached this close
local AT_DOOR = 1.5   -- metres: this near to a shut door on his way he opens it
local ROUND = 0.5     -- metres: how far from an open leaf's edge he goes round it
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

-- The clearest of the new sounds; nil: nothing.
function Keys.loudest(view)
    local best = nil
    for _, sound in ipairs(view.heard) do if not best or sound.level > best.level then best = sound end end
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
        local corner = keys.past_doors(view, keys.corner(view, point, 60))
        corner = keys.unstick(view, corner)
        keys.look(view, Keys.yaw_to(view.own.position, corner))
        keys.go(view, corner, sprint)
        return false
    end
    -- Would F work a door here, and not what he is after? Then he has to go nearer to that.
    function keys.door_wins(view) return view.world:door_first(view.own.position, view.role, view.knows) ~= nil end
    -- The doors on his way to a corner: a shut one he opens (F), round the leaf of an open one he goes. Behind him he shuts the one he
    -- opened, unless somebody he would rather watch is in sight. Returns where to go now.
    function keys.past_doors(view, corner)
        local position, doors = view.own.position, view.world.doors
        keys.door_wait = (keys.door_wait or 0) - 1
        local function press(i)
            if keys.door_wait > 0 or view.world:door_first(position, view.role, view.knows) ~= i then return false end
            keys.press("F")
            keys.door_wait = 25
            return true
        end
        for i, door in ipairs(doors.list) do
            local offset = Keys.flat(position - door.centre)
            if offset:length() < 3.5 then
                local swing, target = Doors.at(view.doors, i)
                local jamb = door.hinge + door.along * door.width
                local through = crosses(position, corner + (corner - position) * 0.05, door.hinge, jamb)
                if through and target == 0 and offset:length() < AT_DOOR then
                    if press(i) then keys.opened, keys.opened_side = i, offset:dot(door.facing) > 0 end
                elseif keys.opened == i and not through and target ~= 0 and (offset:dot(door.facing) > 0) ~= keys.opened_side
                    and offset:length() > 1.0 and (view.role == "thief" or not Keys.sees(view, 180)) then
                    if press(i) then keys.opened = nil end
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
        if not keys.path or keys.path_age >= refresh or keys.path_to:distance(point) > 3 then
            local path = nav.path(position, point)
            keys.path = path and path.points or { point }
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
