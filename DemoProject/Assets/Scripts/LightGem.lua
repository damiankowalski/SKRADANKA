-- The light gem: how much light falls on the player, shown on the HUD as a glass box in a brass frame whose coil glows the
-- more of it there is. Both games draw it here, each in its own style (below): the duel's is bigger and a traced picture. What
-- its value means is each game's own: here PerceptionTarget.LightGem (0..1), in the duel Scripts/Pvp/Light.lua.
-- It shows only the player's own illumination; whether the silhouette stands out against the background is left to the
-- player's judgement.

local LightGem = {}

-- The game for one: the brass stays as it is, the wire goes from cold to white-hot with a small halo in the glass.
local PLAIN = {
    mark = "light gem", width = 108, height = 58, frame = 2, glass = 7, rivet = 4, rivet_in = 6,
    holder = { width = 14, height = 3, below = 9 },
    coil = { turns = 8, left = 23, step = 8, wire = 3, height = 22, link = 2 },
    colors = { brass = { 0.62, 0.46, 0.2, 1 }, dark = { 0.3, 0.21, 0.09, 1 }, glass = { 0.03, 0.035, 0.04, 0.95 } },
}
function PLAIN.wire(value) return { 0.13 + 0.87 * value, 0.11 + 0.62 * value, 0.1 + 0.2 * value * value, 1 } end
function PLAIN.around_turn(value, x, y, w, h)
    if value <= 0 then return end
    for halo = 3, 1, -1 do ui.rect(x - halo * 2, y - halo * 2, w + halo * 4, h + halo * 4, { 1, 0.55, 0.15, 0.05 * value }) end
end

-- The duel (the owner, 2026-12-29 and 31: it should light up more, all round inside as a bulb does): pictures of a glass bulb
-- with a tungsten coil in a brass case, from cold through red and orange to nearly white, traced in Blender with the coil's own
-- light in the glass and on the brass (Tools/HudGen/light_gauge.py). The first is out: nothing in it glows.
local BRIGHT = {
    mark = "light gauge", width = 156, height = 84,
    picture = "Hud/LightGauge.png", frames = 16, columns = 4, -- the pictures, in rows from the top left
    around = "Hud/LightGaugeGlow.png",
}
-- What it throws on the screen around it.
local HEAT = { { 0, 0.9, 0.12, 0.03 }, { 0.3, 0.95, 0.25, 0.05 }, { 0.55, 1.0, 0.5, 0.12 }, { 0.8, 1.0, 0.75, 0.35 }, { 1, 1.0, 0.88, 0.6 } }
local function heat(value, alpha)
    for k = 2, #HEAT do
        local a, b = HEAT[k - 1], HEAT[k]
        if value <= b[1] or k == #HEAT then
            local t = math.min(1, (value - a[1]) / (b[1] - a[1]))
            return { a[2] + (b[2] - a[2]) * t, a[3] + (b[3] - a[3]) * t, a[4] + (b[4] - a[4]) * t, alpha }
        end
    end
end
function BRIGHT.draw(style, value, cx, cy)
    local w, h = style.width, style.height
    local x, y = cx - w / 2, cy - h / 2
    if value > 0 then
        local gw, gh = w * (1.3 + 0.9 * value), h * (1.5 + 1.3 * value)
        ui.image(style.around, cx - gw / 2, cy - gh / 2, gw, gh, heat(value, 0.12 + 0.6 * value * value))
    end
    local function frame(number, alpha)
        local column, row, rows = number % style.columns, number // style.columns, style.frames // style.columns
        ui.image(style.picture, x, y, w, h, { 1, 1, 1, alpha }, { column / style.columns, row / rows, (column + 1) / style.columns, (row + 1) / rows })
    end
    local at = math.max(0, math.min(value, 1)) * (style.frames - 1)
    local below = math.floor(at)
    frame(below, 1)
    if at > below then frame(below + 1, at - below) end
end

LightGem.PLAIN, LightGem.BRIGHT = PLAIN, BRIGHT

-- The duel's coil: it takes a moment to warm up and twice that to cool, and then it is out.
local WARMS, COOLS, SPENT = 0.05, 0.1, 0.02
function LightGem.follow(value, target, dt)
    value = target + (value - target) * math.exp(-dt / (target > value and WARMS or COOLS))
    return target == 0 and value < SPENT and 0 or value
end

-- Smoothed value so the coil breathes with flickering torches instead of jittering.
function LightGem.new()
    return { value = 0 }
end

function LightGem.update(state, target_value, dt)
    state.value = state.value + (target_value - state.value) * math.min(dt * 8, 1)
    return state.value
end

-- Draws the gauge centred at (cx, cy): value 0 is a cold wire, 1 a white-hot one. style: PLAIN when none is given.
function LightGem.draw(value, cx, cy, style)
    style = style or PLAIN
    local w, h, frame, glass, rivet, coil, holder = style.width, style.height, style.frame, style.glass, style.rivet, style.coil, style.holder
    local x, y = cx - w / 2, cy - h / 2
    ui.mark(style.mark, x, y, w, h)
    if style.draw then return style:draw(value, cx, cy) end
    local colors = style.colors
    ui.rect(x, y, w, h, colors.dark)
    ui.rect(x + frame, y + frame, w - 2 * frame, h - 2 * frame, colors.brass)
    ui.rect(x + glass, y + glass, w - 2 * glass, h - 2 * glass, colors.glass)
    local far = style.rivet_in
    for _, corner in ipairs({ { frame, frame }, { w - far, frame }, { frame, h - far }, { w - far, h - far } }) do
        ui.rect(x + corner[1], y + corner[2], rivet, rivet, colors.dark)
    end
    ui.rect(x + glass, cy + holder.below, holder.width, holder.height, colors.brass) -- what holds the coil
    ui.rect(x + w - glass - holder.width, cy + holder.below, holder.width, holder.height, colors.brass)

    local wire, top = style.wire(value), cy - coil.height / 2
    for turn = 0, coil.turns - 1 do
        local tx = x + coil.left + turn * coil.step
        style.around_turn(value, tx, top, coil.wire, coil.height)
        ui.rect(tx, top, coil.wire, coil.height, wire)
        if turn < coil.turns - 1 then
            ui.rect(tx + coil.wire, turn % 2 == 0 and top or cy + holder.below, coil.step - coil.wire, coil.link, wire)
        end
    end
end

return LightGem
