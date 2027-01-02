-- One tick of a duellist's movement: the same function runs on the server, which decides, and on his own client, which
-- predicts and replays. So it takes everything from its arguments and keeps nothing.
--
-- A state: { position (vec3, the feet), fall (vertical speed), grounded, height (of the capsule), lean (metres his head is out to
-- the right), yaw, pitch (units, Rules.lua) }.
-- An input: { buttons (Protocol.lua), yaw, pitch }: where he looks, which is the player's own business.
local Lean = require("Scripts/Shared/Lean")
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")
local Stance = require("Scripts/Shared/Stance")

local Move = {}

Move.ducts = {} -- the map's low passages for the thief alone (World.new): { from, to }, corners of a box

local PITCH_MIN, PITCH_MAX = Rules.units(Rules.pitch_min), Rules.units(Rules.pitch_max)

function Move.spawn(position, yaw_degrees)
    return { position = position, fall = 0, grounded = true, height = Rules.stand_height, lean = 0, yaw = Rules.units(yaw_degrees) % Rules.UNITS, pitch = Rules.units(-10) }
end

function Move.is_crouched(state) return state.height < (Rules.stand_height + Rules.crouch_height) / 2 end

-- How far the top of his head is out to the side, as a vector; what is lower leans less (Shared/Silhouette.lua).
function Move.aside(state)
    if (state.lean or 0) == 0 then return vec3(0, 0, 0) end
    return Lean.right(Rules.degrees(state.yaw)) * state.lean
end

function Move.eye(state) return state.position + vec3(0, state.height - Lean.EYE, 0) + Move.aside(state) end

function Move.speed(role, buttons, crouched)
    if role == "thief" and buttons & Protocol.AIM ~= 0 then buttons = buttons & ~(Protocol.RUN | Protocol.SPRINT) end -- the crossbow up
    local speed = Rules.walk_speed
    if crouched or buttons & Protocol.CROUCH ~= 0 then
        speed = Rules.crouch_speed
    elseif buttons & Protocol.RUN ~= 0 then
        speed = buttons & Protocol.SPRINT ~= 0 and Rules.sprint_speed or Rules.run_speed
    end
    return role == "guard" and speed * Rules.guard_factor or speed
end

-- His gait at the speed he really goes, whatever keys he holds: nobody else is told those.
function Move.gait(role, speed, crouched)
    if crouched then return "crouch" end
    if role == "guard" then speed = speed / Rules.guard_factor end
    return speed > (Rules.run_speed + Rules.sprint_speed) / 2 and "sprint" or speed > (Rules.walk_speed + Rules.run_speed) / 2 and "run" or "walk"
end

-- The gait his legs are in, dt seconds on: from standing at once the right one, else a new one only when it lasts, so that a start
-- or a stop does not run through them all. legs: a table that keeps it (`gait`; nil while he stands).
local SURE = 0.05 -- seconds
function Move.keep_gait(legs, dt, role, speed, crouched)
    local now = Move.gait(role, speed, crouched)
    legs.doubt = legs.gait and now ~= legs.gait and (legs.doubt or 0) + dt or 0
    if not legs.gait or crouched ~= (legs.gait == "crouch") or legs.doubt >= SURE then legs.gait, legs.doubt = now, 0 end
    return legs.gait
end

-- What holds a player at a server tick, from the marks the server leaves on him (Server.lua, `effects`: until which tick he
-- stands or is slowed or has no senses, and the percent his wounds leave him). frozen: before a round and after it; busy: he
-- is at a stash.
function Move.how(tick, effects, frozen, busy)
    local percent = effects.pace
    if tick < effects.slow_until then percent = percent * effects.slow / 100 end
    return { frozen = frozen or busy or tick < effects.stop_until, asleep = tick < effects.stun_until, speed = percent / 100 }
end

-- Onto a grid of a quarter of a millimetre. Server and client may stand a millionth of a metre apart, which neither would notice,
-- and at the corner of a wall the engine makes centimetres of it in one step; from the grid both start from the same place.
local GRID = 4096
local function on_grid(v)
    return vec3(math.floor(v.x * GRID + 0.5) / GRID, math.floor(v.y * GRID + 0.5) / GRID, math.floor(v.z * GRID + 0.5) / GRID)
end

-- Is a position in a duct, `more` metres round it too?
function Move.in_duct(position, more)
    for _, duct in ipairs(Move.ducts) do
        if position.x > duct.from.x - more and position.x < duct.to.x + more and position.z > duct.from.z - more and position.z < duct.to.z + more
            and position.y < duct.to.y then return true end
    end
    return false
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
    if move:length() > 0.01 then
        move = move:normalized() * Move.speed(role, buttons, Move.is_crouched(state)) * how.speed
        if role == "thief" and Move.in_duct(state.position, 0) then move = move * (Rules.duct_pace / 100) end
    end
    local low = buttons & Protocol.CROUCH ~= 0 or not Stance.room(entity, state.position, state.height, Rules.stand_height)
    local wanted = Stance.next(state.height, low, Rules.TICK, Rules.stand_height, Rules.crouch_height)
    -- Up from the ground only (character.simulate): in the air a jump does nothing.
    local jump = buttons & Protocol.JUMP ~= 0 and Rules.jump_speed or 0
    local position, fall, height, grounded = character.simulate(entity, on_grid(state.position), state.fall, state.height, move, wanted, jump)
    position = on_grid(position)
    if role == "guard" and Move.in_duct(position, 0.3) and not Move.in_duct(state.position, 0.3) then -- too narrow for him and his armour
        position = vec3(state.position.x, position.y, state.position.z)
    end
    grounded = grounded and fall <= 0.1 -- a jump's first step still touches the floor
    -- As in the game for one: only on the ground, and only while no key moves him.
    local want = 0
    if grounded and move:length() <= 0.01 then
        if buttons & Protocol.LEAN_LEFT ~= 0 then want = want - 1 end
        if buttons & Protocol.LEAN_RIGHT ~= 0 then want = want + 1 end
    end
    local lean = Lean.update(state.lean or 0, Rules.TICK, want, entity, position, height, Rules.stand_height, Rules.degrees(yaw))
    return { position = position, fall = fall, grounded = grounded, height = height, lean = lean, yaw = yaw, pitch = pitch }
end

return Move
