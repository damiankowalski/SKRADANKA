-- What each of the two may buy before a round (docs/Multiplayer.md, "The shop"): Rules.coins to spend, nothing kept for the next
-- round, and neither is told what the other one bought. Everything else he has is free and always his: the guard's sword, keys, flint and
-- lamp, the thief's blackjack, pick and crossbow.
--
-- A basket is a list of whole numbers, one for each thing of ITEMS[role]. The server takes only one that is valid.
local Rules = require("Scripts/Pvp/Rules")

local Shop = { MOST_ITEMS = 4 }

-- hand: its name in his hands (Hands.lua); most: no more of it than this.
Shop.ITEMS = {
    thief = {
        { hand = "bolts", name = "Water bolt", cost = 10, most = 10, text = "for the crossbow: puts out a flame from afar" },
        { hand = "bombs", name = "Water bomb", cost = 20, most = 5, text = "[T] thrown: puts out every flame where it bursts" },
        { hand = "bandages", name = "Bandage", cost = 20, most = 2, text = "[B] held: heals one wound and stops the blood" },
        { hand = "flashes", name = "Flash grenade", cost = 30, most = 3, text = "[G] thrown: blinds whoever looks at it, you too" },
    },
    guard = {
        { hand = "bells", name = "Bell", cost = 15, most = 6, text = "[B] held at a shut door: rings when anybody opens it" },
        { hand = "braces", name = "Stronger lock", cost = 25, most = 4, text = "[T] held at a shut door: takes twice as long to pick" },
        { hand = "helmet", name = "Helmet", cost = 40, most = 1, text = "turns one blow from behind" },
    },
}

-- Ready baskets, a key each. The first is what he gets who has chosen nothing when the time is up.
Shop.SETS = {
    thief = { { name = "In the dark", basket = { 4, 2, 1, 0 } }, { name = "Bold", basket = { 2, 0, 1, 2 } } },
    guard = { { name = "Watchful", basket = { 5, 1, 0 } }, { name = "Hard to fell", basket = { 2, 1, 1 } } },
}

function Shop.cost(role, basket)
    local sum = 0
    for i, item in ipairs(Shop.ITEMS[role]) do sum = sum + item.cost * (basket[i] or 0) end
    return sum
end

function Shop.valid(role, basket)
    local items = Shop.ITEMS[role]
    for i = 1, Shop.MOST_ITEMS do
        local count = basket[i] or 0
        if count ~= 0 and (not items[i] or count < 0 or count > items[i].most) then return false end
    end
    return Shop.cost(role, basket) <= Rules.coins
end

-- A basket with one more of a thing; nil: he cannot have it.
function Shop.add(role, basket, i)
    local more = { table.unpack(basket) }
    if not Shop.ITEMS[role][i] then return nil end
    more[i] = (more[i] or 0) + 1
    return Shop.valid(role, more) and more or nil
end

-- What a basket puts in his hands: { name of Hands.lua = how many }.
function Shop.kit(role, basket)
    local kit = {}
    for i, item in ipairs(Shop.ITEMS[role]) do kit[item.hand] = basket[i] or 0 end
    return kit
end

return Shop
