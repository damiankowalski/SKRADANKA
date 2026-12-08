-- The picture lab (Tools/BuildDemoProject.py, build_picture_lab): what ui.image does with the game's pictures. Four
-- views, switched by the panel or 1-4: every picture in a grid, a menu over a full-screen picture, an inventory row of
-- icons and a sheet of paper with writing over it. Left/Right (or a click in the gallery) picks the picture the other
-- views use. It shows ArtStudio's final pictures (Textures/Pictures) once there are any, material previews until then.

local LabUI = require("Scripts/Lab/LabUI")

local PictureLab = { Properties = { pictures = "", stand_ins = true, paper = "" } }

local VIEWS = { "Gallery", "Menu", "Inventory", "Note" }
local TEXT = { 0.92, 0.92, 0.9, 1 }
local DIM = { 0.65, 0.65, 0.62, 1 }
local INK = { 0.24, 0.15, 0.08, 0.95 }

local function split(text)
    local list = {}
    for item in string.gmatch(text or "", "[^,]+") do
        list[#list + 1] = item
    end
    return list
end

local NOTE = "To whoever leaves the kitchen last: the cart with the feast's leftovers already stinks up the whole "
    .. "house. Ring the bell by the back door and the guards will take it out past the gate."

-- Words in lines no wider than width at scale (ui.text_width).
local function wrap(text, width, scale)
    local lines, line = {}, ""
    for word in string.gmatch(text, "%S+") do
        local candidate = line == "" and word or line .. " " .. word
        if line ~= "" and ui.text_width(candidate, scale) > width then
            lines[#lines + 1] = line
            line = word
        else
            line = candidate
        end
    end
    if line ~= "" then lines[#lines + 1] = line end
    return lines
end

local function stem(path)
    return path:match("([^/]+)%.png$") or path
end

-- The picture's shape inside (x, y, w, h), centred: whole ("contain"), or filling it with the overflow cut off through
-- the uv rectangle ("cover"). Returns x, y, w, h, uv; nil when the picture cannot be loaded.
local function fit(path, x, y, w, h, cover)
    local pw, ph = ui.image_size(path)
    if not pw then return nil end
    if cover then
        local fx = math.min(1, (w / h) / (pw / ph)) -- the share of the picture's width that shows
        local fy = math.min(1, (pw / ph) / (w / h))
        return x, y, w, h, { (1 - fx) / 2, (1 - fy) / 2, (1 + fx) / 2, (1 + fy) / 2 }
    end
    local scale = math.min(w / pw, h / ph)
    local dw, dh = pw * scale, ph * scale
    return x + (w - dw) / 2, y + (h - dh) / 2, dw, dh, { 0, 0, 1, 1 }
end

local function draw(path, x, y, w, h, cover, color)
    local fx, fy, fw, fh, uv = fit(path, x, y, w, h, cover)
    if not fx then
        ui.rect(x, y, w, h, { 0.4, 0.05, 0.05, 0.9 }) -- missing: a red box, never a silent gap
        return false
    end
    return ui.image(path, fx, fy, fw, fh, color, uv)
end

function PictureLab:on_create()
    self.list = split(self.pictures)
    self.view = 1
    self.current = 1
    self.slot = 1
    self.panel = LabUI.new()
    self.drawn = 0 -- pictures drawn in the last frame (the drive checks it)
end

function PictureLab:picture(offset)
    if #self.list == 0 then return nil end
    return self.list[(self.current - 1 + (offset or 0)) % #self.list + 1]
end

function PictureLab:image(path, x, y, w, h, cover, color)
    if draw(path, x, y, w, h, cover, color) then self.drawn = self.drawn + 1 end
end

function PictureLab:gallery(top)
    local count = #self.list
    if count == 0 then
        ui.text(40, top + 20, "No pictures: Textures/Pictures is empty and no stand-ins were found.", 2, TEXT)
        return
    end
    local columns = math.min(count, 4)
    local rows = math.ceil(count / columns)
    local margin, gap, label = 40, 24, 28
    local cell_w = (ui.width() - 2 * margin - (columns - 1) * gap) / columns
    local cell_h = math.min(cell_w, (ui.height() - top - margin - rows * (gap + label)) / rows)
    for index, path in ipairs(self.list) do
        local column, row = (index - 1) % columns, (index - 1) // columns
        local x, y = margin + column * (cell_w + gap), top + row * (cell_h + gap + label)
        if index == self.current then
            ui.rect(x - 4, y - 4, cell_w + 8, cell_h + 8, LabUI.COLORS.active)
        end
        ui.rect(x, y, cell_w, cell_h, { 0.1, 0.1, 0.11, 1 })
        self:image(path, x, y, cell_w, cell_h, false)
        ui.text(x, y + cell_h + 8, stem(path), 1.6, index == self.current and TEXT or DIM)
        ui.mark("Picture" .. index, x, y, cell_w, cell_h)
        if self.panel.clicked and self.panel:inside(x, y, cell_w, cell_h) then self.current = index end
    end
end

function PictureLab:menu()
    local path = self:picture()
    if path then self:image(path, 0, 0, ui.width(), ui.height(), true) end
    -- A dark band over the picture's left side, the menu on it: rectangles drawn after a picture lie over it.
    ui.rect(0, 0, 520, ui.height(), { 0.02, 0.02, 0.03, 0.72 })
    ui.text(80, 200, "PENUMBRA", 6, TEXT)
    local y = 320
    for _, item in ipairs({ "New game", "Continue", "Options", "Quit" }) do
        ui.text(84, y, item, 2.6, DIM)
        y = y + 52
    end
end

function PictureLab:inventory()
    local slots, size, gap = 8, 96, 12
    local width = slots * size + (slots - 1) * gap
    local x0, y = (ui.width() - width) / 2, ui.height() - size - 60
    ui.rect(x0 - 16, y - 16, width + 32, size + 32, { 0.04, 0.04, 0.05, 0.85 })
    for index = 1, slots do
        local x = x0 + (index - 1) * (size + gap)
        local selected = index == self.slot
        ui.rect(x, y, size, size, selected and LabUI.COLORS.active or { 0.16, 0.16, 0.18, 0.95 })
        local path = self:picture(index - 1)
        if path then self:image(path, x + 8, y + 8, size - 16, size - 16, true) end -- an icon over its slot
        ui.text(x + size - 22, y + size - 22, tostring(index), 1.6, TEXT) -- text lies over pictures
        ui.mark("Slot" .. index, x, y, size, size)
        if self.panel.clicked and self.panel:inside(x, y, size, size) then self.slot = index end
    end
    local path = self:picture(self.slot - 1)
    ui.text(x0, y - 52, path and stem(path) or "-", 2, TEXT)
end

function PictureLab:note()
    local path = self:picture()
    if path then self:image(path, 0, 0, ui.width(), ui.height(), true, { 0.35, 0.35, 0.35, 1 }) end -- tinted darker
    local top = 100 -- below the panel
    local h = math.min(760, ui.height() - top - 40)
    local w = h * 0.77
    local x, y = (ui.width() - w) / 2, top + (ui.height() - top - h) / 2
    self:image(self.paper ~= "" and self.paper or path, x, y, w, h, true, { 1, 0.93, 0.8, 1 })
    -- Manuel's note (docs/research/MissionOne.md, "The way out"), wrapped to the sheet's width.
    local scale, margin = 2.2, w * 0.1
    local lines = wrap(NOTE, w - 2 * margin, scale)
    lines[#lines + 1] = ""
    lines[#lines + 1] = "Manuel"
    self.note_fits = true -- every line inside the sheet's margins (the drive checks it)
    for index, line in ipairs(lines) do
        if ui.text_width(line, scale) > w - 2 * margin then self.note_fits = false end
        local lx = index == #lines and x + w - margin - ui.text_width(line, scale) or x + margin
        ui.text(lx, y + h * 0.14 + (index - 1) * 40, line, scale, INK)
    end
end

function PictureLab:on_update(dt)
    local panel = self.panel
    panel:frame()
    for index = 1, #VIEWS do
        if input.key_pressed(tostring(index)) then self.view = index end
    end
    if #self.list > 0 then
        if input.key_pressed("Right") then self.current = self.current % #self.list + 1 end
        if input.key_pressed("Left") then self.current = (self.current - 2) % #self.list + 1 end
    end

    self.drawn = 0
    ui.rect(0, 0, ui.width(), ui.height(), { 0.06, 0.06, 0.07, 1 })
    local view = VIEWS[self.view]
    if view == "Gallery" then
        self:gallery(124)
    elseif view == "Menu" then
        self:menu()
    elseif view == "Inventory" then
        self:inventory()
    else
        self:note()
    end

    -- The panel last, over every view.
    panel:rect(0, 0, ui.width(), 100, { 0.03, 0.03, 0.04, 0.85 })
    ui.text(20, 12, "Picture Lab   1-4 or the buttons: views   Left/Right: picture", 1.8, TEXT)
    if self.stand_ins then
        ui.text(20, 76, "Stand-ins (material previews) until ArtStudio's final pictures arrive in Textures/Pictures", 1.4, DIM)
    end
    panel:row(20, 38, ui.width() - 40)
    for index, name in ipairs(VIEWS) do
        if panel:button(name, index == self.view) then self.view = index end
    end
end

return PictureLab
