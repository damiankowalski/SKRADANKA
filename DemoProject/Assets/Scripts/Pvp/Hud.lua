-- What a player reads on his screen: the time, what he himself carries, knows and suffers, and what E or the left mouse
-- button would do where he stands. Nothing about the other one, and no word of a theft.
local Controls = require("Scripts/Pvp/Controls")
local Move = require("Scripts/Pvp/Move")
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")

local Hud = {}

local WHITE, GREY, GOLD, RED = { 1, 1, 1, 0.95 }, { 0.75, 0.75, 0.75, 0.9 }, { 1.0, 0.85, 0.4, 1 }, { 1.0, 0.45, 0.35, 1 }
local BLUE, SHADE = { 0.6, 0.8, 1.0, 1 }, { 0, 0, 0, 0.6 }
local NAMES = { guard = "Guard", thief = "Thief" }
local ENDS = { killed = "killed", escaped = "got away", time = "out of time" }
local KEYS = {
    guard = "WASD move   Shift run   Alt+Shift sprint   C crouch   E switch   hold E: light a torch   Left mouse: sword   Esc: free the mouse",
    thief = "WASD move   Shift run   Alt+Shift sprint   C crouch   E take, leave, switch   hold E: stash, put out   Left mouse: blackjack, from behind   Esc: free the mouse",
}

function Hud.say(text, color, y, size)
    size = size or 2.4
    ui.text((ui.width() - ui.text_width(text, size)) / 2, y or ui.height() / 2, text, size, color)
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
    ui.text(x - ui.text_width(text, 1.6) / 2, y, text, 1.6, color)
end

local function progress(part)
    local w = 220
    ui.rect(ui.width() / 2 - w / 2, ui.height() / 2 + 72, w, 10, SHADE)
    ui.rect(ui.width() / 2 - w / 2, ui.height() / 2 + 72, w * part, 10, GOLD)
end

-- What E does to a light here.
local function light_prompt(client, position)
    local s = client.snapshot
    if s.working > 0 then
        progress(s.working / 255)
        return client.role == "thief" and "Putting it out" or "Lighting it"
    end
    local kind, i = client.world:light_for(position, client.role, s.lights, s.broken)
    if kind == "torch" then return client.role == "thief" and "[hold E] put the torch out" or "[hold E] light the torch" end
    if kind == "switch" then return s.lights & 1 << (i - 1) ~= 0 and "[E] lamp off" or "[E] lamp on" end
    return nil
end

-- The thief's light gauge: a glass box in a brass frame, its coil glowing more the more light falls on him. Out: he is as
-- black as the dark on any screen.
local BRASS, BRASS_DARK, GLASS = { 0.62, 0.46, 0.2, 1 }, { 0.3, 0.21, 0.09, 1 }, { 0.03, 0.035, 0.04, 0.95 }
local function draw_gauge(glow)
    local w, h = 108, 58
    local x, y = ui.width() / 2 - w / 2, ui.height() - h - 24
    ui.mark("light gauge", x, y, w, h)
    ui.rect(x, y, w, h, BRASS_DARK)
    ui.rect(x + 2, y + 2, w - 4, h - 4, BRASS)
    ui.rect(x + 7, y + 7, w - 14, h - 14, GLASS)
    for _, corner in ipairs({ { 2, 2 }, { w - 6, 2 }, { 2, h - 6 }, { w - 6, h - 6 } }) do ui.rect(x + corner[1], y + corner[2], 4, 4, BRASS_DARK) end
    local cy = y + h / 2
    ui.rect(x + 7, cy + 9, 14, 3, BRASS)
    ui.rect(x + w - 21, cy + 9, 14, 3, BRASS)
    local wire = { 0.13 + 0.87 * glow, 0.11 + 0.62 * glow, 0.1 + 0.2 * glow * glow, 1 }
    for turn = 0, 7 do -- the coil
        local tx = x + 23 + turn * 8
        if glow > 0 then
            for halo = 3, 1, -1 do ui.rect(tx - halo * 2, cy - 11 - halo * 2, 3 + halo * 4, 22 + halo * 4, { 1, 0.55, 0.15, 0.05 * glow }) end
        end
        ui.rect(tx, cy - 11, 3, 22, wire)
        if turn < 7 then ui.rect(tx + 3, turn % 2 == 0 and cy - 11 or cy + 9, 5, 2, wire) end
    end
end

local function draw_thief(client, shown)
    local s, world = client.snapshot, client.world
    local private, y = s.private, 104
    local function line(text, color)
        ui.text(20, y, text, 1.8, color or WHITE)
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
    local light = light_prompt(client, position)
    local thing = world:thing_for(position, s.gone, client.loot or {}, private.carried)
    if private.stashing > 0 then
        progress(private.stashing / 255)
        prompt = "Hiding it all"
    elseif thing then
        prompt = "[E] take " .. (thing <= Protocol.TARGETS and world.TARGETS[thing] or "loot worth " .. client.loot[thing - Protocol.TARGETS].value)
    elseif world:stash_for(position, private) then
        prompt = "[hold E] stash all you carry"
    elseif light then
        prompt = light
    elseif world:exit_for(position) then
        prompt = "[E] leave: the round ends"
    end
    if prompt then say(prompt, GOLD, ui.height() / 2 + 40) end
