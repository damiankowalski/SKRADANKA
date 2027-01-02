-- One player's end of the duel (docs/Multiplayer.md). His own character is predicted: it moves the moment he presses a key,
-- by the same Move.step the server uses, and when a snapshot shows the server got somewhere else, the client takes the
-- server's state and plays the inputs it has sent since over it again. Where he looks is never predicted nor corrected: his
-- view follows his mouse every frame, as in the game for one, and the server takes it as it comes. The rival is shown where he was INTERPOLATION
-- seconds ago, between two snapshots that have both arrived.
local Bolt = require("Scripts/Pvp/Bolt")
local Controls = require("Scripts/Pvp/Controls")
local Doors = require("Scripts/Pvp/Doors")
local Flash = require("Scripts/Pvp/Flash")
local Hands = require("Scripts/Pvp/Hands")
local Lamp = require("Scripts/Pvp/Lamp")
local Locks = require("Scripts/Pvp/Locks")
local Move = require("Scripts/Pvp/Move")
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")
local Shop = require("Scripts/Pvp/Shop")

local Client = {}
Client.__index = Client

local SERVER = 1              -- net.send's peer
local INTERPOLATION = 0.1     -- seconds: three snapshots, so one may be lost or late
local LATEST = 0.5            -- seconds: a step further ahead of the picture than this is not waited for
local RESEND = 10             -- every packet carries this many of the newest inputs again
local TARGET_MARGIN = 2       -- inputs waiting on the server at the worst moment of the last MARGIN_WINDOW snapshots
local MARGIN_WINDOW = 15
local JUMP_BELOW = -3         -- further behind than this: skip ahead instead of running faster
local SETTLE = 0.1            -- seconds, and a round trip, after skipping ahead before he judges again
local MAX_RATE = 0.05         -- the client's clock runs up to this much faster or slower to keep the margin
local SNAP = 1.5              -- metres: a correction bigger than this is a new place, not smoothed
local SMOOTHING = 12          -- per second: how fast the picture catches up with a correction
local MOUSE_SENSITIVITY = 0.12 -- degrees a count (Scripts/Player.lua)
local COMING_BACK = Rules.rejoin_time + 10 -- seconds he tries to get his connection back: the server waits no longer
local SAME = 1e-4             -- metres: below this the prediction was right

function Client.new(world, source, wanted_role)
    return setmetatable({
        world = world, controls = Controls.new(source), yaw = 0, pitch = 0, wanted_role = wanted_role, status = "connecting", role = nil,
        seq = 0, history = {}, state = nil, previous = nil, pending = 0, rate = 1, margins = {}, jumped_to = 0, settled = 0, lost = 0,
        ticks_before = 0, token = nil, gone_since = nil,
        snapshot = nil, buffer = {}, clock = 0, offset = nil, smooth = vec3(0, 0, 0), rival = nil,
        order = 0, heard = {}, blood = nil, events = {}, coming = {}, loot = nil, loot_round = nil, result = nil, seat = nil, basket = {}, ready = false, kit = nil,
        stats = { corrections = 0, max_error = 0, snaps = 0, skipped = 0, snapshots = 0 },
    }, Client)
end

-- As at the start: what comes next is all he knows. The bots' clock goes on.
function Client:start_over()
    self.ticks_before = self.ticks_before + self.seq
    self.seq, self.history, self.state, self.previous, self.pending, self.rate = 0, {}, nil, nil, 0, 1
    self.margins, self.jumped_to, self.settled, self.lost = {}, 0, 0, 0
    self.snapshot, self.newest_snapshot, self.place, self.buffer, self.offset, self.rival = nil, nil, nil, {}, nil, nil
    self.smooth, self.heard, self.coming = vec3(0, 0, 0), {}, {}
end

function Client:is_frozen(seq)
    local s = self.snapshot
    return s.tick + (seq - s.ack) < s.frozen_until -- the server's tick when this input's turn comes
end

-- The moment of the server's time at which he is being shown the rival, for a blow (Server:seen).
function Client:seen() return Protocol.seen(self.rival and self.rival.tick or self.snapshot.tick) end

