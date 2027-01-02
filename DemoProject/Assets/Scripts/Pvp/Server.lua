-- The duel's server (docs/Multiplayer.md): it alone moves both players, from the inputs they send, and decides blows, loot
-- and the end of a round. Clients are never believed about where they are.
--
-- A match is two rounds (Rules.match_rounds) with the roles swapped. A round: the thief chooses his order ("choosing"), it is
-- played, and it ends with his death, his escape or the time ("over"). After the last one both scores are shown ("final").
--
-- Every tick each player moves by exactly one input: the next in sequence. One that has not come in time is played as the
-- last one again and is too late from then on, so nobody gains by sending more, or later. Clients run a little ahead so
-- their inputs are here when their turn comes; `margin` in the snapshots tells them how far.
--
-- A blow is judged against the other one as the striker saw him when he pressed: his client says which moment that was, the
-- server looks up where the other was then in its own records, and never further back than Rules.blow_rewind.
--
-- What a player may not know is not sent to him (send_snapshots, see_what_is_gone, end_round): the guard's messages are the
-- same whatever the thief chose and carries, and nobody's tell the first round's score.
--
-- A player whose connection is gone has Rules.rejoin_time to come back (hold, rejoin): everything stands still meanwhile, for
-- both. If he does not, the match ends and is the other one's. Who knows the match's code (game value match_code, none: anybody) is let in.
--
-- Game values: matches (0: for ever, else the server quits after so many), wait_time (with matches: seconds to wait for two players, 0: for ever), round_time, choose_time, timed (0: no countdown and no
-- choice: chance draws the order and the round runs at once), choose (1: the thief chooses even so, within choose_time), shop (1: both buy
-- before each round, "shopping", at most shop_time), blow_rewind (0: judge by the present), spawn_guard and spawn_thief ("x z yaw", for tests).
local Bolt = require("Scripts/Pvp/Bolt")
local Doors = require("Scripts/Pvp/Doors")
local Flash = require("Scripts/Pvp/Flash")
local Hands = require("Scripts/Pvp/Hands")
local Lamp = require("Scripts/Pvp/Lamp")
local Locks = require("Scripts/Pvp/Locks")
local Move = require("Scripts/Pvp/Move")
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")
local Shop = require("Scripts/Pvp/Shop")
local Sight = require("Scripts/Pvp/Sight")
local Steps = require("Scripts/Pvp/Steps")

local Server = {}
Server.__index = Server

local SNAPSHOT_EVERY = 2      -- ticks
local MAX_AHEAD = 60          -- inputs further ahead of their turn than this are thrown away
local TRIM_ABOVE, TRIM_TO = 20, 3 -- a player this many inputs ahead is brought back to the newest few
local REPEAT_TICKS = 15       -- a silent player goes on as he did for a quarter of a second, then stands
local HELLO_TIME = 5          -- seconds a connection has to say who it is
local MAX_BAD = 20            -- messages that make no sense before a connection is closed
local GUESSES, GUESS_TIME = 5, 60 -- wrong codes from one address before it has to wait, and seconds after which they are forgotten
local NOTE_EVERY = 10         -- seconds between two lines of the log about strangers, however many come
local WAIT_TIME = 30          -- with matches: seconds to wait for both players before giving up (game value wait_time)
local GOODBYE_TIME = 1        -- with matches: seconds the last result is up before the server quits
local LOOK_EVERY = 6          -- ticks between looks at what the guard sees is gone
local LOOK_FAR, LOOK_WIDE = 25, 50 -- metres, and degrees either side: about what his screen shows
local LIGHTS_EVERY = 12       -- ticks between looks at whether he can see that a light has changed
local DOORS_EVERY = 6         -- ticks between looks at whether he can see that a door has moved
local DOOR_NEAR = 3           -- metres: and this near to a doorway he always knows, for he may walk into the leaf
local LAMP_EVERY = 6          -- ticks between looks at whether he can see the guard's lamp, or what it lights
local LAMP_HOLD = 18          -- ticks he is told of it after he last could
local POUR_EVERY = 60         -- ticks between one gurgle of the oil and the next
local WRAP_EVERY = 80         -- and between one turn of the bandage and the next
local MARKS_AT_ONCE = 4       -- blood marks looked for with each snapshot
local LEANING_CHEST = 0.7     -- how far out the chest of one who leans is, of what his head is
local NEVER = 0xFFFFFFFF
local OTHER = Protocol.OTHER
local WAITS = { choosing = true, shopping = true, playing = true, over = true } -- the phases that wait for one who is gone

local function fresh_effects() return { stop_until = 0, slow_until = 0, slow = 100, pace = 100, stun_until = 0, blind_until = 0 } end

-- send(peer, data, reliable): net.send, or a test's.
function Server.new(world, send)
    return setmetatable({
        world = world, send = send or net.send, players = {}, peers = {}, tick = 0, pending = 0, phase = "waiting", round = 0, matches_played = 0,
        phase_time = 0, time_left = 0, frozen_until = 0, waited = 0, finished = false, scores = {}, was = { guard = {}, thief = {} },
        rewind = Rules.rewind(), code = tostring(game.get("match_code", "")), guesses = {}, notes = {}, noted = nil, age = 0, paused = false,
        matches = math.floor(game.get("matches", 0)), wait_time = game.get("wait_time", WAIT_TIME), round_time = game.get("round_time", Rules.round_time),
        choose_time = game.get("choose_time", Rules.choose_time), timed = game.get("timed", 1) ~= 0,
        chooses = game.get("timed", 1) ~= 0 or game.get("choose", 0) ~= 0,
        loot = {}, marks = {}, gone = 0, gone_seen = 0, sight = Sight.new(world), broken = 0, doors = world.doors.all_shut, door_by = {}, locks = 0, locked_first = 0, lamp = { fuel = 0, lit = false }, bolts = {}, flashes = {}, bells = 0, strong = 0,
        shops = game.get("shop", 0) ~= 0, shop_time = game.get("shop_time", Rules.shop_time),
        thief = { wounds = 0, order = 0, open = 0, used = 0, carried = 0, stashed = 0, loot = 0, stashing = 0 },
    }, Server)
end

function Server:reset(player)
    local spawn = self.world.spawns[player.role]
    player.state = { position = spawn.position, fall = 0, height = spawn.height, yaw = spawn.yaw, pitch = spawn.pitch, hands = Hands.full(player.role) }
    if player.role == "guard" then
        local has = player.state.hands.lamp
        self.lamp, self.bolts, self.flashes = { fuel = has and Rules.ticks(Rules.lamp_fuel) or 0, lit = has }, {}, {}
        player.lamp = { fuel = self.lamp.fuel, lit = has } -- as far as he knows
    else
        player.lamp, player.lamp_until = nil, 0
    end
    player.placed = self.tick
    player.pause, player.blows, player.effects = 0, 0, fresh_effects()
    player.velocity, player.stashing, player.working, player.working_on = vec3(0, 0, 0), 0, 0, nil
    player.marks_told, player.mark_at = {}, 0
    player.steps, player.steps_until, player.step_noise = Steps.new(self.world.entities[player.role], player.role), 0, 0
    player.lights, player.broken = self.world.light.on, self.broken -- as far as he knows
    player.doors, player.spent = self.doors, false
    player.locks = player.role == "guard" and self.locks or 0 -- the doors he knows to be locked
    player.bells, player.strong = 0, 0 -- and those that he knows to have a bell or a stronger lock
    player.basket, player.ready = nil, false
end

-- ---------------------------------------------------------------------------------------------- the match

function Server:start_match()
    self.round, self.scores, self.locked_first = 0, {}, 0
    for _, player in pairs(self.players) do player.away_left = Rules.ticks(Rules.rejoin_time) end
    self:start_round()
end

