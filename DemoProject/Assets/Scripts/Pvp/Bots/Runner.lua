-- A thief for tests: runs to whichever spot around him the guard is furthest from, so he circles pillars instead of ending up
-- in a corner. A measuring tool, not an opponent (Bots/Chaser.lua).
local Keys = require("Scripts/Pvp/Bots/Keys")

local Runner = {}

local DIRECTIONS = 12
local AFRAID = 14          -- metres (walking distance): with the guard further off he stands and saves his breath

function Runner.new(seed)
    local keys = Keys.new(seed)
    local target, think_in = nil, 0
    local daring = 0.3 + keys.random() * 0.7 -- how much noise there is in his choices

    local function choose(position, rival)
        local best, best_score = nil, -math.huge
        for ring = 1, 2 do
            for i = 1, DIRECTIONS do
                local angle = (i + keys.random()) * 2 * math.pi / DIRECTIONS
                local point = nav.closest_point(position + vec3(math.sin(angle), 0, math.cos(angle)) * (ring * 4), 2)
                if point then
                    local mine, his = nav.distance(position, point), nav.distance(rival, point)
                    if mine and his then
                        -- Reaching it well before the guard counts; so does having come away from him.
                        local score = (his - mine) + his * 0.5 + keys.random() * 2 * daring
                        if score > best_score then best, best_score = point, score end
                    end
                end
            end
        end
        return best
    end

    function keys.think(view)
        if view.phase ~= "playing" or not view.rival or view.frozen then
            target, keys.path = nil, nil
            return keys.stand()
        end
        local position, rival = view.own.position, view.rival.position
        think_in = think_in - 1
        if think_in <= 0 then
            think_in = math.floor(12 + keys.random() * 14)
            local distance = nav.distance(rival, position) or 0
            local chosen = distance < AFRAID and choose(position, rival) or nil
            if chosen or distance >= AFRAID then target, keys.path = chosen, nil end
        end
        if not target or Keys.flat(target - position):length() < 0.4 then
            think_in = math.min(think_in, 2)
            return keys.stand()
        end
        local corner = keys.corner(view, target, 60)
        keys.look(view, Keys.yaw_to(position, corner))
        keys.go(view, corner, true)
    end
    return keys
end

return Runner
