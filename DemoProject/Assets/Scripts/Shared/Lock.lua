-- A door's lock being picked, the same in both games: where on the door it is, and the bar that says how far it has got, which
-- stands at the lock on the screen, over everything: the thief's own body and walls never hide it, and it stays near the middle when
-- the camera turns away. How a pin is set, how long it takes and who hears it is for each game to say (Scripts/World/Lockpick.lua,
-- Scripts/Pvp/Locks.lua).
local Lock = {
    PINS = 6,            -- of a lock that says nothing else
    BAR_HEIGHT = 10,     -- logical pixels
    PADDING = 12,        -- the dark panel's margin around the bar and what stands under it
    SPACING = 38,        -- the bar's length for a pin
    STANDOFF = 0.3,      -- metres out from the door: where the picking is heard, and the bar's place in the view
}

-- The side of a door somebody at a position stands on: 1 or -1. leaf: a DoorLeaf, or a door that answers as one.
function Lock.side(leaf, position) return (position - leaf:center()):dot(leaf:facing()) >= 0 and 1 or -1 end

-- The place in the scene: above the lock, out from the door's face on that side.
function Lock.anchor(lock, leaf, side) return lock + leaf:facing() * (Lock.STANDOFF * side) + vec3(0, 0.25, 0) end

-- The panel's middle on the screen: at the lock, kept near the middle (clear of the objectives and the controls);
-- a lock behind the camera has no place on the screen, then it stands in the middle.
function Lock.screen_position(anchor)
    local w, h = ui.width(), ui.height()
    local x, y = ui.world_to_screen(anchor)
    if not x then return w * 0.5, h * 0.6 end
    return math.max(w * 0.4, math.min(w * 0.6, x)), math.max(h * 0.35, math.min(h * 0.75, y))
end

-- The panel and the bar. below: how much room under the bar, its own margin with it. Returns where the bar begins, and its top.
function Lock.draw(anchor, pins, progress, below)
    local pad = Lock.PADDING
    local x, y = Lock.screen_position(anchor)
    local width, height = pins * Lock.SPACING, Lock.BAR_HEIGHT + below
    local left, top = x - width / 2, y - height / 2
    ui.rect(left - pad, top - pad, width + 2 * pad, height + 2 * pad, { 0, 0, 0, 0.65 })
    ui.mark("lockpick", left - pad, top - pad, width + 2 * pad, height + 2 * pad)
    ui.rect(left, top, width, Lock.BAR_HEIGHT, { 0.2, 0.2, 0.2, 0.9 })
    ui.rect(left, top, width * progress, Lock.BAR_HEIGHT, { 0.85, 0.7, 0.25, 0.95 })
    return left, top
end

return Lock