-- What his own movement depends on at an input's turn (Move.how), as far as the last snapshot tells. The server reckons alike.
function Client:how(seq, state, input)
    local s = self.snapshot
    local tick, frozen = s.tick + (seq - s.ack), self:is_frozen(seq)
    local busy = s.phase == "playing" and not frozen and state.grounded ~= false and tick >= s.effects.stun_until
        and input.buttons & (Protocol.USE | Protocol.LAMP | Protocol.ITEM | Protocol.GEAR) ~= 0
        and self.world:held_for(state.position, self.role, state.spent and input.buttons & ~Protocol.USE or input.buttons,
            self:knows(state.doors, state.hands, state.locks), state.hands) ~= nil
    return Move.how(tick, s.effects, frozen, busy or state.turn ~= nil or Hands.busy(state))
end

-- What he knows of the things F is for (World:door_first).
function Client:knows(doors, hands, locks)
    local s, lamp = self.snapshot, nil
    hands = hands or self.state.hands
    if s.lamp and self.role == "thief" then
        lamp = { at = not s.lamp.held and s.lamp.at or nil, lit = s.lamp.level > 0 }
    elseif s.lamp then
        lamp = { at = hands.at, lit = s.lamp.level > 0, fuel = s.lamp.fuel }
    end
    return { doors = doors, locks = locks or self.state.locks, bells = s.bells, strong = s.strong, lights = s.lights, broken = s.broken, gone = s.gone, private = s.private, loot = self.loot_round == s.round and self.loot or {}, lamp = lamp }
end

-- The state after an input's turn: the doors first, his hand on one among them, then what his hands hold, then he himself (as
-- Server:step). Second: what he did now, "doorOpen" or Hands.step's. A shut door the thief cannot know to be open: his waits for the
-- server's word, which comes a round trip later; were it to swing and fall back, that would show him what is behind a locked one.
function Client:advance(seq, state, input)
    local s, world = self.snapshot, self.world
    local use, last = input.buttons & Protocol.USE ~= 0, self.history[seq - 1]
    local before = last and last.input.buttons or 0
    local pressed = { use = use and before & Protocol.USE == 0, strike = input.buttons & ~before & Protocol.STRIKE ~= 0,
        lamp = input.buttons & ~before & Protocol.LAMP ~= 0,
        key = input.buttons & ~before & Protocol.KEY ~= 0, item = input.buttons & ~before & Protocol.ITEM ~= 0 }
    local held = { position = state.position, height = state.height, lean = state.lean, yaw = state.yaw, grounded = state.grounded, spent = use and state.spent }
    local doors, did, locks, turn = state.doors, nil, state.locks or 0, nil
    local free = s.phase == "playing" and not self:is_frozen(seq) and state.grounded ~= false and s.tick + (seq - s.ack) >= s.effects.stun_until
    local knows = self:knows(doors, state.hands, locks)
    local door = pressed.use and free and not state.turn and world:door_first(state.position, self.role, knows)
    if self.role == "guard" then
        local turned
        turn, turned = Locks.step(world, state, pressed, free, knows, door)
        if turned then
            locks = Locks.set(locks, turned.door, turned.locked)
            door = turned.opens and turned.door or nil
        elseif turn then
            door = nil
            if not state.turn then held.spent = use end
        end
        if turn or state.turn then pressed = {} end
    elseif door and Locks.shut(doors, door) then
        held.spent, pressed.use = not Locks.known(knows, door), false
        door = nil
    end
    if door then
        if Doors.at(doors, door) == 0 then did = "doorOpen" end
        doors, held.spent, locks = world.doors:work(doors, door, state.position), true, Locks.set(locks, door, false)
        pressed.use = false
    end
    doors = world.doors:step(doors, { state.position, self.rival and self.rival.position })
    world.doors:pose(doors)
    local hands, done = Hands.step(world, self.role, state, input.buttons, pressed, free, self:knows(state.doors, state.hands, state.locks))
    held.hands, held.doors, held.locks, held.turn = hands, doors, locks, turn
    if done == "up" then held.spent = true end
    local after = Move.step(world.entities[self.role], self.role, state, input, self:how(seq, held, input))
    after.doors, after.spent, after.hands, after.locks, after.turn = doors, held.spent, hands, locks, turn
    return after, did or done
