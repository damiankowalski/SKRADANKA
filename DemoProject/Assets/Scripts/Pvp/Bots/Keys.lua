-- A bot's virtual keyboard and mouse: the functions of the input table that Scripts/Pvp/Controls.lua reads, and the two
-- things every bot does with them, turning the view and walking a path, and what it can see. A bot sets keys, never positions, so it is bound
-- by the same speeds and the same network as a person; it turns no faster than TURN (a person's mouse has no such limit).
local Rules = require("Scripts/Pvp/Rules")

local Keys = {}

local TURN = 180      -- degrees a second a bot turns its view at most
local SENSITIVITY = 0.12 -- degrees a count (Client.lua)
local CORNER = 0.35   -- metres: a path's corner counts as reached this close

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

-- Degrees between where somebody looks and a point.
function Keys.off(state, point)
    return math.abs(Rules.degrees(Rules.turn(state.yaw, Rules.units(Keys.yaw_to(state.position, point)) % Rules.UNITS)))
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
    local keys = { held = {}, pressed = {}, dx = 0, dy = 0, clicked = false, random = Keys.random(seed) }
    function keys.key(name) return keys.held[name] == true end
    function keys.key_pressed(name)
        local was = keys.pressed[name] == true
        keys.pressed[name] = nil
        return was
    end
    function keys.mouse_pressed()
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

    -- Holds the keys to go straight towards a point whatever way the view faces.
    function keys.go(view, point, sprint)
        local off = Rules.degrees(Rules.turn(view.own.yaw, Rules.units(Keys.yaw_to(view.own.position, point)) % Rules.UNITS))
        keys.held = { LeftShift = sprint, LeftAlt = sprint }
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
        local corner = keys.corner(view, point, 60)
        keys.look(view, Keys.yaw_to(view.own.position, corner))
        keys.go(view, corner, sprint)
        return false
    end
    function keys.stand() keys.held = {} end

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
