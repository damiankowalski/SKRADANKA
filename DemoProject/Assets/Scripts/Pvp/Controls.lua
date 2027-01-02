-- What a player asks for, tick by tick, from a keyboard: the real one (the input table) or a bot's virtual one
-- (Scripts/Pvp/Bots), which has the same functions and is read by the same code. Frames and ticks do not line up, so
-- presses are kept until the next tick takes them. The mouse is the client's (Client:look), every frame.
local Protocol = require("Scripts/Pvp/Protocol")

local Controls = {}
Controls.__index = Controls

function Controls.new(source)
    return setmetatable({ source = source, crouch = false, strike = false, aimed = false, use = false, jump = false, lamp = false, lock = false, item = false }, Controls)
end

-- Every frame.
function Controls:frame()
    if self.source.think then return end -- a bot is asked once a tick
    self:read()
end

function Controls:read()
    if self.source.key_pressed("C") then self.crouch = not self.crouch end -- down, and again up
    if self.source.mouse_pressed("Left") then self.strike, self.aimed = true, self.source.mouse_button("Right") end
    if self.source.key_pressed("F") then self.use = true end
    if self.source.key_pressed("G") then self.lamp = true end
    if self.source.key_pressed("R") then self.lock = true end
    if self.source.key_pressed("T") then self.item = true end
    if self.source.key_pressed("Space") then self.jump = true end
end

-- Every tick: the buttons held or pressed since the last one.
function Controls:take()
    if self.source.think then self:read() end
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
    add(self.use or key("F"), Protocol.USE)
    add(key("Q"), Protocol.LEAN_LEFT)
    add(key("E"), Protocol.LEAN_RIGHT)
    add(self.jump, Protocol.JUMP)
    add(self.strike and self.aimed or self.source.mouse_button("Right"), Protocol.AIM) -- a shot is one, though the other button is up again
    add(self.lamp or key("G"), Protocol.LAMP)
    add(self.lock or key("R"), Protocol.KEY)
    add(self.item or key("T"), Protocol.ITEM)
    add(key("B"), Protocol.GEAR)
    self.aimed = false
    self.strike, self.use, self.jump, self.lamp, self.lock, self.item = false, false, false, false, false, false
    return buttons
end

return Controls
