-- Leaning round a corner (Q and E held), the same in both games: how far his head gets out to the side, square to where he
-- looks. A wall at the side stops it at once; easing out and back is gradual. When he may lean is for each game to say.
local Lean = {}

local MOST = 0.45      -- metres the head leans out standing (less crouched)
local RADIUS = 0.15    -- the head's clearance from walls
local SPEED = 10       -- how fast it eases (per second)
local NOTHING = 0.005  -- metres: less is upright
Lean.EYE = 0.15        -- metres from the top of his head down to his eyes

-- The way to the right of somebody who looks along a yaw (degrees).
function Lean.right(yaw)
    yaw = math.rad(yaw)
    return vec3(math.cos(yaw), 0, -math.sin(yaw))
end

-- His lean dt later, in metres to the right (negative: left). want: 1 right, -1 left, 0 upright; who: his entity, which is not in
-- the way; feet: where he stands; height: his now; stand_height: his upright; yaw: where he looks, in degrees.
function Lean.update(lean, dt, want, who, feet, height, stand_height, yaw)
    local target = want * MOST * height / stand_height
    if target ~= 0 then
        local side = Lean.right(yaw) * (target > 0 and 1 or -1)
        local hit = physics.spherecast(feet + vec3(0, height - Lean.EYE, 0), side, RADIUS, math.abs(target), who)
        if hit then target = (target > 0 and 1 or -1) * hit.distance end
    end
    if math.abs(target) < math.abs(lean) and target * lean >= 0 and want ~= 0 then
        lean = target -- a wall: in at once
    else
        lean = lean + (target - lean) * math.min(dt * SPEED, 1)
    end
    return math.abs(lean) < NOTHING and 0 or lean
end

-- How far his model tilts from the feet so that the head ends up there, in degrees.
function Lean.tilt(lean, height)
    return math.deg(math.asin(math.max(-0.5, math.min(0.5, lean / math.max(height, 0.5)))))
end

return Lean
