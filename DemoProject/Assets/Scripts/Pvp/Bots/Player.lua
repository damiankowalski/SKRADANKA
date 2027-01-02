-- A bot for a whole match: plays whichever role he has in this round (Patrol.lua, Burglar.lua). Values of the match can set him to
-- a tactic that would spoil the game were it too good: bot_guard=camp, a guard who stays by one target, or =lock, who locks every door he passes; bot_thief=snuff, a thief who
-- first puts out every flame he can get at, or =ambush, who turns on the guard he has blinded and strikes him from behind.
local Burglar = require("Scripts/Pvp/Bots/Burglar")
local Keys = require("Scripts/Pvp/Bots/Keys")
local Patrol = require("Scripts/Pvp/Bots/Patrol")

local Player = {}

function Player.new(seed)
    local keys = Keys.new(seed)
    local minds = { guard = Patrol.new(keys, game.get("bot_guard", "") == "camp"), thief = Burglar.new(keys, game.get("bot_thief", "") == "snuff", game.get("bot_thief", "") == "ambush") }
    if game.get("bot_guard", "") == "lock" then keys.locks = "all" end
    function keys.think(view) minds[view.role](view) end
    return keys
end

return Player
