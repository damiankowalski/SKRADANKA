-- Shared behaviour helpers for NPC scripts (Guard.lua, Servant.lua): walking along the navmesh,
-- animation, falling when knocked out (letting go of a lantern), and spoken lines ("barks") shown above the head.
-- Use: Actor.init(self) in on_create, then Actor.go(self, ...), Actor.bark(self, ...) etc.
-- Every call takes the script instance; the state lives in it.
-- Actor.save / Actor.restore: his part of a checkpoint (Scripts/Mission/Checkpoint.lua).

local Clips = require("Scripts/AI/Clips")
local Noises = require("Scripts/AI/Noises")
local Props = require("Scripts/AI/Props")

local Actor = {}

function Actor.init(self)
    self.goal = nil
    self.bark_text = nil
    self.bark_timer = 0
    self.fallen = nil
    self.steps = { walked = 0, count = 0, state = 1 }
    for _, child in ipairs(self.entity:children()) do
        if child:get_name() == "Model" then self.model = child end
    end
    self.lantern = Props.find(self.model, "Lantern") -- held up in the right hand (the arm's layer), or nil
end

-- Plays a looping clip; moving clips run at a rate matching the ground speed (their own in Scripts/AI/Clips.lua).
function Actor.animate(self, clip)
    if not self.model then return end
    anim.play(self.model, clip, 0.25, true)
    local rate = 1.0
    local ground = Clips[clip] and Clips[clip].ground_speed or 0
    if ground > 0 then
        local velocity = character.get_velocity(self.entity)
        rate = math.max(0.6, math.min(vec3(velocity.x, 0, velocity.z):length() / ground, 1.8))
    end
    anim.set_speed(self.model, rate)
end

-- Walks to the target along the navmesh; a new path is only requested when the goal moves, so
-- calling this every frame is cheap. Returns true once there (or when it cannot get closer).
-- The clip: given, else the actor's walk (self.walk_clip) or "Walk".
function Actor.go(self, target, speed, clip)
    if not self.goal or self.goal:distance(target) > 0.5 or nav.status(self.entity) == "Idle" then
        self.goal = target
        nav.move_to(self.entity, target, speed)
    end
    if nav.status(self.entity) == "Moving" then
        Actor.animate(self, clip or self.walk_clip or "Walk")
        return false
    end
    return true -- Arrived, or Failed / Stuck: either way, carry on with the next step
end

function Actor.stand(self, clip)
    if nav.status(self.entity) == "Moving" then nav.stop(self.entity) end
    self.goal = nil
    Actor.animate(self, clip or "Idle")
end

-- His steps as the player hears them: one each stride he covers on the ground. Call it every frame he is up.
function Actor.footsteps(self, dt)
    local velocity = character.get_velocity(self.entity)
    local speed = vec3(velocity.x, 0, velocity.z):length()
    local steps = self.steps
    if speed < 0.2 or not character.is_grounded(self.entity) then
        steps.walked = 0
        return
    end
    local running = speed >= Noises.others_steps.run.speed
    steps.walked = steps.walked + speed * dt
    if steps.walked >= (running and Noises.others_steps.run or Noises.others_steps.walk).stride then
        steps.walked = 0
        steps.count = steps.count + 1
        Noises.others_step(self.entity, running, steps)
    end
end

-- True while the NPC is down (knocked out or dead); plays the fall once, then holds the pose.
function Actor.down(self, dt)
    if ai.vital_state(self.entity) == "Awake" then return false end
    if not self.fallen then
        self.fallen = 0
        self.bark_text = nil
        if self.model then
            anim.play(self.model, "Death", 0.1, false)
            anim.set_speed(self.model, 1.0)
            anim.clear_layer(self.model) -- the arm goes limp with the rest of him
        end
        -- The lantern falls from his hand and burns on where it lands.
        if self.lantern then
            Props.drop(self.lantern)
            self.lantern = nil
        end
    end
    self.fallen = self.fallen + dt
    -- Laid down by a checkpoint: limp once the lying pose is on him.
    if self.settle then
        self.settle = self.settle - 1
        if self.settle <= 0 then
            self.settle = nil
            if self.entity:has("Ragdoll") then
                self.entity:set("Ragdoll", { Enabled = true })
                physics.ragdoll_start(self.entity)
            end
        end
    end
    if self.model and self.fallen > 1.5 and anim.is_playing(self.model, "Death") == false then
        anim.play(self.model, "Death_Pose", 0.0, true)
    end
    return true
end

local LYING_CENTER = 0.8 -- metres from a lying body's feet (its origin, the head along +Z) to its middle

local function flat(v) return vec3(v.x, 0, v.z) end

local function floor_under(entity, point)
    local hit = physics.raycast(point + vec3(0, 0.5, 0), vec3(0, -1, 0), 3, entity)
    return hit and hit.point or point
end

-- What a checkpoint keeps of him: where he stands on his round, or where and which way he lies, his health and the
-- bodies he already knows of.
function Actor.save(self)
    local entity = self.entity
    local data = { vital = ai.vital_state(entity), position = entity:get_position(), index = self.index, wait = self.wait, knows = {} }
    if entity:has("Vitality") then data.health = entity:get("Vitality").Health end
    local forward = entity:forward()
    if data.vital == "Awake" then
        data.facing = flat(forward)
        for _, body in ipairs(scene.entities_with("PerceptionTarget")) do
            if body ~= entity and ai.knows(entity, body) then data.knows[#data.knows + 1] = body.id end
        end
        return data
    end
    local carrier = entity:parent()
    if carrier then -- on the thief's shoulders: he lies behind him
        local back = flat(carrier:forward()):normalized() * -1
        data.position, data.facing = floor_under(carrier, carrier:get_position()) + back * 0.6, back
    else
        -- Limp, his origin follows his hips; else it is at his feet. The way he lies: from there to his head.
        data.facing = flat(forward) * -1
        if self.model and physics.ragdoll_active(entity) then
            local along = flat(anim.bone_transform(self.model, "Head") - data.position)
            if along:length() > 0.1 then data.facing = along:normalized() end
        else
            data.position = data.position + data.facing * LYING_CENTER
        end
        data.position = floor_under(entity, data.position)
    end
    return data
end

function Actor.restore(self, data)
    local entity = self.entity
    self.index, self.wait = data.index, data.wait
    self.goal = nil
    if data.health then
        if entity:has("Vitality") then entity:set("Vitality", { Health = data.health }) else entity:add("Vitality", { Health = data.health }) end
    end
    if data.vital == "Awake" then
        entity:set_position(data.position)
        entity:look_at(data.position + data.facing, true)
        for _, id in ipairs(data.knows) do
            local body = scene.get(id)
            if body then ai.remember(entity, body) end
        end
        return
    end
    -- He lies there already: no fall, no noise. His own body goes limp from the lying pose (Actor.down).
    if entity:has("Ragdoll") then entity:set("Ragdoll", { Enabled = false }) end
    ai.knock_out(entity, data.vital == "Dead")
    entity:set_position(data.position - data.facing * LYING_CENTER)
    entity:look_at(entity:get_position() - data.facing, true)
    self.fallen, self.settle = 10, 3
    if self.model then
        anim.play(self.model, "Death_Pose", 0.0, true)
        anim.set_speed(self.model, 1.0)
        anim.clear_layer(self.model)
    end
    if self.lantern then
        Props.drop(self.lantern)
        self.lantern:set_position(data.position + data.facing:cross(vec3(0, 1, 0)) * 0.6 + vec3(0, 0.3, 0))
        self.lantern = nil
    end
end

-- Says a line: one picked at random from a list (or the string itself), shown above the head for
-- a few seconds. Voices are placeholders: a short sound plus the subtitle.
function Actor.bark(self, lines, sound)
    local line = type(lines) == "table" and lines[math.random(#lines)] or lines
    self.bark_text = line
    self.bark_timer = 2.5
    audio.play_at(sound or "Audio/Mumble.wav", self.entity:get_position() + vec3(0, 1.7, 0), 0.6, 0, "Speech")
end

function Actor.draw_bark(self, dt)
    if not self.bark_text then return end
    self.bark_timer = self.bark_timer - dt
    if self.bark_timer <= 0 then
        self.bark_text = nil
        return
    end
    local x, y = ui.world_to_screen(self.entity:get_position() + vec3(0, 2.25, 0))
    if x then
        local alpha = math.min(self.bark_timer / 0.5, 1.0)
        ui.text(x - #self.bark_text * 5.4, y, self.bark_text, 1.8, { 1.0, 0.95, 0.8, alpha })
    end
end

return Actor
