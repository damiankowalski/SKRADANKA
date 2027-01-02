-- What the duellists have in their hands (docs/Multiplayer.md, "Hands"): the guard's lamp, which keeps his sword from him, and the
-- thief's crossbow and flash grenades. As with Move.step the same function runs on the server, which decides, and on his own client, which predicts
-- and replays; it takes everything from its arguments and keeps nothing.
--
-- A state's `hands`, never changed, only replaced. The guard's: { lamp (he holds it), lay (ticks until it stands), at (where it stands,
-- its foot; nil: he holds it or has none), spent (G has done its work and is still held), fitted (so has B), bells, braces (stronger
-- locks), helmet (1: whole) }. The thief's: { bolts, reload (ticks), flashes, bombs, bandages }.
local Lamp = require("Scripts/Pvp/Lamp")
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")

local Hands = {}

-- Hands with some things otherwise; at = false: nowhere.
function Hands.with(hands, changes)
    local new = {}
    for key, value in pairs(hands) do new[key] = value end
    for key, value in pairs(changes) do new[key] = value end
    if new.at == false then new.at = nil end
    return new
end

-- At the start of a round. kit: what he bought (Shop.kit); nil: there is no shop, and everybody has the same.
function Hands.full(role, kit)
    local function count(name) return math.max(0, math.min(255, math.floor(game.get(name, Rules[name])))) end
    local hands = role == "thief" and { bolts = count("bolts"), reload = 0, flashes = count("flashes"), bombs = 0, bandages = 0 }
        or { lamp = Rules.guard_lamp and game.get("lamp", 1) ~= 0, lay = 0, spent = false, fitted = false, bells = 0, braces = 0, helmet = 0 }
    return kit and Hands.with(hands, kit) or hands
end

local EMPTY = { lamp = false, lay = 0, spent = false, fitted = false, bolts = 0, reload = 0, flashes = 0, bombs = 0, bandages = 0, bells = 0, braces = 0, helmet = 0 }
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

-- A tick. pressed: { use, strike, lamp, item }, the keys that went down with this input; free: the round is on, he has his senses, stands on
-- something and nothing holds him; know: what he knows (World:door_first). Returns the hands, and what happened: "laying", "laid",
-- "up", "out" (he puts his lamp out), "shot", "loaded", "threw", "bombed".
function Hands.step(world, role, state, buttons, pressed, free, know)
    local hands = state.hands
    if not hands then return nil end
    if role == "thief" then
        local reload = math.max(0, hands.reload - 1)
        if free and pressed.strike and Hands.aims(role, buttons) and reload == 0 and hands.bolts > 0 then
            local left = hands.bolts - 1
            return Hands.with(hands, { bolts = left, reload = left > 0 and Rules.ticks(Rules.reload_time) or 0 }), "shot"
        end
        if free and pressed.lamp and hands.flashes > 0 then return Hands.with(hands, { reload = reload, flashes = hands.flashes - 1 }), "threw" end
        if free and pressed.item and (hands.bombs or 0) > 0 then return Hands.with(hands, { reload = reload, bombs = hands.bombs - 1 }), "bombed" end
        if reload == hands.reload then return hands end
        return Hands.with(hands, { reload = reload }), reload == 0 and "loaded" or nil
    end
    local spent = hands.spent and buttons & Protocol.LAMP ~= 0
    if hands.fitted and buttons & Protocol.GEAR == 0 then hands = Hands.with(hands, { fitted = false }) end
    if hands.lay > 0 then
        if hands.lay > 1 then return Hands.with(hands, { lay = hands.lay - 1, spent = spent }) end
        return Hands.with(hands, { lamp = false, lay = 0, spent = spent, at = Lamp.down(world, state) }), "laid"
    end
    if free and hands.lamp and pressed.strike then return Hands.with(hands, { lay = Rules.ticks(Rules.lamp_down), spent = spent }), "laying" end
    if free and pressed.use and world:lamp_first(state.position, know) then return Hands.with(hands, { lamp = true, lay = 0, spent = spent, at = false }), "up" end
    if free and pressed.lamp and know.lamp and know.lamp.lit and Hands.has_lamp(world, state) then
        return Hands.with(hands, { spent = true }), "out"
    end
    if spent == hands.spent then return hands end
    return Hands.with(hands, { spent = spent })
end

-- Are two the same, as far as a client has to put itself right?
function Hands.same(a, b)
    if a == b then return true end
    if not a or not b then return false end
    for _, key in ipairs({ "lamp", "lay", "at", "spent", "fitted", "bolts", "reload", "flashes", "bombs", "bandages", "bells", "braces", "helmet" }) do
        if a[key] ~= b[key] then return false end
    end
    return true
end

return Hands
