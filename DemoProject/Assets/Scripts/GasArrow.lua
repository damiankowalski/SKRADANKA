-- Gas arrow: bursts into a cloud of sleeping gas wherever it lands (Prefabs/GasCloud.pprefab).
-- The cloud is a continuous "Gas" stim; NPCs whose StimResponse has a Gas -> Knockout rule fall
-- asleep in it (the demo's guards and servants do).

local Noises = require("Scripts/AI/Noises")

local GasArrow = {}

function GasArrow:on_collision(other)
    if self.burst then return end
    self.burst = true
    require("Scripts/Arrow").push(self.entity, other)
    local position = self.entity:get_position()
    scene.instantiate("Prefabs/GasCloud.pprefab", position)
    -- The vial cracks and the gas hisses out (the noise guards hear is the arrow's, as for any bolt).
    Noises.arrow_impact(position, require("Scripts/Arrow").struck_entity(self.entity, other), self.entity, Noises.bursts.Gas)
    self.entity:destroy()
end

return GasArrow
