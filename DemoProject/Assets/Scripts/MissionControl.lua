-- Runs the mission of a level: starts it at the difficulty chosen in the menu (game.get), keeps
-- count of what happens (knockouts, kills, alarms, bodies found), shows the loot and the
-- objectives (Tab), and the summary when the thief escapes or fails.
-- Enter on the summary: back to the menu after a success, try again after a failure: from the last checkpoint
-- (Scripts/Mission/Checkpoint.lua), else from the start of the place the thief came to last, when the mission spans
-- several scenes. R then starts the whole mission over. A mission with an `ending` shows it first: a picture and how the
-- story ends; Enter turns to the summary.

local Checkpoint = require("Scripts/Mission/Checkpoint")
local Mission = require("Scripts/Mission/Mission")
local Paper = require("Scripts/World/Paper")

local MissionControl = {
    Properties = {
        mission = "Scripts/Missions/Manor",
        menu_scene = "Scenes/Menu.pscene",
        scene = "",         -- this scene's own path, where it has checkpoints (Scripts/World/Checkpoint.lua)
        when_chosen = false, -- a place the mission shares with free play: runs only when the menu chose this mission
    }
}

local MARK = { done = "[x]", open = "[ ]", failed = "[!]" }
local COLOR = { done = { 0.55, 0.95, 0.6, 1 }, open = { 0.85, 0.85, 0.85, 1 }, failed = { 1, 0.35, 0.3, 1 } }
local RANK = { Unaware = 0, Suspicious = 1, Investigating = 2, Searching = 3, Alarmed = 4 }

function MissionControl:on_create()
    if self.when_chosen and game.get("mission", "") ~= self.mission then
        self.idle = true
        return
    end
    self.mission_path = self.mission
    self.mission = Mission.start(self.mission, game.get("difficulty", "Normal"))
    Mission.resume()
    local total = 0
    for _, entity in ipairs(scene.entities_with("Script")) do
        local instance = entity:script()
        if instance and instance.value and instance.label and instance.value > 0 then total = total + 1 end
    end
    self.mission.total_items = total
    -- Everyone who walks about but the thief (the cook has no eyes to count alarms with, but can die).
    self.npcs = {}
    for _, npc in ipairs(scene.entities_with("CharacterController")) do
        if npc:get_name() ~= "Player" then
            self.npcs[#self.npcs + 1] = { entity = npc, name = npc:get_name(), vital = "Awake", state = "Unaware", cause = "",
                                          sees = npc:has("Perception") }
        end
    end
    self.show_objectives = 4.0 -- seconds the list stays up at the start
    self.notice_timer = 0
end

-- The first frame, once every script is there: back to the last checkpoint, if this is a new try.
function MissionControl:begin()
    self.begun = true
    if self.scene == "" then return end
    Checkpoint.begin()
    if not Checkpoint.restore(self.scene) then return end
    self.show_objectives = 0
    -- Whoever lies there was counted when he fell.
    for _, npc in ipairs(self.npcs) do
        if npc.entity:valid() then npc.vital = ai.vital_state(npc.entity) end
    end
end

-- Knockouts, kills, alarms and bodies found, from what every NPC is doing.
function MissionControl:watch_npcs()
    for _, npc in ipairs(self.npcs) do
        if npc.entity:valid() then
            local vital = ai.vital_state(npc.entity)
            if vital ~= npc.vital and vital ~= "Awake" then
                -- Finishing off someone knocked out turns that knockout into a kill.
                if npc.vital == "Unconscious" then self.mission.stats.knockouts = self.mission.stats.knockouts - 1 end
                Mission.on_down(npc.name, vital)
            end
            npc.vital = vital
            if vital == "Awake" and npc.sees then
                local reaction = ai.reaction(npc.entity)
                if reaction.state == "Alarmed" and RANK[npc.state] < RANK.Alarmed then Mission.count("alerts") end
                if reaction.cause == "Body" and npc.cause ~= "Body" then Mission.count("bodies_found") end
                npc.state, npc.cause = reaction.state, reaction.cause
            end
        end
    end
end

function MissionControl:draw_objectives(x, y)
    for _, objective in ipairs(self.mission.objectives) do
        local status = Mission.status(self.mission, objective)
        ui.text(x, y, MARK[status] .. " " .. objective.text, 2, COLOR[status])
        y = y + 28
    end
end

