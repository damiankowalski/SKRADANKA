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
    pitch_min = -70, pitch_max = 45, -- degrees the view goes down and up (the same as Scripts/Player.lua)

    jump_speed = 4.5,         -- m/s upwards, for both (the same as Scripts/Player.lua): about a metre high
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
    door_reach = 1.8,         -- to a door: far enough to shut it without standing in the leaf's way
    stashes_open = 2,         -- of the four, each good for one use
    stash_time = 3,           -- seconds of standing with F held

    -- The fires in the hearths and the candles; false: all of them cold and out of the game (the owner, 2026-12-31: they stay).
    fires = true,
    -- How bright the picture is as a whole: the camera's exposure (1.4 in the game for one, whose lamps are weaker). The picture,
    -- the thief's gauge, who counts as black, what the server tells and what the bots see all follow this one value.
    exposure = 0.8,
    -- Light. How long F is held at a torch, and how loud things are (0 to 10, docs/Perception.md "Hearing").
    torch_time = 2,           -- seconds: the thief puts it out, the guard lights it again
    smash_reach = 1.4,        -- metres from the thief's blackjack to a lamp
    noise = { douse = 1, light = 3, switch = 2, smash = 9, hit = 8, miss = 5, stun = 5, blocked = 7, take = 1, stash = 3,
        lampDown = 3, lampUp = 2, lampOut = 1, flint = 3, pour = 3, throw = 2, flash = 9.5, bandage = 1.5, bell = 8, brace = 3, hang = 2, shot = 3, splash = 3.5, reload = 1,
        pick = 3, key = 3, keyLoose = 2, locked = 2 }, -- a pin set; the key turned, or finding no bolt; a locked door tried
    -- The guard's oil lamp (the owner, 2027-01-01): light takes a hand. While he holds it, burning or not, he cannot strike; set
    -- down it stands where it is, burns on and lights the place, and F takes it up again.
    guard_lamp = true,        -- false: he has none (game value lamp = 0)
    lamp_fuel = 90,           -- seconds it burns, full at the start of a round
    lamp_low = 15,            -- the last of them: it dims and flickers
    lamp_down = 0.5,          -- seconds of standing to set it down
    lamp_flint = 2,           -- seconds of standing to light it again, whoever or whatever put it out
    lamp_refill = 3,          -- seconds of standing at one of the places with oil, lamp in hand
    lamp_light = 11, lamp_range = 9, -- its light (a torch on the wall is 42)
    -- The thief's crossbow: water bolts only, which wound nobody.
    bolts = 4,                -- a round's without the shop (game value bolts)
    bolt_speed = 32, bolt_fall = 0.3, -- m/s, and the part of gravity that pulls it (Scripts/Player.lua, WaterArrow)
    reload_time = 2.5,        -- seconds (Scripts/Player.lua)
    bolt_touch = 0.2,         -- metres: a flame this near to its way bursts it
    bolt_splash = 0.6,        -- metres from where it bursts: every flame there goes out
    bolt_lamp = true,         -- a proposal: it puts out the guard's lamp too, held or standing
    -- The thief's flash grenade.
    flashes = 1,              -- a round's without the shop (game value flashes)
    flash_speed = 9,          -- m/s he throws it with
    flash_fuse = 1,           -- seconds from his hand until it goes off
    flash_range = 12,         -- metres: farther away it blinds nobody
    flash_angle = 60,         -- degrees either side of where he looks: there he has it before his eyes...
    flash_time = 3,           -- ...and sees nothing for this many seconds, clearing in the last
    flash_aside = 0.6,        -- seconds for one turned away from it: a moment of glare
    flash_clears = 1,         -- seconds, the last ones, in which the picture comes back
    -- What only the shop has (Shop.lua).
    coins = 100,              -- to spend before each round; what is left is lost
    price = { bolts = 10, bombs = 20, bandages = 20, flashes = 30, bells = 15, braces = 25, helmet = 40 }, -- one of each (Shop.lua)
    shop_time = 45,           -- seconds at most; it ends as soon as both are ready
    bomb_splash = 2.0,        -- metres from where a water bomb bursts: every flame there goes out (a bolt: bolt_splash)
    bomb_lasts = 4,           -- seconds: one that meets nothing bursts all the same
    bandage_time = 4,         -- seconds of standing with B held: one wound less, no more blood
    bell_time = 1.5,          -- seconds of standing at a shut door with B held to hang a bell on it
    brace_time = 2,           -- seconds of standing at a shut door with T held to fit a stronger lock, which locks it
    brace_pick_time = 8,      -- seconds to pick one (another lock: pick_time)
    door_wait = 0.3,          -- seconds after one player worked a door in which the other one's press does nothing
    -- The locks of the doors. The guard has the keys and can lock any door; the thief has one pick, which never breaks.
    locks = 0.5,              -- the part of the doors that is locked at first, drawn for a match, the same in both rounds (game value locks: how many; 0: none)
    pick_time = 4,            -- seconds of standing with F held; begun again when he lets go
    key_time = 0.5,           -- seconds of standing while the guard's key turns, either way
    hum = 2.5,                -- what is no louder than this where a listener stands beside a humming machine (the map's Hum1..) he does not hear
    duct_pace = 50,           -- percent of his speed in a duct, where only the thief gets in
    guard_noise = 1,          -- his boots are this much louder than the thief's at the same gait (which: Scripts/AI/Noises.lua)
    masking = 0.3,            -- one's own step hides this part of its loudness from what comes from elsewhere...
    masking_time = 0.4,       -- ...for this many seconds

    round_time = 480,         -- seconds (game value round_time)
    choose_time = 20,         -- seconds to choose the order; after it the server chooses
    countdown = 3,            -- seconds both stand still before a round
    over_time = 6,            -- seconds between rounds
    -- Test play (game value timed = 0; Tools/Playtest/duel.py unless told --timed): nobody waits. Chance draws the
    -- order, both play at once, and the next round follows the last this soon.
    quick_over_time = 2,
    final_time = 20,          -- seconds the scores stay up before the next match
    rejoin_time = 45,         -- (t) seconds a match waits for a player whose connection is gone, all his absences together
    match_rounds = 2,         -- the roles swap after each
}

function Rules.units(degrees) return math.floor(degrees * Rules.UNITS / 360 + 0.5) end
function Rules.degrees(units) return units * 360 / Rules.UNITS end
-- How many seconds back a match judges a blow: the game value, never more than the rule.
function Rules.rewind()
    local asked = tonumber(game.get("blow_rewind", Rules.blow_rewind))
    return asked and asked == asked and math.max(0, math.min(asked, Rules.blow_rewind)) or Rules.blow_rewind
end
-- Seconds as whole ticks.
function Rules.ticks(seconds) return math.floor(seconds / Rules.TICK + 0.5) end
-- The shorter way round from one yaw to another, in units.
function Rules.turn(from, to)
    local d = (to - from) % Rules.UNITS
    return d >= Rules.UNITS // 2 and d - Rules.UNITS or d
end

return Rules
