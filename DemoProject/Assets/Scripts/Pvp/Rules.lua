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
    -- The mouse moves the direction a player wants to look in; the view and the body turn there at one speed, as a turret
    -- does, whatever the mouse and the hand (Look.lua). Degrees a second, up and round together, for both roles; the server's
    -- game value turn_speed, within these bounds.
    turn_speed = 180, turn_speed_min = 90, turn_speed_max = 360,
    pitch_min = -70, pitch_max = 45,

    stand_height = 1.8,
    crouch_height = 1.1,

    -- The guard's sword (left mouse). Touching wounds nobody: the thief has to be within reach in front of him.
    sword_reach = 1.2,        -- metres between the two
    sword_angle = 60,         -- degrees either side of where he looks
    sword_pause = 1.0,        -- seconds before the next blow, hit or miss
    hit_still = 1.0,          -- seconds the guard stands after a hit, and the thief cannot be wounded again
    miss_slow_time = 1.0, miss_slow = 50, -- after a miss: seconds, and percent of his speed
    deadly_wounds = 3,        -- this one kills
    hurt_wounds = 2, hurt_pace = 85, -- from this one on the thief moves at this percent, to the end of the round
    bleed_time = 20,          -- seconds after each wound that he leaves marks
    bleed_every = 1.0,        -- metres between marks

    -- The thief's blackjack (left mouse): only from outside the arc in front of the guard.
    blackjack_reach = 1.2, blackjack_angle = 60, blackjack_pause = 1.0,
    guard_front = 120,        -- degrees, the whole arc
    stun_time = 8, stun_immune = 10, -- seconds without senses, and after them proof against the next
    unbalance_time = 1.0, unbalance_slow = 40, -- struck from the front: seconds, and percent of his speed

    -- Provisional, for the owner to decide: a blow is judged against the other one as the striker's screen showed him, at
    -- most this many seconds ago. 0: against where he is when the blow reaches the server (game value blow_rewind, at most this).
    blow_rewind = 0.2,

    -- What the thief is after.
    target_value = 200,       -- each of the ordered main targets; the one not ordered is worth nothing
    order_size = 2,           -- of the three, his choice before the round
    escape_bonus = 200,       -- for getting out when at least one ordered target is out or stashed
    loot = { { value = 10, count = 8 }, { value = 20, count = 6 }, { value = 30, count = 4 }, { value = 40, count = 2 } }, -- 400
    use_reach = 1.6,          -- metres to a thing, a stash or an exit
    stashes_open = 2,         -- of the four, each good for one use
    stash_time = 3,           -- seconds of standing with E held

    round_time = 480,         -- seconds (game value round_time)
    choose_time = 20,         -- seconds to choose the order; after it the server chooses
    countdown = 3,            -- seconds both stand still before a round
    over_time = 6,            -- seconds between rounds
    final_time = 20,          -- seconds the scores stay up before the next match
    match_rounds = 2,         -- the roles swap after each
}

function Rules.units(degrees) return math.floor(degrees * Rules.UNITS / 360 + 0.5) end
function Rules.degrees(units) return units * 360 / Rules.UNITS end
-- How many seconds back a match judges a blow: the game value, never more than the rule.
function Rules.rewind()
    local asked = tonumber(game.get("blow_rewind", Rules.blow_rewind))
    return asked and asked == asked and math.max(0, math.min(asked, Rules.blow_rewind)) or Rules.blow_rewind
end
-- A speed of turning in whole units a tick.
function Rules.turn_units(degrees)
    degrees = tonumber(degrees) or Rules.turn_speed
    if degrees ~= degrees then degrees = Rules.turn_speed end
    return Rules.units(math.max(Rules.turn_speed_min, math.min(degrees, Rules.turn_speed_max)) * Rules.TICK)
end
-- Seconds as whole ticks.
function Rules.ticks(seconds) return math.floor(seconds / Rules.TICK + 0.5) end
-- Yaws are kept over four whole turns, so that the way from the view to a wanted direction nearly half a turn off is never
-- taken for the shorter one, even when one end is a few ticks behind the other. Everything else about a yaw repeats each turn.
Rules.SPAN = 4 * Rules.UNITS
function Rules.way(from, to) return (to - from + Rules.SPAN // 2) % Rules.SPAN - Rules.SPAN // 2 end
-- The shorter way round from one yaw to another, in units.
function Rules.turn(from, to)
    local d = (to - from) % Rules.UNITS
    return d >= Rules.UNITS // 2 and d - Rules.UNITS or d
end

return Rules
