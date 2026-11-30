-- A small clickable panel for labs and tools (the audio lab's first): buttons laid out in rows that wrap, hit-tested
-- against the mouse in the HUD's logical pixels (ui.mouse). Immediate mode: call frame() once per update, then draw;
-- a button returns true on the frame it is clicked. Every button marks itself (ui.mark) under its label, or the name
-- given, so a test drive can click it by name (PenumbraRuntime --drive, docs/Automation.md).
--
--   local LabUI = require("Scripts/Lab/LabUI")
--   local panel = LabUI.new()
--   panel:frame()
--   panel:rect(20, 20, 400, 600)
--   panel:row(30, 40, 380)
--   if panel:button("Wind_01", playing) then ... end

local LabUI = {}
LabUI.__index = LabUI

LabUI.TEXT = 1.6          -- text scale of buttons and labels
LabUI.CHAR = 9.6          -- logical pixels per character at that scale
LabUI.HEIGHT = 26         -- a button's height
LabUI.GAP = 6

local COLORS = {
    panel = { 0.05, 0.05, 0.06, 0.82 },
    idle = { 0.18, 0.18, 0.2, 0.92 },
    hover = { 0.3, 0.3, 0.34, 0.95 },
    active = { 0.62, 0.46, 0.18, 0.95 },
    text = { 0.92, 0.92, 0.9, 1 },
    dim = { 0.65, 0.65, 0.62, 1 },
}
LabUI.COLORS = COLORS

function LabUI.new()
    return setmetatable({ mx = -1, my = -1, clicked = false, x = 0, y = 0, left = 0, right = 0, top = -math.huge,
                          bottom = math.huge }, LabUI)
end

-- Reads the mouse for this frame.
function LabUI:frame()
    self.mx, self.my = ui.mouse()
    self.clicked = input.mouse_pressed("Left")
end

function LabUI:inside(x, y, w, h)
    return self.mx >= x and self.mx <= x + w and self.my >= y and self.my <= y + h
end

function LabUI:rect(x, y, w, h, color)
    ui.rect(x, y, w, h, color or COLORS.panel)
end

-- Only rows between top and bottom are drawn (a scrolled list).
function LabUI:clip(top, bottom)
    self.top, self.bottom = top, bottom
end

-- Starts a row of buttons at (x, y) that wraps at x + width.
function LabUI:row(x, y, width)
    self.left, self.right, self.x, self.y = x, x + width, x, y
end

-- Moves to the next line.
function LabUI:newline(extra)
    self.x = self.left
    self.y = self.y + LabUI.HEIGHT + LabUI.GAP + (extra or 0)
end

local function visible(self, y, h)
    return y >= self.top and y + h <= self.bottom
end

-- A line of text in the flow (a group's name).
function LabUI:label(text, color)
    if self.x > self.left then self:newline() end
    if visible(self, self.y, LabUI.HEIGHT) then
        ui.text(self.x, self.y + 6, text, LabUI.TEXT, color or COLORS.dim)
    end
    self:newline(-8)
end

-- A button sized to its label; true when clicked this frame. `mark`: the name a test drive clicks (default the label).
function LabUI:button(text, active, width, mark)
    width = width or (#text * LabUI.CHAR + 16)
    if self.x > self.left and self.x + width > self.right then self:newline() end
    local x, y = self.x, self.y
    self.x = self.x + width + LabUI.GAP
    if not visible(self, y, LabUI.HEIGHT) then return false end
    ui.mark(mark or text, x, y, width, LabUI.HEIGHT)
    local hover = self:inside(x, y, width, LabUI.HEIGHT)
    ui.rect(x, y, width, LabUI.HEIGHT, active and COLORS.active or hover and COLORS.hover or COLORS.idle)
    ui.text(x + 8, y + 6, text, LabUI.TEXT, COLORS.text)
    return hover and self.clicked
end

-- The flow's current height below its first row's top (to size a scrolled list).
function LabUI:bottom_y()
    return self.y + LabUI.HEIGHT
end

return LabUI
