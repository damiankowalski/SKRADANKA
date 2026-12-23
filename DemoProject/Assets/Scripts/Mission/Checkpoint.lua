-- Checkpoints: what a mission's scene looked like when the thief last got somewhere (docs/Missions.md, "Checkpoints").
-- A caught thief starts again from there instead of from the scene's start.
--
-- The snapshot is one string in the game values, so it outlives the scene's reload and ends with the session. It keeps
-- the mission (loot, items, counts, time), what is gone from the scene, the lights put out or lit, and whatever each
-- script hands over through two optional functions:
--   Script:checkpoint_save() -> table (booleans, numbers, strings, vec3 and tables of them) or nil
--   Script:checkpoint_load(data)      in the freshly loaded scene, after every on_create
-- Not kept: things spawned meanwhile (bolts, moss, gas) and loose bodies that were pushed about.
--
-- Places ask for one with Checkpoint.reach (Scripts/World/Checkpoint.lua); MissionControl.lua takes it once nobody is
-- after the thief, so he never comes back into a chase.

local Mission = require("Scripts/Mission/Mission")

local Checkpoint = {}

-- The switches of everything that gives light: component -> its on/off field.
local SWITCHES = { PointLight = "Enabled", SpotLight = "Enabled", Material = "EmissiveEnabled", Flame = "Enabled", StimSource = "Enabled" }

local entities = {}  -- ids of everything the scene started with
local switches = {}  -- component -> id -> how it was switched when the scene started
local reached = {}   -- names of the checkpoints passed
local pending = nil  -- { label } of one waiting to be taken

-- ------------------------------------------------------------------ tables as text

local function encode(value)
    local kind = type(value)
    if kind == "number" then return string.format("%.9g", value) end
    if kind == "boolean" then return tostring(value) end
    if kind == "string" then return string.format("%q", value) end
    if kind == "userdata" then return string.format("V(%.9g,%.9g,%.9g)", value.x, value.y, value.z) end
    if kind ~= "table" then error("Checkpoint: cannot keep a " .. kind) end
    local parts = {}
    for key, item in pairs(value) do parts[#parts + 1] = "[" .. encode(key) .. "]=" .. encode(item) end
    table.sort(parts) -- the same state gives the same text
    return "{" .. table.concat(parts, ",") .. "}"
end

local function decode(text)
    local chunk = load("return " .. text, "checkpoint", "t", { V = vec3 })
    local ok, value = pcall(chunk or error)
    return ok and type(value) == "table" and value or nil
end

-- ------------------------------------------------------------------ the scene

-- Remembers how the scene started. Called once, before anything in it changes.
function Checkpoint.begin()
    entities, switches, reached, pending = {}, {}, {}, nil
    for _, entity in ipairs(scene.entities_with("Transform")) do entities[#entities + 1] = entity.id end
    for component, field in pairs(SWITCHES) do
        switches[component] = {}
        for _, entity in ipairs(scene.entities_with(component)) do switches[component][entity.id] = entity:get(component)[field] end
    end
end

-- Everything a snapshot holds, as a table.
function Checkpoint.capture(label)
    local mission = Mission.current
    local state = { label = label, reached = reached, gone = {}, switches = {}, scripts = {}, mission = {
        loot = mission.loot, loot_items = mission.loot_items, items = mission.items, stats = mission.stats,
        time = time.elapsed() - mission.started } }
    for _, id in ipairs(entities) do
        local entity = scene.get(id)
        if not entity or not entity:valid() then state.gone[#state.gone + 1] = id end
    end
    for component, field in pairs(SWITCHES) do
        local changed = {}
        for id, before in pairs(switches[component]) do
            local entity = scene.get(id)
            if entity and entity:valid() and entity:has(component) and entity:get(component)[field] ~= before then changed[id] = not before end
        end
        state.switches[component] = changed
    end
    for _, entity in ipairs(scene.entities_with("Script")) do
        local instance = entity:script()
        if instance and instance.checkpoint_save then state.scripts[entity.id] = instance:checkpoint_save() end
    end
    return state
end

-- Puts a freshly loaded scene into the snapshot's state.
function Checkpoint.apply(state)
    local mission, kept = Mission.current, state.mission
    mission.loot, mission.loot_items, mission.items, mission.stats = kept.loot, kept.loot_items, kept.items, kept.stats
    mission.started = time.elapsed() - kept.time
    reached = state.reached
    for _, id in ipairs(state.gone) do
        local entity = scene.get(id)
        if entity then scene.destroy(entity) end
    end
    for component, changed in pairs(state.switches) do
        for id, on in pairs(changed) do
            local entity = scene.get(id)
            if entity and entity:has(component) then entity:set(component, { [SWITCHES[component]] = on }) end
        end
    end
    for id, data in pairs(state.scripts) do
        local entity = scene.get(id)
        local instance = entity and entity:has("Script") and entity:script()
        if instance and instance.checkpoint_load then instance:checkpoint_load(data) end
    end
end

-- ------------------------------------------------------------------ taking one

-- The thief got to a checkpoint: true the first time. It is taken as soon as things are calm (Checkpoint.update).
function Checkpoint.reach(name, label)
    if reached[name] or not Mission.active() then return false end
    reached[name] = true
    pending = { label = label }
    return true
end

function Checkpoint.waiting() return pending ~= nil end

-- Nobody has noticed anything, and the thief stands free on his own feet.
function Checkpoint.calm()
    local player = scene.find("Player")
    local thief = player and player:script()
    if not thief or thief.hidden_in or thief.busy or game.get("ui_open", false) then return false end
    if not character.is_grounded(player) then return false end
    for _, npc in ipairs(scene.entities_with("Perception")) do
        if npc ~= player and ai.vital_state(npc) == "Awake" then
            local script = npc:has("Script") and npc:script() or nil
            if ai.state(npc) ~= "Unaware" or (script and (script.fleeing or script.caught_timer)) then return false end
        end
    end
    return true
end

-- Takes the waiting checkpoint when it can. Returns its label when it did.
function Checkpoint.update(scene_path)
    if not pending or not Mission.active() or not Checkpoint.calm() then return nil end
    local label = pending.label
    pending = nil
    game.set("checkpoint", encode(Checkpoint.capture(label)))
    game.set("checkpoint_label", label)
    game.set("checkpoint_scene", scene_path)
    log.info("Checkpoint: " .. label)
    return label
end

-- The last snapshot as a table (nil without one, or when it cannot be read).
function Checkpoint.saved() return decode(game.get("checkpoint", "nil")) end

-- Goes back to the checkpoint taken in this scene; false when there is none.
function Checkpoint.restore(scene_path)
    if scene_path == "" or game.get("checkpoint_scene", nil) ~= scene_path or not Mission.active() then return false end
    local state = Checkpoint.saved()
    if not state then
        log.error("Checkpoint: the snapshot cannot be read, starting from the scene's start")
        Mission.forget_checkpoint()
        return false
    end
    Checkpoint.apply(state)
    return true
end

return Checkpoint
