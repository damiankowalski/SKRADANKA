-- A bot for a whole match: plays whichever role he has in this round (Patrol.lua, Burglar.lua).
local Burglar = require("Scripts/Pvp/Bots/Burglar")
local Keys = require("Scripts/Pvp/Bots/Keys")
local Patrol = require("Scripts/Pvp/Bots/Patrol")

local Player = {}

function Player.new(seed)
    local keys = Keys.new(seed)
    local minds = { guard = Patrol.new(keys), thief = Burglar.new(keys) }
    function keys.think(view) minds[view.role](view) end
    return keys
end

return Player
