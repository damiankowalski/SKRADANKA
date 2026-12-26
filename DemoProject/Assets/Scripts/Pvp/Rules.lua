-- The numbers of the duel, guard against thief (docs/Multiplayer.md). The server decides by them; the clients use the
-- same ones to predict their own character.
local Rules = {
    TICK = 1 / 60,            -- one simulation step (PhysicsWorld::FixedTimestep)
    UNITS = 65536,            -- view angles are whole numbers: this many in a full turn, so both ends count exactly alike

    walk_speed = 1.6,         -- the thief's, m/s (the same as Scripts/Player.lua)
    run_speed = 3.0,
    sprint_speed = 5.0,
    crouch_speed = 1.2,
    guard_factor = 1.15,      -- the guard is this much faster at everything
    turn_rate = 240,          -- degrees a second the view turns at most, yaw and pitch together, for both roles
    pitch_min = -70, pitch_max = 45,

    stand_height = 1.8,
    crouch_height = 1.1,

    catch_range = 1.2,        -- metres between the two, measured by the server (catch_rewind: when)
    catch_angle = 60,         -- degrees either side of where the guard looks
    catch_cooldown = 0.8,     -- seconds after an attempt before the next
    -- Provisional, for the owner to decide: a grab is judged against the thief as the guard's screen showed him, at most
    -- this many seconds ago. 0: against where he is when the grab reaches the server (game value catch_rewind, at most this).
    catch_rewind = 0.2,

    round_time = 90,          -- seconds the thief has to stay free (game value round_time)
    countdown = 2,            -- seconds both stand still before a round
    result_time = 4,          -- seconds the result stays up before the next round
}

function Rules.units(degrees) return math.floor(degrees * Rules.UNITS / 360 + 0.5) end
function Rules.degrees(units) return units * 360 / Rules.UNITS end
-- How many seconds back a match judges a grab: the game value, never more than the rule.
function Rules.rewind()
    local asked = tonumber(game.get("catch_rewind", Rules.catch_rewind))
    return asked and asked == asked and math.max(0, math.min(asked, Rules.catch_rewind)) or Rules.catch_rewind
end
-- The shorter way round from one yaw to another, in units.
function Rules.turn(from, to)
    local d = (to - from) % Rules.UNITS
    return d >= Rules.UNITS // 2 and d - Rules.UNITS or d
end

return Rules
