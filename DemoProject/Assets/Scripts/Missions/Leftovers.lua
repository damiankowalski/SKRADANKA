-- The first mission as the vertical slice plays it (docs/research/VerticalSlice.md): the tavern, the street, the
-- catacombs and the mayor's manor, three scenes joined by doors. The whole route in grey boxes, the church and the
-- vineyard with it, is Mission1.lua. The way out through the cart of the feast's leftovers comes with its own package.
return {
    name = "The Mayor's Leftovers",
    scene = "Scenes/Tavern.pscene",
    briefing = {
        "Last night the mayor feasted the city council at his manor beyond the walls. Tonight the house sleeps it off.",
        "Leave the tavern and go up the street to the sexton's door, under the iron cross at its north end: the old",
        "crypt runs on into a tunnel that comes up in the mayor's garden. His ledger lies in the library upstairs.",
    },
    objectives = {
        { item = "Ledger", text = "Steal the mayor's ledger from his library" },
        { loot = { Normal = 400, Hard = 700, Expert = 1000 } },
        { item = "SignetRing", text = "Take the mayor's signet ring from his bedroom", difficulty = { "Hard", "Expert" } },
        { no_kill = "all", text = "Do not kill anyone", difficulty = { "Expert" } },
        { escape = true, text = "Get away the way you came: through the garden into the tunnel" },
    },
}
