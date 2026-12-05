-- The character lab (Scenes/CharacterLab.pscene, docs/CharacterLab.md): every character side by side, to judge
-- their looks and clips in the game's light, and the thief himself (walk, sneak with C, run with Shift, sprint with Alt + Shift, jump).
--
--   The panel   Tab (on the right): the mouse is free and the thief stands still.
--               Clips: any clip on every figure (looping or once), at a chosen speed.
--               Light: the lamps over the figures, the moon only (night, as a guard sees them), or bright.
--               Turn: the figures face you, show a side or their back, or spin.
--               Hands: what they carry (Scripts/AI/Props.lua): the thief's crossbow on his back and blackjack at his
--               hip, the watch's swords, the watchman's lantern held up (the arm's layer) whatever the legs do. The thief
--               can aim (the crossbow in his hand, his upper body holding the shot), the lantern arm can swing free,
--               and everything can be put away to see the bodies bare.
--               Colours: the files' material variants (Mesh.Variant, glTF KHR_materials_variants) on every figure
--               whose file has them: the watch's livery, the peasant's shirt and the hair in other colours; "mixed"
--               gives each figure another one, as a crowd would look.
--               Faces: the face shapes (Mesh.Shapes, morph targets): each figure's own face, every face of
--               Scripts/AI/Faces.lua on all of them, or one shape at a time at full weight, to judge it.
--               Wardrobe: the looks of Scripts/AI/Wardrobe.lua (the parts of a file a character shows, Mesh.HiddenNodes):
--               each figure as cast, or one look on every figure whose file has it (the men's on the men, the
--               women's on the maid).
--               Cast: every character of the game (Scripts/AI/Cast.lua, CAST in Tools/BuildDemoProject.py), the
--               second row behind the figures: pick one and the thief steps up to it; its card says who it is, what
--               it wears and carries, where it stands in the levels and the owner's attributes. The same cast with
--               pictures from four sides and the owner's decisions: the asset library's Characters (Tools/AssetLibrary).
--
-- Adding to it: a new character is a line in CHARACTER_LAB_FIGURES (Tools/BuildDemoProject.py); new clips appear
-- by themselves (Scripts/AI/Clips.lua, written by Tools/ImportCharacters.py).

local LabUI = require("Scripts/Lab/LabUI")
local Clips = require("Scripts/AI/Clips")

local TABS = { { "clips", "Clips" }, { "light", "Light" }, { "turn", "Turn" }, { "hands", "Hands" }, { "colours", "Colours" }, { "faces", "Faces" }, { "wardrobe", "Wardrobe" }, { "cast", "Cast" } }
local LIGHTS = { { "lamps", "lamps" }, { "moon", "moon only" }, { "bright", "bright" } }
local TURNS = { { "front", "facing you", 180 }, { "side", "side", 90 }, { "back", "back", 0 }, { "spin", "spin", nil } }
local SPEEDS = { 0.25, 0.5, 1.0, 1.5, 2.0 }
local Props = require("Scripts/AI/Props")
local Faces = require("Scripts/AI/Faces")
local Wardrobe = require("Scripts/AI/Wardrobe")
local Cast = require("Scripts/AI/Cast")
local CAST_STEP = 3.0 -- how far in front of a cast member the thief stands
local CAST_ASIDE = -0.8 -- and a step to the left, so the camera over his shoulder sees the one he stepped up to
local AIM_LAYER = { clip = "Shoot", bone = "spine_02" } -- as Player.lua aims
local PANEL_W = 600
local SPIN = 30 -- degrees per second

local CharacterLab = {
    Properties = {
        figure_names = "Fig_Thief:thief",  -- entity:label, comma-separated (BuildDemoProject.py writes it)
    }
}

-- The meshes and lights under `entity` that are on (the second row's parts, which the Cast tab shows and hides).
local function collect_shown(entity, parts)
    if entity:has("Mesh") and entity:get("Mesh").Visible then table.insert(parts, { entity = entity, component = "Mesh", field = "Visible" }) end
    for _, light in ipairs({ "PointLight", "SpotLight" }) do
        if entity:has(light) and entity:get(light).Enabled then table.insert(parts, { entity = entity, component = light, field = "Enabled" }) end
    end
    for _, child in ipairs(entity:children()) do collect_shown(child, parts) end
end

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
    self.carried = "carried" -- Hands: carried, aiming, nothing
    self.lantern_arm = true  -- the watchman's arm holds the lantern up (its layer)
    self.face_shown = "cast"       -- Faces: "cast" (each figure's own), a face of Faces.lua, or "shape:<name>"
    self.face_names = {}
    for name in pairs(Faces) do table.insert(self.face_names, name) end
    table.sort(self.face_names)
    self.shape_names = {}
    self.look = "cast"       -- Wardrobe: "cast" (each figure's own parts) or a look of Wardrobe.lua
    self.look_names = {}
    for _, file in pairs(Wardrobe) do
        for name in pairs(file.looks) do table.insert(self.look_names, name) end
    end
    table.sort(self.look_names)
    for _, figure in ipairs(self.figures) do
        if figure.model then
            figure.cast = {}
            local own = figure.model:get("Mesh")
            figure.file = own.Mesh:match("([^/]+)$")
            figure.cast_hidden = own.HiddenNodes or {}
            for _, shape in ipairs(figure.model:get("Mesh").Shapes or {}) do figure.cast[shape.Name] = shape.Weight end
            if #self.shape_names == 0 then self.shape_names = mesh.shapes(figure.model) end
        end
    end
    self.variant = ""        -- Colours: "" (each file's own), a variant's name, or "mixed"
    self.variants = {}       -- every variant the figures' files have, in their order
    for _, figure in ipairs(self.figures) do
        figure.variants = figure.model and mesh.variants(figure.model) or {}
        for _, name in ipairs(figure.variants) do
            local known = false
            for _, other in ipairs(self.variants) do known = known or other == name end
            if not known then table.insert(self.variants, name) end
        end
    end
    self.cast = {}           -- Cast: the second row, Cast.lua's characters with their entities
    for _, member in ipairs(Cast) do
        local entity = scene.find(member.entity)
        if entity then
            local entry = { member = member, entity = entity, parts = {} }
            collect_shown(entity, entry.parts)
            local lamp = scene.find(member.entity .. "_Lamp")
            if lamp then collect_shown(lamp, entry.parts) end
            table.insert(self.cast, entry)
        end
    end
    self.cast_shown = nil    -- the id of the cast member the thief stepped up to
    self:set_cast_visible(false)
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

-- Every prop the figures carry: { entity, figure, name }.
function CharacterLab:props()
    local list = {}
    for _, figure in ipairs(self.figures) do
        if figure.model then
            for _, child in ipairs(figure.model:children()) do
                if child:has("BoneAttachment") then table.insert(list, { entity = child, figure = figure, name = child:get_name() }) end
            end
        end
    end
    return list
end

-- carried: as in the game; aiming: the thief's crossbow in his hand, his upper body holding the shot; nothing: the
-- props hidden.
function CharacterLab:set_carried(mode)
    self.carried = mode
    for _, prop in ipairs(self:props()) do Props.show(prop.entity, mode ~= "nothing") end
    for _, figure in ipairs(self.figures) do
        local crossbow = Props.find(figure.model, "Crossbow")
        if crossbow then
            Props.move(crossbow, figure.model, mode == "aiming" and "hand_r" or "back")
            if mode == "aiming" then anim.set_layer(figure.model, AIM_LAYER.clip, AIM_LAYER.bone, 1.0, 0)
            else anim.clear_layer(figure.model) end
        end
    end
end

-- The lantern arm: held up (its layer) or swinging with the walk (the clip alone).
function CharacterLab:set_lantern_arm(held)
    self.lantern_arm = held
    for _, figure in ipairs(self.figures) do
        if Props.find(figure.model, "Lantern") then
            if held then
                local arm = Props.lantern_arm
                anim.set_layer(figure.model, arm.LayerClip, arm.LayerBone, arm.LayerWeight, arm.LayerSpeed)
            else
                anim.clear_layer(figure.model)
            end
        end
    end
end

-- ---------------------------------------------------------------- the panel

-- "" puts every figure in its file's own colours; "mixed" gives the figures that have variants one each, in turn.
function CharacterLab:set_variant(variant)
    self.variant = variant
    local turn = 0
    for _, figure in ipairs(self.figures) do
        if figure.model and #figure.variants > 0 then
            local name = variant
            if variant == "mixed" then
                name = figure.variants[turn % #figure.variants + 1]
                turn = turn + 1
            else
                local has = false
                for _, own in ipairs(figure.variants) do has = has or own == variant end
                if not has then name = "" end
            end
            mesh.set_variant(figure.model, name)
        end
    end
end

-- "cast": each figure's own parts; a look of Wardrobe.lua: those parts on every figure whose file has the look (the
-- others stay as cast).
function CharacterLab:set_look(look)
    self.look = look
    for _, figure in ipairs(self.figures) do
        if figure.model then
            local hidden = figure.cast_hidden
            local file = Wardrobe[figure.file]
            local shown = look ~= "cast" and file and file.looks[look]
            if shown then
                local wears = {}
                for _, part in ipairs(shown) do wears[part] = true end
                hidden = {}
                for _, part in ipairs(file.parts) do
                    if not wears[part] then table.insert(hidden, part) end
                end
            end
            figure.model:set("Mesh", { HiddenNodes = hidden })
        end
    end
end

-- The second row is drawn only while the Cast tab is chosen: the other tabs act on the figures in front, and nine
-- more skinned characters with their lamps cost every frame (the CI's software renderer took twice as long).
function CharacterLab:set_cast_visible(on)
    self.cast_visible = on
    for _, entry in ipairs(self.cast) do
        for _, part in ipairs(entry.parts) do part.entity:set(part.component, { [part.field] = on }) end
    end
end

-- Steps the thief up to a cast member (its id in Cast.lua), facing it; returns false for an unknown id.
function CharacterLab:show_cast(id)
    for _, entry in ipairs(self.cast) do
        if entry.member.id == id then
            self.cast_shown = id
            self.tab = "cast"
            self:set_cast_visible(true)
            local player = scene.find("Player")
            if player then
                player:set_position(entry.entity:get_position() + vec3(CAST_ASIDE, 0.05, CAST_STEP))
                local thief = player:script()
                if thief then
                    thief.yaw = 0
                    thief.pitch = -5
                end
            end
            return true
        end
    end
    return false
end

-- "cast": each figure's own face; a name of Faces.lua: that face on everyone; "shape:<name>": that shape alone, at 1.
function CharacterLab:set_face(face)
    self.face_shown = face
    for _, figure in ipairs(self.figures) do
        if figure.model then
            local weights = figure.cast
            if face ~= "cast" then
                weights = Faces[face] or {}
                local shape = face:match("^shape:(.+)$")
                if shape then weights = { [shape] = 1 } end
            end
            for _, name in ipairs(mesh.shapes(figure.model)) do mesh.set_shape(figure.model, name, weights[name] or 0) end
        end
    end
end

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
    panel:label("What they carry")
    if panel:button("carried", self.carried == "carried") then self:set_carried("carried") end
    if panel:button("thief aims", self.carried == "aiming") then self:set_carried("aiming") end
    if panel:button("nothing", self.carried == "nothing") then self:set_carried("nothing") end
    panel:label("The watchman's lantern arm")
    if panel:button("held up", self.lantern_arm) then self:set_lantern_arm(true) end
    if panel:button("swinging", not self.lantern_arm) then self:set_lantern_arm(false) end
    panel:label("Thief: crossbow (back), blackjack (hip). Watch: swords; the watchman's lantern.")
end

function CharacterLab:draw_colours(panel)
    panel:label("Colours (material variants of one file)")
    if panel:button("default", self.variant == "") then self:set_variant("") end
    for _, name in ipairs(self.variants) do
        if panel:button(name, self.variant == name) then self:set_variant(name) end
    end
    if #self.variants > 0 and panel:button("mixed", self.variant == "mixed") then self:set_variant("mixed") end
    panel:label("Livery, the peasant's shirt and the hair change together. The thief has one look.")
end

function CharacterLab:draw_faces(panel)
    panel:label("Faces (Scripts/AI/Faces.lua)")
    if panel:button("as cast", self.face_shown == "cast") then self:set_face("cast") end
    for _, name in ipairs(self.face_names) do
        if panel:button(name, self.face_shown == name) then self:set_face(name) end
    end
    panel:label("One shape at full weight")
    for _, name in ipairs(self.shape_names) do
        if panel:button(name, self.face_shown == "shape:" .. name) then self:set_face("shape:" .. name) end
    end
    panel:label("Walk up to the figures (W) to see them close.")
end

function CharacterLab:draw_wardrobe(panel)
    panel:label("Looks (Scripts/AI/Wardrobe.lua)")
    if panel:button("as cast", self.look == "cast") then self:set_look("cast") end
    for _, name in ipairs(self.look_names) do
        if panel:button(name, self.look == name) then self:set_look(name) end
    end
    panel:label("A look dresses every figure whose file has it. Colours and faces stay as they are.")
end

function CharacterLab:draw_cast(panel)
    panel:label("The cast (Scripts/AI/Cast.lua): pick one to step up to it")
    for _, entry in ipairs(self.cast) do
        if panel:button(entry.member.name, self.cast_shown == entry.member.id) then self:show_cast(entry.member.id) end
    end
    local shown = nil
    for _, entry in ipairs(self.cast) do
        if entry.member.id == self.cast_shown then shown = entry.member end
    end
    if not shown then
        panel:label("The second row, behind the figures. Pictures and decisions: the asset library's Characters.")
        return
    end
    local bright = { 0.95, 0.92, 0.85, 1 }
    panel:label(shown.name, bright)
    panel:label(shown.role)
    panel:label("File: " .. shown.file .. "    face: " .. shown.face)
    panel:label("Carries: " .. (#shown.kit > 0 and table.concat(shown.kit, ", ") or "nothing"))
    panel:label("Source: " .. shown.source)
    if #shown.used_in == 0 then
        panel:label("In no level yet.")
    else
        panel:label("Stands in:")
        for _, place in ipairs(shown.used_in) do panel:label("  " .. place) end
    end
    for _, attribute in ipairs(shown.attributes) do panel:label(attribute[1] .. ": " .. attribute[2]) end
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
            self:set_cast_visible(self.tab == "cast")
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
    for _, entry in ipairs(self.cast_visible and self.cast or {}) do
        ui.world_text(entry.entity:get_position() + vec3(-0.4, 2.2, 0), entry.member.name, 0.12, { 0.8, 0.85, 0.95, 1 })
    end
    local color = { 0.82, 0.82, 0.8, 0.92 }
    ui.text(20, 14, "Character Lab   Tab: the panel (clips, light, turn, hands, colours, faces, wardrobe, cast)   C: sneak   Shift: run   Alt + Shift: sprint   Space: jump", 1.8, color)
    ui.text(20, 40, string.format("clip: %s (%s)    speed: x%.2f    light: %s    colours: %s", self.clip,
        self.loop and "looping" or "once", self.speed, self.light, self.variant == "" and "default" or self.variant), 1.6, color)
    if self.open then
        self.panel:frame()
        self:draw_panel()
    end
end

function CharacterLab:on_destroy()
    game.set("ui_open", false)
end

return CharacterLab
