-- One leaf of a gate that is opened for something passing through (the leftovers cart, Scripts/World/Cart.lua): its
-- entity stands at the hinge, the leaf hangs from it. The thief cannot open it himself.

local Gate = {
    Properties = {
        open_angle = 100.0, -- degrees; negative swings the other way
        swing_speed = 40.0, -- degrees per second
    }
}

function Gate:on_create()
    local right = self.entity:right()
    self.base_yaw = math.deg(math.atan(-right.z, right.x))
    self.angle, self.target = 0, 0
end

function Gate:swing(open)
    local target = open and self.open_angle or 0
    if target == self.target then return end
    self.target = target
    audio.play_at("Audio/Generated/Door_01.wav", self.entity:get_position() + vec3(0, 1.5, 0), 0.8)
end

function Gate:is_wide_open() return self.angle ~= 0 and self.angle == self.target end

function Gate:on_update(dt)
    if self.angle == self.target then return end
    local step = self.swing_speed * dt
    local delta = self.target - self.angle
    self.angle = math.abs(delta) <= step and self.target or self.angle + (delta > 0 and step or -step)
    self.entity:set_rotation(vec3(0, self.base_yaw + self.angle, 0))
end

return Gate
