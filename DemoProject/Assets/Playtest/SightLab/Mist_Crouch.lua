-- The sight lab (docs/SightLab.md), corridor "lit mist, dark wood": the thief crouched on the mark, 9 m in front of the guard,
-- facing him, the corridor's end wall 2 m behind. Success: unseen to the time limit.
return {
    name = "lit mist, dark wood, crouched",
    time_limit = 20,
    survive = true,
    jitter = 0,
    start = { at = vec3(22, 0.05, -9.0), yaw = 180 },
    steps = {
        { wait = 60, gait = "crouch", label = "stand crouched on the mark" },
    },
}
