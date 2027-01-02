-- What the duel's two ends say to each other (docs/Multiplayer.md). Everything that arrives is a stranger's until it has
-- been through decode_*: those return nil for whatever is not exactly a message we know, and never raise an error.
--
-- Client to server: hello (the role it wants first, the match's code, and when it comes back the token it was given), choose (the thief's order), shop (what he buys) and inputs (keys, view angles
-- and which moment of the rival was on the screen; never a position).
-- Server to client: welcome or refused, snapshots, the round's layout of small loot, events (marks on the ground), sounds, and the
-- match's result, which is sent once the last round is over and not before.
--
-- What only the thief may know (his order, the open stashes, what he carries) is in a part of the snapshot that is written
-- for him alone; the guard's snapshot has no place for it, so it cannot get there by mistake.
local Doors = require("Scripts/Pvp/Doors")

local Protocol = { VERSION = 20, MAX_INPUTS = 16 }

Protocol.SEEN = 16 -- parts of a tick in an input's `seen`, which starts again from 0 every 65536 (68 s)
Protocol.TARGETS, Protocol.STASHES, Protocol.LOOT = 3, 4, 20
Protocol.DOORS = nil -- as many as the map has (Protocol.for_map)

Protocol.ROLES = { "guard", "thief" } -- on the wire: 1, 2 (0: any)
Protocol.OTHER = { guard = "thief", thief = "guard" }
Protocol.PHASES = { "waiting", "choosing", "shopping", "playing", "over", "final" }
Protocol.POSES = { "normal", "stunned", "dead", "stashing" }
Protocol.ENDS = { "killed", "escaped", "time" }
Protocol.EVENTS = { "blood", "splash", "flash" } -- what is seen, and where: on the ground, a bolt's water, a grenade that goes off
-- What is heard: how things sound, never where they are. A footstep is "step" and its floor.
Protocol.SOUNDS = { "miss", "hit", "stun", "blocked", "douse", "light", "switch", "smash", "take", "stash", "doorOpen", "doorShut",
    "lampDown", "lampUp", "lampOut", "flint", "pour", "shot", "splash", "reload",
    "pick", "key", "keyLoose", "locked", "throw", "flash", "bandage", "bell", "brace", "hang",
    "stepStone", "stepCarpet", "stepGrass", "stepMoss", "stepWood", "stepGravel", "stepMetal" }
Protocol.REFUSALS = { "version", "taken", "code", "guesses" } -- guesses: too many wrong codes, he has to wait
Protocol.NO_TOKEN = string.rep("\0", 16)

-- The input's buttons.
Protocol.FORWARD, Protocol.LEFT, Protocol.BACK, Protocol.RIGHT = 1, 2, 4, 8
Protocol.RUN, Protocol.SPRINT, Protocol.CROUCH, Protocol.STRIKE, Protocol.USE = 16, 32, 64, 128, 256
Protocol.LEAN_LEFT, Protocol.LEAN_RIGHT, Protocol.JUMP = 512, 1024, 2048
Protocol.AIM, Protocol.LAMP, Protocol.KEY = 4096, 8192, 16384 -- the thief's crossbow up; the guard's lamp put out or lit, the thief's grenade thrown; the guard's key turned
Protocol.ITEM, Protocol.GEAR = 32768, 65536 -- T: the thief throws a water bomb, held: the guard fits a stronger lock; B held: the thief's bandage, the guard's bell, hung or taken down

