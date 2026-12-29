-- The first mission as the vertical slice plays it (docs/research/VerticalSlice.md): the tavern, the street, the
-- catacombs and the mayor's manor, three scenes joined by doors. Two ways out: in the cart of the feast's
-- leftovers (Scripts/World/Cart.lua; Manuel's note on the kitchen wall tells how), or back into the tunnel. The whole
-- route in grey boxes, the church and the vineyard with it, is Mission1.lua.
return {
    name = "The Mayor's Leftovers",
    scene = "Scenes/Tavern.pscene",
    briefing = {
        "Last night the mayor feasted the city council at his manor beyond the walls. Tonight the house sleeps it off.",
        "Leave the tavern and go up the street to the sexton's door, under the iron cross at its north end: the old",
        "crypt runs on into a tunnel that comes up in the mayor's garden. His ledger lies in the library upstairs.",
        "The client gave no name. His letter bore only a heron in red wax.",
    },
    objectives = {
        { item = "Ledger", text = "Steal the mayor's ledger from his library" },
        { loot = { Normal = 400, Hard = 700, Expert = 1000 } },
        { item = "SignetRing", text = "Take the mayor's signet ring from his bedroom", difficulty = { "Hard", "Expert" } },
        { no_kill = "all", text = "Do not kill anyone", difficulty = { "Expert" } },
        { escape = true, text = "Get away: back into the tunnel, or find a quicker way out" },
    },
    -- After the escape, before the summary (Scripts/MissionControl.lua): the last entry is the thief's own client. He either
    -- read it at the mayor's desk ("LedgerRead": the ledger's last page was before his eyes) or opens the book now.
    ending = {
        picture = "Textures/Pictures/ending_heron.png",
        text = "At first light you open the book, to see what the night was for. The last entry is sealed with a heron, like the "
            .. "letter that hired you. | Councillor Hern did not want the mayor's secrets. He wanted his own. | You keep walking. "
            .. "The price has just gone up.",
        known = "LedgerRead",
        known_text = "At first light you open the book at its last page once more, to be sure. The heron in the wax is the one on the "
            .. "letter that hired you. | Councillor Hern paid you to carry off his own secret, and hoped you could not read. | You "
            .. "keep walking. The price has just gone up.",
    },
}