end

-- Without his senses, at the newest input's turn.
function Client:is_asleep()
    local s = self.snapshot
    return s.phase == "playing" and s.tick + (self.seq - s.ack) < s.effects.stun_until
end

-- How much of his picture a flash has taken, 0 to 1, at the newest input's turn.
function Client:blinded()
    local s = self.snapshot
    if s.phase ~= "playing" then return 0 end
    local left = (s.effects.blind_until or 0) - (s.tick + (self.seq - s.ack))
    return math.max(0, math.min(1, left / Rules.ticks(Rules.flash_clears)))
end

function Client:own_pose()
    local private = self.snapshot.private
    if private and private.wounds >= Rules.deadly_wounds then return "dead" end
    if self:is_asleep() then return "stunned" end
    return (self.snapshot.working > 0 or private and private.stashing > 0) and "stashing" or "normal"
end

-- The thief's order: 1, 2 and 3 mark a target or take the mark off, Enter sends it.
function Client:choose_keys()
    if self.role ~= "thief" or self.snapshot.phase ~= "choosing" then return end
    for i = 1, Protocol.TARGETS do
        local bit = 1 << (i - 1)
        local pressed = self.controls.source.key_pressed
        if (pressed(tostring(i)) or pressed("Keypad" .. i)) and (self.order & bit ~= 0 or Protocol.count(self.order, Protocol.TARGETS) < Rules.order_size) then
            self.order = self.order ~ bit
        end
    end
    if (self.controls.source.key_pressed("Enter") or self.controls.source.key_pressed("KeypadEnter")) and Protocol.count(self.order, Protocol.TARGETS) == Rules.order_size then
        net.send(SERVER, Protocol.choose(self.order), true)
    end
end

-- The shop: a number takes one more of a thing, 5 and 6 a ready set, Backspace puts all back, Enter ends it. The server is told of every
-- change, so that it has what he chose when the time is up.
function Client:shop_keys()
    if self.snapshot.phase ~= "shopping" or self.ready then return end
    local pressed, basket = self.controls.source.key_pressed, self.basket
    local function key(name) return pressed(name) or pressed("Keypad" .. name) end
    for i = 1, #Shop.ITEMS[self.role] do if key(tostring(i)) then basket = Shop.add(self.role, basket, i) or basket end end
    for i, set in ipairs(Shop.SETS[self.role]) do if key(tostring(Shop.MOST_ITEMS + i)) then basket = set.basket end end
    if pressed("Backspace") then basket = {} end
    self.ready = pressed("Enter") or pressed("KeypadEnter")
    if basket ~= self.basket or self.ready then net.send(SERVER, Protocol.shop(basket, self.ready), true) end
    self.basket = basket
end

-- His view after this frame's way of the mouse: the same reckoning as Player:update_look. Without his senses it stays.
function Client:look()
    local dx, dy = self.controls.source.mouse_delta()
    if self:is_asleep() then return end
    self.yaw = self.yaw - dx * MOUSE_SENSITIVITY
    self.pitch = math.max(Rules.pitch_min, math.min(Rules.pitch_max, self.pitch - dy * MOUSE_SENSITIVITY))
end

-- Turned to where a state looks: at the start, and wherever he is put.
function Client:face(state) self.yaw, self.pitch = Rules.degrees(state.yaw), Rules.degrees(state.pitch) end