function MissionControl:draw_hud(dt)
    local w = ui.width()
    local loot_target = 0
    for _, objective in ipairs(self.mission.objectives) do
        if objective.loot then loot_target = objective.target end
    end
    -- Missions without a loot objective (the cloister) show what was taken, without a target.
    local loot = loot_target > 0 and string.format("Loot %d / %d", self.mission.loot, loot_target) or string.format("Loot %d", self.mission.loot)
    -- Under the compass (Scripts/Compass.lua), right-aligned.
    ui.text(w - #loot * 14.4 - 20, 64, loot, 2.4, { 1.0, 0.85, 0.4, 1 })
    local line = self.mission.difficulty .. "   [Tab] objectives"
    ui.text(w - #line * 10.8 - 20, 96, line, 1.8, { 0.7, 0.7, 0.7, 0.8 })

    if self.notice_timer > 0 then
        self.notice_timer = self.notice_timer - dt
        local text = "Checkpoint: " .. self.notice
        ui.text((w - ui.text_width(text, 2.4)) / 2, 64, text, 2.4, { 0.6, 0.9, 1.0, math.min(self.notice_timer, 1) })
    end

    self.show_objectives = math.max(self.show_objectives - dt, 0)
    if input.key("Tab") or self.show_objectives > 0 then self:draw_objectives(20, 50) end
end

function MissionControl:draw_summary()
    local w, h = ui.width(), ui.height()
    ui.rect(0, 0, w, h, { 0, 0, 0, 0.75 })
    local complete = self.mission.state == "complete"
    local title = complete and "MISSION COMPLETE" or "MISSION FAILED"
    ui.text(w / 2 - #title * 12, 90, title, 4, complete and { 0.5, 1.0, 0.6, 1 } or { 1, 0.35, 0.3, 1 })
    local y = 170
    if self.mission.reason then
        ui.text(w / 2 - #self.mission.reason * 9, y, self.mission.reason, 2, { 1, 0.7, 0.6, 1 })
        y = y + 50
    end
    for _, line in ipairs(Mission.summary(self.mission)) do
        ui.text(w / 2 - 220, y, line, 2, { 0.9, 0.9, 0.9, 1 })
        y = y + 32
    end
    self:draw_objectives(w / 2 - 220, y + 20)
    local next_step = complete and "[Enter] back to the menu" or "[Enter] try again"
    if not complete and game.get("checkpoint_scene", nil) then
        next_step = "[Enter] from the last checkpoint: " .. game.get("checkpoint_label", "")
    end
    if self:can_start_over() then next_step = next_step .. "      [R] start the mission over" end
    ui.text((w - ui.text_width(next_step, 2)) / 2, h - 80, next_step, 2, { 0.8, 0.8, 0.8, 1 })
end

-- The story's end is up: the mission is complete, has one, and Enter has not turned it over yet.
function MissionControl:ending_up()
    return self.mission.state == "complete" and self.mission.definition.ending ~= nil and not self.ending_read
end

-- How the story ends for this thief: some missions tell it otherwise to one who already knows.
function MissionControl:ending_text()
    local ending = self.mission.definition.ending
    if ending.known and self.mission.items[ending.known] then return ending.known_text end
    return ending.text
end

-- The picture over the whole window (cut, never stretched), the text on a dark band at its foot.
function MissionControl:draw_ending()
    local w, h = ui.width(), ui.height()
    ui.rect(0, 0, w, h, { 0, 0, 0, 1 })
    local pw, ph = ui.image_size(self.mission.definition.ending.picture)
    if pw then
        local scale = math.max(w / pw, h / ph)
        ui.image(self.mission.definition.ending.picture, (w - pw * scale) / 2, (h - ph * scale) / 2, pw * scale, ph * scale, { 1, 1, 1, 1 })
    end
    local small = math.min(1, h / 820) -- a smaller window shows the same lines, as a sheet does (Scripts/World/Readable.lua)
    local scale, room = 2.2 * small, math.min(w - 80 * small, 1100 * small)
    local lines = Paper.wrap(self:ending_text(), room, scale)
    local step = 16 * scale
    local top = h - 90 * small - #lines * step
    ui.rect(0, top - 24 * small, w, h - top + 24 * small, { 0, 0, 0, 0.72 })
    for index, line in ipairs(lines) do
        ui.text((w - ui.text_width(line, scale)) / 2, top + (index - 1) * step, line, scale, { 0.93, 0.89, 0.8, 1 })
    end
    ui.text((w - ui.text_width("[Enter]", 1.8 * small)) / 2, h - 50 * small, "[Enter]", 1.8 * small, { 0.7, 0.7, 0.7, 1 })
    self.ending_fits = top > h * 0.4
end

-- Enter on the ending or the summary: what happens next (returned for tests).
function MissionControl:continue()
    if self:ending_up() then
        self.ending_read = true
        return "summary"
    elseif self.mission.state == "complete" then
        scene.load(self.menu_scene)
        return "menu"
    elseif self.mission.state == "failed" then
        scene.load(game.get("checkpoint_scene", nil) or game.get("carried_scene", nil) or self.mission.definition.scene or self.menu_scene)
        return "retry"
    end
    return nil
end

-- After a failure: is there more to go back over than Enter does?
function MissionControl:can_start_over()
    return self.mission.state == "failed" and (game.get("checkpoint_scene", nil) or game.get("carried_scene", nil)) ~= nil
end

-- R on the summary: the whole mission from its first scene, at the same difficulty.
function MissionControl:start_over()
    if not self:can_start_over() then return end
    Mission.forget()
    game.set("arrival", nil)
    game.set("mission", self.mission_path) -- its first scene may be shared with free play (when_chosen)
    scene.load(self.mission.definition.scene or self.menu_scene)
end

function MissionControl:on_update(dt)
    if self.idle then return end
    if not self.begun then self:begin() end
    if self.mission.state == "running" then
        self:watch_npcs()
        local taken = self.scene ~= "" and Checkpoint.update(self.scene)
        if taken then self.notice, self.notice_timer = taken, 4 end
        -- A note held up to the eyes (Scripts/World/Readable.lua) covers the screen: the HUD's text would lie on it.
        if not game.get("reading", false) then self:draw_hud(dt) end
        return
    end
    -- Over: the thief stands still (Player.lua) and the summary shows how it went.
    input.set_cursor_locked(false)
    if self:ending_up() then self:draw_ending() else self:draw_summary() end
    if input.key_pressed("Enter") then
        self:continue()
    elseif input.key_pressed("R") then
        self:start_over()
    end
end

return MissionControl
