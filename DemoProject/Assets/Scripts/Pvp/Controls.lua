-- What a player asks for, tick by tick, from a keyboard: the real one (the input table) or a bot's virtual one
-- (Scripts/Pvp/Bots), which has the same functions and is read by the same code. Frames and ticks do not line up, so the
-- mouse is added up and presses are kept until the next tick takes them.
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")

local Controls = {}
Controls.__index = Controls

-- How far the hand goes, not how fast he turns (that is Rules.turn_speed): so many centimetres of mouse point out a full turn
-- (a mouse of 800 counts to the inch is assumed: one of 1600 needs half the way).
Controls.DPI = 800
Controls.TURN_CM, Controls.TURN_CM_MIN, Controls.TURN_CM_MAX = 20, 5, 100
Controls.HAND_KEYS = { LeftBracket = 1, RightBracket = -1 } -- a longer way, a shorter way: centimetres a press
Controls.SPEED_KEYS = { Minus = -15, Equal = 15 }           -- slower, faster: degrees a second a press

-- View units a count of the mouse turns.
function Controls.per_count(cm) return Rules.UNITS / (cm / 2.54 * Controls.DPI) end

function Controls.new(source)
    return setmetatable({ source = source, dx = 0, dy = 0, crouch = false, strike = false, use = false, cm = Controls.TURN_CM }, Controls)
end

-- Sets the sensitivity, within its range; true when that changed it.
function Controls:set_turn(cm)
    cm = tonumber(cm) or self.cm
    if cm ~= cm then return false end
    cm = math.max(Controls.TURN_CM_MIN, math.min(math.floor(cm + 0.5), Controls.TURN_CM_MAX))
    local changed = cm ~= self.cm
    self.cm = cm
    return changed
end

-- Every frame.
function Controls:frame()
    if self.source.think then return end -- a bot is asked once a tick
    self:read()
end

function Controls:read()
    local dx, dy = self.source.mouse_motion()
    self.dx, self.dy = self.dx + dx, self.dy + dy
    if self.source.key_pressed("C") then self.crouch = not self.crouch end -- down, and again up
    if self.source.mouse_pressed("Left") then self.strike = true end
    if self.source.key_pressed("E") then self.use = true end
end

-- Every tick: the buttons held or pressed since the last one, and how far the hand turned (view units, yaw and pitch).
function Controls:take(view)
    if self.source.think then
        self.source.think(view)
        self:read()
    end
    local key = self.source.key
    local buttons = 0
    local function add(held, bit) if held then buttons = buttons | bit end end
    add(key("W"), Protocol.FORWARD)
    add(key("S"), Protocol.BACK)
    add(key("A"), Protocol.LEFT)
    add(key("D"), Protocol.RIGHT)
    local running = key("LeftShift")
    if running and buttons ~= 0 then self.crouch = false end -- setting off at a run stands him up
    add(running, Protocol.RUN)
    add(running and key("LeftAlt"), Protocol.SPRINT)
    add(self.crouch, Protocol.CROUCH)
    add(self.strike, Protocol.STRIKE)
    add(self.use or key("E"), Protocol.USE)
    -- Whole units now, the rest of a unit with the next tick: rounded away, slow turning would come out shorter than fast.
    local each = Controls.per_count(self.cm)
    local yaw, pitch = math.floor(-self.dx * each + 0.5), math.floor(-self.dy * each + 0.5)
    self.dx, self.dy, self.strike, self.use = self.dx + yaw / each, self.dy + pitch / each, false, false
    return buttons, yaw, pitch
end

return Controls
