-- The light gem: how much light falls on the player, shown on the HUD as a glass box in a brass frame whose coil glows the
-- more of it there is. Both games draw it here, each in its own style (below): the duel's is bigger and burns brighter. What
-- its value means is each game's own: here PerceptionTarget.LightGem (0..1), in the duel Scripts/Pvp/Light.lua.
-- It shows only the player's own illumination; whether the silhouette stands out against the background is left to the
-- player's judgement.

local LightGem = {}

local function mixed(a, b, t) return { a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t, a[3] + (b[3] - a[3]) * t, a[4] or 1 } end

-- The game for one: the brass stays as it is, the wire goes from cold to white-hot with a small halo in the glass.
local PLAIN = {
    mark = "light gem", width = 108, height = 58, frame = 2, glass = 7, rivet = 4, rivet_in = 6,
    holder = { width = 14, height = 3, below = 9 },
    coil = { turns = 8, left = 23, step = 8, wire = 3, height = 22, link = 2 },
    colors = { brass = { 0.62, 0.46, 0.2, 1 }, dark = { 0.3, 0.21, 0.09, 1 }, glass = { 0.03, 0.035, 0.04, 0.95 } },
}
function PLAIN.wire(value) return { 0.13 + 0.87 * value, 0.11 + 0.62 * value, 0.1 + 0.2 * value * value, 1 } end
function PLAIN.lit(style) return style.colors end
function PLAIN.around_turn(value, x, y, w, h)
    if value <= 0 then return end
    for halo = 3, 1, -1 do ui.rect(x - halo * 2, y - halo * 2, w + halo * 4, h + halo * 4, { 1, 0.55, 0.15, 0.05 * value }) end
end

-- The duel (the owner, 2026-12-29: it should light up more): dim red in the half-dark, orange, then yellow-white with a glow
-- that lights the glass, the brass and the screen around it. Out: he is as black as the dark on any screen.
local BRIGHT = {
    mark = "light gauge", width = 156, height = 84, frame = 3, glass = 10, rivet = 6, rivet_in = 9,
    holder = { width = 20, height = 4, below = 13 },
    coil = { turns = 8, left = 30, step = 13, wire = 4, height = 32, link = 3 },
    colors = { brass = { 0.5, 0.36, 0.15, 1 }, dark = { 0.22, 0.15, 0.06, 1 }, glass = { 0.02, 0.022, 0.025, 1 } },
}
local HEAT = { { 0, 0.1, 0.09, 0.09 }, { 0.06, 0.42, 0.05, 0.02 }, { 0.3, 0.85, 0.17, 0.03 }, { 0.55, 1.0, 0.5, 0.08 }, { 0.8, 1.0, 0.82, 0.35 }, { 1, 1.0, 0.95, 0.68 } }
local function heat(value, alpha)
    for k = 2, #HEAT do
        local a, b = HEAT[k - 1], HEAT[k]
        if value <= b[1] or k == #HEAT then
            local t = math.min(1, (value - a[1]) / (b[1] - a[1]))
            return { a[2] + (b[2] - a[2]) * t, a[3] + (b[3] - a[3]) * t, a[4] + (b[4] - a[4]) * t, alpha or 1 }
        end
    end
end
-- A soft round glow: ellipses one in another, each of flat strips.
local function glow(x, y, rx, ry, color, strength)
    local rings, strips = 14, 36
    color[4] = strength / rings
    for ring = 1, rings do
        local size = ring / rings
        local h = 2 * ry * size / strips
        for k = 0, strips - 1 do
            local v = (k + 0.5) / strips * 2 - 1
            local half = rx * size * math.sqrt(1 - v * v)
            ui.rect(x - half, y - ry * size + k * h, half * 2, h, color)
        end
    end
end
BRIGHT.wire = heat
function BRIGHT.lit(style, value)
    local hot, part, colors = heat(value), 0.55 * value, style.colors
    return { brass = mixed(colors.brass, hot, part), frame = mixed(colors.dark, hot, part * 0.6), dark = mixed(colors.dark, hot, part),
        glass = mixed(colors.glass, hot, 0.05 * math.min(1, value * 10) + 0.3 * value) }
end
function BRIGHT.behind(value, cx, cy, w, h)
    if value > 0 then glow(cx, cy, w * (0.5 + 0.75 * value), h * (0.5 + 1.0 * value), heat(value), 0.1 + 0.75 * value * value) end
end
function BRIGHT.inside(value, cx, cy, w, h)
    if value > 0 then glow(cx, cy, w * 0.42, h * 0.36, heat(value), 0.25 + 0.55 * value) end
end
function BRIGHT.around_turn(value, x, y, w, h)
    if value > 0 then ui.rect(x - 2, y - 2, w + 4, h + 4, heat(value, 0.35)) end
end
function BRIGHT.over_turn(value, x, y, w, h)
    if value > 0.5 then ui.rect(x + 1, y + 1, w - 2, h - 2, mixed(heat(value), { 1, 1, 1 }, 0.6 * value)) end
end
function BRIGHT.shine(value, x, y, w)
    if value > 0 then ui.rect(x + 14, y + 14, w - 60, 2, { 1, 1, 1, 0.1 + 0.25 * value }) end
end

LightGem.PLAIN, LightGem.BRIGHT = PLAIN, BRIGHT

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
    if style.behind then style.behind(value, cx, cy, w, h) end
    local colors = style:lit(value)
    ui.rect(x, y, w, h, colors.frame or colors.dark)
    ui.rect(x + frame, y + frame, w - 2 * frame, h - 2 * frame, colors.brass)
    ui.rect(x + glass, y + glass, w - 2 * glass, h - 2 * glass, colors.glass)
    local far = style.rivet_in
    for _, corner in ipairs({ { frame, frame }, { w - far, frame }, { frame, h - far }, { w - far, h - far } }) do
        ui.rect(x + corner[1], y + corner[2], rivet, rivet, colors.dark)
    end
    if style.inside then style.inside(value, cx, cy, w, h) end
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
        if style.over_turn then style.over_turn(value, tx, top, coil.wire, coil.height) end
    end
    if style.shine then style.shine(value, x, y, w) end
end

return LightGem