function Client:step()
    self.seq = self.seq + 1
    local state = self.state
    if self.controls.source.think then -- a bot is asked once a tick
        self.controls.source.think(self:view())
        self.heard = {}
        self:look()
    end
    local input = { buttons = self.controls:take(), yaw = Rules.units(self.yaw) % Rules.UNITS, pitch = Rules.units(self.pitch), seen = self:seen() }
    self.previous = state
    local did = nil
    self.state, did = self:advance(self.seq, state, input)
    if did == "threw" or did == "bombed" then
        self.events[#self.events + 1] = { name = did, own = true, grenade = Flash.start(self.world.entities[self.role], { position = state.position, height = state.height,
            lean = state.lean, yaw = input.yaw, pitch = input.pitch }, did == "bombed") }
    elseif did == "doorOpen" or did == "shot" then
        self.events[#self.events + 1] = { name = did, level = did == "shot" and Rules.noise.shot or Doors.OPEN_NOISE, direction = vec3(0, 0, 0), muffling = 0,
            bolt = did == "shot" and Bolt.start(self.world.entities[self.role], { position = state.position, height = state.height, lean = state.lean,
                yaw = input.yaw, pitch = input.pitch }) or nil }
    end
    self.history[self.seq] = { input = input, state = self.state }
    if playtest.enabled() then
        local p = self.state.position
        playtest.record({ type = "own", seq = self.seq, at = { p.x, p.y, p.z }, yaw = self.state.yaw, clock = net.clock(),
            round = self.snapshot.round, phase = self.snapshot.phase })
    end
end

