-- A bot for a whole match: plays whichever role he has in this round (Patrol.lua, Burglar.lua). Values of the match can set him to
-- a tactic that would spoil the game were it too good: bot_guard=camp, a guard who stays by one target, or =lock, who locks every door he passes; bot_thief=snuff, a thief who
-- first puts out every flame he can get at, or =ambush, who turns on the guard he has blinded and strikes him from behind.
local Burglar = require("Scripts/Pvp/Bots/Burglar")
local Keys = require("Scripts/Pvp/Bots/Keys")
local Patrol = require("Scripts/Pvp/Bots/Patrol")
local Shop = require("Scripts/Pvp/Shop")

local Player = {}

function Player.new(seed)
    local keys = Keys.new(seed)
    local minds = { guard = Patrol.new(keys, game.get("bot_guard", "") == "camp"), thief = Burglar.new(keys, game.get("bot_thief", "") == "snuff", game.get("bot_thief", "") == "ambush") }
    if game.get("bot_guard", "") == "lock" then keys.locks = "all" end
    -- In the shop he takes one of the two ready sets, at once: who plays against him does not wait. bot_guard_buys, bot_thief_buys: 1 or 2, always that one.
    local bought = nil
    function keys.think(view)
        if view.phase == "shopping" and bought ~= view.round then
            bought = view.round
            local set = game.get("bot_" .. view.role .. "_buys", 0)
            keys.press(tostring(Shop.MOST_ITEMS + (set ~= 0 and set or 1 + math.floor(keys.random() * 2))))
            keys.press("Enter")
        elseif view.phase ~= "shopping" and bought ~= view.round then
            bought = nil
        end
        minds[view.role](view)
    end
    return keys
end

return Player
