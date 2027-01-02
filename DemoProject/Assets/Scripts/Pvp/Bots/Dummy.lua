-- The other player for tests of one's window (DemoProject/Drives/Duel*.jsonl): as the guard he stands where he starts and looks
-- ahead; as the thief he comes to a spot three metres in front of where the guard starts and stands there to be struck, and
-- strikes himself when the guard, in reach, turns his back on him.
local Keys = require("Scripts/Pvp/Bots/Keys")
local Rules = require("Scripts/Pvp/Rules")

local Dummy = {}

local THINKS = 90 -- ticks before he sends his order, so that who watches sees him choose
local AHEAD = 3.0 -- metres in front of the guard's start

function Dummy.new(seed)
    local keys = Keys.new(seed)
    local waited = 0
    function keys.think(view)
        waited = view.phase == "choosing" and view.role == "thief" and waited + 1 or 0
        if waited == THINKS then
            for _, key in ipairs({ "1", "2", "Enter" }) do keys.press(key) end
        end
        if view.phase == "shopping" and not view.ready then keys.press("Enter") end -- he buys nothing
        if view.phase ~= "playing" or view.frozen or view.role == "guard" then
            keys.path = nil
            return keys.stand()
        end
        local start = view.world.spawns.guard
        local angle = start.yaw * 2 * math.pi / 65536
        local spot = start.position - vec3(math.sin(angle), 0, math.cos(angle)) * AHEAD
        local left = Keys.flat(spot - view.own.position):length()
        if left < 0.2 or view.private.wounds > 0 then
            keys.stand()
            local rival = view.rival
            if not rival or rival.pose ~= "normal" or Keys.flat(rival.position - view.own.position):length() > Rules.blackjack_reach then return end
            local off = keys.look(view, Keys.yaw_to(view.own.position, rival.position))
            if off < 20 and view.pause <= 0 and Keys.off(rival, view.own.position) > 120 then keys.clicked = true end
            return
        end
        -- Straight for the last steps: a path's end counts as reached a little early.
        local corner = left < 1 and spot or keys.corner(view, spot, 60)
        keys.look(view, Keys.yaw_to(view.own.position, corner))
        keys.go(view, corner, left >= 1)
    end
    return keys
end

return Dummy