local HELLO, INPUTS, WELCOME, REFUSED, SNAPSHOT, CHOOSE, LAYOUT, EVENT, RESULT, SOUND, BOLT, GRENADE, SHOP = 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13
local NAMES = { "hello", "inputs", "welcome", "refused", "snapshot", "choose", "layout", "event", "result", "sound", "bolt", "grenade", "shop" }
local HELLO_HEAD, HELLO_FORMAT = "<BI2", "<BI2Bc16s1" -- the head stays as it is for ever: whoever has another version is told so
local CHOOSE_FORMAT = "<BB"               -- the ordered targets, a bit each
local INPUTS_HEAD, INPUT_FORMAT = "<BI4B", "<I3I2i2I2"
local ANSWER_FORMAT = "<BI2BB"            -- refused (why), and the beginning of welcome (role, seat; then his token)
-- tick, his role, phase, round, time left, frozen until tick, what is gone as far as he knows (a bit each: targets, loot),
-- the lights that burn and those smashed as far as he knows (a bit each), how far he is with a torch (0-255) |
-- how the doors stand as far as he knows (Doors.lua), and which he knows to be locked, to have a bell and a stronger lock (a bit each) |
-- ack, margin, x y z, fall speed, height, lean, yaw, pitch, pause left, his blows, stands until, slowed until, slowed
-- to %, pace %, without senses until, blinded until | flags (is there a rival; do he and the rival stand on something; is F still held from a door), the rival's x y z,
-- height, lean, yaw, pose, blows | the guard's lamp as far as he knows: flags (1: he knows of it, 2: it is in the guard's hand, 4: the
-- rival sets it down or holds a crossbow up, 8: G is still held, 16: B is still held, 32: the rival wears a helmet), where its foot stands or, in a hand, its flame, and how brightly it burns |
-- for how many seconds yet the match waits for a player whose connection is gone (0: both are there)
local SNAPSHOT_FORMAT = nil
-- The thief's alone: wounds, order, open stashes, stashes used, the target he carries, targets stashed, small loot carried,
-- how far he is with the stash (0-255), his bolts, ticks until the crossbow is loaded, his flash grenades, water bombs and bandages.
local PRIVATE_FORMAT = "<BBBBBBI2BBBBBB"
-- The guard's alone: the oil left in his lamp as far as he knows (0-65535: full), ticks until he has set it down; the door his key turns
-- in (0: none; 128 more: he goes through), and for how many ticks yet; his bells, his stronger locks, his helmet.
local GUARD_FORMAT = "<I2BBBBBB"
local BOLT_FORMAT = "<Bffffff" -- a bolt in the air: where, and where it goes
local SHOP_FORMAT = "<BBBBBB" -- is he ready; how many of each thing of Shop.ITEMS
local GRENADE_FORMAT = "<BBfffffff" -- a flash grenade (1: a water bomb): where, where it goes, and for how long it has been on its way
local EVENT_FORMAT = "<BBfff"
local SOUND_FORMAT = "<BBi1i1i1BBI2" -- which, the way it comes from (127: 1; all 0: he made it himself), level and muffling (25: 1),
-- and the server's tick, which starts again from 0 every 65536
local RESULT_HEAD, RESULT_ROUND = "<BBB", "<BI2BfB" -- winner's seat (0: a draw), rounds | the thief's seat, score, targets, time, end

local SHUT = nil

-- A snapshot tells of every door of the map, so both ends first have to know how many there are (World.new). A snapshot made for another
-- number is none of ours.
function Protocol.for_map(doors)
    Protocol.DOORS, SHUT = doors, Doors.shut(doors)
    SNAPSHOT_FORMAT = "<BI4BBBfI4I4I3I3Bc" .. doors .. "I4I4I4I4i1ffffffI2i2fBI4I4BBI4I4" .. "BfffffI2BB" .. "BfffB" .. "B"
end

local function index_of(list, value)
    for i, v in ipairs(list) do
        if v == value then return i end
    end
    return nil
end

local function finite(...)
    for i = 1, select("#", ...) do
        local x = select(i, ...)
        if x ~= x or x == math.huge or x == -math.huge then return false end
    end
    return true
end

local function flag(value) return value and 1 or 0 end

-- The bits set in a mask of n.
function Protocol.count(mask, n)
    local count = 0
    for i = 0, n - 1 do count = count + ((mask >> i) & 1) end
    return count
end

-- The message's kind, for the end that has to tell them apart; nil: not one of ours.
function Protocol.kind(data) return NAMES[data:byte(1)] end

