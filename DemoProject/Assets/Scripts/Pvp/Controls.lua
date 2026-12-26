-- What a player asks for, tick by tick, from a keyboard: the real one (the input table) or a bot's virtual one
-- (Scripts/Pvp/Bots), which has the same functions and is read by the same code. Frames and ticks do not line up, so the
-- mouse is added up and presses are kept until the next tick takes them.
local Protocol = require("Scripts/Pvp/Protocol")
local Rules = require("Scripts/Pvp/Rules")

local Controls = {}
Controls.__index = Controls

Controls.SENSITIVITY = 0.12 -- degrees a mouse unit turns the view (as Scripts/Player.lua)

function Controls.new(source)
    return setmetatable({ source = source, dx = 0, dy = 0, crouch = false, catch = false }, Controls)
end

-- Every frame.
function Controls:frame()
    if self.source.think then return end -- a bot is asked once a tick
    self:read()
end

function Controls:read()
    local dx, dy = self.source.mouse_delta()
    self.dx, self.dy = self.dx + dx, self.dy + dy
    if self.source.key_pressed("C") then self.crouch = not self.crouch end -- down, and again up
    if self.source.mouse_pressed("Left") then self.catch = true end
end

-- Every tick: the buttons held or pressed since the last one, and how far to turn (degrees, yaw and pitch).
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
    add(self.catch, Protocol.CATCH)
    local yaw, pitch = -self.dx * Controls.SENSITIVITY, -self.dy * Controls.SENSITIVITY
    self.dx, self.dy, self.catch = 0, 0, false
    return buttons, yaw, pitch
end

return Controls
