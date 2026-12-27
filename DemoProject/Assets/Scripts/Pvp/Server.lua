-- The duel's server (docs/Multiplayer.md): it alone moves both players, from the inputs they send, and decides catches and
-- the end of a round. Clients are never believed about where they are.
--
-- Every tick each player moves by exactly one input: the next in sequence. One that has not come in time is played as the
-- last one again and is too late from then on, so nobody gains by sending more, or later. Clients run a little ahead so
-- their inputs are here when their turn comes; `margin` in the snapshots tells them how far.
--
-- A grab is judged against the thief as the guard saw him when he pressed: his client says which moment that was, the server
-- looks up where the thief was then in its own records, and never further back than Rules.catch_rewind.
--
-- Game values: rounds (0: for ever, else the server quits after so many), round_time, catch_rewind (0: judge by the present),
-- turn_speed (degrees a second, for both), turn_free (a player may change it: practice on one's own computer only).
local Move = require("Scripts/Pvp/Move")
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")

local Server = {}
Server.__index = Server

local SNAPSHOT_EVERY = 2      -- ticks
local MAX_AHEAD = 60          -- inputs further ahead of their turn than this are thrown away
local TRIM_ABOVE, TRIM_TO = 20, 3 -- a player this many inputs ahead is brought back to the newest few
local REPEAT_TICKS = 15       -- a silent player goes on as he did for a quarter of a second, then stands
local HELLO_TIME = 5          -- seconds a connection has to say who it is
local MAX_BAD = 20            -- messages that make no sense before a connection is closed
local WAIT_TIME = 30          -- with rounds: seconds to wait for both players before giving up
local GOODBYE_TIME = 1        -- with rounds: seconds the last result is repeated before the server quits
local OTHER = { guard = "thief", thief = "guard" }

function Server.new(world) -- world: entities = { guard, thief }, spawns = { guard, thief } (states)
    return setmetatable({
        world = world, players = {}, peers = {}, tick = 0, pending = 0, phase = "waiting", result = "none", round = 0,
        time_left = 0, frozen_until = 0, swings = 0, waited = 0, finished = false,
        rounds = math.floor(game.get("rounds", 0)), round_time = game.get("round_time", Rules.round_time),
        rewind = Rules.rewind(), thief_was = {},
        turn = Rules.turn_units(game.get("turn_speed", Rules.turn_speed)), turn_free = game.get("turn_free", false) == true,
    }, Server)
end

function Server:reset(player)
    local spawn = self.world.spawns[player.role]
    player.state = { position = spawn.position, fall = 0, height = spawn.height, yaw = spawn.yaw, pitch = spawn.pitch }
    player.placed = self.tick
    player.cooldown = 0
end

function Server:start_round()
    self.phase, self.result = "playing", "none"
    self.round = self.round + 1
    self.time_left = self.round_time
    self.frozen_until = self.tick + math.floor(Rules.countdown / Rules.TICK)
    self.thief_was = {}
    for _, player in pairs(self.players) do self:reset(player) end
    playtest.record({ type = "round", round = self.round, tick = self.tick, round_time = self.round_time, rewind = self.rewind })
    log.info("round", self.round, "starts")
end

function Server:end_round(result)
    self.phase, self.result = "over", result
    self.over_time = 0
    self.frozen_until = 0xFFFFFFFF
    local played = self.round_time - self.time_left
    playtest.record({ type = "result", round = self.round, tick = self.tick, result = result, t = played, swings = self.swings,
        round_time = self.round_time })
    log.info("round", self.round, "over:", result, string.format("after %.1f s", played))
end

function Server:join(peer, hello)
    local role = hello.role
    if not role then role = not self.players.guard and "guard" or "thief" end
    local why = hello.version ~= Protocol.VERSION and "version" or (self.players[role] and "taken") or nil
    if why then
        net.send(peer.id, Protocol.refused(why), true)
        net.disconnect(peer.id)
        log.warn("refused a player:", why)
        return
    end
    local player = { role = role, peer = peer.id, inputs = {}, last = { buttons = 0, yaw = 0, pitch = 0 }, silent = 0, starved = 0, margin = 0, ack = 0 }
    self:reset(player)
    player.last.yaw, player.last.pitch = player.state.yaw, player.state.pitch
    peer.player = player
    self.players[role] = player
    net.send(peer.id, Protocol.welcome(role, self.turn_free), true)
    log.info(role, "joined")
end

function Server:leave(peer)
    local player = peer.player
    self.peers[peer.id] = nil
    if not player then return end
    self.players[player.role] = nil
    log.info(player.role, "left")
    if self.phase == "playing" then self:end_round("left") end
    if self.phase == "waiting" then self.waited = 0 end
end

function Server:take_inputs(player, first, inputs)
    local newest = first + #inputs - 1
    if not player.next then player.next, player.newest = newest, newest end
    for i, input in ipairs(inputs) do
        local seq = first + i - 1
        if seq >= player.next and seq <= player.next + MAX_AHEAD then
            player.inputs[seq] = input
            player.newest = math.max(player.newest, seq)
        elseif seq < player.next then
            player.newest = math.max(player.newest, seq)
        end
    end
end

function Server:on_message(peer, data)
    local kind = Protocol.kind(data)
    if kind == "hello" and not peer.player then
        local hello = Protocol.decode_hello(data)
        if hello then return self:join(peer, hello) end
    elseif kind == "turning" and peer.player and self.turn_free then
        local degrees = Protocol.decode_turning(data)
        if degrees then
            self.turn = Rules.turn_units(degrees)
            return
        end
    elseif kind == "inputs" and peer.player then
        local first, inputs = Protocol.decode_inputs(data)
        if first then return self:take_inputs(peer.player, first, inputs) end
    end
    peer.bad = peer.bad + 1
    if peer.bad == MAX_BAD then
        log.warn("closing a connection that makes no sense")
        net.disconnect(peer.id)
    end
end

function Server:poll(dt)
    for _, event in ipairs(net.poll()) do
        local peer = self.peers[event.peer]
        if event.type == "connected" then
            self.peers[event.peer] = { id = event.peer, bad = 0, age = 0 }
        elseif event.type == "disconnected" then
            if peer then self:leave(peer) end
        elseif peer then
            self:on_message(peer, event.data)
        end
    end
    for _, peer in pairs(self.peers) do
        peer.age = peer.age + dt
        if not peer.player and peer.age > HELLO_TIME and not peer.closing then
            peer.closing = true
            net.disconnect(peer.id)
        end
    end
end

-- The input whose turn it is.
function Server:next_input(player)
    if not player.next then return player.last end
    if player.newest - player.next > TRIM_ABOVE then -- after a stall: his inputs would stay late for ever
        local to = player.newest - TRIM_TO
        for seq = player.next, to - 1 do player.inputs[seq] = nil end
        player.next = to
    end
    local input = player.inputs[player.next]
    player.inputs[player.next] = nil
    if input then
        player.last, player.silent = input, 0
    else
        player.silent = player.silent + 1
        player.starved = player.starved + 1
        input = player.last
        -- A press is not repeated, and after a while he lets go of the keys.
        input = { buttons = player.silent > REPEAT_TICKS and 0 or input.buttons, yaw = input.yaw, pitch = input.pitch,
            seen = input.seen }
    end
    player.ack = player.next
    player.next = player.next + 1
    player.margin = player.newest - player.ack
    return input
end

-- An input made before the player knew that he had been put somewhere else still wants the old direction: not that one.
function Server:view_of(player, input)
    if not input.seen or Protocol.seen_age(self.tick, input.seen) <= self.tick - player.placed then return input end
    return { buttons = input.buttons, yaw = player.state.yaw, pitch = player.state.pitch, seen = input.seen }
end

-- Where the thief was on the guard's screen for an input, from the server's own records; and how many ticks ago that was, as
-- used and as the client said. What the client says only picks a record no older than the rule allows.
function Server:thief_seen(thief, input)
    local said = input.seen and Protocol.seen_age(self.tick, input.seen) or 0
    local age = math.max(0, math.min(said, self.rewind / Rules.TICK))
    local now = { position = thief.state.position, height = thief.state.height }
    local before = math.floor(self.tick - age)
    local a, b = self.thief_was[before], self.thief_was[before + 1] or now
    if age == 0 or not a then return now, 0, said end
    local t = self.tick - age - before
    return { position = a.position:lerp(b.position, t), height = a.height + (b.height - a.height) * t }, age, said
end

function Server:remember(thief)
    self.thief_was[self.tick] = { position = thief.state.position, height = thief.state.height }
    self.thief_was[self.tick - math.ceil(Rules.catch_rewind / Rules.TICK) - 2] = nil
end

-- Is there anything solid from one point to another, the two players apart?
function Server:blocked(from, to)
    local players = self.world.entities
    local offset = to - from
    local hit = physics.raycast(from, offset:normalized(), offset:length(), players.guard)
    if hit and hit.entity == players.thief then -- he may stand in front of where he was seen
        from = hit.point
        offset = to - from
        hit = offset:length() > 0.01 and physics.raycast(from, offset:normalized(), offset:length(), players.thief) or nil
        if hit and hit.entity == players.guard then hit = nil end
    end
    return hit ~= nil
end

-- Why the guard's hand does not reach the thief at `target` (position, height); nil when it does.
function Server:catch_fails(guard, target)
    local offset = target.position - guard.state.position
    local flat = vec3(offset.x, 0, offset.z)
    local distance = flat:length()
    if distance > Rules.catch_range or math.abs(offset.y) > 1.5 then return "far", distance end
    if distance > 0.1 then
        local yaw = Rules.units(math.deg(math.atan(-flat.x, -flat.z)))
        if math.abs(Rules.turn(guard.state.yaw, yaw)) > Rules.units(Rules.catch_angle) then return "behind", distance end
    end
    if distance > 0.1 then
        local from = guard.state.position + vec3(0, 1, 0)
        local to = target.position + vec3(0, math.min(1, target.height * 0.6), 0)
        if self:blocked(from, to) then return "wall", distance end
    end
    return nil, distance
end

function Server:try_catch(guard, thief, input)
    guard.cooldown = Rules.catch_cooldown
    self.swings = (self.swings + 1) % 256
    local seen, age, said = self:thief_seen(thief, input)
    local why, distance = self:catch_fails(guard, seen)
    local why_now, distance_now = self:catch_fails(guard, thief.state)
    playtest.record({ type = "catch", round = self.round, tick = self.tick, ok = why == nil, why = why, distance = distance,
        ok_now = why_now == nil, distance_now = distance_now, rewind = age * Rules.TICK, said = said * Rules.TICK })
    if not why then self:end_round("caught") end
end

function Server:step()
    self.tick = self.tick + 1
    local frozen = self.tick < self.frozen_until
    local grab = nil -- the guard's input with a grab in it
    for _, role in ipairs(Protocol.ROLES) do
        local player = self.players[role]
        if player then
            local input = self:next_input(player)
            input = self:view_of(player, input)
            player.state = Move.step(self.world.entities[role], role, player.state, input, { turn = self.turn, frozen = frozen })
            player.cooldown = math.max(0, player.cooldown - Rules.TICK)
            local pressed = input.buttons & Protocol.CATCH ~= 0
            if role == "guard" and pressed and not player.pressed and player.cooldown <= 0 then grab = input end
            player.pressed = pressed
            self.world.entities[role]:set_position(player.state.position)
        end
    end
    local guard, thief = self.players.guard, self.players.thief
    if self.phase == "waiting" then
        self.waited = self.waited + Rules.TICK
        if guard and thief and guard.next and thief.next then self:start_round() end
        if self.rounds > 0 and self.waited > WAIT_TIME then self:finish(3, "the players did not come") end
    elseif self.phase == "playing" and not frozen then
        self:record_tick(guard, thief)
        self:remember(thief)
        if grab then self:try_catch(guard, thief, grab) end
        if self.phase == "playing" then
            self.time_left = math.max(0, self.time_left - Rules.TICK)
            if self.time_left <= 0 then self:end_round("escaped") end
        end
    elseif self.phase == "over" then
        self.over_time = self.over_time + Rules.TICK
        if self.rounds > 0 and self.round >= self.rounds then
            if self.over_time > GOODBYE_TIME then self:finish(0) end
        elseif self.over_time > Rules.result_time then
            self.phase, self.waited, self.frozen_until = "waiting", 0, 0
        end
    end
    if self.tick % SNAPSHOT_EVERY == 0 then self:send_snapshots() end
end

function Server:record_tick(guard, thief)
    if not playtest.enabled() then return end
    local function row(p)
        return { p.ack, p.state.position.x, p.state.position.y, p.state.position.z, p.state.yaw, p.silent > 0 and 1 or 0 }
    end
    playtest.record({ type = "tick", tick = self.tick, clock = net.clock(), guard = row(guard), thief = row(thief) })
end

function Server:finish(code, why)
    if self.finished then return end
    self.finished = true
    if why then log.error(why) end
    local starved = {}
    for role, player in pairs(self.players) do starved[role] = player.starved end
    playtest.record({ type = "end", ticks = self.tick, starved = starved, turn = self.turn, stats = net.stats(), why = why })
    for id in pairs(self.peers) do net.disconnect(id) end
    net.flush()
    scene.quit(code)
end

function Server:send_snapshots()
    for role, player in pairs(self.players) do
        local rival = self.players[OTHER[role]]
        net.send(player.peer, Protocol.snapshot({
            tick = self.tick, phase = self.phase, result = self.result, round = self.round % 65536, time_left = self.time_left,
            frozen_until = self.frozen_until, swings = self.swings, turn = self.turn, ack = player.ack, margin = player.margin, own = player.state,
            cooldown = player.cooldown, rival = rival and rival.state or nil,
        }), false)
    end
end

function Server:update(dt)
    if self.finished then return end
    self:poll(dt)
    self.pending = self.pending + dt
    while self.pending >= Rules.TICK - 1e-6 and not self.finished do
        self.pending = self.pending - Rules.TICK
        self:step()
    end
    if not self.finished then net.flush() end
end

return Server
