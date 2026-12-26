-- A guard for tests: sprints at the thief by the shortest way and grabs when he has him within reach. A measuring tool, not
-- an opponent: he always knows where the thief is (the snapshot says so), and nothing about the game's balance follows from
-- how he does.
local Keys = require("Scripts/Pvp/Bots/Keys")
local Rules = require("Scripts/Pvp/Rules")

local Chaser = {}

local CLOSE = 3.0        -- metres: looks at the thief himself, not along the path
local GRAB_AT = 1.05     -- metres on his own screen: a bit inside the reach, since the thief is moving

function Chaser.new(seed)
    local keys = Keys.new(seed)
    local reaction = nil -- ticks until the hand follows the eye
    function keys.think(view)
        if view.phase ~= "playing" or not view.rival or view.frozen then
            keys.path = nil
            return keys.stand()
        end
        local position, rival = view.own.position, view.rival.position
        local distance = Keys.flat(rival - position):length()
        local see = distance < CLOSE and not physics.raycast(position + vec3(0, 1, 0), (rival - position):normalized(), distance, scene.find("Guard"))
        local target = see and rival or keys.corner(view, rival, 12)
        local off = keys.look(view, Keys.yaw_to(position, target))
        keys.go(view, target, true)
        if distance <= GRAB_AT and off < Rules.catch_angle / 2 and view.cooldown <= 0 then
            reaction = reaction or math.floor(4 + keys.random() * 8)
            reaction = reaction - 1
            if reaction <= 0 then
                keys.clicked = true
                reaction = nil
            end
        else
            reaction = nil
        end
    end
    return keys
end

return Chaser
