-- The thief's bot: picks an order, fetches the ordered targets, stashes or carries them out, takes the small loot near his way,
-- runs from the guard, and stuns him when he comes upon his back. For testing whole matches (Bots/Patrol.lua).
--
-- He walks softly while he hears the guard near, waits crouched in the dark when the steps are close, and puts out torches beside
-- what he is after: with a bolt from where he stands when he can, else by hand. The guard's lamp too. More than a person: he judges the distance of a guard he sees and the way he faces exactly, sees all round
-- himself (never through walls, nor in the dark), and works out for every spot around him which of the two gets there first.
local Flash = require("Scripts/Pvp/Flash")
local Keys = require("Scripts/Pvp/Bots/Keys")
local Move = require("Scripts/Pvp/Move")
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")
local ShoulderCamera = require("Scripts/Shared/ShoulderCamera")

local Burglar = {}

local AFRAID = 9           -- metres
local BRAVE = 6            -- metres: close enough to go for a turned back
local DETOUR = 7           -- metres of walking for a piece of small loot
local HURRY = 45           -- seconds left: time to leave with what he has
local DIRECTIONS = 12
local REMEMBERS = 1800     -- ticks he reckons with the guard where he last saw or heard him
local WARY = 30            -- metres: an exit with the guard nearer to it than this counts as so much farther as he is nearer
local FAITHFUL = 8         -- metres: what another exit must save him before he turns round
local CLOSE_STEPS = 2.5    -- the level of a sound that makes him hide
local STEP = 4             -- how loud a step is, about: by it he guesses how far off one is
local QUIET = 240          -- ticks he goes softly after he last heard anything
local CALM = 60            -- ticks without a sound before he bandages a wound
local WAIT = 420           -- ticks he waits in the dark at most, and then does not hide again for as long
local SHOT_NEAR, SHOT_FAR = 2.5, 11 -- metres: from there he shoots at a flame
local LOB_NEAR, LOB_FAR = 2, 6 -- metres: and throws a water bomb, when no bolt is ready
local AIMING = 150         -- ticks he tries
local AGAIN = 420          -- ticks between two shots at the guard's lamp
local THROWS_NEAR, THROWS_FAR = 1.8, 5.5 -- metres: with the guard this close behind him he throws his flash grenade before his own feet
local THROWN_DOWN = -60    -- degrees: it drops at his feet, he has run past it when it goes off, and the guard runs towards it
local AMBUSH = 200         -- ticks after the throw in which he may turn on the blinded guard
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
        if not light.switch and not light.high and view.world.light:lit(i, view.lights) and light.position:distance(place.position) < TORCH_NEAR
            and view.world:clear(view.world.light:flame(i, 1.6), place.position + vec3(0, 1.2, 0), light.entity) then return light, i end
    end
    return nil
end

-- Aims at a flame, and shoots when he has it. False: not from here, or not now.
local function shoot(keys, view, flame)
    local own, hands = view.own, view.hands
    if not hands or hands.bolts == 0 or hands.reload > 0 or own.grounded == false then return false end
    local far = own.position:distance(flame)
    if far < SHOT_NEAR or far > SHOT_FAR then return false end
    local from = ShoulderCamera.aim(view.world.entities.thief, own.position, own.height, Rules.degrees(own.yaw), Rules.degrees(own.pitch), own.lean or 0)
    local hit = physics.raycast(from, (flame - from):normalized(), from:distance(flame) - 0.35, view.world.entities.thief)
    if hit then return false end
    local time = from:distance(flame) / Rules.bolt_speed
    local to = flame + vec3(0, 0.5 * 9.81 * Rules.bolt_fall * time * time, 0) - from
    keys.stand()
    keys.aims = true
    local aside = keys.look(view, math.deg(math.atan(-to.x, -to.z)))
    local up = keys.tilt(view, math.deg(math.asin(to.y / to:length())))
    if aside < 0.4 and up < 0.4 then keys.clicked = true end
    return true
end

