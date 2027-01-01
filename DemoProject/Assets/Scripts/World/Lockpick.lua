-- Picking a lock. A progress bar stands at the lock on the screen (Scripts/Shared/Lock.lua). Under it a
-- row of letters from W, A, S, D, drawn at random, to press in order: each right key sets a pin; a wrong
-- one makes the pick slip and the last pin set falls back.
-- The thief cannot walk meanwhile (W, A, S, D are the letters); F gives up.
--
-- Started by Scripts/World/Door.lua; the thief's script calls update() every frame while busy
-- (Player:start_busy), right after his camera has moved, and update() draws it.

local Lock = require("Scripts/Shared/Lock")
local Noises = require("Scripts/AI/Noises")

local Lockpick = {
    letters = { "W", "A", "S", "D" },
    slip_penalty = 1,  -- pins lost on a wrong key
    letter_scale = 3,    -- ui.text's scale; the next letter is larger
    next_scale = 4,
}
Lockpick.__index = Lockpick

-- door: the Door script instance; pins: how many letters; user: the thief's entity.
function Lockpick.new(door, pins, user)
    local self = setmetatable({ door = door, sequence = {}, index = 1, done = false, slip = 0 }, Lockpick)
    for i = 1, math.max(1, pins) do self.sequence[i] = Lockpick.letters[math.random(#Lockpick.letters)] end
    self.user = user
    self.side = user and user:valid() and Lock.side(door, user:get_position()) or 1 -- the thief's side of the door
    return self
end

function Lockpick:progress() return (self.index - 1) / #self.sequence end
function Lockpick:current() return self.sequence[self.index] end

-- The place in the scene.
function Lockpick:anchor()
    local lock = self.door.lock and self.door.lock:valid() and self.door.lock:get_position() or (self.door:center() + vec3(0, 1, 0))
    return Lock.anchor(lock, self.door, self.side)
end

-- One key: true when it set a pin.
function Lockpick:press(key)
    if self.done then return false end
    local at = self:anchor()
    if key == self.sequence[self.index] then
        self.index = self.index + 1
        Noises.emit("Pick", at, self.user)
        if self.index > #self.sequence then self:finish(true) end
        return true
    end
    self.index = math.max(1, self.index - Lockpick.slip_penalty)
    self.slip = 0.35
    Noises.emit("PickSlip", at, self.user)
    return false
end

function Lockpick:finish(success)
    if self.done then return end
    self.done = true
    self.door:picking_done(success, self.user)
end

-- Gone without a result (the door was opened by someone else).
function Lockpick:abort() self.done = true end

-- The thief's input, every frame while busy. Returns false once it is over.
function Lockpick:update(player, dt)
    if self.done then return false end
    self.slip = math.max(self.slip - dt, 0)
    if player.controls.key_pressed("F") then
        self:finish(false)
        return false
    end
    for _, key in ipairs(Lockpick.letters) do
        if player.controls.key_pressed(key) then self:press(key) end
    end
    local w, h = ui.width(), ui.height()
    local hint = "[W A S D] pick the lock   [F] give up"
    ui.text((w - ui.text_width(hint, 2)) / 2, h - 130, hint, 2, { 1, 1, 1, 0.7 }) -- low: the bar stands near the middle
    if not self.done then self:draw() end
    return not self.done
end

function Lockpick:draw()
    local spacing, pad, letters = Lock.SPACING, Lock.PADDING, 7 * Lockpick.next_scale -- a capital is 7 x its scale tall
    local left, top = Lock.draw(self:anchor(), #self.sequence, self:progress(), pad + letters)
    -- The letters, centred under the bar: set ones dim, the next one large and bright (red after a slip).
    local middle = top + Lock.BAR_HEIGHT + pad + letters / 2
    for i, letter in ipairs(self.sequence) do
        local color = { 0.9, 0.9, 0.9, 0.85 }
        if i < self.index then
            color = { 0.45, 0.6, 0.4, 0.8 }
        elseif i == self.index then
            color = self.slip > 0 and { 1.0, 0.25, 0.2, 1.0 } or { 1.0, 0.9, 0.35, 1.0 }
        end
        local scale = i == self.index and Lockpick.next_scale or Lockpick.letter_scale
        ui.text(left + (i - 0.5) * spacing - ui.text_width(letter, scale) / 2, middle - 3.5 * scale, letter, scale, color)
    end
end

return Lockpick
