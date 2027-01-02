-- What a player reads on his screen: the time, what he himself carries, knows and suffers, and what F or the left mouse
-- button would do where he stands. Nothing about the other one, and no word of a theft.
local Doors = require("Scripts/Pvp/Doors")
local Hands = require("Scripts/Pvp/Hands")
local LightGem = require("Scripts/LightGem")
local Lock = require("Scripts/Shared/Lock")
local Locks = require("Scripts/Pvp/Locks")
local Move = require("Scripts/Pvp/Move")
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")
local Shop = require("Scripts/Pvp/Shop")

local Hud = {}

local WHITE, GREY, GOLD, RED = { 1, 1, 1, 0.95 }, { 0.75, 0.75, 0.75, 0.9 }, { 1.0, 0.85, 0.4, 1 }, { 1.0, 0.45, 0.35, 1 }
local BLUE, SHADE = { 0.6, 0.8, 1.0, 1 }, { 0, 0, 0, 0.6 }
local NAMES = { guard = "Guard", thief = "Thief" }
local ENDS = { killed = "killed", escaped = "got away", time = "out of time" }
local MOVES = "WASD move   Shift run   Alt+Shift sprint   C crouch   Space jump   Q / E lean, standing still   "
local KEYS = {
    guard = { MOVES .. "Esc: free the mouse", "Left mouse: sword, or sets the lamp down   F: door, switch, lamp up   R: lock, unlock   hold F: light a torch, fill the lamp   G: lamp out, held: lit" },
    thief = { MOVES .. "Esc: free the mouse", "Left mouse: blackjack, from behind   right mouse: crossbow, left shoots   F: door, take, leave, switch   hold F: pick a lock, stash, put out   G: flash grenade" },
}

-- Text with a dark edge, to be read over a wall in full light as over the dark.
local function write(x, y, text, size, color)
    ui.text(x + 1, y + 1, text, size, { 0, 0, 0, 0.8 * (color and color[4] or 1) })
    ui.text(x, y, text, size, color)
end

function Hud.say(text, color, y, size)
    size = size or 2.4
    write((ui.width() - ui.text_width(text, size)) / 2, y or ui.height() / 2, text, size, color)
end
local say = Hud.say

