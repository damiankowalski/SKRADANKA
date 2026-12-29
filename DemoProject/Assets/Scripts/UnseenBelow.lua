-- The furniture of a storey nobody underground can see: this entity's children are not drawn while the thief is below
-- `depth` (the engine draws what stands behind walls and ground too). Their collision, and so what guards see and hear,
-- stays as it is. In MayorsManor it holds the first floor's furniture while he is in the catacombs.
local UnseenBelow = { Properties = { depth = -3.5 } }

function UnseenBelow:on_create()
    self.hidden = false
    self.meshes = {}
    for _, child in ipairs(self.entity:children()) do
        if child:has("Mesh") and child:get("Mesh").Visible then table.insert(self.meshes, child) end
    end
end

function UnseenBelow:on_update()
    local player = scene.find("Player")
    if not player then return end
    local hidden = player:get_position().y < self.depth
    if hidden == self.hidden then return end
    self.hidden = hidden
    for _, piece in ipairs(self.meshes) do
        if piece:valid() then piece:set("Mesh", { Visible = not hidden }) end
    end
end

return UnseenBelow