-- Throws a water bomb at a flame: the flattest arc that meets it (Flash.start, Flash.step). False: not from here, or not now.
local function lob(keys, view, flame)
    local own, hands = view.own, view.hands
    if not hands or (hands.bombs or 0) == 0 or own.grounded == false then return false end
    local from = ShoulderCamera.aim(view.world.entities.thief, own.position, own.height, Rules.degrees(own.yaw), Rules.degrees(own.pitch), own.lean or 0)
    local to = flame - from
    local far = Keys.flat(to):length()
    if far < LOB_NEAR or far > LOB_FAR or physics.raycast(from, to:normalized(), to:length() - 0.35, view.world.entities.thief) then return false end
    local best, least = nil, 0.25
    for pitch = -60, 40 do
        local up, along = math.sin(math.rad(pitch)), math.cos(math.rad(pitch))
        local time = (far - Flash.BEFORE * along) / (Rules.flash_speed * along)
        local off = math.abs(Flash.BEFORE * up + (Rules.flash_speed * up + Flash.UP) * time - 4.905 * time * time - to.y)
        if off < least then best, least = pitch, off end
    end
    if not best then return false end
    keys.stand()
    local aside, up = keys.look(view, math.deg(math.atan(-to.x, -to.z))), keys.tilt(view, best)
    if aside < 1.5 and up < 1 then keys.press("T") return true, true end
    return true
end

local function nearest(world, position, places, accepts)
    local best, least = nil, math.huge
    for i, place in ipairs(places) do
        local distance = accepts(i) and Keys.distance(world, position, Keys.floor(place.position))
        if distance and distance < least then best, least = place, distance end
    end
    return best, least
end

-- The exit he makes for: the nearest, but round the guard, as far as he knows where that one is (danger: a place, or nil).
function Burglar.exit(world, position, danger, was)
    local best, least = nil, math.huge
    for _, exit in ipairs(world.exits) do
        local there = Keys.floor(exit.position)
        local way = Keys.distance(world, position, there)
        if way then
            way = way + (danger and math.max(0, WARY - Keys.flat(there - danger):length()) or 0) - (exit == was and FAITHFUL or 0)
            if way < least then best, least = exit, way end
        end
    end
    return best
end

-- What he goes for next: a place, and whether F is held there.
local function errand(view, danger, was)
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
            local place, way = nearest(world, own.position, loot, function(i)
                return view.gone & 1 << (Protocol.TARGETS + i - 1) == 0 and loot[i].position:distance(own.position) < DETOUR
            end)
            if place and way < DETOUR then return place, false end
        end
        if private.carried == 0 and wanted ~= 0 then
            local place = nearest(world, own.position, world.targets, function(i) return wanted & 1 << (i - 1) ~= 0 end)
            if place then return place, false end
        end
        if private.carried > 0 and wanted ~= 0 then
            local place = nearest(world, own.position, world.stashes, function(i) return private.open & ~private.used & 1 << (i - 1) ~= 0 end)
            if place then return place, true end
        end
    end
    return Burglar.exit(world, own.position, danger, was), false
end