function Protocol.hello(role, code, token)
    return string.pack(HELLO_FORMAT, HELLO, Protocol.VERSION, role and index_of(Protocol.ROLES, role) or 0, token or Protocol.NO_TOKEN, code or "")
end

function Protocol.decode_hello(data)
    local head = string.packsize(HELLO_HEAD)
    if #data < head then return nil end
    local kind, version = string.unpack(HELLO_HEAD, data)
    if kind ~= HELLO then return nil end
    if version ~= Protocol.VERSION then return { version = version } end
    if #data < head + 18 or #data ~= head + 18 + data:byte(head + 18) then return nil end
    local _, _, role, token, code = string.unpack(HELLO_FORMAT, data)
    if role > #Protocol.ROLES then return nil end
    return { version = version, role = Protocol.ROLES[role], token = token ~= Protocol.NO_TOKEN and token or nil, code = code }
end

function Protocol.choose(order) return string.pack(CHOOSE_FORMAT, CHOOSE, order) end

-- The order as a mask; nil unless it is exactly as many targets as the rule says.
function Protocol.decode_choose(data, size)
    if #data ~= string.packsize(CHOOSE_FORMAT) then return nil end
    local kind, order = string.unpack(CHOOSE_FORMAT, data)
    if kind ~= CHOOSE or order >= 1 << Protocol.TARGETS or Protocol.count(order, Protocol.TARGETS) ~= size then return nil end
    return order
end

-- A basket of the shop, and whether he is done. Whether he may have it is Shop.valid's to say.
function Protocol.shop(basket, ready)
    return string.pack(SHOP_FORMAT, SHOP, flag(ready), basket[1] or 0, basket[2] or 0, basket[3] or 0, basket[4] or 0)
end

function Protocol.decode_shop(data)
    if #data ~= string.packsize(SHOP_FORMAT) then return nil end
    local kind, ready, a, b, c, d = string.unpack(SHOP_FORMAT, data)
    if kind ~= SHOP or ready > 1 then return nil end
    return { a, b, c, d }, ready == 1
end

