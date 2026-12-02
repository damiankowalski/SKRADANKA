-- What characters carry (Models/Props/weapon, Models/Props/lantern) and where on the body: the props a scene hangs on
-- a character's model (Tools/BuildDemoProject.py `carry`), moved between sockets (the thief's crossbow from his back
-- into his hand), and let go of (a knocked-out guard drops his lantern).
--
-- A prop's pivot is its grip, the grip runs along its +Y (Tools/PropGen/families/weapon.py, lantern.py). A socket
-- (Scripts/AI/Sockets.lua, written from BuildDemoProject.py's SOCKETS) turns that into the body: a bone, an offset in
-- the bone's frame and a rotation.
--
-- Use:   local Props = require("Scripts/AI/Props")
--        local crossbow = Props.find(model, "Crossbow")      -- a prop the scene hung on the model
--        Props.move(crossbow, model, "hand_r")               -- from the back into the hand
--        Props.drop(lantern)                                 -- falls where it is (a body)

local Sockets = require("Scripts/AI/Sockets")

local Props = {
    sockets = Sockets.sockets,
    meshes = Sockets.meshes,
    lantern_arm = Sockets.lantern_arm,
}

-- The prop named `name` (the scene's entity name: Crossbow, Blackjack, Sword, Lantern) on a model, or nil.
function Props.find(model, name)
    if not model then return nil end
    for _, child in ipairs(model:children()) do
        if child:get_name() == name and child:has("BoneAttachment") then return child end
    end
    return nil
end

-- Puts entity in a socket of model (the entity with the skinned Mesh).
function Props.move(entity, model, socket_name)
    local socket = Props.sockets[socket_name]
    if not socket then error("Props: no socket '" .. tostring(socket_name) .. "'") end
    anim.attach(entity, model, socket.bone, socket.offset, socket.rotation)
    entity:set("BoneAttachment", { FollowRotation = not socket.plumb })
end

-- A new prop (a name of Sockets.meshes) in a socket, as the scenes build them; a lantern brings its light.
function Props.hang(model, prop_name, socket_name, name)
    local mesh = Props.meshes[prop_name]
    if not mesh then error("Props: no prop '" .. tostring(prop_name) .. "'") end
    local entity = scene.create(name or prop_name)
    entity:add("Mesh", { Mesh = mesh, CastShadows = prop_name ~= "lantern" })
    Props.move(entity, model, socket_name)
    if prop_name == "lantern" then
        local light = scene.create("Light")
        light:set_parent(entity)
        light:set_local_position(Sockets.lantern_light.offset)
        light:set_rotation(Sockets.lantern_light.rotation)
        light:add("SpotLight", Sockets.lantern_light.light)
    end
    return entity
end

-- Shows or hides a prop (and its light).
function Props.show(entity, visible)
    entity:set("Mesh", { Visible = visible })
    for _, child in ipairs(entity:children()) do
        if child:has("SpotLight") then child:set("SpotLight", { Enabled = visible }) end
    end
end

-- Lets go: the prop falls from where it is as a loose body and stays lit (a lantern on the floor beside a knocked-out
-- guard lights him up). Nothing happens to a prop that is no longer held.
function Props.drop(entity)
    if not entity or not entity:has("BoneAttachment") then return end
    anim.detach(entity)
    local lantern = entity:get("Mesh").Mesh == Props.meshes.lantern
    entity:add("BoxCollider", lantern and { HalfExtents = vec3(0.07, 0.13, 0.07), Offset = vec3(0, -0.13, 0) }
        or { HalfExtents = vec3(0.05, 0.2, 0.05), Offset = vec3(0, 0.15, 0) })
    entity:add("RigidBody", { Type = "Dynamic", Mass = lantern and 1.5 or 1.0, Friction = 0.8 })
end

return Props
