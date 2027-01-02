-- The duel, guard against thief, two players over the network (docs/Multiplayer.md). One script for both ends: with
-- PenumbraRuntime --server it runs the match (Server.lua), with --connect it is one player (Client.lua): his camera, over
-- the shoulder from behind, his HUD, and either the keyboard or a bot (--bot) at the controls.
--
-- Controls, the keys of the game for one: WASD move, Shift run, Alt + Shift sprint, C crouch / stand up, Space jump, Q / E held lean
-- (standing still), mouse look, left mouse the guard's sword or the thief's blackjack, F take, leave by an exit, a lamp's switch, held:
-- stash, put a torch out or light it, fill the lamp; the guard: left mouse with the lamp in his hand sets it down, F takes it up, G puts it
-- out, held: lights it, R locks or unlocks a shut door; the thief: F held at a locked door picks it, right mouse held raises the crossbow, left mouse shoots; 1 2 3 and Enter the thief's order; Esc release the mouse (a click takes it back). The mouse turns the view exactly as in the game for one (Scripts/Player.lua).
local Avatar = require("Scripts/Pvp/Avatar")
local Client = require("Scripts/Pvp/Client")
local Hands = require("Scripts/Pvp/Hands")
local Hud = require("Scripts/Pvp/Hud")
local Lean = require("Scripts/Shared/Lean")
local LightGem = require("Scripts/LightGem")
local Rules = require("Scripts/Pvp/Rules")
local Server = require("Scripts/Pvp/Server")
local ShoulderCamera = require("Scripts/Shared/ShoulderCamera")
local Stage = require("Scripts/Pvp/Stage")
local World = require("Scripts/Pvp/World")

local Duel = { Properties = { camera_distance = 3.2 } }

local LONGEST_FRAME = 0.0999 -- seconds
local GAUGE_EVERY = 0.05   -- seconds between readings of the light that falls on him

function Duel:on_create()
    self.world = World.new()
    self.camera = scene.find("Camera")
    self.view = ShoulderCamera.new(self.camera, self.camera_distance)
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
        self.stage.on_step = function(role) self.avatars[role]:step_heard() end
        self.client.on_role = function(role) self:take_role(role) end
    end
end

function Duel:on_update(dt)
    -- All the doors' light before the first word over the network: a door a frame kept a slow machine silent for a second or two
    -- at a time just while the players were connecting, and they gave up.
    while not self.world.doors:prepare() do end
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
        rival:show(client.rival ~= nil)
        if not client.rival then rival.last = nil end -- he comes back where he is, not from where he went
        if client.rival then rival:update(dt, client.rival, Rules.degrees(client.rival.yaw), client.rival.pose) end
        local doors = self.world.doors
        if client.previous.doors then doors:pose(client.previous.doors, client.state.doors, math.min(client.pending / Rules.TICK, 1)) end
        doors:light()
        local flame, level, foot = client:shown_lamp(shown)
        self.world.lamp:set(flame, level, foot)
        self:carry(client, own, rival)
        self:darken(own, client.role, shown, shown.yaw)
        if client.rival then self:darken(rival, self.rival_role, client.rival, Rules.degrees(client.rival.yaw)) end
        self.stage:update(client)
        self.stage:walk(client)
        self:read_light(dt, shown)
        local own_entity = self.world.entities[client.role]
        self.view:update(dt, own_entity, shown.position, shown.height, shown.yaw, shown.pitch, shown.lean)
        own_entity:set("FogOfWar", { Lean = shown.lean }) -- the eye he sees with leans out too
    end
    Hud.draw(client, shown)
end

-- What the two have in their hands.
function Duel:carry(client, own, rival)
    local hands, aims = client.state.hands, client.controls.source.mouse_button("Right") and not client:is_asleep()
    if client.role == "guard" then
        own:carry(hands and hands.lamp and "lamp" or "sword", client.snapshot.lamp and client.snapshot.lamp.level > 0, Hands.busy(client.state) or client.state.turn ~= nil)
        own:wear((hands and hands.helmet or 0) > 0)
        if client.rival then rival:carry(client.rival.handling and "crossbow" or "blackjack") end
    else
        own:carry(aims and "crossbow" or "blackjack")
        local lamp = client.rival_lamp
        if client.rival then rival:wear(client.rival.helmet == true) end
        if client.rival and lamp then rival:carry(lamp.held and "lamp" or "sword", lamp.level > 0, client.rival.handling) end
    end
end

-- Draws somebody as black as the server takes him to be where he stands (Sight.lua), by the lights as this one sees them.
function Duel:darken(avatar, role, shown, yaw)
    avatar:darken(self.world.light:blackness(shown.position, shown.height, self.world.entities[role], Lean.right(yaw) * (shown.lean or 0)))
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
        self.falls = self.world.light:falls_on(shown.position, shown.height, self.world.entities.thief, Lean.right(shown.yaw) * shown.lean)
    end
    client.glow = LightGem.follow(client.glow or self.falls, self.falls, dt)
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

return Duel
