-- A water bolt's flight (docs/Multiplayer.md, "The crossbow"): on the server, which decides what it puts out, and on the screens,
-- which only draw it. From where he aims, the view's own line (Scripts/Shared/ShoulderCamera.lua), as in the game for one.
local Rules = require("Scripts/Pvp/Rules")
local ShoulderCamera = require("Scripts/Shared/ShoulderCamera")

local Bolt = {}

local BEFORE = 0.8 -- metres from the shoulder along the view (Scripts/Player.lua)
local LONGEST = 3  -- seconds

-- Where his shot begins and where it goes. who: his entity.
function Bolt.start(who, state)
    local pivot, look = ShoulderCamera.aim(who, state.position, state.height, Rules.degrees(state.yaw), Rules.degrees(state.pitch), state.lean or 0)
    local wall = physics.raycast(pivot, look, BEFORE, who)
    return { at = pivot + look * (wall and math.max(0, wall.distance - 0.05) or BEFORE), velocity = look * Rules.bolt_speed, age = 0, who = who }
end

-- A tick on. flames: a function that says whether a flame is met on the way from one point to another, and where. Returns where it
-- bursts, and what it struck (nil: a flame); or nothing.
function Bolt.step(bolt, flames)
    bolt.age = bolt.age + Rules.TICK
    bolt.velocity = bolt.velocity - vec3(0, 9.81 * Rules.bolt_fall * Rules.TICK, 0)
    local way = bolt.velocity * Rules.TICK
    local from, length = bolt.at, way:length()
    local hit = physics.raycast(from, way:normalized(), length, bolt.who)
    local to = hit and hit.point or from + way
    local flame = flames and flames(from, to)
    bolt.at = flame or to
    if flame then return flame, nil end
    if hit then return hit.point - way:normalized() * 0.04, hit.entity end
    if bolt.age > LONGEST then return to, nil end
    return nil
end

-- The point of a way nearest to another point.
function Bolt.nearest(from, to, point)
    local way = to - from
    local length = way:dot(way)
    return length < 1e-9 and from or from + way * math.max(0, math.min(1, (point - from):dot(way) / length))
end

return Bolt
