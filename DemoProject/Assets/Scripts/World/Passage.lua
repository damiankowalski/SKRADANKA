-- A way into another scene: the tavern's door from the street, the street's from the tavern. F (the thief's use) loads
-- the other scene and sets the game value "arrival" to the name of the place he comes out at there (an Arrival
-- entity, Scripts/World/Arrival.lua). Game values outlive the load (docs/ScriptingAPI.md, `game`).

local Passage = {
    Properties = {
        scene = "",         -- the scene to load, e.g. "Scenes/Street.pscene"
        arrival = "",       -- the Arrival entity's name in it, e.g. "FromTavern"
        prompt = "go out",  -- "[F] go out"
    }
}

function Passage:on_create()
    self.use_prompt = self.prompt
    self.used = false
end

function Passage:on_use(user)
    if self.used or self.scene == "" then return end
    self.used = true
    game.set("arrival", self.arrival)
    scene.load(self.scene)
end

return Passage
