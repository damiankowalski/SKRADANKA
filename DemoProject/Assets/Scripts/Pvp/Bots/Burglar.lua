-- The thief's bot: picks an order, fetches the ordered targets, stashes or carries them out, takes the small loot near his way,
-- runs from the guard, and stuns him when he comes upon his back. For testing whole matches (Bots/Patrol.lua).
--
-- More than a person: he judges the guard's distance and the way he faces exactly, sees all round himself (never through
-- walls), and works out for every spot around him which of the two gets there first. Less: he does not sneak or hide.
local Keys = require("Scripts/Pvp/Bots/Keys")
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")

local Burglar = {}

local AFRAID = 9           -- metres
local BRAVE = 6            -- metres: close enough to go for a turned back
local DETOUR = 7           -- metres of walking for a piece of small loot
local HURRY = 45           -- seconds left: time to leave with what he has
local DIRECTIONS = 12

-- The spot around him that he reaches the longest before the guard does.
local function refuge(keys, position, rival)
    local best, best_score = nil, -math.huge
    for ring = 1, 2 do
        for i = 1, DIRECTIONS do
            local angle = (i + keys.random()) * 2 * math.pi / DIRECTIONS
            local point = nav.closest_point(position + vec3(math.sin(angle), 0, math.cos(angle)) * (ring * 5), 2)
            local mine, his = point and nav.distance(position, point), point and nav.distance(rival, point)
            if mine and his then
                local score = (his - mine) + his * 0.5 + keys.random() * 2
                if score > best_score then best, best_score = point, score end
            end
        end
    end
    return best
end

local function nearest(position, places, accepts)
    local best, least = nil, math.huge
    for i, place in ipairs(places) do
        local distance = accepts(i) and nav.distance(position, Keys.floor(place.position))
        if distance and distance < least then best, least = place, distance end
    end
    return best, least
end

-- What he goes for next: a place, and whether E is held there.
local function errand(view)
    local own, world, private = view.own, view.world, view.private
    local wanted = 0
    for i = 1, Protocol.TARGETS do
        local bit = 1 << (i - 1)
        if private.order & bit ~= 0 and view.gone & bit == 0 then wanted = wanted | bit end
    end
    local something = private.carried > 0 or private.stashed > 0 or private.loot > 0
    if not (something and (view.time_left < HURRY or private.wounds >= Rules.hurt_wounds)) then
        if private.carried == 0 or private.loot < 60 then
            local loot = {}
            for i, thing in ipairs(view.loot) do loot[i] = world.spots[thing.spot] end
            local place, way = nearest(own.position, loot, function(i)
                return view.gone & 1 << (Protocol.TARGETS + i - 1) == 0 and loot[i].position:distance(own.position) < DETOUR
            end)
            if place and way < DETOUR then return place, false end
        end
        if private.carried == 0 and wanted ~= 0 then
            local place = nearest(own.position, world.targets, function(i) return wanted & 1 << (i - 1) ~= 0 end)
            if place then return place, false end
        end
        if private.carried > 0 and wanted ~= 0 then
            local place = nearest(own.position, world.stashes, function(i) return private.open & ~private.used & 1 << (i - 1) ~= 0 end)
            if place then return place, true end
        end
    end
    return nearest(own.position, world.exits, function() return true end), false
end

function Burglar.new(keys)
    local round, flee_to, think_in, place, hold, struck, stunned_at = nil, nil, 0, nil, false, 0, nil
    return function(view)
        if view.phase == "choosing" then
            if round ~= view.round then
                round, struck = view.round, 40 + math.floor(keys.random() * 60)
                local left_out = 1 + math.floor(keys.random() * Protocol.TARGETS)
                for i = 1, Protocol.TARGETS do if i ~= left_out then keys.press(tostring(i)) end end
            end
            struck = struck - 1
            if struck == 0 then keys.press("Enter") end
        end
        if view.phase ~= "playing" or view.frozen then
            keys.path, flee_to, place, stunned_at = nil, nil, nil, nil
            return keys.stand()
        end
        local position, rival = view.own.position, view.rival
        local distance = rival and Keys.flat(rival.position - position):length() or math.huge
        local stunned = rival and rival.pose == "stunned"
        if stunned then stunned_at = view.tick end
        think_in = think_in - 1
        if rival and distance < AFRAID and not stunned and Keys.sees(view, 180) then
            local proof = stunned_at and view.tick - stunned_at < Rules.ticks(Rules.stun_immune)
            local behind = Keys.off({ position = rival.position, yaw = rival.yaw }, position) > Rules.guard_front / 2 + 15
            if behind and distance < BRAVE and not proof then
                local off = keys.look(view, Keys.yaw_to(position, rival.position))
                keys.go(view, rival.position, true)
                if distance <= 1.05 and off < 30 and view.pause <= 0 then keys.clicked = true end
                flee_to, place = nil, nil
                return
            end
            if not flee_to or think_in <= 0 then
                flee_to, think_in, keys.path = refuge(keys, position, rival.position), 15, nil
            end
        end
        if flee_to then
            if not keys.walk(view, flee_to, true) then return end
            flee_to = nil
        end
        if not place or think_in <= 0 then
            local was = place
            place, hold = errand(view)
            think_in = 20
            if place ~= was then keys.path = nil end
        end
        if not place then return keys.stand() end
        if view.world:reaches(position, place) then
            keys.stand()
            if hold then
                if not keys.key("E") then keys.held = { E = true } end
            elseif view.tick % 12 == 0 then
                keys.press("E")
            end
            think_in = math.min(think_in, 2)
            return
        end
        keys.walk(view, Keys.floor(place.position), distance < 15)
    end
end

return Burglar
