-- The light gem: how much light the player is standing in, shown on the HUD as a glass box in a brass frame whose coil
-- glows the more light falls on him (the look comes from the duel's gauge).
-- It shows only the player's own illumination (PerceptionTarget.LightGem, 0..1); whether the
-- silhouette stands out against the background is left to the player's judgement.

local LightGem = {}

local WIDTH, HEIGHT = 108, 58
local BRASS, BRASS_DARK, GLASS = { 0.62, 0.46, 0.2, 1 }, { 0.3, 0.21, 0.09, 1 }, { 0.03, 0.035, 0.04, 0.95 }
local TURNS = 8 -- of the coil

-- Smoothed value so the coil breathes with flickering torches instead of jittering.
function LightGem.new()
    return { value = 0 }
end

function LightGem.update(state, target_value, dt)
    state.value = state.value + (target_value - state.value) * math.min(dt * 8, 1)
    return state.value
end

-- Draws the gauge centred at (cx, cy): value 0 is a cold wire, 1 a white-hot one with a halo in the glass.
function LightGem.draw(value, cx, cy)
    local x, y = cx - WIDTH / 2, cy - HEIGHT / 2
    ui.mark("light gem", x, y, WIDTH, HEIGHT)
    ui.rect(x, y, WIDTH, HEIGHT, BRASS_DARK)
    ui.rect(x + 2, y + 2, WIDTH - 4, HEIGHT - 4, BRASS)
    ui.rect(x + 7, y + 7, WIDTH - 14, HEIGHT - 14, GLASS)
    for _, corner in ipairs({ { 2, 2 }, { WIDTH - 6, 2 }, { 2, HEIGHT - 6 }, { WIDTH - 6, HEIGHT - 6 } }) do -- the rivets
        ui.rect(x + corner[1], y + corner[2], 4, 4, BRASS_DARK)
    end
    ui.rect(x + 7, cy + 9, 14, 3, BRASS) -- what holds the coil
    ui.rect(x + WIDTH - 21, cy + 9, 14, 3, BRASS)

    local wire = { 0.13 + 0.87 * value, 0.11 + 0.62 * value, 0.1 + 0.2 * value * value, 1 }
    for turn = 0, TURNS - 1 do
        local tx = x + 23 + turn * 8
        if value > 0 then
            for halo = 3, 1, -1 do
                ui.rect(tx - halo * 2, cy - 11 - halo * 2, 3 + halo * 4, 22 + halo * 4, { 1, 0.55, 0.15, 0.05 * value })
            end
        end
        ui.rect(tx, cy - 11, 3, 22, wire)
        if turn < TURNS - 1 then ui.rect(tx + 3, turn % 2 == 0 and cy - 11 or cy + 9, 5, 2, wire) end
    end
end

return LightGem
