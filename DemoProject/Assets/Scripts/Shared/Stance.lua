-- Going down into a crouch and up again, the same in both games: his height from one moment to the next. It starts and ends
-- softly, can be turned back half way from where he is, and everything that depends on how tall he is follows this one height:
-- the camera, the outline others see, the light on him and, in the duel, his body. The height is the whole state.
local Stance = {}

Stance.DOWN, Stance.UP = 0.4, 0.5 -- seconds from upright to crouched, and up again
local ROOM = 0.25                 -- metres: half the width he needs over his head

-- How far down he is, 0 to 1, as the share of the way's time: the inverse of the soft start and end.
local function gone(height, stand, crouch)
    local way = math.max(0, math.min(1, (stand - height) / (stand - crouch)))
    return 0.5 - math.sin(math.asin(1 - 2 * way) / 3)
end

-- His height dt seconds later. low: he means to be crouched.
function Stance.next(height, low, dt, stand, crouch)
    local t = gone(height, stand, crouch) + (low and dt / Stance.DOWN or -dt / Stance.UP)
    if t >= 1 then return crouch elseif t <= 0 then return stand end
    return stand - (stand - crouch) * t * t * (3 - 2 * t)
end

-- How many seconds he has still to go.
function Stance.left(height, low, stand, crouch)
    local t = gone(height, stand, crouch)
    return low and (1 - t) * Stance.DOWN or t * Stance.UP
end

-- Is there room over him to stand up? who: his entity, which is not in the way; feet: where he stands.
function Stance.room(who, feet, height, stand)
    if height >= stand then return true end
    return physics.spherecast(feet + vec3(0, height - ROOM, 0), vec3(0, 1, 0), ROOM, stand - height, who) == nil
end

return Stance