-- `count` different numbers up to `most`.
local function draw(count, most)
    local all, drawn = {}, {}
    for i = 1, most do all[i] = i end
    for i = 1, count do drawn[i] = table.remove(all, math.random(#all)) end
    return drawn
end

function Server:start_round()
    self.round = self.round + 1
    if self.round > 1 then
        self.players.guard, self.players.thief = self.players.thief, self.players.guard
        for role, player in pairs(self.players) do player.role = role end
    end
    self.phase, self.phase_time, self.time_left = "choosing", 0, self.choose_time
    self.frozen_until, self.was = NEVER, { guard = {}, thief = {} }
    self.marks, self.gone, self.gone_seen, self.loot, self.broken = {}, 0, 0, {}, 0
    self.world.light:set(self.world.light.all)
    self.doors, self.door_by = self.world.doors.all_shut, {}
    if self.round == 1 then
        for _, i in ipairs(draw(math.max(0, math.min(Protocol.DOORS, math.floor(game.get("locks", Protocol.DOORS * Rules.locks)))), Protocol.DOORS)) do
            self.locked_first = Locks.set(self.locked_first, i, true)
        end
    end
    self.locks, self.bells, self.strong = self.locked_first, 0, 0
    self.sight:forget()
    local open = 0
    for _, i in ipairs(draw(Rules.stashes_open, Protocol.STASHES)) do open = open | 1 << (i - 1) end
    self.thief = { wounds = 0, order = 0, open = open, used = 0, carried = 0, stashed = 0, loot = 0, stashing = 0,
        safe_until = 0, bleed_until = 0, bank = 0, bank_targets = 0 }
    local spots = self:draw_spots()
    for _, kind in ipairs(Rules.loot) do
        for _ = 1, kind.count do self.loot[#self.loot + 1] = { spot = spots[#self.loot + 1], value = kind.value } end
    end
    for _, player in pairs(self.players) do
        self:reset(player)
        self:tell(player, Protocol.layout(self.round, self.loot), true)
    end
    playtest.record({ type = "choosing", round = self.round, tick = self.tick, thief_seat = self.players.thief.seat, open = open, locks = self.locks })
    if self.chooses then log.info("round", self.round, ": the thief chooses") else self:draw_order() end
end

-- Where the small loot lies this round: anywhere, or so many in each part of a map that says so (World.new, `loot_groups`).
function Server:draw_spots()
    local groups = self.world.loot_groups
    if #groups == 0 then return draw(Protocol.LOOT, #self.world.spots) end
    local all, before = {}, 0
    for _, group in ipairs(groups) do
        for _, i in ipairs(draw(group.take, group.places)) do all[#all + 1] = before + i end
        before = before + group.places
    end
    local spots = {}
    for i, k in ipairs(draw(#all, #all)) do spots[i] = all[k] end -- or the cheap ones would all lie in the first
    return spots
end

-- Chance chooses: he took too long, or nobody is asked.
function Server:draw_order()
    local order = 0
    for _, i in ipairs(draw(Rules.order_size, Protocol.TARGETS)) do order = order | 1 << (i - 1) end
    self:choose(order)
end

function Server:choose(order)
    self.thief.order = order
    if self.shops then
        self.phase, self.phase_time, self.time_left = "shopping", 0, self.shop_time
    else
        self:begin()
    end
end

-- Both are ready, or the time is up: who chose nothing by then gets the first of the ready sets.
function Server:close_shop()
    local row = { type = "shop", round = self.round, tick = self.tick, t = self.phase_time }
    for role, player in pairs(self.players) do
        local basket = player.basket or Shop.SETS[role][1].basket
        player.state.hands = Hands.full(role, Shop.kit(role, basket))
        row[role] = basket
    end
    playtest.record(row)
    self:begin()
end

function Server:begin()
    local order = self.thief.order
    self.phase, self.time_left = "playing", self.round_time
    self.frozen_until = self.timed and self.tick + Rules.ticks(Rules.countdown) or 0
    playtest.record({ type = "round", round = self.round, tick = self.tick, round_time = self.round_time, rewind = self.rewind, order = order })
    log.info("round", self.round, "starts")
end

local function ordered(thief, mask) return Protocol.count(mask & thief.order, Protocol.TARGETS) end

-- What the round is worth to its thief, and how many of the ordered targets he brought out or hid.
function Server:score(ending)
    local thief = self.thief
    local score, targets = thief.bank, thief.bank_targets
    if ending == "escaped" then
        score = score + thief.loot
        if thief.carried > 0 then targets = targets + ordered(thief, 1 << (thief.carried - 1)) end
        if targets > 0 then score = score + Rules.escape_bonus end
    end
    return score + targets * Rules.target_value, targets
end

function Server:end_round(ending)
    local score, targets = self:score(ending)
    local time = self.round_time - self.time_left
    self.scores[self.round] = { seat = self.players.thief.seat, score = score, targets = targets, time = time, ending = ending }
    playtest.record({ type = "round_end", round = self.round, tick = self.tick, ending = ending, t = time, score = score, targets = targets,
        wounds = self.thief.wounds, seat = self.players.thief.seat })
    -- Only here: the screens say the round is over and no more until the match is.
    log.info("round", self.round, "over:", ending, "score", score, string.format("after %.1f s", time))
    self.phase, self.phase_time, self.frozen_until, self.time_left = "over", 0, NEVER, 0
end

-- The seat that won: more points, then more ordered targets, then the shorter time as the thief; 0: a draw.
function Server.winner(scores)
    local a, b = scores[1], scores[2]
    if not a or not b then return 0 end
    if a.score ~= b.score then return a.score > b.score and a.seat or b.seat end
    if a.targets ~= b.targets then return a.targets > b.targets and a.seat or b.seat end
    if math.abs(a.time - b.time) > Rules.TICK / 2 then return a.time < b.time and a.seat or b.seat end
    return 0
end

-- winner: the seat it goes to when it was not played to its end.
function Server:end_match(winner)
    self.phase, self.phase_time, self.time_left = "final", 0, 0
    self.matches_played = self.matches_played + 1
    winner = winner or Server.winner(self.scores)
    self.winner_seat = winner
    for _, player in pairs(self.players) do self:tell(player, Protocol.result(winner, self.scores), true) end
    playtest.record({ type = "result", tick = self.tick, winner = winner, rounds = self.scores })
    log.info("the match is over: winner", winner)
end

-- ---------------------------------------------------------------------------------------------- the players

-- Reliable or not, to a player; one who is gone is told when he is back.
function Server:tell(player, data, reliable)
    if player.peer then self.send(player.peer, data, reliable) end
end

-- A line of the log about strangers. They must not be able to fill it: the first is written at once, the rest counted.
function Server:note(what)
    self.notes[what] = (self.notes[what] or 0) + 1
    if not self.noted or self.age - self.noted >= NOTE_EVERY then self:write_notes() end
end

function Server:write_notes()
    local parts = {}
    for what, count in pairs(self.notes) do parts[#parts + 1] = what .. (count > 1 and " (" .. count .. " times)" or "") end
    if #parts == 0 then return end
    table.sort(parts)
    self.notes, self.noted = {}, self.age
    log.warn("strangers: " .. table.concat(parts, ", "))
end

-- Are they the same? It takes as long wherever they differ.
local function same(a, b)
    local differ = #a ~ #b
    for i = 1, #a do differ = differ | a:byte(i) ~ (b:byte(i) or 0) end
    return differ == 0
end

-- Why he may not come in by what he says of the code; nil: he may. What he gave is never written down.
function Server:wrong_code(peer, code)
    if self.code == "" then return nil end
    local address = peer.address or 0
    local guesses = self.guesses[address]
    if guesses and self.age - guesses.since > GUESS_TIME then guesses, self.guesses[address] = nil, nil end
    if guesses and guesses.count >= GUESSES then return "guesses" end
    if same(code or "", self.code) then
        self.guesses[address] = nil
        return nil
    end
    for other, old in pairs(self.guesses) do if self.age - old.since > GUESS_TIME then self.guesses[other] = nil end end
    guesses = guesses or { count = 0 }
    guesses.count, guesses.since = guesses.count + 1, self.age
    self.guesses[address] = guesses
    return "code"
end

-- Whose place a newcomer takes again: his who was given this token, also when the server has not noticed yet that the old connection is
-- dead; else one who is gone, for a game started anew knows no token.
function Server:returning(hello)
    local gone = nil
    for _, role in ipairs(Protocol.ROLES) do
        local player = self.players[role]
        if player and hello.token and same(hello.token, player.token) then return player end
        if player and not player.peer and (not gone or player.wanted == hello.role) then gone = player end
    end
    return gone
end

-- He is back, and is told what one who has been here all the time has been told. The view he had is the server's to give.
function Server:rejoin(peer, player)
    local old = player.peer
    if old and self.peers[old] then
        self.peers[old].player = nil
        self.peers[old].closing = true
        net.disconnect(old)
    end
    peer.player, player.peer = player, peer.id
    player.inputs, player.next, player.newest, player.ack, player.margin, player.silent, player.late = {}, nil, nil, 0, 0, 0, 0
    player.last = { buttons = 0, yaw = player.state.yaw, pitch = player.state.pitch }
    player.marks_told, player.mark_at, player.placed = {}, 0, self.tick
    self.send(peer.id, Protocol.welcome(player.role, player.seat, player.token), true)
    if self.round > 0 and self.phase ~= "waiting" then self.send(peer.id, Protocol.layout(self.round, self.loot), true) end
    if self.phase == "final" then self.send(peer.id, Protocol.result(self.winner_seat or 0, self.scores), true) end
    playtest.record({ type = "back", round = self.round, tick = self.tick, role = player.role })
    log.info(player.role, "is back")
end

function Server:join(peer, hello)
    local why = hello.version ~= Protocol.VERSION and "version" or self:wrong_code(peer, hello.code)
    local back = not why and self:returning(hello)
    if back then return self:rejoin(peer, back) end
    local role = hello.role
    if not role then role = not self.players.guard and "guard" or "thief" end
    why = why or self.players[role] and "taken" or nil
    if why then
        self.send(peer.id, Protocol.refused(why), true)
        net.disconnect(peer.id)
        peer.closing = true
        self:note("refused, " .. why)
        return
    end
    local other = self.players[OTHER[role]]
    local seat = other and 3 - other.seat or role == "guard" and 1 or 2 -- who he is through the match, whatever he plays
    local player = { role = role, wanted = role, seat = seat, peer = peer.id, token = net.token(), away_left = Rules.ticks(Rules.rejoin_time), inputs = {},
        last = { buttons = 0, yaw = 0, pitch = 0 }, silent = 0, starved = 0, margin = 0, ack = 0, late = 0 }
    self:reset(player)
    player.last.yaw, player.last.pitch = player.state.yaw, player.state.pitch
    peer.player = player
    self.players[role] = player
    self.send(peer.id, Protocol.welcome(role, player.seat, player.token), true)
    log.info(role, "joined")
end

function Server:leave(peer)
    local player = peer.player
    self.peers[peer.id] = nil
    if not player then return end
    log.info(player.role, "left")
    if self.phase ~= "waiting" then playtest.record({ type = "left", round = self.round, tick = self.tick, phase = self.phase, role = player.role }) end
    player.peer = nil
    if WAITS[self.phase] then return end -- step() waits for him
    self.players[player.role] = nil
    if self.phase == "final" then self:wait_for_players() end
end

-- No match now. Whoever is there goes back to the role he came for and waits for another.
function Server:wait_for_players()
    self.phase, self.waited, self.time_left = "waiting", 0, 0
    self:settle()
end

function Server:settle()
    self.frozen_until, self.gone_seen = 0, 0
    for role, other in pairs(self.players) do
        self.players[role] = nil
        other.role = other.wanted
        self.players[other.role] = other
        self:reset(other)
        break
    end
end

-- A tick in which somebody is missing: nothing goes on, and what ends at a certain tick ends a tick later.
function Server:hold()
    local stayed = nil
    for _, player in pairs(self.players) do
        local effects = player.effects
        for _, name in ipairs({ "stop_until", "slow_until", "stun_until", "blind_until" }) do effects[name] = effects[name] + 1 end
        player.steps_until = player.steps_until + 1
        if player.lamp_until then player.lamp_until = player.lamp_until + 1 end
        if player.peer then stayed = player else player.away_left = player.away_left - 1 end
    end
    self.thief.safe_until, self.thief.bleed_until = self.thief.safe_until + 1, self.thief.bleed_until + 1
    for _, player in pairs(self.players) do
        if not player.peer and player.away_left <= 0 then return self:give_up(stayed) end
    end
end

-- He has not come back. The match is his who stayed; what was played of it is shown.
function Server:give_up(stayed)
    self.paused = false
    for role, player in pairs(self.players) do if not player.peer then self.players[role] = nil end end
    log.info("a player has not come back")
    self:end_match(stayed and stayed.seat or 0)
    if not stayed then return self:wait_for_players() end
    self:settle()
    self.frozen_until = NEVER -- while he reads the result
end

-- How many seconds yet the match waits; 0: nobody is missing.
function Server:waits()
    local left = nil
    for _, player in pairs(self.players) do
        if not player.peer then left = math.min(left or math.huge, player.away_left) end
    end
    return left and math.max(1, math.ceil(left * Rules.TICK)) or 0
end

-- An input that will not be played (his computer or the line stuttered): where he went is lost, but what he pressed goes
-- with the next one.
function Server:keep_press(player, input)
    player.late = player.late | input.buttons & (Protocol.STRIKE | Protocol.USE | Protocol.JUMP)
end

function Server:take_inputs(player, first, inputs)
    local newest = first + #inputs - 1
    if not player.next then player.next, player.newest = newest, newest end
    -- He is so far ahead that all he sends would be thrown away, and nothing else is coming: the count goes on from there. Without
    -- this he would stand for good, and be told that he is late (after a stall in which he skipped ahead too often).
    if newest > player.next + MAX_AHEAD and player.silent > REPEAT_TICKS then player.next, player.newest, player.inputs = newest, newest, {} end
    for i, input in ipairs(inputs) do
        local seq = first + i - 1
        if seq >= player.next and seq <= player.next + MAX_AHEAD then
            player.inputs[seq] = input
            player.newest = math.max(player.newest, seq)
        elseif seq < player.next then
            if seq > player.newest then self:keep_press(player, input) end -- too late for its turn
            player.newest = math.max(player.newest, seq)
        end
    end
end

function Server:on_message(peer, data)
    if peer.closing then return end
    local kind = Protocol.kind(data)
    if kind == "hello" and not peer.player then
        local hello = Protocol.decode_hello(data)
        if hello then return self:join(peer, hello) end
    elseif kind == "choose" and peer.player then
        local order = Protocol.decode_choose(data, Rules.order_size)
        if order then -- late, or from the guard: only the thief's, and only while he may
            if self.phase == "choosing" and peer.player == self.players.thief then self:choose(order) end
            return
        end
    elseif kind == "shop" and peer.player then
        local basket, ready = Protocol.decode_shop(data)
        local player = peer.player
        if basket and self.phase ~= "shopping" then return end -- late
        if basket and Shop.valid(player.role, basket) then
            if not player.ready then player.basket, player.ready = basket, ready end
            return
        end
    elseif kind == "inputs" and peer.player then
        local first, inputs = Protocol.decode_inputs(data)
        if first then return self:take_inputs(peer.player, first, inputs) end
    end
    peer.bad = peer.bad + 1
    if peer.bad == MAX_BAD then
        self:note("closed, makes no sense")
        peer.closing = true
        net.disconnect(peer.id)
    end
end

function Server:poll(dt)
    self.age = self.age + dt
    if self.noted and self.age - self.noted >= NOTE_EVERY then self:write_notes() end
    for _, event in ipairs(net.poll()) do
        local peer = self.peers[event.peer]
        if event.type == "connected" then
            self.peers[event.peer] = { id = event.peer, bad = 0, age = 0, address = event.address }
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
        for seq = player.next, to - 1 do
            if player.inputs[seq] then self:keep_press(player, player.inputs[seq]) end
            player.inputs[seq] = nil
        end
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
        input = { buttons = player.silent > REPEAT_TICKS and 0 or input.buttons & ~Protocol.JUMP, yaw = input.yaw, pitch = input.pitch,
            seen = input.seen }
    end
    if player.late ~= 0 then
        input = { buttons = input.buttons | player.late, yaw = input.yaw, pitch = input.pitch, seen = input.seen }
        player.late = 0
    end
    player.ack = player.next
    player.next = player.next + 1
    player.margin = player.newest - player.ack
    return input
end

-- An input made before the player knew that he had been put somewhere else still looks the old way: not that one.
function Server:view_of(player, input)
    if not input.seen or Protocol.seen_age(self.tick, input.seen) <= self.tick - player.placed then return input end
    return { buttons = input.buttons, yaw = player.state.yaw, pitch = player.state.pitch, seen = input.seen }
end

-- Does he see nothing now: without his senses, or blinded, until the picture begins to come back?
function Server:sightless(player)
    return self.tick < player.effects.stun_until or self.tick < player.effects.blind_until - Rules.ticks(Rules.flash_clears)
end

-- ---------------------------------------------------------------------------------------------- blows

-- How somebody was on the other's screen for an input, from the server's own records; and how many ticks ago that was, as
-- used and as the client said. What the client says only picks a record no older than the rule allows.
function Server:seen(who, input)
    local said = input.seen and Protocol.seen_age(self.tick, input.seen) or 0
    local age = math.max(0, math.min(said, self.rewind / Rules.TICK))
    local was, now = self.was[who.role], who.state
    local before = math.floor(self.tick - age)
    local a, b = was[before], was[before + 1] or now
    if age == 0 or not a then return now, 0, said end
    local t = self.tick - age - before
    return { position = a.position:lerp(b.position, t), height = a.height + (b.height - a.height) * t, lean = a.lean + (b.lean - a.lean) * t,
        yaw = math.floor(a.yaw + Rules.turn(a.yaw, b.yaw) * t) % Rules.UNITS }, age, said
end

function Server:remember(player)
    local s, was = player.state, self.was[player.role]
    was[self.tick] = { position = s.position, height = s.height, lean = s.lean or 0, yaw = s.yaw }
    was[self.tick - Rules.ticks(Rules.blow_rewind) - 3] = nil
end

-- Degrees between where `state` looks and a point.
local function off_view(state, point)
    local yaw = Rules.units(math.deg(math.atan(state.position.x - point.x, state.position.z - point.z)))
    return math.abs(Rules.degrees(Rules.turn(state.yaw, yaw)))
end

-- Why a blow does not reach the other one, as he is given; nil when it does. And how far away he is. One who leans is within
-- reach where his chest is too. The striker's own lean brings him no nearer: his blow comes from where he stands.
function Server:misses(striker, other, reach, angle)
    local why, distance = self:misses_at(striker.state, other, vec3(0, 0, 0), reach, angle)
    if why and (other.lean or 0) ~= 0 then
        local out, nearer = self:misses_at(striker.state, other, Move.aside(other) * LEANING_CHEST, reach, angle)
        if not out then return nil, nearer end
    end
    return why, distance
end

function Server:misses_at(from, other, aside, reach, angle)
    local at = other.position + aside
    local offset = at - from.position
    local distance = vec3(offset.x, 0, offset.z):length()
    if distance > reach or math.abs(offset.y) > 1.5 then return "far", distance end
    if distance > 0.1 then
        if off_view(from, at) > angle then return "aside", distance end
        if not self.world:clear(from.position + vec3(0, 1, 0), at + vec3(0, math.min(1, other.height * 0.6), 0)) then
            return "wall", distance
        end
    end
    return nil, distance
end

-- The guard's sword: nil when it wounds, else why not.
function Server:sword(guard, thief)
    local why, distance = self:misses(guard, thief, Rules.sword_reach, Rules.sword_angle)
    if not why and self.tick < self.thief.safe_until then why = "safe" end
    return why, distance
end

-- The thief's blackjack: nil when it stuns; "front" and "immune" are blows that land and do nothing.
function Server:blackjack(thief, guard)
    local why, distance = self:misses(thief, guard, Rules.blackjack_reach, Rules.blackjack_angle)
    if why then return why, distance end
    local wakes = self.players.guard.effects.stun_until
    if self.tick < wakes then return "immune", distance end
    if off_view(guard, thief.state.position) <= Rules.guard_front / 2 then return "front", distance end
    if (Hands.of(self.players.guard.state).helmet or 0) > 0 then return "helmet", distance end
    if wakes > 0 and self.tick < wakes + Rules.ticks(Rules.stun_immune) then return "immune", distance end
    return nil, distance
end

-- A blow's verdict, judged by what the striker saw and, for the record, by the present.
function Server:judge(verdict, striker, other, input)
    local seen, age, said = self:seen(other, input)
    local why, distance = verdict(self, striker, seen)
    local why_now, distance_now = verdict(self, striker, other.state)
    playtest.record({ type = "blow", round = self.round, tick = self.tick, by = striker.role, ok = why == nil, why = why, distance = distance,
        ok_now = why_now == nil, distance_now = distance_now, rewind = age * Rules.TICK, said = said * Rules.TICK })
    return why
end

-- What somebody hears of a sound: the engine's hearing, the same for both, less what his own steps drown. He is told how it
-- sounds and from which side it comes, round a corner from the opening, never where it was made. maker: the role of who made it.
local OWN = { doorOpen = true, shot = true, splash = true } -- played by his own client the moment he does it, as his steps are
function Server:sound(name, position, maker, loudness)
    loudness = loudness or Rules.noise[name] or name == "doorOpen" and Doors.OPEN_NOISE or name == "doorShut" and Doors.SHUT_NOISE
    for role, player in pairs(self.players) do
        local own = role == maker
        local told = own and (name:sub(1, 4) == "step" or OWN[name]) and not (name == "doorOpen" and role == "thief") -- (Client:advance)
        if self.tick >= player.effects.stun_until and not told then
            local heard = own and { level = loudness, direction = vec3(0, 0, 0), muffling = 0 }
                or ai.hear(self.world.entities[role], position, loudness, maker and self.world.entities[maker] or nil)
            if not own and self.tick < player.steps_until then heard.level = heard.level - player.step_noise * Rules.masking end
            if not own and heard.level <= Rules.hum and self.world:hums(player.state.position) then heard.level = 0 end
            if heard.level > 0.05 then self:tell(player, Protocol.sound(name, heard, own, self.tick), true) end
        end
    end
end

function Server:walk_noise(player)
    local material, loudness = player.steps:update(player.state, Rules.TICK)
    if not material then return end
    player.steps_until, player.step_noise = self.tick + Rules.ticks(Rules.masking_time), loudness
    self:sound("step" .. material, player.state.position, player.role, loudness)
end

function Server:mark(position)
    self.marks[#self.marks + 1] = position
    self.thief.marked_at = position
end

function Server:apply_sword(guard, thief, why)
    local now = self.tick
    guard.pause, guard.blows = Rules.sword_pause, (guard.blows + 1) % 256
    if why then
        guard.effects.slow, guard.effects.slow_until = Rules.miss_slow, now + Rules.ticks(Rules.miss_slow_time) + 1
        return self:sound("miss", guard.state.position + vec3(0, 1.2, 0), "guard")
    end
    local t = self.thief
    t.wounds = t.wounds + 1
    t.bleed_until = now + Rules.ticks(Rules.bleed_time)
    t.safe_until = now + Rules.ticks(Rules.hit_still) + 1
    thief.stashing = 0
    if thief.working_at == "pick" or thief.working_at == "bandage" then thief.working = 0 end
    if t.wounds >= Rules.hurt_wounds then thief.effects.pace = Rules.hurt_pace end
    guard.effects.stop_until = now + Rules.ticks(Rules.hit_still) + 1
    self:sound("hit", thief.state.position + vec3(0, 1.2, 0), "thief")
    self:mark(thief.state.position)
    log.info("the thief is wounded:", t.wounds)
    if t.wounds >= Rules.deadly_wounds then self:end_round("killed") end
end

function Server:apply_blackjack(guard, thief, why)
    thief.pause, thief.blows = Rules.blackjack_pause, (thief.blows + 1) % 256
    if why == "front" then
        thief.effects.slow, thief.effects.slow_until = Rules.unbalance_slow, self.tick + Rules.ticks(Rules.unbalance_time) + 1
    end
    if why == "helmet" then guard.state.hands = Hands.with(guard.state.hands, { helmet = 0 }) end -- it has done its work
    if why == "front" or why == "immune" or why == "helmet" then return self:sound("blocked", guard.state.position + vec3(0, 1.2, 0), "thief") end
    if why then return self:smash(thief) end
    self:sound("stun", guard.state.position + vec3(0, 1.2, 0), "thief")
    guard.effects.stun_until = self.tick + Rules.ticks(Rules.stun_time) + 1
    guard.pause = 0
    local hands = guard.state.hands
    if hands and hands.lamp then -- out of his hand, and stands beside him
        guard.state.hands = Hands.with(hands, { lamp = false, lay = 0, spent = false, at = Lamp.down(self.world, guard.state) })
        self:sound("lampDown", guard.state.hands.at, "guard")
    end
    log.info("the guard is stunned")
end

-- Both at once are judged before either counts.
function Server:blows(guard, thief, sword, blackjack)
    local sword_why = sword and self:judge(Server.sword, guard, thief, sword)
    local jack_why = blackjack and self:judge(Server.blackjack, thief, guard, blackjack)
    if blackjack then self:apply_blackjack(guard, thief, jack_why) end
    if sword then self:apply_sword(guard, thief, sword_why) end
end

-- Blood where a wounded thief goes, for a while after each wound.
function Server:bleed(thief)
    local t, at = self.thief, thief.state.position
    if self.tick < t.bleed_until and thief.state.grounded ~= false and at:distance(t.marked_at) >= Rules.bleed_every then self:mark(at) end
end

-- ---------------------------------------------------------------------------------------------- light

-- The one true state of the lights. Who did it knows at once; the others when they could see it (Server:see_lights).
function Server:change_light(i, player, name)
    local light, bit = self.world.light, 1 << (i - 1)
    light:set(light.on ~ bit)
    player.lights = player.lights & ~bit | light.on & bit
    self:sound(name, name == "switch" and light.list[i].switch_position or light:flame(i, 1.2), player.role)
    playtest.record({ type = "light", round = self.round, tick = self.tick, by = player.role, light = i, how = name, lit = light:lit(i) })
end

-- The thief's blackjack finds nobody: a lamp in its way breaks for good.
function Server:smash(thief)
    local light = self.world.light
    for i, lamp in ipairs(light.list) do
        local bit, from = 1 << (i - 1), thief.state.position
        if lamp.switch and self.broken & bit == 0 and light.flat(lamp.position - from):length() <= Rules.smash_reach
            and off_view(thief.state, lamp.position) <= Rules.blackjack_angle
            and self.world:clear(from + vec3(0, 1.2, 0), lamp.position + vec3(0, 1.2, 0), lamp.entity) then
            self.broken, thief.broken = self.broken | bit, thief.broken | bit
            light:set(light.on & ~bit)
            thief.lights = thief.lights & ~bit
            playtest.record({ type = "light", round = self.round, tick = self.tick, by = "thief", light = i, how = "smash", lit = false })
            return self:sound("smash", lamp.position + vec3(0, 1.6, 0), "thief")
        end
    end
end

-- F at a light: pressed at a switch, held at a torch or at the guard's lamp, and at a lock he picks; the guard's own: F held where there is oil, G held.
local WORKS = { pick = Rules.pick_time, torch = Rules.torch_time, lamp = Rules.torch_time, flint = Rules.lamp_flint, fuel = Rules.lamp_refill,
    bandage = Rules.bandage_time, bell = Rules.bell_time, unhang = Rules.bell_time, brace = Rules.brace_time }
function Server:use_light(player, pressed, held, i)
    if pressed then
        local kind, switch = self.world:light_for(player.state.position, player.role, player.lights, player.broken, self:knows(player).lamp)
        if kind == "switch" and self.broken & 1 << (switch - 1) == 0 then self:change_light(switch, player, "switch") end
    end
    local work = held == "pick" and Locks.pick_time(self.strong, i) or WORKS[held]
    if not work or player.working_on ~= i or player.working_at ~= held then player.working = 0 end
    player.working_on, player.working_at, player.work_time = work and i, work and held, work
    if not work then return end
    player.working = player.working + 1
    local at = player.state.position + vec3(0, 0.8, 0)
    if held == "fuel" and player.working % POUR_EVERY == 1 then self:sound("pour", at, "guard") end
    if held == "bandage" and player.working % WRAP_EVERY == 1 then self:sound("bandage", at, "thief") end
    if held == "pick" and Locks.pin_set(player.working, work) then self:sound("pick", Locks.anchor(self.world, i, player.state.position), "thief") end
    if player.working < Rules.ticks(work) then return end
    player.working = 0
    if held == "bandage" or held == "bell" or held == "unhang" or held == "brace" then return self:use_gear(player, held, i) end
    if held == "pick" then
        self:turn_lock(player, i, false, "picked")
        return self:use_door(player, i)
    elseif held == "fuel" then
        self.lamp.fuel = Rules.ticks(Rules.lamp_fuel)
        return self:lamp_event("fuel", "guard")
    elseif held == "flint" then
        if self.lamp.fuel > 0 then
            self.lamp.lit = true
            self:sound("flint", self.world.lamp.at or at, "guard")
            self:lamp_event("flint", "guard")
        end
        return
    elseif held == "lamp" then
        if self.lamp.lit then
            self:sound("douse", self.world.lamp.at or at, "thief")
            self:lamp_out("thief", "douse")
        end
        return
    end
    if self.world.light:lit(i) == (player.role == "thief") then
        self:change_light(i, player, player.role == "thief" and "douse" or "light")
    end
end

-- What he bought and now has made use of: the thief's bandage, the guard's bell and stronger lock on door i.
function Server:use_gear(player, kind, i)
    local hands, t = player.state.hands, self.thief
    playtest.record({ type = "gear", round = self.round, tick = self.tick, by = player.role, what = kind, door = i })
    if kind == "bandage" then
        player.state.hands = Hands.with(hands, { bandages = hands.bandages - 1 })
        t.wounds, t.bleed_until = math.max(0, t.wounds - 1), self.tick
        if t.wounds < Rules.hurt_wounds then player.effects.pace = 100 end
        return
    end
    local at, bit = Locks.anchor(self.world, i, player.state.position), Locks.bit(i)
    if kind == "bell" or kind == "unhang" then
        local hung = kind == "bell"
        player.state.hands = Hands.with(hands, { bells = hands.bells + (hung and -1 or 1), fitted = true })
        self.bells, player.bells = Locks.set(self.bells, i, hung), Locks.set(player.bells, i, hung)
        return self:sound("hang", at, "guard")
    end
    player.state.hands = Hands.with(hands, { braces = hands.braces - 1 })
    self.strong, player.strong = self.strong | bit, player.strong | bit
    self.locks, player.locks = self.locks | bit, player.locks | bit
    self:sound("brace", at, "guard")
end

-- The thief sees whether a door that is near and before no wall has a bell. That a lock is a stronger one he learns by trying it (try_door).
local BELL_SEEN = 6 -- metres
function Server:see_bells(thief)
    local unknown = self.bells ~ thief.bells
    if unknown == 0 or self.tick % DOORS_EVERY ~= 0 or self:sightless(thief) then return end
    local eye = Move.eye(thief.state)
    for i, door in ipairs(self.world.doors.list) do
        local at = door.centre + vec3(0, 1.8, 0)
        if unknown & Locks.bit(i) ~= 0 and at:distance(eye) < BELL_SEEN and self.world:clear(eye, at, door.panel) then thief.bells = Locks.set(thief.bells, i, self.bells & Locks.bit(i) ~= 0) end
    end
end

function Server:lamp_event(how, role)
    playtest.record({ type = "lamp", round = self.round, tick = self.tick, by = role, how = how, fuel = self.lamp.fuel * Rules.TICK })
end

function Server:lamp_out(role, how)
    self.lamp.lit = false
    self:lamp_event(how, role)
end

-- What a player's hands did this tick (Hands.step). look: his state with the view of this input.
function Server:handled(player, what, look)
    local at, role = player.state.position + vec3(0, 0.8, 0), player.role
    if what == "laid" then
        self:sound("lampDown", player.state.hands.at, role)
        self:lamp_event("down", role)
    elseif what == "up" then
        player.spent = true
        self:sound("lampUp", at, role)
        self:lamp_event("up", role)
    elseif what == "out" and self.lamp.lit then
        self:sound("lampOut", at, role)
        self:lamp_out(role, "out")
    elseif what == "loaded" then
        self:sound("reload", at, role)
    elseif what == "shot" then
        local bolt = Bolt.start(self.world.entities[role], look)
        self.bolts[#self.bolts + 1] = bolt
        self:sound("shot", bolt.at, role)
        playtest.record({ type = "shot", round = self.round, tick = self.tick, left = player.state.hands.bolts })
    elseif what == "threw" or what == "bombed" then
        local flash = Flash.start(self.world.entities[role], look, what == "bombed")
        self.flashes[#self.flashes + 1] = flash
        self:sound("throw", flash.at, role)
        playtest.record({ type = "throw", round = self.round, tick = self.tick, left = player.state.hands.flashes, water = flash.water })
    end
end

-- The guard's lamp: its oil, where it is, and what each of them knows of it.
function Server:tend_lamp(guard, thief)
    local lamp, hands, world = self.lamp, guard.state.hands, self.world
    if not hands or not hands.lamp and not hands.at then return world.lamp:set(nil, 0) end
    if lamp.lit and self.phase == "playing" and not self.paused then
        lamp.fuel = lamp.fuel - 1
        if lamp.fuel <= 0 then
            lamp.fuel = 0
            self:sound("lampOut", world.lamp.at or guard.state.position, "guard")
            self:lamp_out("guard", "empty")
        end
    end
    world.lamp:set(hands.lamp and Lamp.held(world, guard.state) or Lamp.flame(hands.at), lamp.lit and Lamp.burns(lamp.fuel, self.tick) or 0, hands.at)
    local known = guard.lamp
    if hands.lamp or self.tick % LAMP_EVERY == 0 and not self:sightless(guard) and self.sight:notices_lamp(guard) then
        known.lit, known.fuel = lamp.lit, lamp.fuel
    elseif known.lit then
        known.fuel = math.max(1, known.fuel - 1)
    end
    if not thief then return end
    if (self.tick + 3) % LAMP_EVERY == 0 and not self:sightless(thief) and self.sight:notices_lamp(thief) then
        thief.lamp_until = self.tick + LAMP_HOLD
    end
    thief.lamp = self.tick < thief.lamp_until and { at = hands.at or world.lamp.at, held = hands.lamp, level = world.lamp.level } or nil
end

-- What a player is told of the lamp.
function Server:lamp_for(player)
    if player.role == "thief" then return player.lamp end
    local hands, at = player.state.hands, self.world.lamp.at
    if not at or not hands then return nil end
    return { at = hands.at or at, held = hands.lamp, level = player.lamp.lit and Lamp.burns(math.max(1, player.lamp.fuel), self.tick) or 0,
        fuel = player.lamp.fuel / Rules.ticks(Rules.lamp_fuel) }
end

-- ---------------------------------------------------------------------------------------------- bolts

-- A bolt or a water bomb bursts: water on all that burns within `splash` metres. It wounds nobody.
function Server:burst(bolt, at, struck, splash)
    local light, lamp, guard, out = self.world.light, self.world.lamp, self.players.guard, 0
    for _, i in ipairs(light:flames_by(at, splash, self.world)) do
        light:set(light.on & ~(1 << (i - 1)))
        playtest.record({ type = "light", round = self.round, tick = self.tick, by = "thief", light = i, how = "bolt", lit = false })
        out = out + 1
    end
    if Rules.bolt_lamp and self.lamp.lit and lamp.at and lamp.at:distance(at) <= splash and self.world:clear(at, lamp.at) then
        self:lamp_out("thief", "bolt")
        out = out + 1
    end
    self:sound("splash", at, "thief")
    if not self:sightless(guard) and self.world:clear(Move.eye(guard.state), at) then self:tell(guard, Protocol.event("splash", at), true) end
    playtest.record({ type = "burst", round = self.round, tick = self.tick, out = out, guard = struck == self.world.entities.guard, flew = bolt.age * Rules.bolt_speed, bomb = bolt.water })
end

-- The guard sees one only where there is light on it: out of the dark it comes from nowhere.
function Server:step_bolts()
    local guard = self.players.guard
    for k = #self.bolts, 1, -1 do
        local bolt = self.bolts[k]
        if not bolt.told and not self:sightless(guard) and self.world:clear(Move.eye(guard.state), bolt.at)
            and self.world.light:brightness(bolt.at, 0.1) > 1 then
            bolt.told = true
            self:tell(guard, Protocol.bolt(bolt.at, bolt.velocity), true)
        end
        local at, struck = Bolt.step(bolt, function(from, to) return self.world:flame_on_way(from, to) end)
        if at then
            table.remove(self.bolts, k)
            self:burst(bolt, at, struck, Rules.bolt_splash)
        end
    end
end

-- The thief's flash grenades and water bombs: the guard is told of one while he can see it, a grenade by its spark in the dark too.
function Server:step_flashes()
    local guard = self.players.guard
    for k = #self.flashes, 1, -1 do
        local flash = self.flashes[k]
        if not flash.told and not self:sightless(guard) and self.world:clear(Move.eye(guard.state), flash.at)
            and (not flash.water or self.world.light:brightness(flash.at, 0.1) > 1) then
            flash.told = true
            self:tell(guard, Protocol.grenade(flash.at, flash.velocity, flash.age, flash.water), true)
        end
        if Flash.step(flash) then
            table.remove(self.flashes, k)
            if flash.water then self:burst(flash, flash.at, nil, Rules.bomb_splash) else self:go_off(flash.at) end
        end
    end
end

-- It goes off: who has it before his eyes is blind for a while, whoever threw it. Nobody is told whether the other one is.
function Server:go_off(at)
    local row = { type = "flash", round = self.round, tick = self.tick }
    for role, player in pairs(self.players) do
        local seconds, before = Flash.blinds(self.world, player.state, at)
        if seconds > 0 and self.tick >= player.effects.stun_until then
            player.effects.blind_until = math.max(player.effects.blind_until, self.tick + Rules.ticks(seconds))
            self:tell(player, Protocol.event("flash", at), true)
        end
        row[role] = before and "blind" or seconds > 0 and "aside" or "no"
        row[role .. "_far"] = player.state.position:distance(at)
    end
    self:sound("flash", at, nil)
    playtest.record(row)
end

-- Tells a player that a light has gone out or come on once he could see it, and not before: a dark torch at the other end of
-- the map would say where the thief has been.
function Server:see_lights(player)
    local light = self.world.light
    local unknown = (player.lights ~ light.on) | (player.broken ~ self.broken)
    if unknown == 0 or self:sightless(player) then return end
    for i = 1, #light.list do
        local bit = 1 << (i - 1)
        if unknown & bit ~= 0 and (self.tick + i) % LIGHTS_EVERY == 0 and self.sight:notices(player, i) then
            player.lights = player.lights & ~bit | light.on & bit
            player.broken = player.broken & ~bit | self.broken & bit
        end
    end
end

-- ---------------------------------------------------------------------------------------------- doors

-- F pressed at a door, by the doors as he knows them. Within a moment of the other one's hand on it a press does nothing, so that
-- two who reach for it together do not undo each other's.
function Server:use_door(player, i)
    player.spent = true
    local last = self.door_by[i]
    if last and last.role ~= player.role and self.tick - last.tick < Rules.ticks(Rules.door_wait) then return end
    local was_shut = Doors.at(self.doors, i) == 0
    self.door_by[i] = { role = player.role, tick = self.tick }
    self.doors = self.world.doors:work(self.doors, i, player.state.position)
    player.doors, player.locks = Doors.copy(player.doors, self.doors, i), Locks.set(player.locks, i, false)
    if was_shut then self:sound("doorOpen", self.world.doors.list[i].centre + vec3(0, 1, 0), player.role) end
    player.bells = Locks.set(player.bells, i, self.bells & Locks.bit(i) ~= 0)
    if was_shut and self.bells & Locks.bit(i) ~= 0 then -- for everybody, whoever opened it
        self:sound("bell", self.world.doors.list[i].centre + vec3(0, 1.8, 0), nil)
    end
    local _, target = Doors.at(self.doors, i)
    playtest.record({ type = "door", round = self.round, tick = self.tick, by = player.role, door = i, open = target ~= 0 })
end

-- A lock is turned, by the guard's key or the thief's pick. Who did it knows; nobody tells the other one, and no door says that it was picked.
function Server:turn_lock(player, i, locked, how)
    self.locks, player.locks = Locks.set(self.locks, i, locked), Locks.set(player.locks, i, locked)
    if how == "picked" then self:sound("key", Locks.anchor(self.world, i, player.state.position), player.role) end
    playtest.record({ type = "lock", round = self.round, tick = self.tick, by = player.role, door = i, how = how, locked = locked })
end

-- The guard's key has begun to turn: heard, and it sounds otherwise where the thief has been at the lock.
function Server:begin_key(player, turn)
    local bolt = not turn.opens and player.locks & Locks.bit(turn.door) == 0 or self.locks & Locks.bit(turn.door) ~= 0
    self:sound(bolt and "key" or "keyLoose", Locks.anchor(self.world, turn.door, player.state.position), player.role)
end

-- The thief at a shut door: does it open? A locked one he only learns to be locked, and has to let F go before he can pick it, for his
-- client hears of it a moment later. True: it is locked.
function Server:try_door(player, i)
    if not Locks.shut(self.doors, i) or self.locks & Locks.bit(i) == 0 then return false end
    if player.locks & Locks.bit(i) ~= 0 then return true end -- he knows, and picks it
    player.locks, player.spent = Locks.set(player.locks, i, true), true
    player.strong = player.strong | self.strong & Locks.bit(i)
    self:sound("locked", Locks.anchor(self.world, i, player.state.position), player.role)
    playtest.record({ type = "lock", round = self.round, tick = self.tick, by = player.role, door = i, how = "tried", locked = true })
    return true
end

-- The one true state of the doors a tick later, and what each player knows of it: a door he has not seen move goes on in his
-- mind as he left it.
function Server:step_doors()
    local doors, bodies, fell = self.world.doors, {}, nil
    for _, player in pairs(self.players) do bodies[#bodies + 1] = player.state.position end
    self.doors, fell = doors:step(self.doors, bodies)
    doors:pose(self.doors)
    doors:light()
    for _, i in ipairs(fell or {}) do
        self:sound("doorShut", doors.list[i].centre + vec3(0, 1, 0), self.door_by[i] and self.door_by[i].role)
    end
    for _, player in pairs(self.players) do
        local before = player.doors
        player.doors = doors:step(before, {})
        if player.doors ~= self.doors then self:see_doors(player) end
    end
end

function Server:see_doors(player)
    local asleep = self:sightless(player)
    for i, door in ipairs(self.world.doors.list) do
        if player.doors:byte(i) ~= self.doors:byte(i) and (door.centre:distance(player.state.position) < DOOR_NEAR
            or not asleep and (self.tick + i) % DOORS_EVERY == 0 and self.sight:notices_door(player, i, self.doors, player.doors)) then
            player.doors = Doors.copy(player.doors, self.doors, i)
            if not Locks.shut(player.doors, i) then player.locks = Locks.set(player.locks, i, false) end -- what stands open is not locked
        end
    end
end

-- What a player knows of the things F is for (World:door_first).
function Server:knows(player)
    local hands, known, lamp = player.state.hands, player.lamp, nil
    if player.role == "guard" then
        if hands and (hands.lamp or hands.at) then lamp = { at = hands.at, lit = known.lit, fuel = known.fuel / Rules.ticks(Rules.lamp_fuel) } end
    elseif known then
        lamp = { at = not known.held and known.at or nil, lit = known.level > 0 }
    end
    return { doors = player.doors, locks = player.locks, bells = player.bells, strong = player.strong, lights = player.lights, broken = player.broken, gone = self.gone, loot = self.loot,
        private = player.role == "thief" and self.thief or nil, lamp = lamp }
end

-- ---------------------------------------------------------------------------------------------- loot

function Server:place_of(i)
    return i <= Protocol.TARGETS and self.world.targets[i] or self.world.spots[self.loot[i - Protocol.TARGETS].spot]
end

function Server:take(i)
    local t = self.thief
    self.gone = self.gone | 1 << (i - 1)
    if i <= Protocol.TARGETS then t.carried = i else t.loot = t.loot + self.loot[i - Protocol.TARGETS].value end
    self:sound("take", self.players.thief.state.position + vec3(0, 1, 0), "thief")
    playtest.record({ type = "take", round = self.round, tick = self.tick, thing = i })
end

-- F pressed: a thing, else an exit. Held at a stash: everything he carries is handed in after stash_time.
function Server:use(thief, pressed, busy, at_light)
    local t, position = self.thief, thief.state.position
    if pressed then
        local thing = self.world:thing_for(position, self.gone, self.loot, t.carried)
        if thing then
            self:take(thing)
            pressed = false
        elseif not busy and not at_light and self.world:exit_for(position) then
            return self:end_round("escaped")
        end
    end
    thief.stashing = busy and thief.stashing + 1 or 0
    if busy and thief.stashing >= Rules.ticks(Rules.stash_time) then
        local bit = t.carried > 0 and 1 << (t.carried - 1) or 0
        t.bank, t.bank_targets = t.bank + t.loot, t.bank_targets + ordered(t, bit)
        t.stashed, t.used = t.stashed | bit, t.used | 1 << (busy - 1)
        self:sound("stash", position + vec3(0, 0.5, 0), "thief")
        playtest.record({ type = "stash", round = self.round, tick = self.tick, stash = busy, target = t.carried, loot = t.loot })
        t.carried, t.loot, thief.stashing = 0, 0, 0
    end
end

-- The guard learns that a thing is gone when he looks at the place, as he would see it, and is not told otherwise.
function Server:see_what_is_gone(guard)
    if self.tick % LOOK_EVERY ~= 0 or self:sightless(guard) then return end
    local unseen = self.gone & ~self.gone_seen
    local eyes = Move.eye(guard.state)
    for i = 1, Protocol.TARGETS + #self.loot do
        if unseen & 1 << (i - 1) ~= 0 then
            local at = self:place_of(i).position
            if at:distance(eyes) < LOOK_FAR and off_view(guard.state, at) < LOOK_WIDE and self.world:clear(eyes, at + vec3(0, 0.35, 0)) then
                self.gone_seen = self.gone_seen | 1 << (i - 1)
            end
        end
    end
end

-- ---------------------------------------------------------------------------------------------- the tick

function Server:step()
    self.tick = self.tick + 1
    local waited = self.paused
    self.paused = WAITS[self.phase] and self:waits() > 0 or false
    if self.paused then
        self:hold()
    else
        if waited and self.frozen_until ~= NEVER then self.frozen_until = self.tick + Rules.ticks(Rules.countdown) end -- both are ready again
        self.phase_time = self.phase_time + Rules.TICK
    end
    local frozen = self.paused or self.tick < self.frozen_until
    local playing = self.phase == "playing" and not frozen
    local blows, used, held, held_at, inputs, at_lock = {}, {}, {}, {}, {}, {}
    for _, role in ipairs(Protocol.ROLES) do -- first the doors, then the two among them
        local player = self.players[role]
        if player then
            local input = self:view_of(player, self:next_input(player))
            inputs[role] = input
            local use = input.buttons & Protocol.USE ~= 0
            if not use and player.silent <= REPEAT_TICKS then player.spent = false end
            local free = playing and self.tick >= player.effects.stun_until and player.state.grounded ~= false
            local pressed = { use = use and not player.using, strike = input.buttons & Protocol.STRIKE ~= 0 and not player.striking,
                lamp = input.buttons & Protocol.LAMP ~= 0 and not player.lamping, key = input.buttons & Protocol.KEY ~= 0 and not player.keying,
                item = input.buttons & Protocol.ITEM ~= 0 and not player.iteming }
            local knows = self:knows(player)
            local door = pressed.use and free and not player.state.turn and self.world:door_first(player.state.position, role, knows)
            if role == "guard" then
                local was, turned = player.state.turn, nil
                player.state.turn, turned = Locks.step(self.world, player.state, pressed, free, knows, door)
                if turned and Locks.shut(self.doors, turned.door) then
                    self:turn_lock(player, turned.door, turned.locked, "key")
                    if turned.opens then self:use_door(player, turned.door) end
                elseif player.state.turn and not was then
                    self:begin_key(player, player.state.turn)
                    player.spent = use
                end
                if was or player.state.turn then pressed, door = {}, nil end
            elseif door and self:try_door(player, door) then
                at_lock[role], door, pressed.use = true, nil, false
            end
            if door then
                self:use_door(player, door)
                pressed.use = false
            end
            local did
            player.state.hands, did = Hands.step(self.world, role, player.state, input.buttons, pressed, free, self:knows(player))
            if did then
                local s = player.state
                self:handled(player, did, { position = s.position, height = s.height, lean = s.lean, yaw = input.yaw, pitch = input.pitch })
            end
        end
    end
    self:step_doors()
    for _, role in ipairs(Protocol.ROLES) do
        local player = self.players[role]
        if player then
            local input = inputs[role]
            local use = input.buttons & Protocol.USE ~= 0
            local awake = self.tick >= player.effects.stun_until
            if playing and awake and player.state.grounded ~= false then -- not in the air
                held[role], held_at[role] = self.world:held_for(player.state.position, role, player.spent and input.buttons & ~Protocol.USE or input.buttons,
                    self:knows(player), player.state.hands)
            end
            local before, hands, turn = player.state.position, player.state.hands, player.state.turn
            player.state = Move.step(self.world.entities[role], role, player.state, input,
                Move.how(self.tick, player.effects, frozen, held[role] ~= nil or turn ~= nil or Hands.busy(player.state)))
            player.state.hands, player.state.turn = hands, turn
            player.velocity = (player.state.position - before) * (1 / Rules.TICK)
            if not self.paused then player.pause = math.max(0, player.pause - Rules.TICK) end
            local strike = input.buttons & Protocol.STRIKE ~= 0
            if playing and awake and strike and not player.striking and player.pause <= 0 and self.tick >= player.effects.stop_until
                and not held[role] and not turn and not Hands.aims(role, input.buttons) and Hands.sword(player.state) then
                blows[role] = input
            end
            used[role] = use and not player.using and awake and not player.spent and not at_lock[role]
            -- Nothing is heard of him for a while: what he holds is unknown, not let go. A press is still one when he is back, and
            -- what he was at waits for him.
            local quiet = player.silent > REPEAT_TICKS
            player.striking, player.using = strike or quiet and player.striking, use or quiet and player.using
            player.lamping = input.buttons & Protocol.LAMP ~= 0 or quiet and player.lamping
            player.keying = input.buttons & Protocol.KEY ~= 0 or quiet and player.keying
            player.iteming = input.buttons & Protocol.ITEM ~= 0 or quiet and player.iteming
            player.waits = quiet and awake
            self.world.entities[role]:set_position(player.state.position)
        end
    end
    local guard, thief = self.players.guard, self.players.thief
    if guard then self:tend_lamp(guard, thief) end
    if not self.paused then self:run_phase(guard, thief, playing, blows, used, held, held_at) end
    if self.tick % SNAPSHOT_EVERY == 0 then self:send_snapshots() end
end

-- What the phase does with its tick.
function Server:run_phase(guard, thief, playing, blows, used, held, held_at)
    if self.phase == "waiting" then
        self.waited = self.waited + Rules.TICK
        if guard and thief and guard.next and thief.next then self:start_match() end
        if self.matches > 0 and self.wait_time > 0 and self.waited > self.wait_time then self:finish(3, "the players did not come") end
    elseif self.phase == "choosing" then
        self.time_left = math.max(0, self.choose_time - self.phase_time)
        if self.time_left <= 0 then self:draw_order() end
    elseif self.phase == "shopping" then
        self.time_left = math.max(0, self.shop_time - self.phase_time)
        if self.time_left <= 0 or guard.ready and thief.ready then self:close_shop() end
    elseif playing then
        self:record_tick(guard, thief)
        self:remember(guard)
        self:remember(thief)
        self:walk_noise(guard)
        self:walk_noise(thief)
        self:step_bolts()
        self:step_flashes()
        self:blows_and_loot(guard, thief, blows, used, held, held_at)
    elseif self.phase == "over" then
        if self.phase_time > (self.timed and Rules.over_time or Rules.quick_over_time) then
            if self.round < Rules.match_rounds then self:start_round() else self:end_match() end
        end
    elseif self.phase == "final" then
        if self.matches > 0 and self.matches_played >= self.matches then
            if self.phase_time > GOODBYE_TIME then self:finish(0) end
        elseif self.phase_time > Rules.final_time then
            if guard and thief then self:start_match() else self:wait_for_players() end
        end
    end
end

function Server:blows_and_loot(guard, thief, blows, used, held, held_at)
    if blows.guard or blows.thief then self:blows(guard, thief, blows.guard, blows.thief) end
    if self.phase ~= "playing" then return end -- he is dead
    self:bleed(thief)
    if used.thief or not thief.waits then self:use(thief, used.thief, held.thief == "stash" and held_at.thief or nil, held.thief == "torch" or held.thief == "lamp" or held.thief == "pick") end
    if self.phase ~= "playing" then return end -- he is out
    if used.guard or not guard.waits then self:use_light(guard, used.guard, held.guard, held_at.guard) end
    if used.thief or not thief.waits then self:use_light(thief, used.thief, held.thief, held_at.thief) end
    self:see_lights(guard)
    self:see_lights(thief)
    self:see_bells(thief)
    self:see_what_is_gone(guard)
    self.time_left = math.max(0, self.time_left - Rules.TICK)
    if self.time_left <= 0 then self:end_round("time") end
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
    local starved = { 0, 0 } -- by seat, also when only one came
    for _, player in pairs(self.players) do starved[player.seat] = player.starved end
    playtest.record({ type = "end", ticks = self.tick, starved = starved, stats = net.stats(), why = why })
    for id in pairs(self.peers) do net.disconnect(id) end
    net.flush()
    scene.quit(code)
end

function Server:pose(role)
    local player = self.players[role]
    if role == "thief" and self.phase ~= "waiting" and self.thief.wounds >= Rules.deadly_wounds then return "dead" end
    if self.tick < player.effects.stun_until then return "stunned" end
    return (player.stashing > 0 or player.working > 0) and "stashing" or "normal"
end

-- What the thief alone is told. Between rounds only his wounds: what he had says what the round was worth.
function Server:private(thief)
    local t = self.thief
    if self.phase == "over" or self.phase == "final" or self.phase == "waiting" then
        return { wounds = self.phase ~= "waiting" and t.wounds or 0, order = 0, open = 0, used = 0, carried = 0, stashed = 0, loot = 0, stashing = 0 }
    end
    return { wounds = t.wounds, order = t.order, open = t.open, used = t.used, carried = t.carried, stashed = t.stashed, loot = t.loot,
        stashing = math.min(255, math.floor(255 * thief.stashing / Rules.ticks(Rules.stash_time))) }
end

function Server:send_snapshots()
    local waits = self.paused and self:waits() or 0
    for role, player in pairs(self.players) do
        local rival = self.players[OTHER[role]]
        local asleep = self:sightless(player) and self.phase == "playing"
        local seen = rival and not asleep and self.sight:sees(role, player, rival, self.tick)
        self:tell(player, Protocol.snapshot({
            tick = self.tick, role = role, phase = self.phase, round = self.round % 256, time_left = self.time_left,
            waits = waits, frozen_until = self.paused and NEVER or self.frozen_until, gone = role == "thief" and self.gone or self.gone_seen,
            lights = player.lights, broken = player.broken, working = math.min(255, math.floor(255 * player.working / Rules.ticks(player.work_time or 1))), lamp = self:lamp_for(player),
            doors = player.doors, locks = player.locks, bells = player.bells, strong = player.strong, ack = player.ack, margin = player.margin, own = player.state, spent = player.spent, pause = player.pause, blows = player.blows, effects = player.effects,
            rival = seen and { position = rival.state.position, height = rival.state.height, lean = rival.state.lean, grounded = rival.state.grounded, yaw = rival.state.yaw,
                pose = self:pose(OTHER[role]), blows = rival.blows, helmet = (Hands.of(rival.state).helmet or 0) > 0,
                handling = Hands.busy(rival.state) or rival.state.turn ~= nil or self.phase == "playing" and Hands.aims(rival.role, (rival.last or { buttons = 0 }).buttons) } or nil,
            private = role == "thief" and self:private(player) or nil,
        }), false)
        if not asleep and player.peer then self:find_marks(player) end
    end
end

-- Blood he has not found yet, a few marks at a time: he is told of one when he could see it, in the light.
function Server:find_marks(player)
    for _ = 1, math.min(MARKS_AT_ONCE, #self.marks) do
        player.mark_at = player.mark_at % #self.marks + 1
        local i = player.mark_at
        if not player.marks_told[i] and self.sight:finds(player, self.marks[i], LOOK_FAR) then
            player.marks_told[i] = true
            self:tell(player, Protocol.event("blood", self.marks[i]), true)
        end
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