-- inputs: the newest last, `first` the sequence number of the first; each { buttons, yaw, pitch, seen }.
function Protocol.inputs(first, inputs)
    local parts = { string.pack(INPUTS_HEAD, INPUTS, first, #inputs) }
    for _, input in ipairs(inputs) do
        parts[#parts + 1] = string.pack(INPUT_FORMAT, input.buttons, input.yaw, input.pitch, input.seen or 0)
    end
    return table.concat(parts)
end

function Protocol.decode_inputs(data)
    local head, each = string.packsize(INPUTS_HEAD), string.packsize(INPUT_FORMAT)
    if #data < head then return nil end
    local kind, first, count = string.unpack(INPUTS_HEAD, data)
    if kind ~= INPUTS or count < 1 or count > Protocol.MAX_INPUTS or #data ~= head + count * each then return nil end
    local inputs = {}
    for i = 1, count do
        local buttons, yaw, pitch, seen = string.unpack(INPUT_FORMAT, data, head + (i - 1) * each + 1)
        inputs[i] = { buttons = buttons, yaw = yaw, pitch = pitch, seen = seen }
    end
    return first, inputs
end

-- An input's `seen` for a server time in ticks, and back: how many ticks before `tick` that was. A made-up one is only a
-- number: who asks limits it.
function Protocol.seen(ticks) return math.floor(ticks * Protocol.SEEN + 0.5) % 65536 end
function Protocol.seen_age(tick, seen)
    local age = (tick * Protocol.SEEN - seen) % 65536
    return (age >= 32768 and age - 65536 or age) / Protocol.SEEN
end

function Protocol.welcome(role, seat, token)
    return string.pack(ANSWER_FORMAT, WELCOME, Protocol.VERSION, index_of(Protocol.ROLES, role), seat) .. (token or Protocol.NO_TOKEN)
end
function Protocol.refused(why) return string.pack(ANSWER_FORMAT, REFUSED, Protocol.VERSION, index_of(Protocol.REFUSALS, why), 0) end

function Protocol.decode_answer(data)
    local size = string.packsize(ANSWER_FORMAT)
    if #data ~= size and #data ~= size + #Protocol.NO_TOKEN then return nil end
    local kind, version, value, seat = string.unpack(ANSWER_FORMAT, data)
    if kind == WELCOME and #data > size and Protocol.ROLES[value] then
        return { version = version, role = Protocol.ROLES[value], seat = seat, token = data:sub(size + 1) }
    end
    if kind == REFUSED and #data == size and Protocol.REFUSALS[value] then return { version = version, refused = Protocol.REFUSALS[value] } end
    return nil
end

-- s.private only for the thief: { wounds, order, open, used, carried, stashed, loot, stashing }. s.lamp: { at, held, level (0-1), fuel
-- (0-1, the guard's own) } or nil; own.hands: Hands.lua's; own.turn: Locks.lua's.
local function byte_of(part) return math.max(0, math.min(255, math.ceil(part * 255))) end
function Protocol.snapshot(s)
    local own, rival, effects, private = s.own, s.rival, s.effects, s.private
    local lamp, hands = s.lamp, own.hands or {}
    local data = string.pack(SNAPSHOT_FORMAT, SNAPSHOT, s.tick, index_of(Protocol.ROLES, s.role), index_of(Protocol.PHASES, s.phase), s.round,
        s.time_left, s.frozen_until, s.gone, s.lights or 0, s.broken or 0, s.working or 0, s.doors or SHUT, s.locks or 0, s.bells or 0, s.strong or 0,
        s.ack, math.max(-127, math.min(127, s.margin)), own.position.x, own.position.y, own.position.z, own.fall, own.height, own.lean or 0, own.yaw,
        own.pitch, s.pause, s.blows, effects.stop_until, effects.slow_until, effects.slow, effects.pace, effects.stun_until, effects.blind_until or 0,
        flag(rival) | flag(own.grounded ~= false) << 1 | flag(rival and rival.grounded ~= false) << 2 | flag(s.spent) << 3,
        rival and rival.position.x or 0, rival and rival.position.y or 0, rival and rival.position.z or 0,
        rival and rival.height or 0, rival and rival.lean or 0, rival and rival.yaw % 65536 or 0, rival and index_of(Protocol.POSES, rival.pose) or 1, rival and rival.blows or 0,
        flag(lamp) | flag(lamp and lamp.held) << 1 | flag(rival and rival.handling) << 2 | flag(hands.spent) << 3 | flag(hands.fitted) << 4 | flag(rival and rival.helmet) << 5,
        lamp and lamp.at.x or 0, lamp and lamp.at.y or 0, lamp and lamp.at.z or 0, lamp and byte_of(lamp.level) or 0,
        math.min(255, s.waits or 0))
    if s.role ~= "thief" then
        return data .. string.pack(GUARD_FORMAT, lamp and math.max(0, math.min(65535, math.ceil((lamp.fuel or 0) * 65535))) or 0, hands.lay or 0,
            own.turn and own.turn.door | flag(own.turn.opens) << 7 or 0, own.turn and own.turn.left or 0,
            hands.bells or 0, hands.braces or 0, hands.helmet or 0)
    end
    return data .. string.pack(PRIVATE_FORMAT, private.wounds, private.order, private.open, private.used, private.carried, private.stashed,
        private.loot, private.stashing, hands.bolts or 0, hands.reload or 0, hands.flashes or 0, hands.bombs or 0, hands.bandages or 0)
end

function Protocol.decode_snapshot(data)
    local size = string.packsize(SNAPSHOT_FORMAT)
    local thiefs = #data == size + string.packsize(PRIVATE_FORMAT)
    if not thiefs and #data ~= size + string.packsize(GUARD_FORMAT) then return nil end
    local kind, tick, role, phase, round, time_left, frozen_until, gone, lights, broken, working, doors, locks, bells, strong, ack, margin, x, y, z, fall, height, lean, yaw, pitch, pause, blows,
        stop_until, slow_until, slow, pace, stun_until, blind_until, flags, rx, ry, rz, rheight, rlean, ryaw, pose, rblows, lamps, lx, ly, lz, level, waits = string.unpack(SNAPSHOT_FORMAT, data)
    if kind ~= SNAPSHOT or not Protocol.ROLES[role] or not Protocol.PHASES[phase] or not Protocol.POSES[pose] or not Doors.valid(doors) then return nil end
    if not finite(time_left, x, y, z, fall, height, lean, pause, rx, ry, rz, rheight, rlean, lx, ly, lz) then return nil end
    if (Protocol.ROLES[role] == "thief") ~= thiefs then return nil end
    local private, hands, turn = nil, nil, nil
    local lamp = lamps & 1 ~= 0 and { at = vec3(lx, ly, lz), held = lamps & 2 ~= 0, level = level / 255 } or nil
    if thiefs then
        local wounds, order, open, used, carried, stashed, loot, stashing, bolts, reload, flashes, bombs, bandages = string.unpack(PRIVATE_FORMAT, data, size + 1)
        if carried > Protocol.TARGETS then return nil end
        private = { wounds = wounds, order = order, open = open, used = used, carried = carried, stashed = stashed, loot = loot, stashing = stashing }
        hands = { bolts = bolts, reload = reload, flashes = flashes, bombs = bombs, bandages = bandages }
    else
        local fuel, lay, door, left, bells_left, braces, helmet = string.unpack(GUARD_FORMAT, data, size + 1)
        if door & 127 > Protocol.DOORS then return nil end
        if door ~= 0 then turn = { door = door & 127, left = left, opens = door & 128 ~= 0 } end
        if lamp then lamp.fuel = fuel / 65535 end
        hands = { lamp = lamp ~= nil and lamp.held, lay = lay, spent = lamps & 8 ~= 0, fitted = lamps & 16 ~= 0, at = lamp and not lamp.held and lamp.at or nil,
            bells = bells_left, braces = braces, helmet = helmet }
    end
    return {
        tick = tick, role = Protocol.ROLES[role], phase = Protocol.PHASES[phase], round = round, time_left = time_left,
        frozen_until = frozen_until, gone = gone, lights = lights, broken = broken, working = working, ack = ack, margin = margin, pause = pause, blows = blows, private = private, lamp = lamp, bells = bells, strong = strong, waits = waits,
        effects = { stop_until = stop_until, slow_until = slow_until, slow = slow, pace = pace, stun_until = stun_until, blind_until = blind_until },
        own = { position = vec3(x, y, z), fall = fall, height = height, lean = lean, grounded = flags & 2 ~= 0, spent = flags & 8 ~= 0, doors = doors, locks = locks, turn = turn, yaw = yaw, pitch = pitch, hands = hands },
        rival = flags & 1 ~= 0 and { position = vec3(rx, ry, rz), height = rheight, lean = rlean, grounded = flags & 4 ~= 0, yaw = ryaw, pose = Protocol.POSES[pose], blows = rblows, handling = lamps & 4 ~= 0, helmet = lamps & 32 ~= 0 } or nil,
    }
end

-- Where a round's small loot lies: { { spot (a number of the map's places), value }, ... }, LOOT of them.
function Protocol.layout(round, loot)
    local bytes = { string.char(LAYOUT, round) }
    for _, thing in ipairs(loot) do bytes[#bytes + 1] = string.char(thing.spot, thing.value) end
    return table.concat(bytes)
end

function Protocol.decode_layout(data)
    if #data ~= 2 + 2 * Protocol.LOOT or data:byte(1) ~= LAYOUT then return nil end
    local loot = {}
    for i = 1, Protocol.LOOT do loot[i] = { spot = data:byte(1 + 2 * i), value = data:byte(2 + 2 * i) } end
    return data:byte(2), loot
end

function Protocol.event(name, position) return string.pack(EVENT_FORMAT, EVENT, index_of(Protocol.EVENTS, name), position.x, position.y, position.z) end

function Protocol.decode_event(data)
    if #data ~= string.packsize(EVENT_FORMAT) then return nil end
    local kind, name, x, y, z = string.unpack(EVENT_FORMAT, data)
    if kind ~= EVENT or not Protocol.EVENTS[name] or not finite(x, y, z) then return nil end
    return { name = Protocol.EVENTS[name], position = vec3(x, y, z) }
end

function Protocol.bolt(at, velocity) return string.pack(BOLT_FORMAT, BOLT, at.x, at.y, at.z, velocity.x, velocity.y, velocity.z) end

function Protocol.decode_bolt(data)
    if #data ~= string.packsize(BOLT_FORMAT) then return nil end
    local kind, x, y, z, vx, vy, vz = string.unpack(BOLT_FORMAT, data)
    if kind ~= BOLT or not finite(x, y, z, vx, vy, vz) then return nil end
    return { at = vec3(x, y, z), velocity = vec3(vx, vy, vz) }
end

function Protocol.grenade(at, velocity, age, water) return string.pack(GRENADE_FORMAT, GRENADE, flag(water), at.x, at.y, at.z, velocity.x, velocity.y, velocity.z, age) end

function Protocol.decode_grenade(data)
    if #data ~= string.packsize(GRENADE_FORMAT) then return nil end
    local kind, water, x, y, z, vx, vy, vz, age = string.unpack(GRENADE_FORMAT, data)
    if kind ~= GRENADE or water > 1 or not finite(x, y, z, vx, vy, vz, age) then return nil end
    return { at = vec3(x, y, z), velocity = vec3(vx, vy, vz), age = age, water = water == 1 }
end

-- heard: { level, direction, muffling } of ai.hear; own: it is his own; tick: when it was made.
function Protocol.sound(name, heard, own, tick)
    local function part(x) return own and 0 or math.floor(x * 127 + 0.5) end
    local function byte(x) return math.max(0, math.min(255, math.floor(x * 25 + 0.5))) end
    local d = heard.direction
    return string.pack(SOUND_FORMAT, SOUND, index_of(Protocol.SOUNDS, name) or index_of(Protocol.SOUNDS, "stepStone"), part(d.x), part(d.y), part(d.z),
        byte(heard.level), byte(heard.muffling), (tick or 0) % 65536)
end

function Protocol.decode_sound(data)
    if #data ~= string.packsize(SOUND_FORMAT) then return nil end
    local kind, name, x, y, z, level, muffling, tick = string.unpack(SOUND_FORMAT, data)
    if kind ~= SOUND or not Protocol.SOUNDS[name] then return nil end
    return { name = Protocol.SOUNDS[name], heard = true, own = x == 0 and y == 0 and z == 0, direction = vec3(x, y, z) * (1 / 127), level = level / 25,
        muffling = muffling / 25, tick = tick }
end

-- rounds: { { seat (the thief's), score, targets, time, ending }, ... }.
function Protocol.result(winner, rounds)
    local parts = { string.pack(RESULT_HEAD, RESULT, winner, #rounds) }
    for _, r in ipairs(rounds) do
        parts[#parts + 1] = string.pack(RESULT_ROUND, r.seat, r.score, r.targets, r.time, index_of(Protocol.ENDS, r.ending))
    end
    return table.concat(parts)
end

function Protocol.decode_result(data)
    local head, each = string.packsize(RESULT_HEAD), string.packsize(RESULT_ROUND)
    if #data < head then return nil end
    local kind, winner, count = string.unpack(RESULT_HEAD, data)
    if kind ~= RESULT or winner > 2 or #data ~= head + count * each then return nil end
    local rounds = {}
    for i = 1, count do
        local seat, score, targets, time, ending = string.unpack(RESULT_ROUND, data, head + (i - 1) * each + 1)
        if seat < 1 or seat > 2 or not Protocol.ENDS[ending] or not finite(time) then return nil end
        rounds[i] = { seat = seat, score = score, targets = targets, time = time, ending = Protocol.ENDS[ending] }
    end
    return { winner = winner, rounds = rounds }
end

return Protocol
