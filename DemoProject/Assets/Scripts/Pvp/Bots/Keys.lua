-- A bot's virtual keyboard and mouse: the functions of the input table that Scripts/Pvp/Controls.lua reads, and the two
-- things every bot does with them, turning the view and walking a path. A bot sets keys, never positions, so it is bound
-- by the same speeds, the same turning limit and the same network as a person.
local Controls = require("Scripts/Pvp/Controls")
local Rules = require("Scripts/Pvp/Rules")

local Keys = {}

local TURN = 6         -- degrees a tick a bot turns at most: a person's quick hand, under the server's ceiling
local CORNER = 0.35   -- metres: a path's corner counts as reached this close

function Keys.flat(v) return vec3(v.x, 0, v.z) end

function Keys.yaw_to(from, to) return math.deg(math.atan(from.x - to.x, from.z - to.z)) end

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
    function keys.mouse_motion()
        local dx, dy = keys.dx, keys.dy
        keys.dx, keys.dy = 0, 0
        return dx, dy
    end

    -- Moves the mouse so the view turns to a yaw; returns how far off it is now (degrees).
    function keys.look(view, yaw)
        local off = Rules.degrees(Rules.turn(view.own.yaw, Rules.units(yaw) % Rules.UNITS))
        keys.dx = -Rules.units(math.max(-TURN, math.min(TURN, off))) / Controls.per_count(Controls.TURN_CM)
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
