-- The character lab (Scenes/CharacterLab.pscene, docs/CharacterLab.md): every character side by side, to judge
-- their looks and clips in the game's light, and the thief himself (walk, sneak with C, run with Shift, sprint with Alt + Shift, jump).
--
--   The panel   Tab (on the right): the mouse is free and the thief stands still.
--               Clips: any clip on every figure (looping or once), at a chosen speed.
--               Light: the lamps over the figures, the moon only (night, as a guard sees them), or bright.
--               Turn: the figures face you, show a side or their back, or spin.
--               Hands: stand-in props hung on the figures' bones (BoneAttachment): a club in the right hand, a lantern
--               with its light in the left, a scabbard at the hip, a cap on the head. They follow every clip.
--
-- Adding to it: a new character is a line in CHARACTER_LAB_FIGURES (Tools/BuildDemoProject.py); new clips appear
-- by themselves (Scripts/AI/Clips.lua, written by Tools/ImportCharacters.py).

local LabUI = require("Scripts/Lab/LabUI")
local Clips = require("Scripts/AI/Clips")

local TABS = { { "clips", "Clips" }, { "light", "Light" }, { "turn", "Turn" }, { "hands", "Hands" } }
local LIGHTS = { { "lamps", "lamps" }, { "moon", "moon only" }, { "bright", "bright" } }
local TURNS = { { "front", "facing you", 180 }, { "side", "side", 90 }, { "back", "back", 0 }, { "spin", "spin", nil } }
local SPEEDS = { 0.25, 0.5, 1.0, 1.5, 2.0 }
-- Stand-in props until the real ones (the characters, part 2): bone, mesh, size, offset from the bone, rotation (deg),
-- colour, and a light. A bone's axes come from the skeleton (Unreal's names: hand_r, hand_l, pelvis, Head).
local STAND_INS = {
    { name = "Club", bone = "hand_r", mesh = "builtin:cylinder", scale = vec3(0.05, 0.5, 0.05), offset = vec3(0, 0.08, -0.02),
      rotation = vec3(0, 0, 90), color = { 0.35, 0.22, 0.12 } },
    { name = "Lantern", bone = "hand_l", mesh = "builtin:cube", scale = vec3(0.14, 0.2, 0.14), offset = vec3(0, 0.08, 0),
      rotation = vec3(0, 0, 0), color = { 0.9, 0.75, 0.4 }, light = true },
    { name = "Scabbard", bone = "pelvis", mesh = "builtin:cylinder", scale = vec3(0.05, 0.8, 0.05), offset = vec3(0.2, 0, 0.05),
      rotation = vec3(0, 0, 160), color = { 0.15, 0.12, 0.1 } },
    { name = "Cap", bone = "Head", mesh = "builtin:sphere", scale = vec3(0.24, 0.1, 0.26), offset = vec3(0, 0.17, 0.01),
      rotation = vec3(0, 0, 0), color = { 0.5, 0.15, 0.1 } },
}
local PANEL_W = 600
local SPIN = 30 -- degrees per second

local CharacterLab = {
    Properties = {
        figure_names = "Fig_Thief:thief",  -- entity:label, comma-separated (BuildDemoProject.py writes it)
    }
}

function CharacterLab:on_create()
    self.figures = {}
    for entry in string.gmatch(self.figure_names, "[^,]+") do
        local name, label = entry:match("([^:]+):?(.*)")
        local entity = scene.find(name)
        if entity then
            local model = nil
            for _, child in ipairs(entity:children()) do
                if child:get_name() == "Model" then model = child end
            end
            local lamp = scene.find(name .. "_Lamp")
            table.insert(self.figures, { entity = entity, model = model, label = label ~= "" and label or name, lamp = lamp })
        end
    end
    self.clip_names = {}
    for name in pairs(Clips) do table.insert(self.clip_names, name) end
    table.sort(self.clip_names)
    self.environment = scene.find("Environment")
    self.ambient = self.environment and self.environment:get("Environment").AmbientColor or vec3(0.03, 0.03, 0.04)
    self.clip = "Idle"
    self.loop = true
    self.speed = 1.0
    self.light = "lamps"
    self.turn = "front"
    self.yaw = 180
    self.played = {}    -- clips the panel played, in order (the tests read it)
    self.panel = LabUI.new()
    self.open = false
    self.tab = "clips"
    self.scroll = 0
    self.props = {}      -- stand-ins hung on the figures (Hands)
    game.set("ui_open", false)
end

-- ---------------------------------------------------------------- actions (the panel's and the tests')

function CharacterLab:toggle_panel()
    self.open = not self.open
    game.set("ui_open", self.open)
    input.set_cursor_locked(not self.open)
end

function CharacterLab:play(clip)
    self.clip = clip
    for _, figure in ipairs(self.figures) do
        if figure.model then
            anim.play(figure.model, clip, 0.2, self.loop)
            anim.set_speed(figure.model, self.speed)
        end
    end
    table.insert(self.played, clip)
end

function CharacterLab:set_speed(speed)
    self.speed = speed
    for _, figure in ipairs(self.figures) do
        if figure.model then anim.set_speed(figure.model, speed) end
    end
end

function CharacterLab:set_light(light)
    self.light = light
    for _, figure in ipairs(self.figures) do
        if figure.lamp then figure.lamp:set("PointLight", { Enabled = light ~= "moon" }) end
    end
    if self.environment then
        local ambient = light == "bright" and vec3(1.0, 1.0, 1.0) or self.ambient
        self.environment:set("Environment", { AmbientColor = ambient })
    end
