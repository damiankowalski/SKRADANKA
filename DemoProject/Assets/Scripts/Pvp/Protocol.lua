-- What the duel's two ends say to each other (docs/Multiplayer.md). Everything that arrives is a stranger's until it has
-- been through decode_*: those return nil for whatever is not exactly a message we know, and never raise an error.
--
-- Client to server: hello (the role it wants), a speed of turning where the server lets players choose it, and inputs (keys, view angles and
-- which moment of the rival was on the screen; never a position).
-- Server to client: welcome or refused, and snapshots.
local Protocol = { VERSION = 5, MAX_INPUTS = 16 }

Protocol.SEEN = 16 -- parts of a tick in an input's `seen`, which starts again from 0 every 65536 (68 s)

Protocol.ROLES = { "guard", "thief" } -- on the wire: 1, 2 (0: any)
Protocol.PHASES = { "waiting", "playing", "over" }
Protocol.RESULTS = { "none", "caught", "escaped", "left" }
Protocol.REFUSALS = { "version", "taken" }

-- The input's buttons.
Protocol.FORWARD, Protocol.LEFT, Protocol.BACK, Protocol.RIGHT = 1, 2, 4, 8
Protocol.RUN, Protocol.SPRINT, Protocol.CROUCH, Protocol.CATCH = 16, 32, 64, 128

local HELLO, INPUTS, WELCOME, REFUSED, SNAPSHOT, TURNING = 1, 2, 3, 4, 5, 10
local HELLO_FORMAT = "<BI2B"
local INPUTS_HEAD, INPUT_FORMAT = "<BI4B", "<BI4i2I2"
local ANSWER_FORMAT = "<BI2BB" -- welcome (the role, may he choose the speed of turning) and refused (why)
local TURNING_FORMAT = "<BI2"    -- degrees a second
-- tick, phase, result, round, time left, frozen until tick, guard's swings, speed of turning (units a tick) | ack, margin, x y z, fall speed, height, yaw, pitch,
-- cooldown | is there a rival, x y z, height, yaw
local SNAPSHOT_FORMAT = "<BI4BBI2fI4BI2" .. "I4i1fffffI4i2f" .. "BffffI2"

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

-- The message's kind, for the end that has to tell them apart; nil: not one of ours.
function Protocol.kind(data)
    local names = { [HELLO] = "hello", [INPUTS] = "inputs", [WELCOME] = "welcome", [REFUSED] = "refused", [SNAPSHOT] = "snapshot", [TURNING] = "turning" }
    return names[data:byte(1)]
end

function Protocol.hello(role)
    return string.pack(HELLO_FORMAT, HELLO, Protocol.VERSION, role and index_of(Protocol.ROLES, role) or 0)
end

function Protocol.decode_hello(data)
    if #data ~= string.packsize(HELLO_FORMAT) then return nil end
    local kind, version, role = string.unpack(HELLO_FORMAT, data)
    if kind ~= HELLO or role > #Protocol.ROLES then return nil end
    return { version = version, role = Protocol.ROLES[role] }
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

function Protocol.turning(degrees) return string.pack(TURNING_FORMAT, TURNING, degrees) end
function Protocol.decode_turning(data)
    if #data ~= string.packsize(TURNING_FORMAT) then return nil end
    local kind, degrees = string.unpack(TURNING_FORMAT, data)
    return kind == TURNING and degrees or nil
end

function Protocol.welcome(role, free) return string.pack(ANSWER_FORMAT, WELCOME, Protocol.VERSION, index_of(Protocol.ROLES, role), free and 1 or 0) end
function Protocol.refused(why) return string.pack(ANSWER_FORMAT, REFUSED, Protocol.VERSION, index_of(Protocol.REFUSALS, why), 0) end

function Protocol.decode_answer(data)
    if #data ~= string.packsize(ANSWER_FORMAT) then return nil end
    local kind, version, value, free = string.unpack(ANSWER_FORMAT, data)
    if kind == WELCOME and Protocol.ROLES[value] then return { version = version, role = Protocol.ROLES[value], free = free ~= 0 } end
    if kind == REFUSED and Protocol.REFUSALS[value] then return { version = version, refused = Protocol.REFUSALS[value] } end
    return nil
end

function Protocol.snapshot(s)
    local own, rival = s.own, s.rival
    return string.pack(SNAPSHOT_FORMAT, SNAPSHOT, s.tick, index_of(Protocol.PHASES, s.phase), index_of(Protocol.RESULTS, s.result), s.round,
        s.time_left, s.frozen_until, s.swings, s.turn,
        s.ack, math.max(-127, math.min(127, s.margin)), own.position.x, own.position.y, own.position.z, own.fall, own.height, own.yaw,
        own.pitch, s.cooldown,
        rival and 1 or 0, rival and rival.position.x or 0, rival and rival.position.y or 0, rival and rival.position.z or 0,
        rival and rival.height or 0, rival and rival.yaw % 65536 or 0)
end

function Protocol.decode_snapshot(data)
    if #data ~= string.packsize(SNAPSHOT_FORMAT) then return nil end
    local kind, tick, phase, result, round, time_left, frozen_until, swings, turn, ack, margin, x, y, z, fall, height, yaw, pitch, cooldown,
        has_rival, rx, ry, rz, rheight, ryaw = string.unpack(SNAPSHOT_FORMAT, data)
    if kind ~= SNAPSHOT or not Protocol.PHASES[phase] or not Protocol.RESULTS[result] then return nil end
    if not finite(time_left, x, y, z, fall, height, cooldown, rx, ry, rz, rheight) then return nil end
    return {
        tick = tick, phase = Protocol.PHASES[phase], result = Protocol.RESULTS[result], round = round, time_left = time_left,
        frozen_until = frozen_until, swings = swings, turn = turn, ack = ack, margin = margin, cooldown = cooldown,
        own = { position = vec3(x, y, z), fall = fall, height = height, yaw = yaw, pitch = pitch },
        rival = has_rival == 1 and { position = vec3(rx, ry, rz), height = rheight, yaw = ryaw } or nil,
    }
end

return Protocol
