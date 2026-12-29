-- Picking a lock. A progress bar stands at the lock on the screen, over everything: the thief's own
-- body and walls never hide it, and it stays near the middle when the camera turns away from the
-- lock. Under it a row of letters from W, A, S, D, drawn at random, to press in order: each
-- right key sets a pin; a wrong one makes the pick slip and the last pin set falls back.
-- The thief cannot walk meanwhile (W, A, S, D are the letters); F gives up.
--
-- Started by Scripts/World/Door.lua; the thief's script calls update() every frame while busy
-- (Player:start_busy), right after his camera has moved, and update() draws it.

local Noises = require("Scripts/AI/Noises")

local Lockpick = {
    letters = { "W", "A", "S", "D" },
    slip_penalty = 1,  -- pins lost on a wrong key
    letter_spacing = 38, -- logical pixels between the letters' middles
    letter_scale = 3,    -- ui.text's scale; the next letter is larger
    next_scale = 4,
    bar_height = 10,
    standoff = 0.3,      -- metres out from the door: where the picking is heard, and the bar's place in the view
    padding = 12,        -- the dark panel's margin around the bar and the letters
}
Lockpick.__index = Lockpick

-- door: the Door script instance; pins: how many letters; user: the thief's entity.
function Lockpick.new(door, pins, user)
    local self = setmetatable({ door = door, sequence = {}, index = 1, done = false, slip = 0 }, Lockpick)
    for i = 1, math.max(1, pins) do self.sequence[i] = Lockpick.letters[math.random(#Lockpick.letters)] end
    self.user = user
    self.side = 1 -- the thief's side of the door
    if user and user:valid() then
        self.side = (user:get_position() - door:center()):dot(door:facing()) >= 0 and 1 or -1
    end
    return self
end

function Lockpick:progress() return (self.index - 1) / #self.sequence end
function Lockpick:current() return self.sequence[self.index] end

-- The place in the scene: above the lock, out from the door's face on the thief's side.
function Lockpick:anchor()
    local lock = self.door.lock and self.door.lock:valid() and self.door.lock:get_position() or (self.door:center() + vec3(0, 1, 0))
    return lock + self.door:facing() * (Lockpick.standoff * self.side) + vec3(0, 0.25, 0)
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

-- The panel's middle on the screen: at the lock, kept near the middle (clear of the objectives and the controls);
-- a lock behind the camera has no place on the screen, then it stands in the middle.
function Lockpick:screen_position()
    local w, h = ui.width(), ui.height()
    local x, y = ui.world_to_screen(self:anchor())
    if not x then return w * 0.5, h * 0.6 end
    return math.max(w * 0.4, math.min(w * 0.6, x)), math.max(h * 0.35, math.min(h * 0.75, y))
end

function Lockpick:draw()
    local count, spacing, pad = #self.sequence, Lockpick.letter_spacing, Lockpick.padding
    local x, y = self:screen_position()
    local width, letters = count * spacing, 7 * Lockpick.next_scale -- a capital is 7 x its scale tall
    local height = Lockpick.bar_height + pad + letters
    local left, top = x - width / 2, y - height / 2
    ui.rect(left - pad, top - pad, width + 2 * pad, height + 2 * pad, { 0, 0, 0, 0.65 })
    ui.mark("lockpick", left - pad, top - pad, width + 2 * pad, height + 2 * pad)
    ui.rect(left, top, width, Lockpick.bar_height, { 0.2, 0.2, 0.2, 0.9 })
    ui.rect(left, top, width * self:progress(), Lockpick.bar_height, { 0.85, 0.7, 0.25, 0.95 })
    -- The letters, centred under the bar: set ones dim, the next one large and bright (red after a slip).
    local middle = top + Lockpick.bar_height + pad + letters / 2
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