end

local function draw_guard(client, shown)
    local s = client.snapshot
    local light = s.phase == "playing" and not client:is_frozen(client.seq) and light_prompt(client, shown.position)
    if light then say(light, GOLD, ui.height() / 2 + 40) end
    for _, stash in ipairs(client.world.stashes) do sign(stash, "Stash", GREY, shown.position) end
    if client.rival and client.rival.pose ~= "dead" and client.snapshot.phase == "playing" then
        local offset = client.rival.position - shown.position
        -- Never for a thief who is black in the dark: the words would find him.
        local seen = client.world.light:brightness(client.rival.position, client.rival.height, client.world.entities.thief) > 1
        if seen and vec3(offset.x, 0, offset.z):length() <= Rules.sword_reach then say("[left mouse] strike", GOLD, ui.height() / 2 + 100) end
    end
end

local function draw_choice(client)
    local s, h = client.snapshot, ui.height()
    if client.role == "guard" then
        say("You are the guard. The thief is choosing what to steal", WHITE, h * 0.3, 3)
        return say(clock(s.time_left), GREY, h * 0.3 + 40)
    end
    say("You are the thief. Choose two of the three: only those are worth points", WHITE, h * 0.28, 2.6)
    for i = 1, Protocol.TARGETS do
        local marked = client.order & 1 << (i - 1) ~= 0
        say(string.format("[%d]  %s%s", i, target_name(client.world, i), marked and "   - chosen" or ""), marked and GOLD or GREY, h * 0.28 + 20 + i * 32)
    end
    local ready = Protocol.count(client.order, Protocol.TARGETS) == Rules.order_size
    say((ready and "[Enter] begin   " or "") .. clock(s.time_left), ready and GOLD or GREY, h * 0.28 + 160)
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
    say("The next match begins by itself", GREY, h * 0.22 + 190, 1.8)
end

function Hud.draw(client, shown)
    local w, h = ui.width(), ui.height()
    if client.status == "connecting" then return say("Connecting...", GREY) end
    if client.status == "unreachable" then return say("The server does not answer", RED) end
    if client.status == "refused" then
        return say(client.why == "taken" and "Somebody already plays that role" or "The server runs another version", RED)
    end
    local s = client.snapshot
    if client.status == "disconnected" then say("The server closed the connection", RED, h / 2 + 60) end
    if not s or not shown then return end

    local asleep = client:is_asleep()
    if asleep then
        ui.rect(0, 0, w, h, { 0, 0, 0, 1 })
        say("You were struck from behind. You see and hear nothing", GREY)
    end
    ui.text(20, 16, NAMES[client.role], 3, client.role == "guard" and RED or GOLD)
    ui.text(20, 48, string.format("ping %d ms", client.rtt or 0), 1.6, GREY)
    if s.phase == "playing" then say(clock(s.time_left), WHITE, 16, 3) end
    if s.phase ~= "waiting" and s.phase ~= "final" then say(string.format("Round %d of %d", s.round, Rules.match_rounds), GREY, 48, 1.6) end
    if s.phase == "playing" and not asleep then
        local here = client.world:room_at(shown.position)
        say(here, GREY, 70, 2)
        for _, room in ipairs(client.world.rooms) do -- the names of the others, over their walls
            if room.name ~= here then ui.world_text(room.position + vec3(0, 3.4, 0), room.name, 0.35, { 0.9, 0.85, 0.7, 0.6 }) end
        end
    end
    if client.role == "thief" and s.private.wounds > 0 then
        local wounds = s.private.wounds
        ui.text(20, 74, string.format("Wounds: %d of %d%s", wounds, Rules.deadly_wounds, wounds == Rules.hurt_wounds and " - you are slower, the next one kills" or ""), 2, RED)
    end
    if s.phase == "waiting" then
        say("Waiting for the other player", WHITE, h * 0.3)
    elseif s.phase == "choosing" then
        draw_choice(client)
    elseif s.phase == "over" then
        say("The round is over", GOLD, h * 0.3, 4)
        say("The scores are shown after the last round", GREY, h * 0.3 + 46)
    elseif s.phase == "final" then
        draw_result(client)
    elseif not asleep then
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
    if client.glow and s.phase == "playing" then draw_gauge(client.glow) end
    if Move.is_crouched(shown) then ui.text(w / 2 + 70, h - 58, "crouching", 2, GREY) end
    if person then
        draw_turning(client, camera, told)
        ui.text(20, h - 36, KEYS[client.role], 1.8, GREY)
    end
end

return Hud
