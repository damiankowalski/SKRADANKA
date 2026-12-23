-- Pushing a cart out (Scripts/World/Cart.lua): the bell gave a calm guard the job (self.haul_job). He walks to its
-- handles, says what he thinks of it, and pushes it along its route. The cart leads and he keeps to its handles.
-- Anything more pressing comes first: the guard's script lets go of it with Haul.release, and the cart finds someone
-- (perhaps him again) once things are calm.
--
-- Use from a guard's script (which sets self.hauls = true):
--   if Haul.chore(self, dt) then return end   -- while calm: busy with the cart
--   Haul.release(self)                        -- when something else takes over

local Actor = require("Scripts/AI/Actor")

local Haul = {}

local COMING = { "The bell. Always me.", "Yes, yes, I'm coming.", "The leftovers. Lucky me." }
local PUSHING = { "Manuel and his carrion...", "Phew. What a stink.", "One feast, a week of stench." }
local HEAVY = { "Heavier than it looks...", "What did they eat, stones?" }
local PARKED = { "It can stand here till morning.", "By the gate. Good enough." }

local ARMS = "spine_01"   -- from here up he holds the shafts (the carrying clip's arms); his legs walk
local FOLLOW = 6.0        -- how firmly he keeps to the handles (per second)
local LAG = 0.7           -- metres behind the handles at which the cart waits for him

local function flat(v) return vec3(v.x, 0, v.z) end

local function finish(self, lines)
    local cart = self.haul_job.cart
    if self.haul_job.phase == "push" and self.model then anim.clear_layer(self.model) end
    self.haul_job = nil
    character.move(self.entity, vec3(0, 0, 0))
    self.goal = nil
    if lines then Actor.bark(self, lines) end
    return cart
end

-- Drives the chore. Returns true while it keeps him busy.
function Haul.chore(self, dt)
    local job = self.haul_job
    if not job then return false end
    local cart = job.cart
    if not cart.entity:valid() or cart.hauler ~= self then
        finish(self)
        return false
    end
    local spot = cart:standing_point()
    if job.phase == "go" then
        if not job.said then
            job.said = true
            Actor.bark(self, COMING)
        end
        if Actor.go(self, spot, self.walk_speed) then
            if flat(self.entity:get_position() - spot):length() > 1.0 then -- something is in the way: try again
                self.goal = nil
                return true
            end
            job.phase, job.timer = "take", 0.8
        end
        return true
    end
    if job.phase == "take" then
        Actor.stand(self, "Idle")
        self.entity:look_at(cart.entity:get_position(), true)
        job.timer = job.timer - dt
        if job.timer <= 0 then
            job.phase = "push"
            nav.stop(self.entity)
            if self.model then anim.set_layer(self.model, "Walk_Carry", ARMS, 1.0, 1.0) end
            Actor.bark(self, cart.rider and HEAVY or PUSHING)
        end
        return true
    end
    -- Push: the cart rolls on along its route, he walks where its handles are.
    local offset = flat(spot - self.entity:get_position())
    if offset:length() < LAG and cart:push(dt) then
        cart:arrived()
        finish(self, not cart.rider and PARKED or nil)
        return true
    end
    offset = flat(cart:standing_point() - self.entity:get_position())
    local velocity = offset * FOLLOW
    local limit = cart.push_speed * 1.8
    if velocity:length() > limit then velocity = velocity:normalized() * limit end
    character.move(self.entity, velocity)
    self.entity:look_at(self.entity:get_position() + flat(cart.entity:forward()), true)
    Actor.animate(self, "Walk")
    return true
end

-- Lets go of the cart where it stands (it is still wanted: Cart.lua calls someone again).
function Haul.release(self)
    if not self.haul_job then return end
    local cart = finish(self)
    if cart.hauler == self then cart.hauler = nil end
end

return Haul
