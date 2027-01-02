-- The sound of a place: a loop on this entity's AudioSource, as loud as the place the player stands in says, blended
-- when he goes from one to another. Guards hear none of it.

local Ambience = {
    Properties = {
        volume = 0.3, -- anywhere no place below says otherwise
        places = "",  -- "x,y,z,hx,hy,hz=volume; ...": boxes (middle and half size, metres); the first he is in counts
        fade = 1.5,   -- seconds from one place's volume to another's
    }
}

function Ambience:on_create()
    self.boxes = {}
    for place in string.gmatch(self.places, "[^;]+") do
        local n = {}
        for value in string.gmatch(place, "[%-%d%.]+") do table.insert(n, tonumber(value)) end
        if #n == 7 then
            table.insert(self.boxes, { middle = vec3(n[1], n[2], n[3]), half = vec3(n[4], n[5], n[6]), volume = n[7] })
        else
            log.warn("Ambience: cannot read the place '" .. place .. "' on " .. self.entity:get_name())
        end
    end
    self.player = scene.find("Player")
end

function Ambience:level_at(point)
    for _, box in ipairs(self.boxes) do
        local off = point - box.middle
        if math.abs(off.x) <= box.half.x and math.abs(off.y) <= box.half.y and math.abs(off.z) <= box.half.z then
            return box.volume
        end
    end
    return self.volume
end

function Ambience:on_update(dt)
    if self.silent then return end
    local level = self.player and self:level_at(self.player:get_position()) or self.volume
    if level ~= self.level then
        self.silent = not audio.fade(self.entity, level, self.fade) -- no such clip: said once in the log
        self.level = level
    end
end

return Ambience
