-- The thief's bot: picks an order, fetches the ordered targets, stashes or carries them out, takes the small loot near his way,
-- runs from the guard, and stuns him when he comes upon his back. For testing whole matches (Bots/Patrol.lua).
--
-- He walks softly while he hears the guard near, waits crouched in the dark when the steps are close, and puts out torches beside
-- what he is after. More than a person: he judges the distance of a guard he sees and the way he faces exactly, sees all round
-- himself (never through walls, nor in the dark), and works out for every spot around him which of the two gets there first.
local Keys = require("Scripts/Pvp/Bots/Keys")
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")

local Burglar = {}

local AFRAID = 9           -- metres
local BRAVE = 6            -- metres: close enough to go for a turned back
local DETOUR = 7           -- metres of walking for a piece of small loot
local HURRY = 45           -- seconds left: time to leave with what he has
local DIRECTIONS = 12
local CLOSE_STEPS = 2.5    -- the level of a sound that makes him hide
local QUIET = 240          -- ticks he goes softly after he last heard anything
local WAIT = 420           -- ticks he waits in the dark at most, and then does not hide again for as long
local TORCH_NEAR = 5       -- metres from what he is after: a torch he puts out first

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

-- The nearest spot around him where he is black.
local function shade(view)
    local best, least = nil, 9
    local light, position = view.world.light, view.own.position
    for ring = 1, 3 do
        for i = 1, DIRECTIONS do
            local angle = i * 2 * math.pi / DIRECTIONS
            local point = nav.closest_point(position + vec3(math.sin(angle), 0, math.cos(angle)) * (ring * 2), 1)
            if point and light:brightness(point, Rules.crouch_height, view.world.entities.thief) < 1 then
                local way = nav.distance(position, point)
                if way and way < least then best, least = point, way end
            end
        end
    end
    return best
end

-- A burning torch beside a place, near enough to put out first.
local function torch_by(view, place)
    for i, light in ipairs(view.world.light.list) do
        if not light.switch and view.world.light:lit(i, view.lights) and light.position:distance(place.position) < TORCH_NEAR
            and view.world:clear(light.position + vec3(0, 1.6, 0), place.position + vec3(0, 1.2, 0), light.entity) then return light, i end
    end
    return nil
end

local function nearest(position, places, accepts)
    local best, least = nil, math.huge
    for i, place in ipairs(places) do
        local distance = accepts(i) and nav.distance(position, Keys.floor(place.position))
        if distance and distance < least then best, least = place, distance end
    end
    return best, least
end

-- What he goes for next: a place, and whether F is held there.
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
    local heard_at, hide_until, hide_again, hide_at, skipped = -1000, 0, 0, nil, {}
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
            heard_at, hide_until, hide_again, hide_at, skipped = -1000, 0, 0, nil, {}
            return keys.stand()
        end
        local position, rival = view.own.position, view.rival
        local distance = rival and Keys.flat(rival.position - position):length() or math.huge
        local stunned = rival and rival.pose == "stunned"
        if stunned then stunned_at = view.tick end
        think_in = think_in - 1
        if rival and distance < AFRAID and not stunned and Keys.sees(view, 180) and Keys.shows(view) then
            hide_at = nil
            local proof = stunned_at and view.tick - stunned_at < Rules.ticks(Rules.stun_immune)
            local behind = Keys.off({ position = rival.position, yaw = rival.yaw }, position) > Rules.guard_front / 2 + 15
            if behind and distance < BRAVE and not proof then
                local off = keys.look(view, Keys.yaw_to(position, rival.position))
                keys.go(view, keys.past_doors(view, rival.position), true)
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
        local sound = Keys.loudest(view)
        if sound then
            heard_at = view.tick
            if sound.level >= CLOSE_STEPS and not hide_at and view.tick > hide_again and not stunned then
                hide_at = shade(view)
                hide_until, hide_again, keys.path = view.tick + WAIT, view.tick + 2 * WAIT, nil
            end
        end
        if hide_at then
            if view.tick > hide_until or view.tick - heard_at > QUIET / 2 then
                hide_at, keys.path = nil, nil
            else
                if keys.walk(view, hide_at, "crouch") then keys.crouch(view, true) end
                return
            end
        end
        local softly = view.tick - heard_at < QUIET
        if not place or think_in <= 0 then
            local was = place
            place, hold = errand(view)
            think_in = 20
            if place ~= was then keys.path = nil end
        end
        if not place then return keys.stand() end
        local torch, number = nil, nil
        if not softly and view.time_left > HURRY and place.position:distance(position) < 10 then torch, number = torch_by(view, place) end
        if torch and not skipped[number] then
            local kind, i = view.world:light_for(position, "thief", view.lights, view.broken)
            skipped.since = skipped.since or view.tick
            if view.tick - skipped.since > 500 then skipped[number], skipped.since = true, nil end
            if kind == "torch" and i == number and not keys.door_wins(view) then
                keys.held = { F = true }
            else
                keys.walk(view, Keys.floor(torch.position), "run")
            end
            return
        end
        skipped.since = nil
        if view.world:reaches(position, place) and not keys.door_wins(view) then
            keys.stand()
            if hold then
                if not keys.key("F") then keys.held = { F = true } end
            elseif view.tick % 12 == 0 then
                keys.press("F")
            end
            think_in = math.min(think_in, 2)
            return
        end
        keys.walk(view, Keys.floor(place.position), softly and distance >= 15 and "walk" or "run")
    end
end

return Burglar