end

function CharacterLab:set_turn(turn)
    self.turn = turn
    for _, t in ipairs(TURNS) do
        if t[1] == turn and t[3] then self.yaw = t[3] end
    end
    self:face()
end

function CharacterLab:face()
    for _, figure in ipairs(self.figures) do figure.entity:set_rotation(vec3(0, self.yaw, 0)) end
end

-- Hangs the stand-in props on every figure's bones, or takes them off.
function CharacterLab:set_props(on)
    for _, prop in ipairs(self.props) do prop.entity:destroy() end
    self.props = {}
    if not on then return end
    for _, figure in ipairs(self.figures) do
        if figure.model then
            for _, item in ipairs(STAND_INS) do
                local entity = scene.create(figure.entity:get_name() .. "_" .. item.name)
                entity:add("Mesh", { Mesh = item.mesh })
                entity:add("Material", { BaseColor = { item.color[1], item.color[2], item.color[3], 1 }, Roughness = 0.7,
                    EmissiveColor = item.light and { 1.0, 0.8, 0.45 } or { 1, 1, 1 }, EmissiveIntensity = item.light and 2.0 or 0.0 })
                anim.attach(entity, figure.model, item.bone, item.offset, item.rotation)
                entity:set_scale(item.scale)
                if item.light then
                    local light = scene.create(entity:get_name() .. "_Light")
                    light:add("PointLight", { Color = { 1.0, 0.8, 0.5 }, Intensity = 2.5, Range = 4.0 })
                    anim.attach(light, figure.model, item.bone, item.offset - vec3(0, 0.15, 0))
                    table.insert(self.props, { entity = light, model = figure.model, bone = item.bone })
                end
                table.insert(self.props, { entity = entity, model = figure.model, bone = item.bone, name = item.name })
            end
        end
    end
end

-- ---------------------------------------------------------------- the panel

function CharacterLab:draw_clips(panel)
    panel:label(string.format("Speed: %.2f", self.speed))
    for _, speed in ipairs(SPEEDS) do
        if panel:button(string.format("x%.2f", speed), self.speed == speed) then self:set_speed(speed) end
    end
    panel:label("Played")
    if panel:button(self.loop and "looping" or "once", self.loop) then self.loop = not self.loop end
    panel:label("Clips (Scripts/AI/Clips.lua: moving ones play in place)")
    for _, name in ipairs(self.clip_names) do
        if panel:button(name, self.clip == name) then self:play(name) end
    end
end

function CharacterLab:draw_light(panel)
    panel:label("Light over the figures")
    for _, light in ipairs(LIGHTS) do
        if panel:button(light[2], self.light == light[1]) then self:set_light(light[1]) end
    end
end

function CharacterLab:draw_turn(panel)
    panel:label("The figures")
    for _, turn in ipairs(TURNS) do
        if panel:button(turn[2], self.turn == turn[1]) then self:set_turn(turn[1]) end
    end
end

function CharacterLab:draw_hands(panel)
    panel:label("Stand-in props on the bones (the real ones come next)")
    if panel:button("nothing", #self.props == 0) then self:set_props(false) end
    if panel:button("stand-ins", #self.props > 0) then self:set_props(true) end
    panel:label("Club: hand_r   Lantern: hand_l   Scabbard: pelvis   Cap: Head")
end

function CharacterLab:draw_panel()
    local panel = self.panel
    local left, top, height = ui.width() - PANEL_W - 10, 70, ui.height() - 90
    panel:rect(left, top, PANEL_W, height)
    panel:clip(-math.huge, math.huge)
    panel:row(left + 10, top + 10, PANEL_W - 20)
    for _, tab in ipairs(TABS) do
        if panel:button(tab[2], self.tab == tab[1]) then
            self.tab = tab[1]
            self.scroll = 0
        end
    end
    local list_top = top + 50
    panel:clip(list_top, top + height - 10)
    local wheel = input.scroll()
    if wheel ~= 0 and panel:inside(left, top, PANEL_W, height) then self.scroll = math.max(0, self.scroll - wheel * 40) end
    panel:row(left + 10, list_top - self.scroll, PANEL_W - 30)
    self["draw_" .. self.tab](self, panel)
    local overflow = panel:bottom_y() + self.scroll - (top + height - 10)
    self.scroll = math.min(self.scroll, math.max(0, overflow))
end

-- ---------------------------------------------------------------- the frame

function CharacterLab:on_update(dt)
    if input.key_pressed("Tab") then self:toggle_panel() end
    if self.turn == "spin" then
        self.yaw = (self.yaw + SPIN * dt) % 360
        self:face()
    end
    for _, figure in ipairs(self.figures) do
        ui.world_text(figure.entity:get_position() + vec3(-0.4, 2.2, 0), figure.label, 0.15, { 0.9, 0.88, 0.8, 1 })
    end
    local color = { 0.82, 0.82, 0.8, 0.92 }
    ui.text(20, 14, "Character Lab   Tab: the panel (clips, light, turn, hands)   C: sneak   Shift: run   Alt + Shift: sprint   Space: jump", 1.8, color)
    ui.text(20, 40, string.format("clip: %s (%s)    speed: x%.2f    light: %s", self.clip, self.loop and "looping" or "once",
        self.speed, self.light), 1.6, color)
    if self.open then
        self.panel:frame()
        self:draw_panel()
    end
end

function CharacterLab:on_destroy()
    game.set("ui_open", false)
end

return CharacterLab