-- snuffs: he first puts out every flame he can get at; ambushes: he goes for the guard he has blinded (Player.lua).
function Burglar.new(keys, snuffs, ambushes)
    local round, flee_to, think_in, place, hold, stunned_at = nil, nil, 0, nil, false, nil
    local heard_at, hide_until, hide_again, hide_at, skipped = -1000, 0, 0, nil, {}
    local aimed, lamp_shot, thrown_at, chased = {}, -10000, -10000, 0
    local danger = nil -- where he last saw or heard the guard: { at, tick }
    local bombed, bomb_flies = nil, -10000 -- the torch he threw his last water bomb at, and until when he waits for it
    return function(view)
        keys.aims = false
        if view.phase == "choosing" then
            if round ~= view.round then
                round = view.round
                local left_out = 1 + math.floor(keys.random() * Protocol.TARGETS)
                for i = 1, Protocol.TARGETS do if i ~= left_out then keys.press(tostring(i)) end end
                keys.press("Enter") -- at once: who plays against him does not wait
            end
        end
        if view.phase ~= "playing" or view.frozen then
            keys.path, flee_to, place, stunned_at, danger = nil, nil, nil, nil, nil
            heard_at, hide_until, hide_again, hide_at, skipped = -1000, 0, 0, nil, {}
            aimed, lamp_shot, thrown_at, chased, bombed, bomb_flies = {}, -10000, -10000, 0, nil, -10000
            return keys.stand()
        end
        local position, rival = view.own.position, view.rival
        local distance = rival and Keys.flat(rival.position - position):length() or math.huge
        local stunned = rival and rival.pose == "stunned"
        if stunned then stunned_at = view.tick end
        if rival and Keys.sees(view, 180) and Keys.shows(view) then danger = { at = rival.position, tick = view.tick } end
        think_in = think_in - 1
        -- The guard's lamp, from the dark and from afar: one try, then he runs as ever.
        local lamp = view.lamp
        if Rules.bolt_lamp and lamp and lamp.level > 0 and lamp.held and rival and distance > 4.5 and not flee_to and view.tick - lamp_shot > AGAIN
            and view.world.light:brightness(position, view.own.height, view.world.entities.thief, Move.aside(view.own)) < 2 then
            aimed.lamp = (aimed.lamp or 0) + 1
            if aimed.lamp < AIMING and shoot(keys, view, lamp.at) then
                if keys.clicked then lamp_shot, aimed.lamp = view.tick, nil end
                return
            end
        end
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
            local hunted = rival and not stunned and distance > THROWS_NEAR and distance < THROWS_FAR and Keys.sees(view, 180) and Keys.off(rival, position) < 30
            chased = hunted and chased + 1 or 0
            local there = keys.walk(view, flee_to, true)
            if view.hands and view.hands.flashes > 0 and chased > 12 and not there then
                if keys.tilt(view, THROWN_DOWN) < 6 then
                    keys.press("G")
                    thrown_at = view.tick
                end
            elseif view.own.pitch then
                keys.tilt(view, -10)
            end
            -- The guard has run into it and stands: round behind him.
            local since = view.tick - thrown_at
            if ambushes and rival and since > Rules.ticks(Rules.flash_fuse) + 5 and since < AMBUSH and distance < BRAVE + 3 and not stunned then
                local facing = math.rad(Rules.degrees(rival.yaw))
                local back = rival.position + vec3(math.sin(facing), 0, math.cos(facing)) * 0.9
                local side = vec3(math.cos(facing), 0, -math.sin(facing))
                local right = (position - rival.position):dot(side) > 0 and 1 or -1
                local round = Keys.off(rival, position) < 80 and rival.position + side * (right * 1.5) or back
                local off = keys.look(view, Keys.yaw_to(position, rival.position))
                keys.go(view, keys.past_doors(view, round), true)
                if distance <= 1.05 and off < 30 and view.pause <= 0 and Keys.off(rival, position) > Rules.guard_front / 2 + 5 then keys.clicked = true end
                return
            end
            if not there then return end
            flee_to = nil
        end
        local sound = Keys.loudest(view, keys)
        if sound and sound.name ~= "flash" then
            heard_at = view.tick
            if not rival then danger = { at = Keys.guess(view, sound, STEP), tick = view.tick } end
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
        if view.private.wounds > 0 and view.hands and (view.hands.bandages or 0) > 0 and not rival and view.tick - heard_at > CALM then
            keys.held = { B = true }
            return
        end
        if not place or think_in <= 0 then
            local was = place
            place, hold = errand(view, danger and view.tick - danger.tick < REMEMBERS and danger.at or nil, was)
            think_in = 20
            if place ~= was then keys.path = nil end
        end
        if not place then return keys.stand() end
        local torch, number = nil, nil
        if not softly and view.time_left > HURRY and place.position:distance(position) < 10 then torch, number = torch_by(view, place) end
        if snuffs and not torch then
            local least = math.huge
            for i, light in ipairs(view.world.light.list) do
                local far = not light.switch and not light.high and not skipped[i] and view.world.light:lit(i, view.lights) and nav.distance(position, Keys.floor(light.position))
                if far and far < least then torch, number, least = light, i, far end
            end
        end
        local standing = view.knows.lamp
        if not torch and standing and standing.at and standing.lit and not rival and standing.at:distance(position) < TORCH_NEAR then
            local kind = view.world:light_for(position, "thief", view.lights, view.broken, standing)
            skipped.lamp = (skipped.lamp or 0) + 1
            if skipped.lamp < 500 then
                if kind == "lamp" and not keys.door_wins(view) then keys.held = { F = true } else keys.walk(view, Keys.floor(standing.at), "run") end
                return
            end
        end
        if torch and not skipped[number] then
            aimed[number] = (aimed[number] or 0) + 1
            if aimed[number] < AIMING and shoot(keys, view, torch.source:get_position()) then
                if keys.clicked then aimed[number] = AIMING end
                return
            end
            if view.tick < bomb_flies then return keys.stand() end
            if aimed[number] < 2 * AIMING and (not bombed or bombed ~= number) then
                local aims, thrown = lob(keys, view, torch.source:get_position())
                if thrown then bombed, bomb_flies = number, view.tick + Rules.ticks(1) end
                if aims then return end
            end
            local kind, i = view.world:light_for(position, "thief", view.lights, view.broken)
            skipped.since = skipped.since or view.tick
            if view.tick - skipped.since > (snuffs and 1500 or 500) then skipped[number], skipped.since = true, nil end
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
