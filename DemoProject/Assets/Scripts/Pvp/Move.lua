-- One tick of a duellist's movement: the same function runs on the server, which decides, and on his own client, which
-- predicts and replays. So it takes everything from its arguments and keeps nothing.
--
-- A state: { position (vec3, the feet), fall (vertical speed), height (of the capsule), yaw, pitch (units, Rules.lua),
-- spare (units he may still turn beyond this tick's share, Move.look) }.
-- An input: { buttons (Protocol.lua), yaw, pitch }: where the mouse puts the view; it gets there unless that is over the
-- ceiling. What is over it is gone: nothing turns on after the hand has stopped.
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")

local Move = {}

local PITCH_MIN, PITCH_MAX = Rules.units(Rules.pitch_min), Rules.units(Rules.pitch_max)

function Move.spawn(position, yaw_degrees)
    return { position = position, fall = 0, height = Rules.stand_height, yaw = Rules.units(yaw_degrees) % Rules.UNITS, pitch = Rules.units(-10), spare = 0 }
end

-- The view after one tick towards the wanted angles: yaw, pitch, what is left to spare, and whether the ceiling held it.
-- limit: units a tick (Rules.turn_units). A tick's unused share is kept, up to turn_burst ticks of it in all, so a quick
-- hand and a stumbling frame rate go through whole and only turning on and on at speed is held.
function Move.look(yaw, pitch, spare, wanted_yaw, wanted_pitch, limit)
    wanted_pitch = math.max(PITCH_MIN, math.min(PITCH_MAX, wanted_pitch))
    local dy, dp = Rules.turn(yaw, wanted_yaw), wanted_pitch - pitch
    local size = math.sqrt(dy * dy + dp * dp)
    local allowed = math.min(spare + limit, Rules.turn_burst * limit)
    if size <= allowed then return (yaw + dy) % Rules.UNITS, wanted_pitch, allowed - math.ceil(size), false end
    -- Towards zero, so the sum never goes over the limit.
    dy, dp = math.modf(dy * allowed / size), math.modf(dp * allowed / size)
    return (yaw + math.tointeger(dy)) % Rules.UNITS, pitch + math.tointeger(dp), 0, true
end

function Move.is_crouched(state) return state.height < (Rules.stand_height + Rules.crouch_height) / 2 end

function Move.speed(role, buttons, crouched)
    local speed = Rules.walk_speed
    if crouched or buttons & Protocol.CROUCH ~= 0 then
        speed = Rules.crouch_speed
    elseif buttons & Protocol.RUN ~= 0 then
        speed = buttons & Protocol.SPRINT ~= 0 and Rules.sprint_speed or Rules.run_speed
    end
    return role == "guard" and speed * Rules.guard_factor or speed
end

-- The state a tick later, and whether the ceiling held his view. how: { turn (units a tick), frozen (he stands, before a
-- round and after it, but looks about) }.
function Move.step(entity, role, state, input, how)
    local yaw, pitch, spare, held = Move.look(state.yaw, state.pitch, state.spare, input.yaw, input.pitch, how.turn)
    local buttons = how.frozen and 0 or input.buttons
    local angle = math.rad(Rules.degrees(yaw))
    local forward, right = vec3(-math.sin(angle), 0, -math.cos(angle)), vec3(math.cos(angle), 0, -math.sin(angle))
    local move = vec3(0, 0, 0)
    if buttons & Protocol.FORWARD ~= 0 then move = move + forward end
    if buttons & Protocol.BACK ~= 0 then move = move - forward end
    if buttons & Protocol.RIGHT ~= 0 then move = move + right end
    if buttons & Protocol.LEFT ~= 0 then move = move - right end
    if move:length() > 0.01 then move = move:normalized() * Move.speed(role, buttons, Move.is_crouched(state)) end
    local wanted = buttons & Protocol.CROUCH ~= 0 and Rules.crouch_height or Rules.stand_height
    local position, fall, height = character.simulate(entity, state.position, state.fall, state.height, move, wanted)
    return { position = position, fall = fall, height = height, yaw = yaw, pitch = pitch, spare = spare }, held
end

return Move