function Client:send_inputs()
    local first, inputs = nil, {}
    for seq = math.max(1, self.seq - RESEND + 1), self.seq do
        local entry = self.history[seq]
        if entry then
            first = first or seq
            inputs[#inputs + 1] = entry.input
        elseif first then
            first, inputs = nil, {} -- a gap (skipped ahead): only what follows it is one run of numbers
        end
    end
    if first then net.send(SERVER, Protocol.inputs(first, inputs), false) end
end

local function differs(a, b)
    return a.position:distance(b.position) > SAME or math.abs(a.fall - b.fall) > SAME or math.abs(a.height - b.height) > SAME
        or math.abs((a.lean or 0) - (b.lean or 0)) > SAME or a.grounded ~= b.grounded
        or a.yaw ~= b.yaw or a.pitch ~= b.pitch
end

function Client:reconcile(s)
    local place = s.round .. s.role .. tostring(s.phase == "waiting")
    if self.place ~= place then
        -- Put at the start. What he sent before he knew looks the old way: the server passes over it
        -- (Server:view_of), and so does what is played again here.
        for seq = s.ack + 1, self.seq do
            local later = self.history[seq]
            if later then later.input.yaw, later.input.pitch = s.own.yaw, s.own.pitch end
        end
        self:face(s.own)
    end
    self.place = place
    local entry = self.history[s.ack]
    for seq in pairs(self.history) do
        if seq <= s.ack and seq <= self.seq - RESEND then self.history[seq] = nil end
    end
    if not self.state then
        self.state, self.previous = s.own, s.own
        return
    end
    local moved_only = entry and not differs(entry.state, s.own) -- only a door stands otherwise than he thought
    if moved_only and entry.state.doors == s.own.doors and entry.state.locks == s.own.locks and Locks.same(entry.state.turn, s.own.turn) and entry.state.spent == s.own.spent and Hands.same(entry.state.hands, s.own.hands) then return end
    if s.ack == 0 then -- the server has not had an input yet
        self.state, self.previous = s.own, s.own
        return
    end

    local before = self.state.position
    local state, previous = s.own, s.own
    for seq = s.ack + 1, self.seq do
        local later = self.history[seq]
        if later then
            previous = state
            state = self:advance(seq, state, later.input)
            later.state = state
        end
    end
    self.state, self.previous = state, previous
    if entry then entry.state = s.own end

    local moved = before - state.position
    local size = moved:length()
    if size > SNAP then
        self.stats.snaps = self.stats.snaps + 1
        self.smooth = vec3(0, 0, 0)
    else
        self.smooth = self.smooth + moved
    end
    if entry and not (moved_only and size < SAME) then
        self.stats.corrections = self.stats.corrections + 1
        if size <= SNAP then self.stats.max_error = math.max(self.stats.max_error, size) end
        playtest.record({ type = "correction", ack = s.ack, size = size, phase = s.phase, clock = net.clock() })
    end
end

-- Keeps the inputs arriving just before their turn: the clock runs a little faster or slower, or skips when far behind.
function Client:skip(ticks)
    self.seq = self.seq + ticks
    self.jumped_to = self.seq
    self.settled = self.clock + (self.rtt or 0) / 1000 + SETTLE -- what the server says until then is of before
    self.margins = {}
    self.stats.skipped = self.stats.skipped + ticks
end

function Client:keep_ahead(s)
    if s.ack == 0 or s.ack < self.jumped_to or self.clock < self.settled then return end
    local margins = self.margins
    margins[#margins + 1] = s.margin
    if #margins > MARGIN_WINDOW then table.remove(margins, 1) end
    local worst = math.huge
    for _, margin in ipairs(margins) do worst = math.min(worst, margin) end
    if worst < JUMP_BELOW and #margins >= 3 then
        local skip = TARGET_MARGIN - worst
        return self:skip(skip)
    end
    self.rate = 1 + math.max(-MAX_RATE, math.min(MAX_RATE, (TARGET_MARGIN - worst) * 0.01))
end

function Client:on_snapshot(s)
    if self.snapshot and s.tick <= self.snapshot.tick then return end
    local last = self.snapshot
    self.snapshot = s
    if self.role ~= s.role or not last then -- the roles swap after a round
        self.role = s.role
        if self.on_role then self.on_role(s.role) end
    end
    self.stats.snapshots = self.stats.snapshots + 1
    self:reconcile(s)
    self.newest_snapshot = s
    if s.phase == "choosing" and (not last or last.phase ~= "choosing") then self.order = 0 end
    if s.phase == "shopping" and (not last or last.phase ~= "shopping") then self.basket, self.ready = {}, false end
    if s.phase == "playing" and (not last or last.phase ~= "playing" or last.round ~= s.round) then self.kit = s.own.hands end -- what he begins with
    if not last or last.phase ~= s.phase or last.round ~= s.round then self.phase_since = self.clock end

    local arrived = s.tick * Rules.TICK - self.clock
    if not self.offset or math.abs(arrived - self.offset) > 0.25 then self.offset = arrived end
    self.offset = self.offset + (arrived - self.offset) * 0.1
    if last and last.round ~= s.round then self.buffer = {} end -- back at the start: nobody walked there
    -- Also when he is not to be seen: the moment he went is shown when its turn comes, and where he comes back he has not slid to.
    self.buffer[#self.buffer + 1] = { time = s.tick * Rules.TICK, state = s.rival, lamp = s.lamp }
    while #self.buffer > 60 do table.remove(self.buffer, 1) end
end

function Client:on_message(data)
    local kind = Protocol.kind(data)
    if kind == "snapshot" and self.role then
        local s = Protocol.decode_snapshot(data)
        if s then self:on_snapshot(s) end
    elseif kind == "welcome" or kind == "refused" then
        local answer = Protocol.decode_answer(data)
        if answer and answer.role and self.status ~= "playing" then
            if self.role then self:start_over() end
            self.role, self.seat, self.token, self.status, self.gone_since = answer.role, answer.seat, answer.token, "playing", nil
            playtest.record({ type = "joined", role = self.role, clock = net.clock() })
            log.info("playing the", self.role)
        elseif answer and answer.refused then
            self.status, self.why = "refused", answer.refused
            log.error("the server refused us:", answer.refused)
        end
    elseif kind == "event" then
        local event = Protocol.decode_event(data)
        self.events[#self.events + 1] = event
    elseif kind == "bolt" then
        local bolt = Protocol.decode_bolt(data)
        if bolt then self.events[#self.events + 1] = { name = "bolt", bolt = { at = bolt.at, velocity = bolt.velocity, age = 0, who = self.world.entities.thief } } end
    elseif kind == "grenade" then
        local grenade = Protocol.decode_grenade(data)
        if grenade then
            grenade.who = self.world.entities.thief
            self.events[#self.events + 1] = { name = "grenade", grenade = grenade }
        end
    elseif kind == "sound" then
        local sound = Protocol.decode_sound(data)
        local coming = sound and not sound.own and sound.name:sub(1, 4) == "step"
        local list = coming and self.coming or self.events
        list[#list + 1] = sound
        if sound and not sound.own then self.heard[#self.heard + 1] = sound end
    elseif kind == "layout" then
        local round, loot = Protocol.decode_layout(data)
        if round then
            self.loot_round, self.loot, self.result, self.blood = round, loot, nil, nil
            self.events[#self.events + 1] = { name = "layout" }
        end
    elseif kind == "result" then
        self.result = Protocol.decode_result(data)
        if self.result then
            self.last_result = self.result.winner
            playtest.record({ type = "seen_result", winner = self.result.winner, rounds = self.result.rounds })
            log.info("the match is over: winner", self.result.winner)
        end
    end
end

-- In a match he tries to come back to it; the server keeps his place for a while.
function Client:lose_connection()
    self.gone_since = self.gone_since or self.clock
    if self.token and not self.result and self.clock - self.gone_since < COMING_BACK and net.reconnect() then
        if self.status ~= "returning" then log.warn("the connection is gone: trying again") end
        self.status = "returning"
        return
    end
    self.status = self.role and "disconnected" or "unreachable"
    log.warn("connection closed:", self.status)
end

function Client:poll()
    for _, event in ipairs(net.poll()) do
        if event.type == "connected" then
            net.send(SERVER, Protocol.hello(self.wanted_role, tostring(game.get("match_code", "")), self.token), true)
        elseif event.type == "disconnected" then
            if self.status ~= "refused" then self:lose_connection() end
        else
            self:on_message(event.data)
        end
    end
    -- After a stutter many come at once: only the last tells how far behind he is now.
    if self.newest_snapshot then self:keep_ahead(self.newest_snapshot) end
    self.newest_snapshot = nil
end

-- The rival's steps are heard when his feet are shown to fall, not before: seen or not, so that the sound does not tell which.
function Client:hear_steps()
    local shown = self.offset and (self.clock + self.offset - INTERPOLATION) / Rules.TICK or math.huge
    while self.coming[1] do
        local early = shown == math.huge and 0 or (self.coming[1].tick - shown) % 65536
        if early > 0 and early < LATEST / Rules.TICK then return end
        self.events[#self.events + 1] = table.remove(self.coming, 1)
    end
end

-- The rival between the two snapshots around the moment shown.
function Client:interpolate_rival()
    local buffer = self.buffer
    self.rival_lamp = nil
    if #buffer == 0 or not self.offset then
        self.rival = nil
        return
    end
    local time = self.clock + self.offset - INTERPOLATION
    while #buffer > 2 and buffer[2].time <= time do table.remove(buffer, 1) end
    local a, b = buffer[1], buffer[2] or buffer[1]
    if time >= b.time then a = b end
    if a.lamp then -- the guard's, as the thief is told of it: seen also where the guard himself is not
        local next_lamp = b.lamp and b.lamp.held and a.lamp.held and b.lamp or a.lamp
        local part = b.time > a.time and math.max(0, math.min(1, (time - a.time) / (b.time - a.time))) or 0
        self.rival_lamp = { at = a.lamp.at:lerp(next_lamp.at, part), held = a.lamp.held, level = a.lamp.level }
    end
    if not a.state then
        self.rival = nil
        return
    end
    if not b.state then b = a end
    local t = b.time > a.time and math.max(0, math.min(1, (time - a.time) / (b.time - a.time))) or 0
    self.rival = {
        position = a.state.position:lerp(b.state.position, t),
        height = a.state.height + (b.state.height - a.state.height) * t,
        lean = a.state.lean + (b.state.lean - a.state.lean) * t, grounded = b.state.grounded,
        yaw = (a.state.yaw + Rules.turn(a.state.yaw, b.state.yaw) * t) % Rules.UNITS,
        pose = b.state.pose, blows = b.state.blows, handling = b.state.handling, helmet = b.state.helmet,
        tick = (a.time + (b.time - a.time) * t) / Rules.TICK,
    }
    if playtest.enabled() and self.snapshot.phase == "playing" then
        local p = self.rival.position
        playtest.record({ type = "rival", time = math.max(a.time, math.min(b.time, time)), at = { p.x, p.y, p.z }, clock = net.clock() })
    end
end

-- What the player sees, for a bot.
function Client:view()
    local s = self.snapshot
    return { role = self.role, own = self.state, doors = self.state.doors, knows = self:knows(self.state.doors), rival = not self.hidden and self.rival or nil, phase = s.phase,
        frozen = self:is_frozen(self.seq), asleep = self:is_asleep(), blind = self:blinded() >= 1, pause = s.pause, tick = self.ticks_before + self.seq, round = s.round, time_left = s.time_left,
        private = s.private, gone = s.gone, lights = s.lights, broken = s.broken, heard = self.heard, blood = self.blood, working = s.working, hands = self.state.hands, lamp = self.role == "thief" and self.rival_lamp or nil, loot = self.loot_round == s.round and self.loot or {}, world = self.world, order = self.order, ready = self.ready }
end

-- lost: seconds that passed beside dt, in a frame too long to be played. The server has gone on without him, so he does not
-- play them late: his next input is for now.
function Client:update(dt, lost)
    self.clock = self.clock + dt + (lost or 0)
    self.events = {}
    self:poll()
    if self.status ~= "playing" or not self.snapshot then return end
    while #self.heard > 32 do table.remove(self.heard, 1) end
    self.controls:frame()
    if not self.controls.source.think then self:look() end
    self:choose_keys()
    self:shop_keys()
    self:interpolate_rival()
    self:hear_steps()
    self.pending = self.pending + dt * self.rate
    self.lost = self.lost + (lost or 0)
    local skip = math.floor(self.lost / Rules.TICK)
    if skip > 0 then
        self.lost = self.lost - skip * Rules.TICK
        self:skip(skip)
    end
    local ticks = 0
    while self.pending >= Rules.TICK do
        self.pending = self.pending - Rules.TICK
        self:step()
        ticks = ticks + 1
    end
    if ticks > 0 then
        self:send_inputs()
        net.flush()
    end
    self.smooth = self.smooth * math.exp(-dt * SMOOTHING)
end

-- His own character as drawn: between the last two ticks, a correction easing in; the view as it is now.
function Client:shown()
    if not self.state then return nil end
    local a, b, t = self.previous, self.state, math.min(self.pending / Rules.TICK, 1)
    if a.position:distance(b.position) > SNAP then a = b end
    return {
        position = a.position:lerp(b.position, t) + self.smooth,
        height = a.height + (b.height - a.height) * t,
        lean = (a.lean or 0) + ((b.lean or 0) - (a.lean or 0)) * t, grounded = b.grounded,
        yaw = self.yaw, pitch = self.pitch, -- degrees
    }
end

-- The guard's lamp as it is drawn: its flame, how brightly it burns, and its foot where it stands. Nil: he knows of none.
function Client:shown_lamp(shown)
    if self.role == "thief" then
        local lamp = self.rival_lamp
        if not lamp then return nil end
        return lamp.held and lamp.at or Lamp.flame(lamp.at), lamp.level, not lamp.held and lamp.at or nil
    end
    local hands, lamp = self.state.hands, self.snapshot.lamp
    if not lamp or not hands or not hands.lamp and not hands.at then return nil end
    if hands.at then return Lamp.flame(hands.at), lamp.level, hands.at end
    return Lamp.held(self.world, { position = shown.position, height = shown.height, yaw = Rules.units(shown.yaw) }), lamp.level
end

function Client:record_end()
    local s = self.stats
    playtest.record({ type = "end", role = self.role, status = self.status, winner = self.last_result, corrections = s.corrections,
        max_error = s.max_error, snaps = s.snaps, skipped = s.skipped, snapshots = s.snapshots, rtt = self.rtt, stats = net.stats() })
end

return Client
