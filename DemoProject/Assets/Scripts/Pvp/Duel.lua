-- The duel, guard against thief, two players over the network (docs/Multiplayer.md). One script for both ends: with
-- PenumbraRuntime --server it runs the match (Server.lua), with --connect it is one player (Client.lua): his camera, over
-- the shoulder from behind, his HUD, and either the keyboard or a bot (--bot) at the controls.
--
-- Controls: WASD move, Shift run, Alt + Shift sprint, C crouch / stand up, mouse look, left mouse: the guard's grab,
-- Esc release the mouse (a click takes it back). Turning: - and = the speed, [ and ] the hand's way, T how much may wait.
local Avatar = require("Scripts/Pvp/Avatar")
local Client = require("Scripts/Pvp/Client")
local Controls = require("Scripts/Pvp/Controls")
local Protocol = require("Scripts/Pvp/Protocol")
local Look = require("Scripts/Pvp/Look")
local Move = require("Scripts/Pvp/Move")
local Rules = require("Scripts/Pvp/Rules")
local Server = require("Scripts/Pvp/Server")

local Duel = { Properties = { camera_distance = 3.2 } }

local CAMERA_RADIUS = 0.2  -- the camera's clearance from walls (as Scripts/Player.lua)
local SHOULDER = 0.5       -- the over-the-shoulder offset to the right
local WHITE, GREY, GOLD, RED = { 1, 1, 1, 0.95 }, { 0.75, 0.75, 0.75, 0.9 }, { 1.0, 0.85, 0.4, 1 }, { 1.0, 0.45, 0.35, 1 }
local MARK_FROM = 4        -- degrees the view has to be behind before the mark shows
local NAMES = { guard = "Guard", thief = "Thief" }
local OUTCOME = {
    caught = { guard = "You caught the thief", thief = "You were caught" },
    escaped = { guard = "The thief got away", thief = "You got away" },
    left = { guard = "The thief left the game", thief = "The guard left the game" },
}

local function spawn_state(name)
    local entity = scene.find(name)
    if not entity then error("the scene needs an entity called " .. name) end
    local f = entity:forward()
    return Move.spawn(entity:get_position(), math.deg(math.atan(-f.x, -f.z)))
end

function Duel:on_create()
    self.world = { entities = {}, spawns = {} }
    for _, role in ipairs(Protocol.ROLES) do
        self.world.entities[role] = scene.find(NAMES[role])
        if not self.world.entities[role] then error("the scene needs an entity called " .. NAMES[role]) end
        self.world.spawns[role] = spawn_state("Spawn" .. NAMES[role])
    end
    self.camera = scene.find("Camera")
    self.boom, self.told = self.camera_distance, 0
    local mode = net.mode()
    if mode == "server" then
        self.server = Server.new(self.world)
    elseif mode == "client" then
        local source = input
        local bot = game.get("net_bot", nil)
        if bot then source = require(bot).new(game.get("bot_seed", 1)) else input.set_cursor_locked(true) end
        self.bot = bot ~= nil
        self.client = Client.new(self.world, source, game.get("net_role", nil))
        self.client.controls:set_turn(game.get("turn_cm", Controls.TURN_CM))
        if game.get("turn_wait", Look.MOST[1]) == Look.MOST[2] then self.client.look.most = Look.MOST[2] end
        self.avatars = {}
        for role, entity in pairs(self.world.entities) do self.avatars[role] = Avatar.new(entity) end
    end
end

function Duel:on_update(dt)
    if self.server then
        self.server:update(dt)
    elseif self.client then
        self:update_client(dt)
    else
        self:say("Two players: start it with  python3 Tools/Playtest/duel.py play", GREY)
    end
end

function Duel:update_client(dt)
    local client = self.client
    self.told = math.max(0, self.told - dt)
    if not self.bot then
        if input.key_pressed("Escape") then input.set_cursor_locked(false) end
        if input.mouse_pressed("Left") then input.set_cursor_locked(true) end
        self:turning_keys()
    end
    local was = client.role
    client:update(dt)
    if client.role and not was then
        -- The rival is only a picture here: nothing on this side moves him but the snapshots.
        self.rival_role = client.role == "guard" and "thief" or "guard"
        self.world.entities[self.rival_role]:remove("CharacterController")
    end
    if client.status == "playing" and client.snapshot then client.rtt = (net.stats() or {}).rtt or client.rtt end

    local ended = client.status == "disconnected" or client.status == "refused" or client.status == "unreachable"
    if ended and game.get("net_quit", false) and not self.quitting then
        self.quitting = true
        client:record_end()
        scene.quit(client.status == "disconnected" and client.last_result and 0 or 2)
    end
    local shown = client:shown()
    if shown then
        local own, rival = self.avatars[client.role], self.avatars[self.rival_role]
        if client.swung then self.avatars.guard:grab() end
        own:update(dt, shown, client:turn_speed())
        rival:show(client.rival ~= nil)
        if client.rival then rival:update(dt, client.rival, client:turn_speed()) end
        self:update_camera(dt, shown)
    end
    self:draw_hud(shown)
end

function Duel:turning_keys()
    local client, changed = self.client, false
    for key, degrees in pairs(Controls.SPEED_KEYS) do
        if input.key_pressed(key) then
            if client.turn_free then changed = client:ask_turn_speed(client:turn_speed() + degrees) or changed else self.told = 3 end
        end
    end
    for key, cm in pairs(Controls.HAND_KEYS) do
        if input.key_pressed(key) then changed = client.controls:set_turn(client.controls.cm + cm) or changed end
    end
    if input.key_pressed("T") then
        client.look.most = client.look.most == Look.MOST[1] and Look.MOST[2] or Look.MOST[1]
        changed = true
    end
    -- The log line is how Tools/Playtest/duel.py remembers it for the next time.
    if changed then log.info(string.format("turning: speed %d hand %d wait %d", client:turn_speed(), client.controls.cm, client.look.most)) end
