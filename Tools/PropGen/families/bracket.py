"""Iron wall brackets for the street (docs/research/StreetBrief.md, its concept art Textures/Pictures/concept_street.png):
a lantern hung from a short arm, and a sign board hung on two chains from a long one.

Mounted on a wall: the arm reaches out along -Z (away from the wall, towards the street). Like the sconce, the pivot is
the middle of the footprint at the foot of the prop; the wall's face is at z = `wall` (parameters) and the plate's foot
`drop` above the pivot. The lantern's panes glow (`horn`; `lantern_amber`: the lane's, a warmer glass); its light is the scene's own entity, at `light` from the
pivot. The sign's board is plain dark oak: the scene lays the sign's picture on its faces (Tools/BuildDemoProject.py)."""

FAMILY = "bracket"
BUDGET = "furniture"
VARIANTS = {
    # wall, drop: where the plate sits from the pivot (the middle of the footprint at the prop's lowest point).
    "lantern": {"kind": "lantern", "reach": 0.55, "wall": 0.34, "drop": 0.035, "light": [0.0, 0.21, -0.21]},
    "lantern_amber": {"kind": "lantern", "reach": 0.55, "wall": 0.34, "drop": 0.035, "light": [0.0, 0.21, -0.21], "glass": "amber_glass"},
    "sign": {"kind": "sign", "reach": 1.25, "board": [0.9, 0.6], "wall": 0.63, "drop": 0.295, "light": None},
}

PLATE = (0.16, 0.5, 0.02)
BAR = 0.03


class _Shifted:
    """The prop seen from the plate's foot on the wall: every part moved by (0, drop, wall) into the pivot's frame."""

    def __init__(self, prop, dy, dz):
        self.prop, self.d = prop, (0.0, dy, dz)

    def _at(self, c):
        return (c[0] + self.d[0], c[1] + self.d[1], c[2] + self.d[2])

    def box(self, centre, *args, **kwargs):
        self.prop.box(self._at(centre), *args, **kwargs)

    def lathe(self, profile, segments, material, centre=(0, 0, 0), **kwargs):
        self.prop.lathe([(r, h + self.d[1]) for r, h in profile], segments, material, centre=(centre[0], 0, centre[2] + self.d[2]),
                        **kwargs)

    def collide(self, centre, half_extents):
        self.prop.collide(self._at(centre), half_extents)


def build(prop, kind, reach, wall, drop, light=None, board=None, glass="horn"):
    prop = _Shifted(prop, drop, wall)
    # The back plate, two bolts, the arm out from its top and a stay under it from its foot.
    prop.box((0, PLATE[1] / 2, -PLATE[2] / 2), PLATE, "iron", lods=(0, 1, 2), name="plate")
    for y in (0.08, PLATE[1] - 0.08):
        prop.box((0, y, -PLATE[2] - 0.008), (0.03, 0.03, 0.016), "iron", lods=(0,), name="bolt")
    arm_y = PLATE[1] - 0.05
    if kind == "lantern":
        # What bolts and the thief meet: the plate and the arm. Not the lantern under it, whose light (the scene's)
        # would sit inside a solid box and light nothing (LevelTests: no lamp in a solid body).
        prop.collide((0, PLATE[1] / 2, -PLATE[2] / 2), (PLATE[0] / 2, PLATE[1] / 2, PLATE[2] / 2))
        prop.collide((0, arm_y, -reach / 2), (BAR / 2, BAR / 2, reach / 2))
    prop.box((0, arm_y, -reach / 2), (BAR, BAR, reach), "iron", lods=(0, 1, 2) if kind == "sign" else (0, 1), name="arm")
    # The stay: from the plate's foot up to the arm, two thirds out, a diagonal under it.
    import math
    out = reach * 0.66
    rise = arm_y - 0.06
    prop.box((0, 0.06 + rise / 2, -out / 2), (BAR * 0.8, BAR * 0.8, math.hypot(out, rise)), "iron",
             rotate=(math.degrees(math.atan2(rise, out)), 0, 0), lods=(0, 1), name="stay")
    # A curl at the arm's end, a ring the load hangs from.
    prop.box((0, arm_y + 0.05, -reach + 0.02), (BAR * 0.7, 0.1, BAR * 0.7), "iron", lods=(0,), name="finial")
    if kind == "lantern":
        lx, lz = 0.0, -reach
        top = arm_y - BAR / 2
        # The hook, then the lantern: a cap, four horn panes in an iron frame, a base and a drip.
        prop.box((lx, top - 0.04, lz), (0.012, 0.08, 0.012), "iron", lods=(0, 1), name="hook")
        cap_y = top - 0.1
        prop.lathe([(0.13, cap_y - 0.02), (0.13, cap_y), (0.03, cap_y + 0.07), (0.02, cap_y + 0.08)], 4, "iron",
                   centre=(lx, 0, lz), caps=(True, True), lods=(0, 1), name="cap", phase=0.7853981633974483)
        prop.box((lx, cap_y + 0.02, lz), (0.2, 0.06, 0.2), "iron", lods=(2,), name="cap")
        body_top, body_bottom = cap_y - 0.02, cap_y - 0.3
        half = 0.085
        prop.box((lx, (body_top + body_bottom) / 2, lz), (2 * half, body_top - body_bottom, 2 * half), glass, lods=(0, 1, 2),
                 name="panes")
        for x in (-1, 1):
            for z in (-1, 1):
                prop.box((lx + x * half, (body_top + body_bottom) / 2, lz + z * half), (0.014, body_top - body_bottom, 0.014),
                         "iron", lods=(0,), name="post")
        prop.box((lx, body_bottom - 0.015, lz), (2 * half + 0.03, 0.03, 2 * half + 0.03), "iron", lods=(0, 1), name="base")
        prop.box((lx, body_bottom - 0.05, lz), (0.04, 0.04, 0.04), "iron", lods=(0,), name="drip")
        return
    # The sign: two chains from the arm to the board's top, the board itself (dark oak, the picture laid on by the scene).
    width, height = board
    top = arm_y - BAR / 2
    chain = 0.12
    centre_z = -(reach + 0.15) / 2 - 0.05
    for dz in (-width / 2 + 0.08, width / 2 - 0.08):
        prop.box((0, top - chain / 2, centre_z + dz), (0.012, chain, 0.012), "iron", lods=(0, 1), name="chain")
    board_y = top - chain - height / 2
    prop.box((0, board_y, centre_z), (0.04, height, width), "wood_dark", grain="z", lods=(0, 1, 2), name="board")
    # An iron rim round the board's edge.
    for dy in (-height / 2, height / 2):
        prop.box((0, board_y + dy, centre_z), (0.05, 0.02, width + 0.02), "iron", lods=(0,), name="rim")
    for dz in (-width / 2, width / 2):
        prop.box((0, board_y, centre_z + dz), (0.05, height, 0.02), "iron", lods=(0,), name="rim")
    prop.collide((0, (board_y - height / 2 + PLATE[1]) / 2, -reach / 2), (0.05, (PLATE[1] - board_y + height / 2) / 2, reach / 2))
