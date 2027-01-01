-- The over-the-shoulder camera of both games (Scripts/Player.lua, Scripts/Pvp/Duel.lua). It never sees through walls: a sphere
-- wider than the camera's near plane is swept from the head out to the shoulder (a wall on the right pulls the shoulder in),
-- then back along the boom (a wall behind pulls the camera in). Pulling in is instant, easing back out is gradual, so the view
-- does not pump along a rough wall.
local ShoulderCamera = {}
ShoulderCamera.__index = ShoulderCamera

local RADIUS = 0.2     -- the camera's clearance from walls: wider than its near plane
local SHOULDER = 0.5   -- metres: the offset to the right
local ABOVE = 0.15     -- metres over the top of his head
local EASE_OUT = 4.0   -- metres a second

-- camera: the camera's entity (nil: nothing is moved); distance: metres behind the shoulder when nothing is in the way.
function ShoulderCamera.new(camera, distance)
    return setmetatable({ camera = camera, distance = distance, boom = distance }, ShoulderCamera)
end

-- Where the view turns about and the way it looks, which is also where he aims. who: the character's entity, which is never in the
-- way; feet: where he stands; height: his as drawn; yaw and pitch in degrees; lean: metres his head is out to the right.
function ShoulderCamera.aim(who, feet, height, yaw, pitch, lean)
    yaw, pitch = math.rad(yaw), math.rad(pitch)
    local look = vec3(-math.sin(yaw) * math.cos(pitch), math.sin(pitch), -math.cos(yaw) * math.cos(pitch))
    local right = vec3(math.cos(yaw), 0, -math.sin(yaw))
    local head = feet + vec3(0, height + ABOVE, 0) + right * lean
    local side = physics.spherecast(head, right, RADIUS, SHOULDER, who)
    return head + right * (side and side.distance or SHOULDER), look
end

-- The camera there, as `aim` has it; returns the same.
function ShoulderCamera:update(dt, who, feet, height, yaw, pitch, lean)
    if not self.camera then return nil end
    local pivot, look = ShoulderCamera.aim(who, feet, height, yaw, pitch, lean)
    local behind = physics.spherecast(pivot, -look, RADIUS, self.distance, who)
    local wanted = behind and behind.distance or self.distance
    self.boom = wanted < self.boom and wanted or math.min(wanted, self.boom + dt * EASE_OUT)
    self.camera:set_position(pivot - look * self.boom)
    self.camera:look_at(pivot + look * 10)
    return pivot, look
end

return ShoulderCamera
