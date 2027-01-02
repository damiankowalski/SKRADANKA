-- The thief's flash grenade (docs/Multiplayer.md, "The flash grenade"): its flight, on the server, which decides, and on the screens,
-- which only draw it; and whom it blinds, which is the server's alone to say. Thrown from where he aims, as a bolt is shot.
local Move = require("Scripts/Pvp/Move")
local Rules = require("Scripts/Pvp/Rules")
local ShoulderCamera = require("Scripts/Shared/ShoulderCamera")

local Flash = {}

local BEFORE = 0.6            -- metres from the shoulder along the view
local UP = 2.2                -- m/s: an arm throws in an arc
Flash.BEFORE, Flash.UP = BEFORE, UP
local SIZE = 0.05             -- metres: half of it, kept off what it meets
local BOUNCE, GRIP = 0.35, 0.6 -- what is left of its speed off a surface, and along it
Flash.OVER = 0.12             -- metres over where it lies: its light is not cut off by the floor

-- Where his throw begins and where it goes. who: his entity; water: a water bomb (Shop.lua), which bursts on whatever it meets first.
function Flash.start(who, state, water)
    local pivot, look = ShoulderCamera.aim(who, state.position, state.height, Rules.degrees(state.yaw), Rules.degrees(state.pitch), state.lean or 0)
    local wall = physics.raycast(pivot, look, BEFORE, who)
    return { at = pivot + look * (wall and math.max(0, wall.distance - 2 * SIZE) or BEFORE), velocity = look * Rules.flash_speed + vec3(0, UP, 0), age = 0, who = who, water = water }
end

-- A tick on; true: now it goes off, where it is.
function Flash.step(flash)
    flash.age = flash.age + Rules.TICK
    flash.velocity = flash.velocity - vec3(0, 9.81 * Rules.TICK, 0)
    local way = flash.velocity * Rules.TICK
    local length = way:length()
    local hit = length > 1e-6 and physics.raycast(flash.at, way:normalized(), length + SIZE, flash.who)
    if hit and flash.water then
        flash.at = hit.point + hit.normal * SIZE
        return true
    elseif hit then
        local into = hit.normal * flash.velocity:dot(hit.normal)
        flash.velocity = (flash.velocity - into) * GRIP - into * BOUNCE
        flash.at = hit.point + hit.normal * SIZE
    else
        flash.at = flash.at + way
    end
    return flash.age >= (flash.water and Rules.bomb_lasts or Rules.flash_fuse) - 1e-6
end

-- For how many seconds somebody is blinded by one that goes off there, and whether he had it before his eyes. 0: a wall, a shut door
-- or anything else between, or too far away.
function Flash.blinds(world, state, at)
    at = at + vec3(0, Flash.OVER, 0)
    local eye = Move.eye(state)
    local way = at - eye
    if way:length() > Rules.flash_range or not world:clear(eye, at) then return 0, false end
    local yaw, pitch = math.rad(Rules.degrees(state.yaw)), math.rad(Rules.degrees(state.pitch or 0))
    local look = vec3(-math.sin(yaw) * math.cos(pitch), math.sin(pitch), -math.cos(yaw) * math.cos(pitch))
    local before = way:length() < 0.05 or look:dot(way:normalized()) >= math.cos(math.rad(Rules.flash_angle))
    return before and Rules.flash_time or Rules.flash_aside, before
end

return Flash
