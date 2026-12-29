-- The guard's bot: walks from one place worth guarding to the next, chases the thief when he sees him, strikes when he has him
-- in reach, and looks for him where he saw him last. For testing whole matches; how he does says nothing about the balance.
--
-- He sees as his screen shows (SIGHT degrees either side, walls in the way). More than a person: he judges distances exactly,
-- never overlooks what is in view, and knows the shortest way everywhere. He goes to what he hears (as far as he can guess from its
-- side and loudness), follows blood he has found, and lights torches he finds dark. Less: he does not reason from what he heard.
local Keys = require("Scripts/Pvp/Bots/Keys")
local Rules = require("Scripts/Pvp/Rules")

local Patrol = {}

local SIGHT = 50           -- degrees either side
local NEAR = 2.5           -- metres: this close he notices him in any direction (the camera shows what is beside him)
local MEMORY = 240         -- ticks he looks for him after losing sight
local USUAL = { smash = 9, hit = 8, stash = 3, switch = 2, douse = 1, take = 1 } -- how loud things are; a step about 4
local CURIOUS = 360        -- ticks he spends on a sound, at most
local DARK_NEAR = 9        -- metres: a dark torch this close is worth the way
local STRIKE_AT = 1.05     -- metres on his own screen: a bit inside the reach, since the thief is moving

function Patrol.new(keys)
    local places, at, last_seen, seen_tick, reaction = nil, 0, nil, nil, nil
    local noise, noise_until, blood = nil, 0, nil
    return function(view)
        if view.phase ~= "playing" or view.frozen or view.asleep then
            keys.path, last_seen, reaction, noise, blood = nil, nil, nil, nil, nil
            return keys.stand()
        end
        if not places then
            places = {}
            for _, list in ipairs({ view.world.targets, view.world.stashes, view.world.exits }) do
                for _, place in ipairs(list) do table.insert(places, 1 + math.floor(keys.random() * (#places + 1)), Keys.floor(place.position)) end
            end
            at = 1
        end
        local position, rival = view.own.position, view.rival and view.rival.position
        local distance = rival and Keys.flat(rival - position):length() or math.huge
        if Keys.sees(view, distance < NEAR and 180 or SIGHT) and Keys.shows(view) then
            noise = nil
            last_seen, seen_tick = rival, view.tick
            local off = keys.look(view, Keys.yaw_to(position, rival))
            keys.go(view, distance < 4 and rival or keys.corner(view, rival, 12), true)
            if distance < 0.6 then keys.stand() end
            if distance <= STRIKE_AT and off < Rules.sword_angle / 2 and view.pause <= 0 then
                reaction = (reaction or math.floor(6 + keys.random() * 12)) - 1
                if reaction <= 0 then keys.clicked, reaction = true, nil end
            else
                reaction = nil
            end
            return
        end
        reaction = nil
        if last_seen then
            if keys.walk(view, Keys.floor(last_seen), true) or view.tick - seen_tick > MEMORY then last_seen, keys.path = nil, nil end
            return
        end
        local sound = Keys.loudest(view)
        if sound then
            noise, noise_until = Keys.guess(view, sound, USUAL[sound.name] or 4), view.tick + CURIOUS
            keys.path = nil
        end
        if noise then
            if keys.walk(view, noise, "run") or view.tick > noise_until then noise, keys.path = nil, nil end
            return
        end
        if view.blood and view.blood ~= blood then
            if keys.walk(view, Keys.floor(view.blood), "run") then blood, keys.path = view.blood, nil end
            return
        end
        local dark, near = nil, DARK_NEAR
        for i, light in ipairs(view.world.light.list) do
            local off = light.position:distance(position)
            if not light.switch and not view.world.light:lit(i, view.lights) and off < near then dark, near = light, off end
        end
        if dark then
            local kind = view.world:light_for(position, "guard", view.lights, view.broken)
            if kind == "torch" then
                keys.held = { F = true }
            else
                keys.walk(view, Keys.floor(dark.position), false)
            end
            return
        end
        if keys.walk(view, places[at], false) then at, keys.path = at % #places + 1, nil end
    end
end

return Patrol
