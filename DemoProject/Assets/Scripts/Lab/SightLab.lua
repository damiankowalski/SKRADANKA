-- The sight lab (Scenes/SightLab.pscene, docs/SightLab.md): which wall hides the thief and which gives him away.
-- One corridor per scenario, side by side; in each a guard at the open end faces in, the thief's mark 9 m in front of
-- him, and the end wall the guard sees him against 2 m behind the mark: plaster (pale), dark wood or stone, unlit,
-- the wall lit, the thief lit, or both; a lit doorway; a bank of lit mist.
--
--   Tab         the panel (on the left): a corridor puts the thief on its mark facing its guard (the guards calm
--               down); "stand" / "crouch" his stance; "hall" back to the hall behind the guards.
--   F2          the readout (on the right): the numbers of the guard of the corridor the thief is in.
--   R           through the guard's eyes: the camera at that guard's eye, on the thief and the wall behind him
--               (again: back to the thief).
--
-- Adding a corridor: a line in SIGHT_BAYS (Tools/BuildDemoProject.py), then python3 Tools/BuildDemoProject.py.

local LabUI = require("Scripts/Lab/LabUI")

local PANEL_W = 420

local STATE_COLORS = {
    Unaware = { 0.4, 0.9, 0.5, 1 },
    Suspicious = { 1.0, 0.9, 0.2, 1 },
    Investigating = { 1.0, 0.72, 0.15, 1 },
    Searching = { 1.0, 0.55, 0.1, 1 },
    Alarmed = { 1.0, 0.2, 0.15, 1 },
}

local SightLab = {
    Properties = {
        bays = "Bay_PlasterDark:plaster, no light", -- entity:label, separated by ";" (BuildDemoProject.py writes it)
        mark_z = -9.0,  -- the thief's mark in every corridor
        guard_z = 0.0,  -- the guards' line: the hall is beyond it
    }
}

function SightLab:on_create()
    self.corridors = {}
    for entry in string.gmatch(self.bays, "[^;]+") do
        local name, label = entry:match("([^:]+):?(.*)")
        local bay = scene.find(name)
        local guard = scene.find(name .. "_Guard")
        if bay and guard then
            table.insert(self.corridors, { name = name, label = label ~= "" and label or name, x = bay:get_position().x,
                                           guard = guard })
        end
    end
    self.player = scene.find("Player")
    self.camera = scene.find("Camera")
    self.hall_at = self.player and self.player:get_position()
    self.panel = LabUI.new()
    self.open = false
    self.readout = true
    self.crouched = false
    self.current = nil     -- the corridor the thief is in (the tests read it)
    self.guard_view = false -- the camera at the current corridor's guard's eye
    game.set("ui_open", false)
end

-- ---------------------------------------------------------------- actions (the panel's and the tests')

-- The thief stands still (Player.lua reads "ui_open") while the panel has the mouse or the camera is the guard's.
function SightLab:hold_thief()
    game.set("ui_open", self.open or self.guard_view)
end

function SightLab:toggle_panel()
    self.open = not self.open
    self:hold_thief()
    input.set_cursor_locked(not self.open)
end

-- Through the guard's eyes, from the corridor the thief is in (none in the hall). The thief's fog of war is off
-- meanwhile: the picture is the guard's, not his.
function SightLab:set_guard_view(on)
    self.guard_view = on and self.current ~= nil
    if self.player and self.player:has("FogOfWar") then self.player:set("FogOfWar", { Enabled = not self.guard_view }) end
    self:hold_thief()
end

-- The camera at the guard's eye (a little in front of his face), looking at the thief's chest.
function SightLab:place_guard_camera()
    local guard = self.current.guard
    local target = self.player:get_position() + vec3(0, self.crouched and 0.6 or 1.0, 0)
    local eye = guard:get_position() + vec3(0, 1.65, 0)
    eye = eye + vec3(target.x - eye.x, 0, target.z - eye.z):normalized() * 0.35
    self.camera:set_position(eye)
    self.camera:look_at(target)
end

function SightLab:find(name)
    for index, corridor in ipairs(self.corridors) do
        if corridor.name == name then return corridor, index end
    end
    return nil
end

-- Calms every guard (a new trial starts from scratch).
function SightLab:calm()
    for _, corridor in ipairs(self.corridors) do ai.calm(corridor.guard) end
end

-- Puts the thief at `position` facing `yaw` degrees (0: -Z, 180: +Z), and holds his view there.
function SightLab:place(position, yaw)
    if not self.player then return end
    self.player:set_position(position)
    local thief = self.player:script()
    if thief then
        thief.yaw = yaw
        thief.pitch = -5
    end
    self:calm()
end

-- The thief on a corridor's mark, facing its guard.
function SightLab:go(name)
    local corridor = self:find(name)
    if not corridor then return false end
    self:place(vec3(corridor.x, 0.05, self.mark_z), 180)
    return true
end

function SightLab:hall()
    if self.hall_at then self:place(self.hall_at, 0) end
end

function SightLab:stance(crouched)
    self.crouched = crouched
    local thief = self.player and self.player:script()
    if thief then thief.want_crouch = crouched end
end

