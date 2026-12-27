-- Something to read: a note pinned to a door, a letter on a desk, a book. F (the thief's use) holds it up to the eyes: the
-- sheet fills the screen with its text (Scripts/World/Paper.lua) and the thief stands still (game value "ui_open",
-- Player.lua), but the world goes on: a guard may walk in while he reads. F or Esc puts it down.
--
-- A longer text has pages ("||" ends one), turned with A and D or the arrows; `spread` shows an open book, two pages at a
-- time. What names an `item` is a thing to steal as well (the mayor's ledger): F takes it along, Esc leaves it there.
--
-- Its text is the game's own (Properties.text, "|" between paragraphs), drawn over a picture of blank paper, so it
-- is crisp and can be changed without a new picture.

local Mission = require("Scripts/Mission/Mission")
local Paper = require("Scripts/World/Paper")

local Readable = {
    Properties = {
        title = "the note",                                -- the prompt: "[F] read the note"
        paper = "Textures/Pictures/note_paper.png",        -- the blank sheet (an ArtStudio final)
        text = "",                                         -- what is written, "|" between paragraphs, "||" between pages
        signature = "",                                    -- at the bottom right of the last page
        scale = 2.2,                                       -- the writing's text scale
        spread = false,                                    -- an open book: two pages side by side
        item = "",                                         -- id for objectives: F takes it from the reader's hands
        known = "",                                        -- mission item given once the last page was before his eyes
    }
}

function Readable:on_create()
    self.is_readable = true
    self.use_prompt = "read " .. self.title
    self.open = false
    self.times_read = 0
    self.pages = Paper.pages(self.text)
    self.page = 1
    if self.item ~= "" then self.taken = false end -- as Scripts/Loot.lua: what is not taken yet
end

function Readable:on_use(user)
    if self.open or self.taken then return end
    self.open = true
    self.armed = false -- the F that opened it must be let go before F puts it down
    self.reader = user
    self.page = 1
    self.times_read = self.times_read + 1
    game.set("ui_open", true)
    game.set("reading", true) -- the mission's HUD steps aside (MissionControl.lua)
end

-- Puts it down. The thief gets his hands back once F and Esc are let go, or the F that put the note down would pick it
-- up again (Player.lua uses what is in front while "ui_open" is not set).
function Readable:close()
    if not self.open then return end
    self.open = false
    self.releasing = true
    game.set("reading", false)
end

-- Taken along: counts for the mission and is gone. Returns false when there is nothing to take, or it already is.
function Readable:take()
    if self.item == "" or self.taken then return false end
    self.taken = true
    Mission.take(0, self.item, "taken")
    audio.play_at("Audio/Footstep_Soft.wav", self.entity:get_position(), 0.5)
    scene.destroy(self.entity)
    return true
end

-- The reader's keys: the keyboard, or the playtester's (Scripts/Playtest/Bot.lua).
function Readable:controls()
    local thief = self.reader and self.reader:valid() and self.reader:has("Script") and self.reader:script() or nil
    return thief and thief.controls or input
end

function Readable:keys_down()
    local controls = self:controls()
    return controls.key("F") or controls.key("Escape")
end

function Readable:step() return self.spread and 2 or 1 end

function Readable:last_page() return self.page + self:step() > #self.pages end

-- Turns to the next opening (1) or back (-1). Returns whether there was one.
function Readable:turn(direction)
    local page = self.page + direction * self:step()
    if page < 1 or page > #self.pages then return false end
    self.page = page
    audio.play_at("Audio/Footstep_Soft.wav", self.entity:get_position(), 0.15)
    return true
end

-- The sheet's place on the screen: as tall as fits under a small margin, centred.
function Readable:sheet()
    local aspect = self.spread and Paper.SPREAD or Paper.ASPECT
    local h = math.min(820, ui.height() - 80, (ui.width() - 80) / aspect)
    local w = h * aspect
    return (ui.width() - w) / 2, (ui.height() - h) / 2, w, h
end

function Readable:hint()
    local parts = {}
    if #self.pages > self:step() then parts[1] = "[A] [D] turn the page" end
    if self.item ~= "" then
        parts[#parts + 1] = "[F] take it"
        parts[#parts + 1] = "[Esc] leave it"
    else
        parts[#parts + 1] = "[F] / [Esc] put it down"
    end
    return table.concat(parts, "     ")
end

function Readable:draw()
    ui.rect(0, 0, ui.width(), ui.height(), { 0, 0, 0, 0.55 }) -- the world dimmed behind the sheet
    local x, y, w, h = self:sheet()
    local scale = self.scale * h / 820 -- a smaller window shows the same lines
    if self.spread then
        self.fits = Paper.draw_spread(self.paper, self.pages[self.page], self.pages[self.page + 1], x, y, w, h, scale)
    else
        self.fits = Paper.draw(self.paper, self.pages[self.page], self:last_page() and self.signature or "", x, y, w, h, scale)
    end
    ui.text(x, y + h + 10, self:hint(), 1.6, { 0.85, 0.85, 0.82, 1 })
end

function Readable:on_update(dt)
    if not self.open then
        if self.releasing and not self:keys_down() then
            self.releasing = false
            self.reader = nil
            game.set("ui_open", false)
            if self.taking then self:take() end
        end
        return
    end
    local controls = self:controls()
    if not self.armed then
        self.armed = not self:keys_down()
    elseif controls.key_pressed("F") or controls.key_pressed("Escape") then
        self.taking = self.item ~= "" and controls.key_pressed("F")
        self:close()
        return
    elseif controls.key_pressed("D") or controls.key_pressed("Right") then
        self:turn(1)
    elseif controls.key_pressed("A") or controls.key_pressed("Left") then
        self:turn(-1)
    end
    if self.known ~= "" and self:last_page() then Mission.take(0, self.known) end
    self:draw()
end

function Readable:on_destroy()
    if self.open or self.releasing then
        game.set("ui_open", false)
        game.set("reading", false)
    end
end

return Readable
