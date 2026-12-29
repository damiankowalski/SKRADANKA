-- The duel, guard against thief, two players over the network (docs/Multiplayer.md). One script for both ends: with
-- PenumbraRuntime --server it runs the match (Server.lua), with --connect it is one player (Client.lua): his camera, over
-- the shoulder from behind, his HUD, and either the keyboard or a bot (--bot) at the controls.
--
-- Controls: WASD move, Shift run, Alt + Shift sprint, C crouch / stand up, mouse look, left mouse the guard's sword or the thief's
-- blackjack, E take, leave by an exit, a lamp's switch, held: stash, put a torch out or light it; 1 2 3 and Enter the thief's order; Esc release the mouse (a click takes it
-- back). The mouse turns the view exactly as in the game for one (Scripts/Player.lua).
local Avatar = require("Scripts/Pvp/Avatar")
local Client = require("Scripts/Pvp/Client")
local Hud = require("Scripts/Pvp/Hud")
local Rules = require("Scripts/Pvp/Rules")
local Server = require("Scripts/Pvp/Server")
local Stage = require("Scripts/Pvp/Stage")
local World = require("Scripts/Pvp/World")

local Duel = { Properties = { camera_distance = 3.2 } }

local CAMERA_RADIUS = 0.2  -- the camera's clearance from walls (as Scripts/Player.lua)
local LONGEST_FRAME = 0.0999 -- seconds
local OUTLINE = vec3(0.13, 0.18, 0.26) -- one's own, on one's own screen only
local GAUGE_EVERY = 0.05   -- seconds between readings of the light that falls on him
local SHOULDER = 0.5       -- the over-the-shoulder offset to the right

function Duel:on_create()
    self.world = World.new()
    self.camera = scene.find("Camera")
    self.boom = self.camera_distance
    local mode = net.mode()
    if mode == "server" then
        self.server = Server.new(self.world)
    elseif mode == "client" then
        local source = input
        local bot = game.get("net_bot", nil)
        if bot then source = require(bot).new(game.get("bot_seed", 1)) else input.set_cursor_locked(true) end
        self.bot = bot ~= nil
        self.client = Client.new(self.world, source, game.get("net_role", nil))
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
    self.world.light:prepare()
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
    if not self.bot then
        if input.key_pressed("Escape") then input.set_cursor_locked(false) end
        if input.mouse_pressed("Left") then input.set_cursor_locked(true) end
    end
    -- A frame longer than the engine lets the game's time go on (Application::Run): the server's went on all the same.
    local now = net.clock()
    local lost = self.clock and dt >= LONGEST_FRAME and math.max(now - self.clock - dt, 0) or 0
    self.clock = now
    client.hidden = self.rival_role ~= nil and fog.hidden(self.world.entities[self.rival_role]) -- as last drawn
    client:update(dt, lost)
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
        own:update(dt, shown, shown.yaw, client:own_pose())
        own:outline(OUTLINE)
        rival:outline(nil)
        rival:show(client.rival ~= nil)
        if not client.rival then rival.last = nil end -- he comes back where he is, not from where he went
        if client.rival then rival:update(dt, client.rival, Rules.degrees(client.rival.yaw), client.rival.pose) end
        self.stage:update(client)
        self.stage:walk(client)
        self:read_light(dt, shown)
        self:update_camera(dt, shown)
    end
    Hud.draw(client, shown)
end

-- The thief's gauge: how much light falls on him, by the lights as he sees them. Never whether anybody looks.
function Duel:read_light(dt, shown)
    local client = self.client
    if client.role ~= "thief" then
        client.glow = nil
        return
    end
    self.gauge_in = (self.gauge_in or 0) - dt
    if self.gauge_in <= 0 then
        self.gauge_in = GAUGE_EVERY
        self.falls = self.world.light:falls_on(shown.position, shown.height, self.world.entities.thief)
    end
    local glow = client.glow or self.falls
    glow = glow + (self.falls - glow) * math.min(1, dt * 16)
    if self.falls == 0 and glow < 0.02 then glow = 0 end
    client.glow = glow
end

-- He plays this one from now on. The rival is only a picture here: nothing on this side moves him but the snapshots.
function Duel:take_role(role)
    self.role, self.rival_role = role, role == "guard" and "thief" or "guard"
    local own, rival = self.world.entities[role], self.world.entities[self.rival_role]
    if not own:has("CharacterController") then own:add("CharacterController", self.controllers[role]) end
    if rival:has("CharacterController") then rival:remove("CharacterController") end
    -- He sees what his character's eye sees, as in the game for one: its fog of war with its settings (docs/FogOfWar.md). A
    -- Perception makes the rival a character to it, who is not drawn where he cannot be seen.
    if rival:has("FogOfWar") then rival:remove("FogOfWar") end
    if not own:has("FogOfWar") then own:add("FogOfWar", {}) end
    if own:has("Perception") then own:remove("Perception") end
    if not rival:has("Perception") then rival:add("Perception", {}) end
end

-- Behind him and over his right shoulder; pulled in by a wall at once, back out slowly (as Scripts/Player.lua).
function Duel:update_camera(dt, shown)
    if not self.camera then return end
    local yaw, pitch = math.rad(shown.yaw), math.rad(shown.pitch)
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