-- The corridor the thief stands in (between its dividers, in front of its guard), or nil in the hall.
function SightLab:corridor_of(position)
    if position.z > self.guard_z then return nil end
    for _, corridor in ipairs(self.corridors) do
        if math.abs(position.x - corridor.x) < 2.0 then return corridor end
    end
    return nil
end

-- ---------------------------------------------------------------- drawing

function SightLab:draw_panel()
    local panel = self.panel
    local left, top = 10, 70
    panel:rect(left, top, PANEL_W, self.panel_height or 600) -- as tall as its contents were last frame
    panel:clip(-math.huge, math.huge)
    panel:row(left + 10, top + 10, PANEL_W - 20)
    panel:label("Stand on a mark, facing its guard")
    for _, corridor in ipairs(self.corridors) do
        if panel:button(corridor.label, self.current == corridor, PANEL_W - 20, corridor.name) then
            self:go(corridor.name)
            self:toggle_panel()
            return
        end
    end
    panel:label("The thief")
    if panel:button("stand", not self.crouched) then self:stance(false) end
    if panel:button("crouch", self.crouched) then self:stance(true) end
    if panel:button("hall") then
        self:hall()
        self:toggle_panel()
    end
    self.panel_height = panel:bottom_y() + 10 - top
end

local READOUT_W = 520

local function line(y, text, color)
    ui.text(ui.width() - READOUT_W, y, text, 1.8, color or { 0.85, 0.85, 0.85, 1 })
    return y + 22
end

function SightLab:draw_readout()
    local corridor = self.current
    if not corridor then
        ui.rect(ui.width() - READOUT_W - 10, 70, READOUT_W, 40, { 0, 0, 0, 0.55 })
        line(80, "In the hall: Tab, then a corridor")
        return
    end
    local guard = corridor.guard
    local v = ai.visibility(guard, self.player)
    local p = guard:get("Perception")
    local t = self.player:get("PerceptionTarget")
    local state = ai.state(guard)
    local left = ui.width() - READOUT_W
    ui.rect(left - 10, 70, READOUT_W, 270, { 0, 0, 0, 0.55 })
    local y = 80
    y = line(y, string.format("%s   (%s)", corridor.label, corridor.name), { 0.95, 0.85, 0.6, 1 })
    y = line(y, string.format("GUARD  %s   suspicion %.2f", state, p.Suspicion), STATE_COLORS[state])
    ui.rect(left, y, 490, 8, { 0.2, 0.2, 0.2, 1 })
    ui.rect(left, y, 490 * p.Suspicion, 8, STATE_COLORS[state])
    y = y + 16
    y = line(y, string.format("stimulus B      %.2f  (>= 1 noticed)", v.stimulus), v.stimulus >= 1 and { 1, 0.5, 0.4, 1 } or nil)
    y = line(y, string.format("contrast C      %.2f   threshold %.2f", v.contrast, v.threshold))
    y = line(y, string.format("thief  Lp       %.4f", v.target_luminance))
    y = line(y, string.format("wall   Lb       %.4f", v.background_luminance))
    y = line(y, string.format("visible points  %d / %d   distance %.1f m", v.visible_points, v.total_points, v.distance))
    y = line(y, string.format("clothes (as drawn) %.3f   light gem %.2f", t.EffectiveReflectance, t.LightGem))
    line(y, string.format("guard adaptation La  %.4f", p.Adaptation))
end

-- ---------------------------------------------------------------- the frame

function SightLab:on_update(dt)
    if input.key_pressed("Tab") then self:toggle_panel() end
    if input.key_pressed("F2") then self.readout = not self.readout end
    if not self.player then return end
    self.current = self:corridor_of(self.player:get_position())
    if input.key_pressed("R") then self:set_guard_view(not self.guard_view) end
    if self.guard_view and not self.current then self:set_guard_view(false) end
    local thief = self.player:script()
    if thief then thief.has_flint = false end -- R is the guard's eyes here, and his own light would spoil the readings
    if self.guard_view and thief then
        -- Player.lua holds still while the camera is the guard's: the lab keeps his stance (C) going meanwhile.
        if input.key_pressed("C") then self:stance(not self.crouched) end
        thief:update_stance(dt, self.crouched)
        thief:update_silhouette()
        thief:update_animation(dt, "walk")
    elseif thief then
        self.crouched = thief.want_crouch
    end
    if self.guard_view and self.camera then self:place_guard_camera() end
    for _, corridor in ipairs(self.corridors) do
        ui.world_text(vec3(corridor.x, 3.3, self.guard_z + 1.0), corridor.label, 0.14, { 0.9, 0.88, 0.8, 1 })
    end
    local color = { 0.82, 0.82, 0.8, 0.92 }
    ui.text(20, 14, self.guard_view and "Sight Lab   through the guard's eyes   R: back to the thief   Tab: the panel   F2: the readout"
        or "Sight Lab   Tab: the panel (stand on a mark)   R: through the guard's eyes   F2: the readout   C: crouch", 1.8, color)
    ui.text(20, 40, "Each guard sees only his own corridor; the wall behind the mark is what he sees the thief against.", 1.6, color)
    if self.readout then self:draw_readout() end
    if self.open then
        self.panel:frame()
        self:draw_panel()
    end
end

function SightLab:on_destroy()
    game.set("ui_open", false)
    if self.player and self.player:has("FogOfWar") then self.player:set("FogOfWar", { Enabled = true }) end
end

return SightLab