end

-- Where the view is still turning to: a mark on the screen, at its edge when that is out of the picture.
function Duel:draw_wanted(shown)
    local yaw, pitch = self.client.look:waiting(self.client.state)
    if math.sqrt(yaw * yaw + pitch * pitch) < Rules.units(MARK_FROM) then return end
    local w, h, edge = ui.width(), ui.height(), 24
    local look = self.client.look
    local a, b = math.rad(Rules.degrees(look.yaw)), math.rad(Rules.degrees(look.pitch))
    local way = vec3(-math.sin(a) * math.cos(b), math.sin(b), -math.cos(a) * math.cos(b))
    local x, y = nil, nil
    if math.abs(yaw) < Rules.units(80) then x, y = ui.world_to_screen(self.camera:get_position() + way * 50) end
    if not x then x, y = yaw < 0 and w or 0, h / 2 end
    x, y = math.max(edge, math.min(w - edge, x)), math.max(edge, math.min(h - edge, y))
    ui.rect(x - 7, y - 7, 14, 14, { 0, 0, 0, 0.5 })
    ui.rect(x - 5, y - 5, 10, 10, GOLD)
end

-- Behind him and over his right shoulder; pulled in by a wall at once, back out slowly (as Scripts/Player.lua).
function Duel:update_camera(dt, shown)
    if not self.camera then return end
    local yaw, pitch = math.rad(Rules.degrees(shown.yaw)), math.rad(Rules.degrees(shown.pitch))
    local look = vec3(-math.sin(yaw) * math.cos(pitch), math.sin(pitch), -math.cos(yaw) * math.cos(pitch))
    local right = vec3(math.cos(yaw), 0, -math.sin(yaw))
    local own = self.world.entities[self.client.role]
    local head = shown.position + vec3(0, shown.height + 0.15, 0)
    local side = physics.spherecast(head, right, CAMERA_RADIUS, SHOULDER, own)
    local pivot = head + right * (side and side.distance or SHOULDER)
    local behind = physics.spherecast(pivot, -look, CAMERA_RADIUS, self.camera_distance, own)
    local wanted = behind and behind.distance or self.camera_distance
    self.boom = wanted < self.boom and wanted or math.min(wanted, self.boom + dt * 4)
    self.camera:set_position(pivot - look * self.boom)
    self.camera:look_at(pivot + look * 10)
end

function Duel:say(text, color, y, size)
    size = size or 2.4
    ui.text((ui.width() - ui.text_width(text, size)) / 2, y or ui.height() / 2, text, size, color)
end

function Duel:draw_hud(shown)
    local client, w, h = self.client, ui.width(), ui.height()
    if client.status == "connecting" then return self:say("Connecting...", GREY) end
    if client.status == "unreachable" then return self:say("The server does not answer", RED) end
    if client.status == "refused" then
        return self:say(client.why == "taken" and "Somebody already plays that role" or "The server runs another version", RED)
    end
    local s = client.snapshot
    if client.status == "disconnected" then
        self:say("The match is over: the server closed the connection", RED, h / 2 + 60)
    end
    if not s or not shown then return end

    ui.text(20, 16, NAMES[client.role], 3, client.role == "guard" and RED or GOLD)
    ui.text(20, 48, string.format("ping %d ms", client.rtt or 0), 1.8, GREY)
    local seconds = math.ceil(s.time_left)
    if s.phase == "playing" then self:say(string.format("%d:%02d", seconds // 60, seconds % 60), WHITE, 16, 3) end
    ui.rect(w / 2 - 3, h / 2 - 3, 6, 6, { 0, 0, 0, 0.4 })
    ui.rect(w / 2 - 2, h / 2 - 2, 4, 4, { 1, 1, 1, 0.6 })

    if s.phase == "waiting" then
        self:say("Waiting for the other player", WHITE, h * 0.3)
    elseif s.phase == "over" and OUTCOME[s.result] then
        self:say(OUTCOME[s.result][client.role], GOLD, h * 0.3, 4)
    elseif client:is_frozen(client.seq) then
        self:say(client.role == "guard" and "Catch the thief" or "Stay free until the time runs out", WHITE, h * 0.3, 3)
    elseif client.role == "guard" and client.rival then
        local offset = client.rival.position - shown.position
        if vec3(offset.x, 0, offset.z):length() <= Rules.catch_range then self:say("[left mouse] grab", GOLD, h / 2 + 40) end
    end
    if Move.is_crouched(shown) then ui.text(w / 2 + 70, h - 58, "crouching", 2, GREY) end
    if not self.bot then
        local _, _, raw = input.mouse_motion()
        local speed = string.format("Turning: %d degrees a second   - slower   = faster", client:turn_speed())
        if not client.turn_free then speed = string.format("Turning: %d degrees a second (the server's)", client:turn_speed()) end
        local hand = string.format("Hand: %d cm for a full turn   [ longer   ] shorter      Waiting: up to %d degrees   T changes", client.controls.cm,
            client.look.most)
        if not raw then hand = hand .. "      (mouse at the system's pointer speed)" end
        ui.text(20, h - 88, speed, 1.8, self.told > 0 and GOLD or GREY)
        ui.text(20, h - 62, hand, 1.8, GREY)
        self:draw_wanted(shown)
        ui.text(20, h - 36, "WASD move   Shift run   Alt+Shift sprint   C crouch"
            .. (client.role == "guard" and "   Left mouse grab" or "") .. "   Esc mouse", 1.8, GREY)
    end
end

return Duel
