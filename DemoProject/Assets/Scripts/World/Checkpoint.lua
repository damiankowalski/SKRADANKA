-- A place where the mission takes a checkpoint (Scripts/Mission/Checkpoint.lua): a box as large as the entity's scale,
-- standing on its position, or, with `item`, the moment the thief has that item. Each counts once.

local Checkpoint = require("Scripts/Mission/Checkpoint")
local Mission = require("Scripts/Mission/Mission")

local Place = {
    Properties = {
        label = "checkpoint", -- "from the last checkpoint: <label>"
        item = "",            -- taken with this Mission item instead of at a place
    }
}

function Place:on_create()
    self.player = scene.find("Player")
end

function Place:holds(point)
    local at, size = self.entity:get_position(), self.entity:get_scale()
    local offset = point - at
    return math.abs(offset.x) <= size.x / 2 and math.abs(offset.z) <= size.z / 2 and offset.y >= -0.5 and offset.y <= size.y
end

function Place:on_update(dt)
    if self.done or not Mission.active() or not self.player or not self.player:valid() then return end
    local here
    if self.item ~= "" then here = Mission.has(self.item) else here = self:holds(self.player:get_position()) end
    if here then
        self.done = true
        Checkpoint.reach(self.entity:get_name(), self.label)
    end
end

return Place
