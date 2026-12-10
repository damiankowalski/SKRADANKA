-- Something to read: a note pinned to a door, a letter on a desk, a page of a book. F (the thief's use) holds it up to
-- the eyes: the sheet fills the screen with its text (Scripts/World/Paper.lua) and the thief stands still (game value
-- "ui_open", Player.lua), but the world goes on: a guard may walk in while he reads. F or Esc puts it down.
--
-- Its text is the game's own (Properties.text, "|" between paragraphs), drawn over a picture of blank paper, so it
-- is crisp and can be changed without a new picture.

local Paper = require("Scripts/World/Paper")

local Readable = {
    Properties = {
        title = "note",                                    -- the prompt: "[F] read the note"
        paper = "Textures/Pictures/note_paper.png",        -- the blank sheet (an ArtStudio final)
        text = "",                                         -- what is written, "|" between paragraphs
        signature = "",                                    -- at the bottom right
        scale = 2.2,                                       -- the writing's text scale
    }
}

function Readable:on_create()
    self.is_readable = true
    self.use_prompt = "read the " .. self.title
    self.open = false
    self.times_read = 0
end

function Readable:on_use(user)
    if self.open then return end
    self.open = true
    self.armed = false -- the F that opened it must be let go before F puts it down
    self.reader = user
    self.times_read = self.times_read + 1
    game.set("ui_open", true)
    game.set("reading", true) -- the mission's HUD steps aside (MissionControl.lua)
end

-- Puts it down. The thief gets his hands back once F and Esc are let go, or the F that put the note down would pick it
-- up again (Player.lua uses what is in front while "ui_open" is not set).
function Readable:close()
    if not self.open then return end
    self.open = false
    self.reader = nil
    self.releasing = true
    game.set("reading", false)
end

local function keys_down()
    return input.key("F") or input.key("Escape")
end

-- The sheet's place on the screen: as tall as fits under a small margin, centred.
function Readable:sheet()
    local h = math.min(820, ui.height() - 80)
    local w = h * Paper.ASPECT
    return (ui.width() - w) / 2, (ui.height() - h) / 2, w, h
end

function Readable:on_update(dt)
    if not self.open then
        if self.releasing and not keys_down() then
            self.releasing = false
            game.set("ui_open", false)
        end
        return
    end
    if not self.armed then
        self.armed = not keys_down()
    elseif input.key_pressed("F") or input.key_pressed("Escape") then
        self:close()
        return
    end
    ui.rect(0, 0, ui.width(), ui.height(), { 0, 0, 0, 0.55 }) -- the world dimmed behind the sheet
    local x, y, w, h = self:sheet()
    self.fits = Paper.draw(self.paper, self.text, self.signature, x, y, w, h, self.scale)
    ui.text(x, y + h + 10, "[F] / [Esc] put it down", 1.6, { 0.85, 0.85, 0.82, 1 })
end

function Readable:on_destroy()
    if self.open or self.releasing then
        game.set("ui_open", false)
        game.set("reading", false)
    end
end

return Readable
