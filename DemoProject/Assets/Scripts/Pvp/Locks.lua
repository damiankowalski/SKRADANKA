-- The locks of the duel's doors (docs/Multiplayer.md, "Locks"): the guard turns his key in them, the thief picks them. Where on a door a
-- lock is, and the bar that stands there while it is picked, are the game for one's (Scripts/Shared/Lock.lua).
--
-- Which doors are locked is one number, a bit each. The server has the true one; each player has his own, the doors he knows to be locked:
-- the guard all of them when a round begins (not that one has been picked since), the thief only those he has tried. As with Hands.step
-- the guard's key turns by a function of a state and an input alone, on the server and, predicted and replayed, on his client.
local Doors = require("Scripts/Pvp/Doors")
local Lock = require("Scripts/Shared/Lock")
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")

local Locks = {}

function Locks.bit(i) return 1 << (i - 1) end

-- Is door i shut, and has it stopped?
function Locks.shut(doors, i)
    local swing, target = Doors.at(doors, i)
    return swing == 0 and target == 0
end

-- Does he know door i to be locked? know: World:door_first's.
function Locks.known(know, i) return (know.locks or 0) & Locks.bit(i) ~= 0 and Locks.shut(know.doors, i) end

-- A mask after one door's lock is turned.
function Locks.set(mask, i, locked) return locked and mask | Locks.bit(i) or mask & ~Locks.bit(i) end

-- The guard's key. turn: what he is at, { door, left (ticks), opens (he wants to go through) }; nil: nothing. pressed: { use, key }, the
-- keys that went down with this input; door: what F would work here (World:door_first), when it was pressed. Returns the turn, and once the
-- key has turned the door and whether it is locked now. He turns it by what he knows: in a lock picked meanwhile it finds no bolt.
function Locks.step(world, state, pressed, free, know, door)
    local turn = state.turn
    if turn then
        if not free or not Locks.shut(know.doors, turn.door) then return nil end
        if turn.left > 1 then return { door = turn.door, left = turn.left - 1, opens = turn.opens } end
        return nil, { door = turn.door, opens = turn.opens, locked = not turn.opens and know.locks & Locks.bit(turn.door) == 0 }
    end
    if not free then return nil end
    if door and Locks.known(know, door) then return { door = door, left = Rules.ticks(Rules.key_time), opens = true } end
    if pressed.key then
        local i = world:door_for(state.position, know.doors)
        if i and Locks.shut(know.doors, i) then return { door = i, left = Rules.ticks(Rules.key_time), opens = false } end
    end
    return nil
end

function Locks.same(a, b)
    return a == b or a ~= nil and b ~= nil and a.door == b.door and a.left == b.left and a.opens == b.opens
end

-- Where a door's lock is picked from a position, for the ear and for the bar on the screen.
function Locks.anchor(world, i, position)
    local door = world.doors.list[i]
    return Lock.anchor(door.lock, door.leaf, Lock.side(door.leaf, position))
end

-- For how long door i's lock is picked; strong: the mask of the stronger ones.
function Locks.pick_time(strong, i) return (strong or 0) & Locks.bit(i) ~= 0 and Rules.brace_pick_time or Rules.pick_time end

-- After how many ticks of picking a pin is set; the last one opens it. time: pick_time's.
function Locks.pin_set(ticks, time)
    local all = Rules.ticks(time or Rules.pick_time)
    return ticks < all and ticks * Lock.PINS // all > (ticks - 1) * Lock.PINS // all
end

return Locks
