-- One tick of a duellist's movement: the same function runs on the server, which decides, and on his own client, which
-- predicts and replays. So it takes everything from its arguments and keeps nothing.
--
-- A state: { position (vec3, the feet), fall (vertical speed), height (of the capsule), yaw, pitch (units, Rules.lua) }.
-- An input: { buttons (Protocol.lua), yaw, pitch }: where he looks, which is the player's own business.
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")

local Move = {}

local PITCH_MIN, PITCH_MAX = Rules.units(Rules.pitch_min), Rules.units(Rules.pitch_max)

function Move.spawn(position, yaw_degrees)
    return { position = position, fall = 0, height = Rules.stand_height, yaw = Rules.units(yaw_degrees) % Rules.UNITS, pitch = Rules.units(-10) }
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

-- What holds a player at a server tick, from the marks the server leaves on him (Server.lua, `effects`: until which tick he
-- stands or is slowed or has no senses, and the percent his wounds leave him). frozen: before a round and after it; busy: he
-- is at a stash.
function Move.how(tick, effects, frozen, busy)
    local percent = effects.pace
    if tick < effects.slow_until then percent = percent * effects.slow / 100 end
    return { frozen = frozen or busy or tick < effects.stop_until, asleep = tick < effects.stun_until, speed = percent / 100 }
end

-- The state a tick later. how: { frozen (he stands but looks about), asleep (he does not even that), speed (a part of his own) }.
function Move.step(entity, role, state, input, how)
    local yaw, pitch = state.yaw, state.pitch
    if not how.asleep then yaw, pitch = input.yaw % Rules.UNITS, math.max(PITCH_MIN, math.min(PITCH_MAX, input.pitch)) end
    local buttons = (how.frozen or how.asleep) and input.buttons & Protocol.CROUCH or input.buttons
    local angle = math.rad(Rules.degrees(yaw))
    local forward, right = vec3(-math.sin(angle), 0, -math.cos(angle)), vec3(math.cos(angle), 0, -math.sin(angle))
    local move = vec3(0, 0, 0)
    if buttons & Protocol.FORWARD ~= 0 then move = move + forward end
    if buttons & Protocol.BACK ~= 0 then move = move - forward end
    if buttons & Protocol.RIGHT ~= 0 then move = move + right end
    if buttons & Protocol.LEFT ~= 0 then move = move - right end
    if move:length() > 0.01 then move = move:normalized() * Move.speed(role, buttons, Move.is_crouched(state)) * how.speed end
    local wanted = buttons & Protocol.CROUCH ~= 0 and Rules.crouch_height or Rules.stand_height
    local position, fall, height = character.simulate(entity, state.position, state.fall, state.height, move, wanted)
    return { position = position, fall = fall, height = height, yaw = yaw, pitch = pitch }
end

return Move
