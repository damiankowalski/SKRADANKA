-- Where the thief comes out when a Passage (Scripts/World/Passage.lua) in another scene brought him here: if the game
-- value "arrival" names this entity, the Player stands at its place, facing its -Z, on the first frame. The value is
-- then cleared, so a scene loaded any other way (a checkpoint, the menu) keeps its own start.

local Arrival = {}

function Arrival:on_update(dt)
    if self.done then return end
    self.done = true
    if game.get("arrival", "") ~= self.entity:get_name() then return end
    game.set("arrival", nil)
    local player = scene.find("Player")
    if not player or not player:valid() then return end
    player:set_position(self.entity:get_position())
    local facing = self.entity:forward()
    local yaw = math.deg(math.atan(-facing.x, -facing.z))
    player:set_rotation(vec3(0, yaw, 0))
    local thief = player:script()
    if thief then thief.yaw = yaw end
end

return Arrival
