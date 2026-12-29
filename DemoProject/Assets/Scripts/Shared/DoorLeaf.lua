-- A hinged door's leaf, the same in both games: where the doorway is, which way it swings and how fast. The entity stands at
-- the hinge, the closed leaf runs along its +X. Who may open it, what is heard of it and when it shuts is for each game to say
-- (Scripts/World/Door.lua, Scripts/Pvp/Doors.lua).
local DoorLeaf = {}
DoorLeaf.__index = DoorLeaf

DoorLeaf.WIDTH, DoorLeaf.OPEN_ANGLE, DoorLeaf.SWING_SPEED = 1.2, 95.0, 160.0 -- metres, degrees, degrees a second

function DoorLeaf.new(entity, width, open_angle, swing_speed)
    -- The yaw from where the closed panel runs (its local +X). The Euler angles may read back as
    -- (180, 0, 180) for a leaf turned half round, whose y alone would be 0.
    local right = entity:right()
    return setmetatable({ entity = entity, width = width, open_angle = open_angle, swing_speed = swing_speed,
        base_yaw = math.deg(math.atan(-right.z, right.x)),
        angle = 0,   -- current swing, degrees (0 = closed)
        target = 0 }, DoorLeaf)
end

-- The closed panel runs along this direction from the hinge.
function DoorLeaf:along()
    local yaw = math.rad(self.base_yaw)
    return vec3(math.cos(yaw), 0, -math.sin(yaw))
end

-- The closed door's facing (its -Z): a positive swing moves the panel to this side.
function DoorLeaf:facing()
    local yaw = math.rad(self.base_yaw)
    return vec3(-math.sin(yaw), 0, -math.cos(yaw))
end

-- The middle of the doorway (closed panel), on the floor.
function DoorLeaf:center() return self.entity:get_position() + self:along() * (self.width * 0.5) end

-- The swing, 1 or -1, that takes the leaf away from somebody at a position (nil: towards the facing side).
function DoorLeaf:away_from(position)
    if not position then return 1 end
    return (position - self:center()):dot(self:facing()) > 0 and -1 or 1
end

-- Swings on towards the target for dt; true when it has got there now.
function DoorLeaf:swing(dt)
    if self.angle == self.target then return false end
    local step = self.swing_speed * dt
    local delta = self.target - self.angle
    if math.abs(delta) <= step then
        self.angle = self.target
        return true
    end
    self.angle = self.angle + (delta > 0 and step or -step)
    return false
end

-- Turns the entity to where the leaf is, or to a given swing.
function DoorLeaf:show(angle) self.entity:set_rotation(vec3(0, self.base_yaw + (angle or self.angle), 0)) end

return DoorLeaf