local function clock(seconds)
    seconds = math.ceil(seconds)
    return string.format("%d:%02d", seconds // 60, seconds % 60)
end

local function target_name(world, i)
    local room = world:room_at(world.targets[i].position)
    return world.TARGETS[i] .. (room and " (" .. room .. ")" or "")
end

-- A place in the map as a small sign over it, also through walls: the players do not know this map yet.
local function sign(place, text, color, position)
    local x, y = ui.world_to_screen(place.position + vec3(0, 1.3, 0))
    if not x or x < 0 or x > ui.width() or y < 0 or y > ui.height() then return end
    text = string.format("%s  %d m", text, math.floor(place.position:distance(position) + 0.5))
    write(x - ui.text_width(text, 1.6) / 2, y, text, 1.6, color)
end

local function progress(part)
    local w = 220
    ui.rect(ui.width() / 2 - w / 2, ui.height() / 2 + 72, w, 10, SHADE)
    ui.rect(ui.width() / 2 - w / 2, ui.height() / 2 + 72, w * part, 10, GOLD)
end

-- What he does with something he bought, or could do with it here (World:held_for).
local GEAR = {
    bandage = { Protocol.GEAR, "[hold B] bandage a wound", "Bandaging" }, bell = { Protocol.GEAR, "[hold B] hang a bell on the door", "Hanging the bell" },
    unhang = { Protocol.GEAR, "[hold B] take the bell down", "Taking the bell down" },
    brace = { Protocol.ITEM, "[hold T] fit the stronger lock", "Fitting the lock" },
}
local function gear_prompt(client, position)
    local hands, know, key = client.state.hands, client:knows(client.state.doors), client.controls.source.key
    if client.snapshot.working > 0 then
        local held = (key("B") and Protocol.GEAR or 0) | (key("T") and Protocol.ITEM or 0)
        local kind = held ~= 0 and client.world:held_for(position, client.role, held, know, hands)
        if not kind then return nil end
        progress(client.snapshot.working / 255)
        return GEAR[kind][3]
    end
    local said = {}
    for _, button in ipairs({ Protocol.GEAR, Protocol.ITEM }) do
        local kind = client.world:held_for(position, client.role, button, know, hands)
        if kind then said[#said + 1] = GEAR[kind][2] end
    end
    return said[1] and table.concat(said, "   ") or nil
end

-- What he still has of what he bought and no picture shows.
local function draw_gear(client)
    local hands, said = client.state.hands, {}
    local function has(count, text) if (count or 0) > 0 then said[#said + 1] = string.format(text, count) end end
    has(hands.bombs, "[T] water bomb: %d")
    has(hands.bandages, "[B] bandage: %d")
    has(hands.bells, "[B] bell: %d")
    has(hands.braces, "[T] stronger lock: %d")
    has(hands.helmet, "helmet")
    for i, line in ipairs(said) do write(ui.width() - 20 - ui.text_width(line, 1.8), ui.height() - 90 - i * 24, line, 1.8, WHITE) end
end

-- What F does to a door here.
local function door_prompt(client, position)
    local guard, working = client.role == "guard", client.snapshot.working
    if client.state.turn then return "Turning the key" end
    if working > 0 and guard then return nil end
    local know = client:knows(client.state.doors)
    local i = client.world:door_first(position, client.role, know)
    if not i then return nil end
    if Locks.known(know, i) then
        if guard then return "[F] unlock and open   [R] unlock" end
        if working == 0 then return client.snapshot.strong & Locks.bit(i) ~= 0 and "Locked, with a stronger lock. [hold F] pick it" or "Locked. [hold F] pick the lock" end
        Lock.draw(Locks.anchor(client.world, i, position), Lock.PINS, working / 255, 0)
        return "Picking the lock"
    end
    if working > 0 then return nil end
    local _, target = Doors.at(client.state.doors, i)
    if target ~= 0 then return "[F] close the door" end
    return guard and Locks.shut(client.state.doors, i) and "[F] open the door   [R] lock it" or "[F] open the door"
end

-- What F does to a light here.
local function light_prompt(client, position)
    local s = client.snapshot
    if s.working > 0 then
        progress(s.working / 255)
        if client.role == "thief" then return "Putting it out" end
        local hands = client.state.hands
        local fills = hands and hands.lamp and not client.lamp_key and s.lamp and s.lamp.fuel < 0.98 and client.world:fuel_for(position)
        return fills and "Filling the lamp" or "Lighting it"
    end
    local kind, i = client.world:light_for(position, client.role, s.lights, s.broken, client:knows(client.state.doors).lamp)
    if kind == "lamp" then return "[hold F] put the lamp out" end
    if kind == "torch" then
        local names = { torch = "the torch", fire = "the fire", candle = "the candles" }
        local name = names[client.world.light.list[i].kind]
        return client.role == "thief" and "[hold F] put " .. name .. " out" or "[hold F] light " .. name
    end
    if kind == "switch" then return s.lights & 1 << (i - 1) ~= 0 and "[F] lamp off" or "[F] lamp on" end
    return nil
end

local function draw_thief(client, shown)
    local s, world = client.snapshot, client.world
    local private, y = s.private, 104
    local function line(text, color)
        write(20, y, text, 1.8, color or WHITE)
        y = y + 24
    end
    for i = 1, Protocol.TARGETS do
        local bit = 1 << (i - 1)
        if private.order & bit ~= 0 then
            local state = private.carried == i and "you carry it" or private.stashed & bit ~= 0 and "stashed" or "to take"
            line("Order: " .. target_name(world, i) .. " - " .. state, private.carried == i and GOLD or private.stashed & bit ~= 0 and GREY or WHITE)
        end
    end
    if private.carried > 0 and private.order & 1 << (private.carried - 1) == 0 then
        line("You carry " .. world.TARGETS[private.carried] .. ", which nobody ordered", GREY)
    end
    line("Small loot on you: " .. private.loot)
    local position = shown.position
    for i, stash in ipairs(world.stashes) do
        local bit = 1 << (i - 1)
        if private.open & bit ~= 0 and private.used & bit == 0 then sign(stash, "Stash", GOLD, position) end
    end
    for _, exit in ipairs(world.exits) do sign(exit, "Exit", BLUE, position) end
    if s.phase ~= "playing" or client:is_frozen(client.seq) then return end
    local prompt
    local door = door_prompt(client, position)
    local light = not door and light_prompt(client, position)
    local thing = world:thing_for(position, s.gone, client.loot or {}, private.carried)
    if private.stashing > 0 then
        progress(private.stashing / 255)
        prompt = "Hiding it all"
    elseif door then
        prompt = door
    elseif thing then
        prompt = "[F] take " .. (thing <= Protocol.TARGETS and world.TARGETS[thing] or "loot worth " .. client.loot[thing - Protocol.TARGETS].value)
    elseif world:stash_for(position, private) then
        prompt = "[hold F] stash all you carry"
    elseif light then
        prompt = light
    elseif world:exit_for(position) then
        prompt = "[F] leave: the round ends"
    end
    local gear = private.stashing == 0 and gear_prompt(client, position)
    if gear and s.working > 0 then prompt = gear elseif gear then say(gear, GREY, ui.height() / 2 + 68, 2) end
    if prompt then say(prompt, GOLD, ui.height() / 2 + 40) end
end

-- The bolts he has left, a stroke each; the one on the crossbow fills as it is loaded.
local BOLT, SPENT = { 0.55, 0.75, 0.95, 0.95 }, { 0.5, 0.5, 0.5, 0.35 }
local function draw_flashes(client, x, y)
    local most, left = (client.kit or client.state.hands).flashes, client.state.hands.flashes
    ui.mark("flashes", x, y, most * 20, 14)
    for i = 1, most do ui.rect(x + (i - 1) * 20, y, 14, 14, i <= left and WHITE or SPENT) end
end

local function draw_bolts(client)
    local hands = client.state.hands
    local x, y, most = ui.width() / 2 + LightGem.BRIGHT.width / 2 + 24, ui.height() - 48 - LightGem.BRIGHT.height / 2 - 17, (client.kit or hands).bolts
    draw_flashes(client, x + most * 12 + 16, y + 20)
    ui.mark("bolts", x, y, most * 12, 34)
    for i = 1, most do
        local part = i > hands.bolts and 0 or i == hands.bolts and hands.reload > 0 and 1 - hands.reload / Rules.ticks(Rules.reload_time) or 1
        ui.rect(x + (i - 1) * 12, y, 4, 34, SPENT)
        ui.rect(x + (i - 1) * 12, y + 34 * (1 - part), 4, 34 * part, BOLT)
    end
    if Hands.aims("thief", client.controls.source.mouse_button("Right") and Protocol.AIM or 0) then
        ui.rect(ui.width() / 2 - 2, ui.height() / 2 - 2, 4, 4, WHITE)
    end
end

-- The oil in the lamp: a glass in a brass frame, where the thief has his gauge. Only he sees it.
local BRASS, GLASS = { 0.45, 0.33, 0.14, 0.95 }, { 0.03, 0.035, 0.04, 0.9 }
local LOW = Rules.lamp_low / Rules.lamp_fuel
local function draw_oil(client)
    local lamp, w, h = client.snapshot.lamp, 120, 16
    if not lamp then return end
    local x, y, burns = ui.width() / 2 - w / 2, ui.height() - 70, lamp.level > 0
    ui.mark("oil", x, y, w, h)
    ui.rect(x - 3, y - 3, w + 6, h + 6, BRASS)
    ui.rect(x, y, w, h, GLASS)
    local color = not burns and { 0.5, 0.42, 0.3, 0.8 } or { 1.0, 0.62 * (0.5 + 0.5 * lamp.level), 0.18, 0.95 }
    ui.rect(x, y, w * lamp.fuel, h, color)
    ui.rect(x + w * LOW, y, 1, h, BRASS)
end

local function oil_prompt(client, position)
    local s, hands = client.snapshot, client.state.hands
    if s.working > 0 or not s.lamp or not hands then return nil end
    if client.world:lamp_first(position, client:knows(client.state.doors)) then return "[F] take the lamp" end
    if hands.lamp and s.lamp.fuel < 0.9 and client.world:fuel_for(position) then return "[hold F] fill the lamp" end
    return nil
end

local function draw_guard(client, shown)
    local s = client.snapshot
    client.lamp_key = client.controls.source.key("G")
    local playing = s.phase == "playing" and not client:is_frozen(client.seq)
    if s.phase == "playing" then draw_oil(client) end
    local light = playing and (oil_prompt(client, shown.position) or door_prompt(client, shown.position) or light_prompt(client, shown.position))
    if playing and not light and s.lamp and s.lamp.level <= 0 and s.lamp.fuel > 0 and Hands.has_lamp(client.world, client.state) then light = "[hold G] light the lamp" end
    if s.lamp and s.lamp.fuel < 0.5 then
        for _, place in ipairs(client.world.fuel) do sign(place, "Oil", GREY, shown.position) end
    end
    local gear = playing and gear_prompt(client, shown.position)
    if gear and s.working > 0 then light = gear elseif gear then say(gear, GREY, ui.height() / 2 + 68, 2) end
    if light then say(light, GOLD, ui.height() / 2 + 40) end
    for _, stash in ipairs(client.world.stashes) do sign(stash, "Stash", GREY, shown.position) end
    if client.rival and not client.hidden and client.rival.pose ~= "dead" and client.snapshot.phase == "playing" then
        local offset = client.rival.position - shown.position
        -- Never for a thief who is black in the dark: the words would find him.
        local seen = client.world.light:brightness(client.rival.position, client.rival.height, client.world.entities.thief, Move.aside(client.rival)) > 1
        if seen and vec3(offset.x, 0, offset.z):length() <= Rules.sword_reach then
            say(Hands.sword(client.state) and "[left mouse] strike" or "[left mouse] set the lamp down", GOLD, ui.height() / 2 + 100)
        end
    end
end

local function draw_choice(client)
    local s, h = client.snapshot, ui.height()
    local left = clock(s.time_left)
    if client.role == "guard" then
        say("You are the guard. The thief is choosing what to steal", WHITE, h * 0.3, 3)
        return say(left, GREY, h * 0.3 + 40)
    end
    say("You are the thief. Choose two of the three: only those are worth points", WHITE, h * 0.28, 2.6)
    for i = 1, Protocol.TARGETS do
        local marked = client.order & 1 << (i - 1) ~= 0
        say(string.format("[%d]  %s%s", i, target_name(client.world, i), marked and "   - chosen" or ""), marked and GOLD or GREY, h * 0.28 + 20 + i * 32)
    end
    local ready = Protocol.count(client.order, Protocol.TARGETS) == Rules.order_size
    say(ready and "Press [Enter] to begin" or "Press [1], [2] or [3] to mark two of them, then [Enter]", ready and GOLD or WHITE, h * 0.28 + 160)
    say("The round begins by itself in " .. left, GREY, h * 0.28 + 196, 1.8)
end

-- The shop: what there is, what he has in his basket, and the two ready sets.
local function draw_shop(client)
    local w, h, role, basket = ui.width(), ui.height(), client.role, client.basket
    local left, width = math.max(20, w / 2 - 430), math.min(860, w - 40)
    local y = h * 0.2
    ui.rect(left, y - 20, width, 440, { 0, 0, 0, 0.75 })
    local x, coins = left + 24, Rules.coins - Shop.cost(role, basket)
    write(x, y, "You are the " .. role .. ". What do you take with you?", 2.6, WHITE)
    write(x, y + 34, string.format("%d of %d coins left. Nothing is kept for the next round", coins, Rules.coins), 1.8, GOLD)
    if role == "thief" then
        local names = {}
        for i = 1, Protocol.TARGETS do if client.snapshot.private.order & 1 << (i - 1) ~= 0 then names[#names + 1] = target_name(client.world, i) end end
        write(x, y + 60, "You are to steal " .. table.concat(names, " and "), 1.8, WHITE)
    end
    for i, item in ipairs(Shop.ITEMS[role]) do
        local line, count = y + 64 + i * 40, basket[i] or 0
        local color = count > 0 and GOLD or Shop.add(role, basket, i) and WHITE or GREY
        write(x, line, string.format("[%d]  %s", i, item.name), 2.1, color)
        write(x + 230, line, tostring(item.cost), 2.1, color)
        write(x + 290, line, "x " .. count, 2.1, color)
        write(x + 360, line + 3, item.text, 1.6, GREY)
    end
    for i, set in ipairs(Shop.SETS[role]) do
        local parts = {}
        for k, item in ipairs(Shop.ITEMS[role]) do if set.basket[k] > 0 then parts[#parts + 1] = set.basket[k] .. " x " .. item.name:lower() end end
        write(x, y + 244 + i * 30, string.format("[%d]  %s: %s", Shop.MOST_ITEMS + i, set.name, table.concat(parts, ", ")), 1.8, WHITE)
    end
    local time = clock(client.snapshot.time_left)
    if client.ready then
        write(x, y + 356, "Ready. The round begins when the other one is too, in " .. time .. " at the latest", 1.9, GOLD)
    else
        write(x, y + 356, "[Enter] ready   [Backspace] put all back   The round begins by itself in " .. time, 1.9, GOLD)
    end
end

-- Nobody was asked what to steal: what it is, large, while the round is young.
local TOLD, OVERDUE = 6, 10 -- seconds
local function draw_task(client)
    local h = ui.height()
    if client.role == "guard" then return say("You are the guard. Find the thief and stop him", WHITE, h * 0.24, 2.6) end
    local names = {}
    for i = 1, Protocol.TARGETS do
        if client.snapshot.private.order & 1 << (i - 1) ~= 0 then names[#names + 1] = target_name(client.world, i) end
    end
    say("You are the thief. Steal:", WHITE, h * 0.24, 2.6)
    for i, name in ipairs(names) do say(name, GOLD, h * 0.24 + 6 + i * 34, 2.6) end
end

-- Why there is no round yet.
local function draw_waiting(client)
    local h, other = ui.height(), client.role == "guard" and "thief" or "guard"
    say("Waiting for the " .. other .. " to join", WHITE, h * 0.3)
    if client.clock - client.phase_since > OVERDUE then
        say("The " .. other .. " has not come. Close this window and start the game again", RED, h * 0.3 + 46, 2.2)
    end
end

local function draw_result(client)
    local result, h = client.result, ui.height()
    if not result then return end
    ui.rect(0, h * 0.22, ui.width(), 230, SHADE)
    local own = result.winner == client.seat
    say(result.winner == 0 and "A draw" or own and "You win the match" or "You lose the match", GOLD, h * 0.22 + 20, 4)
    for i, r in ipairs(result.rounds) do
        say(string.format("Round %d, %s the thief: %d points, ordered targets %d, %s after %s", i, r.seat == client.seat and "you" or "the other one",
            r.score, r.targets, ENDS[r.ending], clock(r.time)), WHITE, h * 0.22 + 60 + i * 34)
    end
    if #result.rounds < Rules.match_rounds then say("The other player has not come back", WHITE, h * 0.22 + 60 + (#result.rounds + 1) * 34) end
    say("The next match begins by itself", GREY, h * 0.22 + 190, 1.8)
end

-- metres: the letters over a doorway, from the wall to the nearer end of the word, and nearer to the camera than this it would fill the screen
local NAME_HEIGHT, NAME_CLEAR, NAME_NEAR = 0.22, 0.3, 4.5

local REFUSED = { taken = "Somebody already plays that role", version = "The server runs another version", code = "The match code is wrong",
    guesses = "Too many wrong codes. Wait a minute and try again" }

-- Over whatever there is: nobody plays while one of the two is missing.
local function draw_gone(client)
    local h, s = ui.height(), client.snapshot
    local waits = client.status == "playing" and s and s.waits or 0
    if client.status ~= "returning" and waits == 0 then return end
    ui.rect(0, h * 0.4, ui.width(), 96, SHADE)
    if client.status == "returning" then
        say("Your connection is gone. Trying to get back into the match", RED, h * 0.4 + 32)
    else
        say("The other player's connection is gone", WHITE, h * 0.4 + 16)
        say("The match stands still and waits for " .. waits .. " more seconds", GREY, h * 0.4 + 56, 2)
    end
end

local function draw(client, shown)
    local w, h = ui.width(), ui.height()
    if client.status == "connecting" then return say("Connecting...", GREY) end
    if client.status == "unreachable" then return say("The server does not answer", RED) end
    if client.status == "refused" then
        return say(REFUSED[client.why] or "The server does not let you in", RED)
    end
    local s = client.snapshot
    if client.status == "disconnected" then say("The server closed the connection", RED, h / 2 + 60) end
    if not s or not shown then return end

    local asleep = client:is_asleep()
    if asleep then
        ui.rect(0, 0, w, h, { 0, 0, 0, 1 })
        say("You were struck from behind. You see and hear nothing", GREY)
    end
    local blinded = client:blinded()
    if blinded > 0 and not asleep then ui.rect(0, 0, w, h, { 1, 1, 0.97, blinded }) end
    write(20, 16, NAMES[client.role], 3, client.role == "guard" and RED or GOLD)
    write(20, 48, string.format("ping %d ms", client.rtt or 0), 1.6, GREY)
    if s.phase == "playing" then say(clock(s.time_left), WHITE, 16, 3) end
    if s.phase ~= "waiting" and s.phase ~= "final" then say(string.format("Round %d of %d", s.round, Rules.match_rounds), GREY, 48, 1.6) end
    if s.phase == "playing" and not asleep and blinded < 1 then
        local here = client.world:room_at(shown.position)
        say(here, GREY, 70, 2)
        local eye = scene.find("Camera"):get_position()
        for _, door in ipairs(client.world.doorways) do -- over each doorway of this room, where it leads
            local across = door.entity:forward()
            local side = (shown.position - door.position):dot(across) > 0 and 1 or -1
            if client.world:room_at(door.position + across * side) == here and door.position:distance(shown.position) > 3.5 then
                local name = client.world:room_at(door.position - across * side)
                -- It turns to whoever looks: as far out as half of it is long, or the wall and the door's frame would cut it from the
                -- side; and clear of the moulding under the ceiling.
                local out = NAME_CLEAR + ui.text_width(name, 1) / 7 * NAME_HEIGHT / 2
                local at = door.position + across * (side * out) - vec3(0, 0.06, 0)
                if at:distance(eye) > NAME_NEAR then ui.world_text(at, name, NAME_HEIGHT, { 0.9, 0.85, 0.7, 0.5 }) end
            end
        end
    end
    if client.role == "thief" and s.private.wounds > 0 then
        local wounds = s.private.wounds
        write(20, 74, string.format("Wounds: %d of %d%s", wounds, Rules.deadly_wounds, wounds == Rules.hurt_wounds and " - you are slower, the next one kills" or ""), 2, RED)
    end
    if s.phase == "waiting" then
        draw_waiting(client)
    elseif s.phase == "choosing" then
        draw_choice(client)
    elseif s.phase == "shopping" then
        draw_shop(client)
    elseif s.phase == "over" then
        say("The round is over", GOLD, h * 0.3, 4)
        say("The scores are shown after the last round", GREY, h * 0.3 + 46)
    elseif s.phase == "final" then
        draw_result(client)
    elseif not asleep then
        if client.clock - client.phase_since < TOLD and not client:is_frozen(client.seq) then draw_task(client) end
        ui.rect(w / 2 - 3, h / 2 - 3, 6, 6, { 0, 0, 0, 0.4 })
        ui.rect(w / 2 - 2, h / 2 - 2, 4, 4, { 1, 1, 1, 0.6 })
        if client.role == "thief" then draw_thief(client, shown) else draw_guard(client, shown) end
        if client:is_frozen(client.seq) then
            say(client.role == "guard" and "Stop the thief: three wounds of your sword kill" or "Steal what was ordered and get out alive", WHITE, h * 0.3, 3)
        elseif client.role == "guard" and s.tick < s.effects.slow_until then
            say("Missed", GREY, h / 2 + 70, 2)
        elseif client.role == "thief" and s.tick < s.effects.slow_until then
            say("He saw it coming: you are off balance", RED, h / 2 + 100, 2)
        end
    end
    if client.glow and s.phase == "playing" then LightGem.draw(client.glow, w / 2, h - 48 - LightGem.BRIGHT.height / 2, LightGem.BRIGHT) end
    if client.role == "thief" and s.phase == "playing" and client.state.hands then draw_bolts(client) end
    if s.phase == "playing" and not asleep and client.state.hands then draw_gear(client) end
    local beside = w / 2 + (client.role == "thief" and 200 or 96) -- of the thief's gauge and what he has in his hands
    if Move.is_crouched(shown) then write(beside, h - 80, "crouching", 2, GREY) end
    if math.abs(shown.lean) > 0.02 then write(beside, h - 56, shown.lean < 0 and "leaning left" or "leaning right", 2, GREY) end
    for i, line in ipairs(KEYS[client.role]) do write(20, h - 60 + i * 20, line, 1.5, GREY) end
end

function Hud.draw(client, shown)
    draw(client, shown)
    draw_gone(client)
end

return Hud
