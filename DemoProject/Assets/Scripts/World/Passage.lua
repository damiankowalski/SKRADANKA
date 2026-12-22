-- A way into another scene: the tavern's door from the street, the street's from the tavern. F (the thief's use) loads
-- the other scene and sets the game value "arrival" to the name of the place he comes out at there (an Arrival
-- entity, Scripts/World/Arrival.lua). Game values outlive the load (docs/ScriptingAPI.md, `game`). A mission in
-- progress goes with him (Mission.carry): what he took and did, and the place he starts again from when caught.

local Mission = require("Scripts/Mission/Mission")

local Passage = {
    Properties = {
        scene = "",         -- the scene to load, e.g. "Scenes/Street.pscene"
        arrival = "",       -- the Arrival entity's name in it, e.g. "FromTavern"
        prompt = "go out",  -- "[F] go out"
        mission_only = false, -- a way only the mission opens: without one it is a shut door
    }
}

function Passage:on_create()
    self.used = false
end

function Passage:is_open() return not self.mission_only or Mission.active() ~= nil end

-- The mission starts with its own entity, so whether the way is open is asked every frame, not on creation.
function Passage:on_update(dt)
    self.use_prompt = self:is_open() and self.prompt or "shut"
end

function Passage:on_use(user)
    if self.used or self.scene == "" or not self:is_open() then return end
    self.used = true
    Mission.carry(self.scene)
    game.set("arrival", self.arrival)
    scene.load(self.scene)
end

return Passage
