-- The guard's bot: walks from one place worth guarding to the next, chases the thief when he sees him, strikes when he has him
-- in reach, and looks for him where he saw him last. For testing whole matches; how he does says nothing about the balance.
--
-- He sees as his screen shows (SIGHT degrees either side, walls in the way). More than a person: he judges distances exactly,
-- never overlooks what is in view, and knows the shortest way everywhere. He goes to what he hears (as far as he can guess from its
-- side and loudness), checks a door that stands otherwise than he knew, follows blood he has found, and lights torches he finds dark. His lamp he sets down to fight, fetches
-- again, lights when it is out, and fills in time. Less: he does not reason from what he heard.
local Doors = require("Scripts/Pvp/Doors")
local Keys = require("Scripts/Pvp/Bots/Keys")
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")

local Patrol = {}

local SIGHT = 50           -- degrees either side
local NEAR = 2.5           -- metres: this close he notices him in any direction (the camera shows what is beside him)
local MEMORY = 240         -- ticks he looks for him after losing sight
local USUAL = { smash = 9, hit = 8, stash = 3, switch = 2, douse = 1, take = 1, doorOpen = 3, doorShut = 4, pick = 3, locked = 2, key = 3, flash = 9.5, throw = 2, bell = 8, bandage = 1.5 } -- how loud things are; a step about 4
local CURIOUS = 360        -- ticks he spends on a sound, at most
local DARK_NEAR = 9        -- metres: a dark torch this close is worth the way
local SET_DOWN = 3.2       -- metres: this close he wants his sword
local FETCH = 14           -- metres: his lamp stands no farther, or what he hears comes first
local FILL = 0.3           -- of the oil: then he goes for more
local CAMP = 2.2           -- metres from the target he stays by, when that is his tactic
local BRACE_NEAR = 12      -- metres from a target: there he fits his stronger locks
local STRIKE_AT = 1.05     -- metres on his own screen: a bit inside the reach, since the thief is moving

