-- Where a player wants to look: the direction his mouse has pointed out, and how far his view still has to turn to it. The view
-- itself only ever turns at Rules.turn_speed (Move.look, on both ends alike), so nothing here can make it faster.
--
-- * What the hand is ahead of the view waits, up to `most` (half a turn: one swipe turns him right round).
-- * A hand that goes back means it: what was waiting is dropped and the view starts back at once, so a small move the other
--   way stops a turn. Only a move, not a tremble: it has to come to TURN_BACK degrees, and not in dribs.
local Rules = require("Scripts/Pvp/Rules")

local Look = {}
Look.__index = Look

Look.MOST = { 180, 45 }       -- degrees that may wait, the choices
local TURN_BACK = 2           -- degrees of the hand's way against the turn
local FORGET = 0.15           -- seconds after which a tremble the other way no longer counts

function Look.new() return setmetatable({ most = Look.MOST[1], yaw = nil, pitch = nil, back = { 0, 0 }, quiet = { 0, 0 } }, Look) end

-- Wants what it sees: at the start, and wherever he is put.
function Look:rest(state)
    self.yaw, self.pitch = state.yaw, state.pitch
    self.back, self.quiet = { 0, 0 }, { 0, 0 }
end

-- How far the view has to turn, in units.
function Look:waiting(state)
    if not self.yaw then return 0, 0 end
    return Rules.way(state.yaw, self.yaw), self.pitch - state.pitch
end

-- One axis: `wait` is what waits, `moved` the hand's way this tick. Returns what waits now.
function Look:turn(axis, wait, moved)
    local against = moved * wait < 0
    self.quiet[axis] = against and 0 or self.quiet[axis] + Rules.TICK
    if against then
        self.back[axis] = self.back[axis] + moved
    elseif moved ~= 0 or self.quiet[axis] > FORGET then
        -- Going on takes a tremble back; one that has been over for a while is forgotten.
        local left = math.abs(self.back[axis]) - math.abs(moved)
        self.back[axis] = left > 0 and self.quiet[axis] <= FORGET and (self.back[axis] > 0 and left or -left) or 0
    end
    local now = wait + moved
    if math.abs(self.back[axis]) >= Rules.units(TURN_BACK) and now * self.back[axis] < 0 then
        now = self.back[axis] -- only what the hand has done since it turned back
    end
    if now * wait <= 0 then self.back[axis] = 0 end
    local most = self.most >= 180 and Rules.UNITS // 2 - 1 or Rules.units(self.most)
    return math.max(-most, math.min(most, now))
end

-- The hand moved this much (units) with the view at `state`. Returns the wanted direction, for the input.
function Look:move(state, yaw, pitch)
    if not self.yaw then self:rest(state) end
    local wait_yaw, wait_pitch = self:waiting(state)
    self.yaw = (state.yaw + self:turn(1, wait_yaw, yaw)) % Rules.SPAN
    self.pitch = math.max(Rules.units(Rules.pitch_min), math.min(Rules.units(Rules.pitch_max), state.pitch + self:turn(2, wait_pitch, pitch)))
    return self.yaw, self.pitch
end

return Look
