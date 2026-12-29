-- What others see of a character, the same in both games: the points of his outline (PerceptionTarget.SilhouettePoints). They
-- follow his height (crouched: lower, harder to tell from a bright background) and his lean (the head and shoulders out past
-- the corner, the feet where they stand).
local Silhouette = {}

local STANDING = {
    vec3(0, 1.70, 0), vec3(-0.22, 1.45, 0), vec3(0.22, 1.45, 0), vec3(0, 1.15, 0),
    vec3(-0.2, 0.9, 0), vec3(0.2, 0.9, 0), vec3(0, 0.45, 0),
}

-- In his own axes. height: his now; stand_height: his upright; lean: metres his head is out to the right.
function Silhouette.points(height, stand_height, lean)
    local scale, top = height / stand_height, STANDING[1].y
    local points = {}
    for i, p in ipairs(STANDING) do points[i] = vec3(p.x + lean * p.y / top, p.y * scale, p.z) end
    return points
end

return Silhouette
