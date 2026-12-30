-- Written by Tools/BuildDemoProject.py (SOCKETS, CARRIED, LANTERN_LIGHT): do not edit. Where characters carry
-- their props (Scripts/AI/Props.lua): a bone, an offset in the bone's frame, a rotation (Euler degrees);
-- plumb: the bone's position only (a lantern hangs straight down).
return {
    sockets = {
        back = { bone = "spine_03", offset = vec3(0.02, 0, -0.21), rotation = vec3(90, 0, -20) },
        hand_r = { bone = "hand_r", offset = vec3(-0.03, 0.085, 0.01), rotation = vec3(90, 0, 0) },
        hip_l = { bone = "pelvis", offset = vec3(0.19, 0, 0.1), rotation = vec3(-83.1, -62.4, -90) },
        hip_r = { bone = "pelvis", offset = vec3(-0.18, -0.02, 0.06), rotation = vec3(95.8, 78.3, -90) },
        lantern = { bone = "middle_01_r", offset = vec3(0, -0.01, 0), rotation = vec3(0, 0, 0), plumb = true },
        staff = { bone = "middle_01_r", offset = vec3(0, 0, 0), rotation = vec3(0, 0, 0), plumb = true },
    },
    meshes = {
        blackjack = "Models/Props/weapon/weapon_blackjack.glb",
        crossbow = "Models/Props/weapon/weapon_crossbow.glb",
        flint = "Models/Props/flint/flint_striker.glb",
        lantern = "Models/Props/lantern/lantern_hand.glb",
        staff = "Models/Props/staff/staff_witch.glb",
        sword = "Models/Props/weapon/weapon_sword.glb",
        sword_sheathed = "Models/Props/weapon/weapon_sword_sheathed.glb",
    },
    lantern_light = {
        offset = vec3(0, -0.16, 0), rotation = vec3(-15, 180, 0),
        light = { Color = { 1, 0.85, 0.6 }, Intensity = 30, Range = 14, InnerAngle = 18, OuterAngle = 32, CastShadows = true },
    },
    lantern_arm = { LayerClip = "Idle_Lantern", LayerBone = "clavicle_r", LayerWeight = 1.0, LayerSpeed = 1.0 },
}
