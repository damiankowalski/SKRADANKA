-- What the duellists have in their hands (docs/Multiplayer.md, "Hands"): the guard's lamp, which keeps his sword from him, and the
-- thief's crossbow and flash grenades. As with Move.step the same function runs on the server, which decides, and on his own client, which predicts
-- and replays; it takes everything from its arguments and keeps nothing.
--
-- A state's `hands`, never changed, only replaced. The guard's: { lamp (he holds it), lay (ticks until it stands), at (where it stands,
-- its foot; nil: he holds it or has none), spent (G has done its work and is still held) }. The thief's: { bolts, reload (ticks), flashes }.
local Lamp = require("Scripts/Pvp/Lamp")
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")

local Hands = {}

-- At the start of a round.
function Hands.full(role)
    local function count(name) return math.max(0, math.min(255, math.floor(game.get(name, Rules[name])))) end
    if role == "thief" then return { bolts = count("bolts"), reload = 0, flashes = count("flashes") } end
    return { lamp = Rules.guard_lamp and game.get("lamp", 1) ~= 0, lay = 0, spent = false }
end

local EMPTY = { lamp = false, lay = 0, spent = false, bolts = 0, reload = 0, flashes = 0 }
function Hands.of(state) return state.hands or EMPTY end

-- Does he hold the crossbow up? Then there is no blackjack, and no running (Move.speed).
function Hands.aims(role, buttons) return role == "thief" and buttons & Protocol.AIM ~= 0 end

-- Is his sword to hand?
function Hands.sword(state) return not Hands.of(state).lamp end

-- Does what his hands do keep him where he stands?
function Hands.busy(state) return (Hands.of(state).lay or 0) > 0 end

-- Can he get at his own lamp: in his hand, or standing within reach?
function Hands.has_lamp(world, state)
    local hands = Hands.of(state)
    return hands.lamp and hands.lay == 0 or hands.at ~= nil and world:reaches(state.position, { position = hands.at })
end

-- A tick. pressed: { use, strike, lamp }, the keys that went down with this input; free: the round is on, he has his senses, stands on
-- something and nothing holds him; know: what he knows (World:door_first). Returns the hands, and what happened: "laying", "laid",
-- "up", "out" (he puts his lamp out), "shot", "loaded", "threw".
function Hands.step(world, role, state, buttons, pressed, free, know)
    local hands = state.hands
    if not hands then return nil end
    if role == "thief" then
        local reload = math.max(0, hands.reload - 1)
        if free and pressed.strike and Hands.aims(role, buttons) and reload == 0 and hands.bolts > 0 then
            local left = hands.bolts - 1
            return { bolts = left, reload = left > 0 and Rules.ticks(Rules.reload_time) or 0, flashes = hands.flashes }, "shot"
        end
        if free and pressed.lamp and hands.flashes > 0 then return { bolts = hands.bolts, reload = reload, flashes = hands.flashes - 1 }, "threw" end
        if reload == hands.reload then return hands end
        return { bolts = hands.bolts, reload = reload, flashes = hands.flashes }, reload == 0 and "loaded" or nil
    end
    local spent = hands.spent and buttons & Protocol.LAMP ~= 0
    if hands.lay > 0 then
        if hands.lay > 1 then return { lamp = true, lay = hands.lay - 1, spent = spent } end
        return { lamp = false, lay = 0, spent = spent, at = Lamp.down(world, state) }, "laid"
    end
    if free and hands.lamp and pressed.strike then return { lamp = true, lay = Rules.ticks(Rules.lamp_down), spent = spent }, "laying" end
    if free and pressed.use and world:lamp_first(state.position, know) then return { lamp = true, lay = 0, spent = spent }, "up" end
    if free and pressed.lamp and know.lamp and know.lamp.lit and Hands.has_lamp(world, state) then
        return { lamp = hands.lamp, lay = 0, at = hands.at, spent = true }, "out"
    end
    if spent == hands.spent then return hands end
    return { lamp = hands.lamp, lay = 0, at = hands.at, spent = spent }
end

-- Are two the same, as far as a client has to put itself right?
function Hands.same(a, b)
    if a == b then return true end
    if not a or not b then return false end
    return a.lamp == b.lamp and a.lay == b.lay and a.at == b.at and a.bolts == b.bolts and a.reload == b.reload and a.flashes == b.flashes and a.spent == b.spent
end

return Hands
