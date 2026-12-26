-- A player for tests of the other one's window (DemoProject/Drives/DuelGuard.jsonl): comes to a spot in front of where the
-- guard starts and stands there to be caught. It presses keys like every bot (Bots/Keys.lua).
local Keys = require("Scripts/Pvp/Bots/Keys")

local Decoy = {}

local AHEAD = 3.0 -- metres in front of the guard's start

function Decoy.new(seed)
    local keys = Keys.new(seed)
    local start = scene.find("SpawnGuard")
    local spot = start:get_position() + Keys.flat(start:forward()) * AHEAD
    function keys.think(view)
        if view.phase ~= "playing" or view.frozen or Keys.flat(spot - view.own.position):length() < 0.2 then
            keys.path = nil
            return keys.stand()
        end
        -- Straight for the last steps: a path's end counts as reached a little early.
        local near = Keys.flat(spot - view.own.position):length() < 1
        local corner = near and spot or keys.corner(view, spot, 60)
        keys.look(view, Keys.yaw_to(view.own.position, corner))
        keys.go(view, corner, not near)
    end
    return keys
end

return Decoy
