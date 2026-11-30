-- The audio lab (Scenes/AudioLab.pscene, docs/AudioLab.md): every sound the game has, where and when the game plays
-- it, to judge sounds in play and in sync with the picture.
--
--   The floors   walk, sneak (C), run (Shift) and jump on each floor; climb the ramp to the ledge and drop onto any
--                floor to hear a landing. The floor underfoot and the last clip played show top left.
--   The doors    the wall west of the strip: each door plays its own variant (its label says which); F works them.
--                The far doors east of the strip's end (3, 10, 25 m): from the panel's Doors tab, or its cycle.
--   The panel    Tab (on the right): the mouse is free and the thief stands. Ambience (any loop, its volume, the
--                hearth), Effects (any accepted clip, played at a distance and side you choose, relative to where you
--                look), Candidates (AudioGen's series not yet judged: Tools/AudioGen/lab.py copies them in), Doors.
--                The game's font has no Polish letters: the lab speaks English like the rest of the HUD.
--
-- Adding to it: new accepted sounds appear by themselves (Tools/BuildDemoProject.py writes Scripts/Lab/
-- AudioCatalog.lua); a new floor, door or station is a line in BuildDemoProject.py (AUDIO_LAB_*, build_audio_lab);
-- a new tab is an entry in TABS and a draw_<tab> method below.

local Noises = require("Scripts/AI/Noises")
local LabUI = require("Scripts/Lab/LabUI")
local Catalog = require("Scripts/Lab/AudioCatalog")

local TABS = { { "ambience", "Ambience" }, { "effects", "Effects" }, { "candidates", "Candidates" }, { "doors", "Doors" } }
local DISTANCES = { 0, 2, 8, 20 }                    -- metres from the thief ("0": at his ears)
local SIDES = { { "ahead", 0 }, { "left", -90 }, { "right", 90 }, { "behind", 180 } }
local PANEL_W = 600

local AudioLab = {
    Properties = {
        interval = 4.0,                        -- seconds between two far-door sounds in the cycle
        door_names = "Door_3m,Door_10m,Door_25m",
        floors = "Stone,Wood,Metal,Gravel,Carpet,Grass,Moss",  -- each lit by its Lamp_<floor>, which carries the label
        candidates = "Audio/Lab/candidates",   -- written by Tools/AudioGen/lab.py (git-ignored); missing is fine
    }
}

local function stem(path)
    return (path:match("([^/]+)%.wav$") or path)
end

function AudioLab:on_create()
    self.doors = {}
    for name in string.gmatch(self.door_names, "[^,]+") do
        local door = scene.find(name)
        if door then table.insert(self.doors, door) end
    end
    self.lab_doors = {}
    for _, entity in ipairs(scene.entities_with("Script")) do
        if entity:get_name():match("^LabDoor_") then table.insert(self.lab_doors, entity) end
    end
    table.sort(self.lab_doors, function(a, b) return a:get_position().z < b:get_position().z end)
    self.cycle = false
    self.timer = self.interval
    self.next = 1
    self.worked = 0     -- far-door sounds so far (the tests read it)
    self.played = {}    -- clips the panel played, in order (the tests read it)
    self.player = scene.find("Player")
    self.camera = scene.find("Camera")
    self.ambience = scene.find("Ambience")
    self.hearth = scene.find("Hearth")
    self.ambience_clip = self.ambience and self.ambience:get("AudioSource").Clip or nil
    self.volume = self.ambience and self.ambience:get("AudioSource").Volume or 0.5
    self.labels = {}
    for floor in string.gmatch(self.floors, "[^,]+") do
        local lamp = scene.find("Lamp_" .. floor)
        if lamp then table.insert(self.labels, { text = floor, position = lamp:get_position() + vec3(1.6, -2.7, 0) }) end
    end
    local ok, candidates = pcall(require, self.candidates)
    self.candidate_groups = ok and type(candidates) == "table" and candidates or {}
    self.panel = LabUI.new()
    self.open = false
    self.tab = "ambience"
    self.distance = 2
    self.side = 1
    self.scroll = 0
    self.marker = nil
    game.set("ui_open", false)
end

-- ---------------------------------------------------------------- actions (the panel's and the tests')

function AudioLab:toggle_panel()
    self.open = not self.open
    game.set("ui_open", self.open)
    input.set_cursor_locked(not self.open)
end

function AudioLab:set_ambience(clip)
    if not self.ambience then return end
    audio.stop(self.ambience)
    self.ambience_clip = clip
    if clip then
        self.ambience:set("AudioSource", { Clip = clip, Volume = self.volume })
        audio.play(self.ambience)
    end
end

function AudioLab:set_volume(volume)
    self.volume = math.max(0.0, math.min(1.0, volume))
    if self.ambience then self.ambience:set("AudioSource", { Volume = self.volume }) end
    if self.ambience_clip then self:set_ambience(self.ambience_clip) end
end

function AudioLab:toggle_hearth()
    if not self.hearth then return end
    if audio.is_playing(self.hearth) then audio.stop(self.hearth) else audio.play(self.hearth) end
end

-- Where a clip from the panel plays: `distance` metres from the thief, to the chosen side of where the camera looks.
function AudioLab:speaker_position()
    local origin = self.player and self.player:valid() and self.player:get_position() + vec3(0, 1.6, 0) or vec3(0, 1.6, 0)
    if self.distance == 0 then return origin end
    local look = (self.camera and self.camera:valid() and self.camera:forward()) or vec3(0, 0, -1)
    local yaw = math.atan(look.x, -look.z) + math.rad(SIDES[self.side][2])
    return origin + vec3(math.sin(yaw), 0, -math.cos(yaw)) * self.distance
end

function AudioLab:play(clip)
    local position = self:speaker_position()
    audio.play_at(clip, position, 1.0)
    Noises.last_clip = clip
    table.insert(self.played, clip)
    self.marker = { position = position, time = 1.5 }
end

-- Opens a closed door or shuts an open one (Scripts/World/Door.lua makes the creak and the thud).
function AudioLab:work_door(door)
    if not (door and door:valid()) then return end
    local instance = door:script()
    if instance:is_open() then instance:close(nil) else instance:open(nil) end
end

function AudioLab:work(index)
    local door = self.doors[index]
    if not door then return end
    self:work_door(door)
    self.worked = self.worked + 1
end

-- ---------------------------------------------------------------- the panel

function AudioLab:draw_ambience(panel)
    panel:label("Ambience loop (2D)")
    if panel:button("silence", self.ambience_clip == nil) then self:set_ambience(nil) end
    for _, group in ipairs(Catalog.loops) do
        panel:label(group.name)
        for _, clip in ipairs(group.clips) do
            if panel:button(stem(clip), self.ambience_clip == clip) then self:set_ambience(clip) end
        end
    end
    panel:label(string.format("Ambience volume: %.1f", self.volume))
    if panel:button("-") then self:set_volume(self.volume - 0.1) end
    if panel:button("+") then self:set_volume(self.volume + 0.1) end
    panel:label("Hearth (3D, south-west of the start)")
    if panel:button(self.hearth and audio.is_playing(self.hearth) and "hearth: on" or "hearth: off",
        self.hearth and audio.is_playing(self.hearth)) then self:toggle_hearth() end
end

function AudioLab:draw_speaker(panel)
    panel:label("Where it plays: distance and side (from where you look)")
    for _, d in ipairs(DISTANCES) do
        if panel:button(d == 0 and "at the ears" or (d .. " m"), self.distance == d) then self.distance = d end
    end
    for index, side in ipairs(SIDES) do
        if panel:button(side[1], self.side == index) then self.side = index end
    end
end

function AudioLab:draw_groups(panel, groups, empty)
    if #groups == 0 then panel:label(empty) end
    for _, group in ipairs(groups) do
        panel:label(group.name)
        for _, clip in ipairs(group.clips) do
            if panel:button(stem(clip), false, nil, group.name .. "/" .. stem(clip)) then self:play(clip) end
        end
    end
end

function AudioLab:draw_effects(panel)
    self:draw_speaker(panel)
    self:draw_groups(panel, Catalog.effects, "")
    self:draw_groups(panel, { { name = "Procedural (the old ones)", clips = Catalog.procedural } }, "")
end

function AudioLab:draw_candidates(panel)
    self:draw_speaker(panel)
    self:draw_groups(panel, self.candidate_groups,
        "None: Tools/AudioGen/lab.py <series> copies a series here; then load the scene again.")
end

function AudioLab:draw_doors(panel)
    panel:label("The far doors (3, 10, 25 m east of the strip's end)")
    if panel:button(self.cycle and "cycle: on" or "cycle: off", self.cycle) then self.cycle = not self.cycle end
    for index, door in ipairs(self.doors) do
        if panel:button(door:get_name():gsub("Door_", "") .. (door:script():is_open() and " (open)" or ""),
            door:script():is_open()) then self:work(index) end
    end
    panel:label("The wall of doors (each plays its own variant)")
    for _, door in ipairs(self.lab_doors) do
        local instance = door:script()
        if panel:button(instance.label, instance:is_open(), PANEL_W - 40) then self:work_door(door) end
    end
end

function AudioLab:draw_panel()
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
    -- Never scroll past the end.
    local overflow = panel:bottom_y() + self.scroll - (top + height - 10)
    self.scroll = math.min(self.scroll, math.max(0, overflow))
end

-- ---------------------------------------------------------------- the frame

function AudioLab:on_update(dt)
    if input.key_pressed("Tab") then self:toggle_panel() end
    if self.cycle and #self.doors > 0 then
        self.timer = self.timer - dt
        if self.timer <= 0 then
            self.timer = self.interval
            self:work(self.next)
            -- Each door twice (open, shut), then the next one.
            if not self.doors[self.next]:script():is_open() then self.next = self.next % #self.doors + 1 end
        end
    end

    for _, label in ipairs(self.labels) do
        ui.world_text(label.position, label.text, 0.2, { 0.8, 0.8, 0.75, 1 })
    end
    for _, door in ipairs(self.doors) do
        ui.world_text(door:get_position() + vec3(0, 2.6, 0), (door:get_name():gsub("Door_", "")), 0.25, { 0.9, 0.85, 0.7, 1 })
    end
    for _, door in ipairs(self.lab_doors) do
        ui.world_text(door:get_position() + vec3(0.5, 2.85, 0.6), door:script().label, 0.12, { 0.95, 0.88, 0.7, 1 })
    end
    if self.marker then
        self.marker.time = self.marker.time - dt
        ui.world_rect(self.marker.position, 0.25, 0.25, { 1.0, 0.75, 0.3, math.max(0, self.marker.time / 1.5) })
        if self.marker.time <= 0 then self.marker = nil end
    end

    local floor = self.player and self.player:valid() and Noises.surface_under(self.player) or nil
    local color = { 0.82, 0.82, 0.8, 0.92 }
    ui.text(20, 14, "Audio Lab   Tab: the panel (sounds, ambience, far doors)   F: a door", 1.8, color)
    ui.text(20, 40, "floor: " .. (floor or "-") .. "    last sound: " .. (Noises.last_clip and stem(Noises.last_clip) or "-")
        .. "    ambience: " .. (self.ambience_clip and stem(self.ambience_clip) or "silence"), 1.6, color)
    if self.open then
        self.panel:frame()
        self:draw_panel()
    end
end

function AudioLab:on_destroy()
    game.set("ui_open", false)
end

return AudioLab
