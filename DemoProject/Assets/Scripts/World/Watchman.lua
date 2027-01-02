-- A town watchman walking his round with a lantern where the thief has nothing to fear (the street outside the
-- tavern is neutral ground): he follows his waypoints along the navmesh, stops a while at each, and greets the thief
-- when he passes close. He has no Perception component, so he never grows suspicious, searches or raises the alarm.

local Actor = require("Scripts/AI/Actor")

local Watchman = {
    Properties = {
        waypoints = "",       -- comma separated entity names
        walk_speed = 1.1,     -- an unhurried round
        wait_time = 4.0,      -- standing a while at each end, looking about
        greet_distance = 2.5, -- how close the thief comes before he says good evening
    }
}

local GREETINGS = { "Evening.", "Mind the cobbles, they're wet.", "Quiet night.", "Fog's thick tonight." }

local function parse_waypoints(list)
    local points = {}
    for name in string.gmatch(list, "[^,%s]+") do
        local waypoint = scene.find(name)
        if waypoint then
            table.insert(points, waypoint:get_position())
        else
            log.warn("Watchman: waypoint '" .. name .. "' not found")
        end
    end
    return points
end

function Watchman:on_create()
    Actor.init(self)
    self.walk_clip = "Walk_Formal"
    self.points = parse_waypoints(self.waypoints)
    self.index = 1
    self.wait = 0
    self.player = scene.find("Player")
    self.greeted = false
end

function Watchman:greet()
    if not self.player then return end
    local near = self.player:get_position():distance(self.entity:get_position()) < self.greet_distance
    if near and not self.greeted then
        Actor.bark(self, GREETINGS)
    end
    self.greeted = near
end

function Watchman:on_update(dt)
    self:greet()
    if #self.points == 0 then
        Actor.stand(self, "Idle")
    elseif self.wait > 0 then
        self.wait = self.wait - dt
        Actor.stand(self, "Idle")
    elseif Actor.go(self, self.points[self.index], self.walk_speed) then
        self.index = self.index % #self.points + 1
        self.wait = self.wait_time
        self.goal = nil
    end
    Actor.draw_bark(self, dt)
    Actor.footsteps(self, dt)
end

return Watchman
