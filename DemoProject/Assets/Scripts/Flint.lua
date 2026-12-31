-- The thief's own light, a flint and steel (docs/research/FlintBrief.md): R strikes, a small flame shows the few metres
-- round him and dies away in a second and a half. For the dark passages, where nobody looks: the guards see him by the
-- same light the player does (his light gem jumps with it), and hear the click close by. One who sees only the walls it
-- lights, round a corner or past his back, comes to look at the lit place (StrayLight: docs/Perception.md).
--
-- He holds it up in his right hand (the watchmen's lantern arm, over whatever his legs do), so not while the hand is
-- taken: aiming, a blackjack's swing, a body on his shoulders, a lock. Scripts/Player.lua owns it:
--   self.flint = Flint.new()
--   Flint.update(self.flint, dt)                 -- every frame, a menu or a hiding place included: it burns down anyway
--   Flint.strike(self.flint, model, source)      -- true when it caught (false: too soon after the last)
--   Flint.burning(self.flint)                    -- the hand is up with it

local Noises = require("Scripts/AI/Noises")
local Props = require("Scripts/AI/Props")

local Flint = {
    burn = 1.5,        -- seconds from the flare to the dark
    pause = 2.5,       -- seconds from one strike to the next
    intensity = 4.0,   -- at the flare (a wall candle down there is 3.8)
    range = 5.0,       -- metres
    wick = 0.085,      -- metres from the grip up to the flame (Tools/PropGen/families/flint.py)
    color = { 1.0, 0.6, 0.28 },
    flame = 0.05,      -- metres tall at the flare
}

function Flint.new()
    return { age = math.huge, prop = nil, light = nil }
end

-- How bright it burns `age` seconds after the strike (0-1): a flare at once, a slow fall, out at `burn`.
function Flint.level(age)
    if age < 0 or age >= Flint.burn then return 0 end
    local left = 1 - age / Flint.burn
    return left * (2 - left)
end

function Flint.burning(flint) return flint.age < Flint.burn end
function Flint.ready(flint) return flint.age >= Flint.pause end

local function show(flint)
    if not flint.prop or not flint.prop:valid() then return end
    local level = Flint.level(flint.age)
    local lit = level > 0
    if not lit and not flint.lit then return end
    flint.lit = lit
    flint.light:set("PointLight", { Enabled = lit, Intensity = Flint.intensity * level })
    flint.light:set("Flame", { Enabled = lit, Height = Flint.flame * (0.4 + 0.6 * level) })
end

-- Made at the first strike and kept: a thief who never strikes costs the scene nothing.
local function make(flint, model)
    flint.prop = Props.hang(model, "flint", "hand_r", "Flint")
    flint.light = scene.create("FlintLight")
    flint.light:set_parent(flint.prop)
    flint.light:set_local_position(vec3(0, Flint.wick, -0.011))
    flint.light:add("PointLight", { Color = Flint.color, Intensity = 0, Range = Flint.range, Flicker = 0.15,
        SourceRadius = 0.35, CastShadows = true, Enabled = false })
    flint.light:add("StrayLight")
    flint.light:add("Flame", { Height = Flint.flame, Radius = 0.012, Intensity = 5.0, Enabled = false })
end

function Flint.strike(flint, model, source)
    if not model or not Flint.ready(flint) then return false end
    if not flint.prop or not flint.prop:valid() then make(flint, model) end
    flint.age = 0
    show(flint)
    Noises.emit("Flint", source:get_position() + vec3(0, 1.3, 0), source)
    return true
end

function Flint.update(flint, dt)
    flint.age = flint.age + dt
    show(flint)
end

-- Out at once (his hand is taken, or he climbs into a hiding place).
function Flint.douse(flint)
    if Flint.burning(flint) then flint.age = Flint.burn end
    show(flint)
end

return Flint
