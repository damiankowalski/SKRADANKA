-- The duel, guard against thief, two players over the network (docs/Multiplayer.md). One script for both ends: with
-- PenumbraRuntime --server it runs the match (Server.lua), with --connect it is one player (Client.lua): his camera, over
-- the shoulder from behind, his HUD, and either the keyboard or a bot (--bot) at the controls.
--
-- Controls: WASD move, Shift run, Alt + Shift sprint, C crouch / stand up, mouse look, left mouse the guard's sword or the thief's
-- blackjack, E take, leave by an exit, held: stash; 1 2 3 and Enter the thief's order; Esc release the mouse (a click takes it
-- back). Turning: - and = the speed, [ and ] the hand's way, T how much may wait.
local Avatar = require("Scripts/Pvp/Avatar")
local Client = require("Scripts/Pvp/Client")
local Controls = require("Scripts/Pvp/Controls")
local Hud = require("Scripts/Pvp/Hud")
local Look = require("Scripts/Pvp/Look")
local Rules = require("Scripts/Pvp/Rules")
local Server = require("Scripts/Pvp/Server")
local Stage = require("Scripts/Pvp/Stage")
local World = require("Scripts/Pvp/World")

local Duel = { Properties = { camera_distance = 3.2 } }

local CAMERA_RADIUS = 0.2  -- the camera's clearance from walls (as Scripts/Player.lua)
local SHOULDER = 0.5       -- the over-the-shoulder offset to the right

function Duel:on_create()
    self.world = World.new()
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
        self.controllers = {}
        for role, entity in pairs(self.world.entities) do
            self.avatars[role] = Avatar.new(entity, role)
            self.controllers[role] = entity:get("CharacterController")
        end
        self.stage = Stage.new(self.world)
        self.client.on_role = function(role) self:take_role(role) end
    end
end

function Duel:on_update(dt)
    if self.server then
        self.server:update(dt)
    elseif self.client then
        self:update_client(dt)
    else
        Hud.say("Two players: start it with  python3 Tools/Playtest/duel.py play", { 0.75, 0.75, 0.75, 0.9 })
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
    client:update(dt)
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
        shown.blows = client.snapshot.blows
        own:show(true)
        own:update(dt, shown, client:turn_speed(), client:own_pose())
        rival:show(client.rival ~= nil)
        if client.rival then rival:update(dt, client.rival, client:turn_speed(), client.rival.pose) end
        self.stage:update(client)
        self:update_camera(dt, shown)
    end
    Hud.draw(client, shown, self.camera, not self.bot, self.told > 0)
end

-- He plays this one from now on. The rival is only a picture here: nothing on this side moves him but the snapshots.
function Duel:take_role(role)
    self.role, self.rival_role = role, role == "guard" and "thief" or "guard"
    local own, rival = self.world.entities[role], self.world.entities[self.rival_role]
    if not own:has("CharacterController") then own:add("CharacterController", self.controllers[role]) end
    if rival:has("CharacterController") then rival:remove("CharacterController") end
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

return Duel