-- camps: he stays by one target (Player.lua).
function Patrol.new(keys, camps)
    local places, at, last_seen, seen_tick, reaction = nil, 0, nil, nil, nil
    local noise, noise_until, blood, doors, trying, left = nil, 0, nil, nil, nil, {}
    local wait, stuck, fitting, fitting_again = 0, nil, nil, nil
    -- What his lamp needs now; true when he is at it.
    local function tend(view, position)
        local lamp, hands = view.knows.lamp, view.hands
        if not lamp or not hands then return false end
        if stuck and view.tick < stuck then return false end
        stuck = nil
        if lamp.at then
            local far = nav.distance(position, Keys.floor(lamp.at))
            if noise and far and far > FETCH then return false end
            if view.world:lamp_first(position, view.knows) then
                keys.stand()
                if wait <= 0 then
                    keys.press("F")
                    wait, keys.path = 30, nil
                end
            elseif keys.walk(view, Keys.floor(lamp.at), "run") then
                stuck = view.tick + 600 -- he stands where it should be, and does not get it
            end
            return true
        end
        if not hands.lamp then return false end
        if lamp.fuel < FILL then
            local place, least = nil, math.huge
            for _, one in ipairs(view.world.fuel) do
                local way = nav.distance(position, Keys.floor(one.position))
                if way and way < least then place, least = one, way end
            end
            if not place then return false end
            if view.world:fuel_for(position) and not keys.door_wins(view) then keys.held = { F = true } else keys.walk(view, Keys.floor(place.position), false) end
            return true
        end
        if view.working > 0 and view.world:fuel_for(position) and lamp.fuel < 0.9 then -- not before it is full
            keys.held = { F = true }
            return true
        end
        if not lamp.lit then
            keys.held = { G = true }
            return true
        end
        return false
    end
    return function(view)
        wait = wait - 1
        if view.phase ~= "playing" or view.frozen or view.asleep then
            keys.path, last_seen, reaction, noise, blood, doors, trying, left = nil, nil, nil, nil, nil, nil, nil, {}
            fitting, fitting_again = nil, nil
            return keys.stand()
        end
        if view.blind then -- he dares no step, and then goes on where he had seen him last
            reaction = nil
            return keys.stand()
        end
        if not places then
            places = {}
            for _, list in ipairs({ view.world.targets, view.world.stashes, view.world.exits }) do
                for _, place in ipairs(list) do table.insert(places, 1 + math.floor(keys.random() * (#places + 1)), Keys.floor(place.position)) end
            end
            at = 1
            if camps then
                local target = view.world.targets[1 + math.floor(keys.random() * #view.world.targets)].position
                places = {}
                for k = 0, 3 do
                    local there = nav.closest_point(target + vec3(math.sin(k * math.pi / 2), 0, math.cos(k * math.pi / 2)) * CAMP, 1.5)
                    if there and there.y < 0.3 and view.world:clear(there + vec3(0, 1.2, 0), target + vec3(0, 1.2, 0)) then places[#places + 1] = there end
                end
                if #places == 0 then places[1] = Keys.floor(target) end
            end
        end
        local position, rival = view.own.position, view.rival and view.rival.position
        local distance = rival and Keys.flat(rival - position):length() or math.huge
        if Keys.sees(view, distance < NEAR and 180 or SIGHT) and Keys.shows(view) then
            noise = nil
            last_seen, seen_tick = rival, view.tick
            local off = keys.look(view, Keys.yaw_to(position, rival))
            keys.go(view, keys.past_doors(view, distance < 4 and rival or keys.corner(view, rival, 12)), true)
            if distance < 0.6 then keys.stand() end
            if view.hands and view.hands.lamp then
                if distance <= SET_DOWN and view.hands.lay == 0 and wait <= 0 then keys.clicked, wait = true, 45 end
                return
            end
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
        local sound = Keys.loudest(view, keys)
        if sound then
            noise, noise_until = Keys.guess(view, sound, USUAL[sound.name] or 4), view.tick + CURIOUS
            keys.path = nil
        end
        -- A door that somebody else has left otherwise: he looks behind it.
        for i, door in ipairs(view.world.doors.list) do
            local _, target = Doors.at(view.doors, i)
            local _, knew = Doors.at(doors or view.doors, i)
            if (target == 0) ~= (knew == 0) and keys.door_wait and keys.door_wait < -40 and not noise then
                local side = (position - door.centre):dot(door.facing) > 0 and -1 or 1
                noise, noise_until, keys.path = Keys.floor(door.centre + door.facing * (side * 2)), view.tick + CURIOUS, nil
            end
        end
        doors = view.doors
        if tend(view, position) then return end
        if noise and not (camps and noise:distance(places[1]) > 8) then
            if keys.walk(view, noise, "run") or view.tick > noise_until then noise, keys.path = nil, nil end
            return
        end
        if view.blood and view.blood ~= blood then
            if keys.walk(view, Keys.floor(view.blood), "run") then blood, keys.path = view.blood, nil end
            return
        end
        local dark, near, number = nil, DARK_NEAR, nil
        for i, light in ipairs(view.world.light.list) do
            local off = light.position:distance(position)
            if not light.switch and not view.world.light:lit(i, view.lights) and off < near and view.tick > (left[i] or 0) then dark, near, number = light, off, i end
        end
        if dark then
            local kind = view.world:light_for(position, "guard", view.lights, view.broken)
            trying = trying or view.tick
            if view.tick - trying > 900 then left[number], trying = view.tick + 3600, nil end -- it does not work: he leaves it for a minute
            if kind == "torch" and not keys.door_wins(view) then
                keys.held = { F = true }
            else
                keys.walk(view, Keys.floor(dark.position), false)
            end
            return
        end
        trying = nil
        -- A bell or a stronger lock for the shut door he stands at; the lock only near a target.
        local hands = view.hands
        if hands and (hands.bells or 0) + (hands.braces or 0) > 0 and view.tick > (fitting_again or 0) and not keys.to_lock then
            local near = false
            for _, target in ipairs(view.world.targets) do near = near or target.position:distance(position) < BRACE_NEAR end
            local kind = near and view.world:held_for(position, "guard", Protocol.ITEM, view.knows, hands) and "T"
                or (hands.bells or 0) > 0 and view.world:held_for(position, "guard", Protocol.GEAR, view.knows, hands) == "bell" and "B"
            fitting = kind and (fitting or view.tick) or nil
            if kind and view.tick - fitting < 240 then
                keys.held = { [kind] = true }
                return
            elseif kind then
                fitting, fitting_again = nil, view.tick + 600
            end
        end
        if camps and view.own.position:distance(places[at]) < 0.6 and view.tick % 240 < 200 then return keys.stand() end -- turns about now and then
        if keys.walk(view, places[at], false) then at, keys.path = at % #places + 1, nil end
    end
end

return Patrol
