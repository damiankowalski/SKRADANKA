"""The tavern's steam still in its corner: a stone firebox with embers glowing through its iron door, a copper pot
with a domed top and a column up to a bulbous helmet, the swan-neck pipe over to a tall copper condenser on iron legs,
brass gauges on the pot's front (-Z), a valve wheel, a whistle on a vent, and the spirit's pipe down into a small
keg. Its light (the embers) and steam are the scene's; this is stone, copper, brass and iron."""

import math

FAMILY = "still"
BUDGET = "big"
VARIANTS = {
    "copper": {},
}

X0 = -0.33                      # everything shifted so the footprint sits round the pivot
SIDES = (16, 10, 6)             # a round part's segments in LOD0, 1, 2
POT = [(0.38, 0.52), (0.44, 0.66), (0.46, 0.84), (0.42, 0.98), (0.3, 1.08), (0.14, 1.14)]
COLUMN = (0.075, 1.14, 1.66)
HELMET = [(0.08, 1.66), (0.16, 1.72), (0.18, 1.8), (0.15, 1.88), (0.06, 1.93)]
CONDENSER = (0.98, 0.22, 0.42, 1.32)  # x, radius, bottom, top


def pipe(prop, a, b, radius, material, lods, sides, name="pipe"):
    """A round pipe from a to b (in the x-y plane or along z)."""
    d = [b[i] - a[i] for i in range(3)]
    length = math.sqrt(sum(c * c for c in d))
    mid = tuple((a[i] + b[i]) / 2 for i in range(3))
    if abs(d[2]) > 1e-9 and abs(d[0]) < 1e-9 and abs(d[1]) < 1e-9:
        rotate = (90 if d[2] > 0 else -90, 0, 0)
    else:
        rotate = (0, 0, math.degrees(math.atan2(-d[0], d[1])))
    prop.lathe([(radius, -length / 2), (radius, length / 2)], sides, material, centre=mid, rotate=rotate, lods=lods,
               name=name, smooth=True)


def joint(prop, at, radius, material, lods, sides):
    """A round knuckle where two pipes meet."""
    prop.lathe([(radius * 0.5, -radius), (radius, -radius * 0.5), (radius, radius * 0.5), (radius * 0.5, radius)], sides,
               material, centre=(at[0], at[1] - 0.0, at[2]), caps=(True, True), lods=lods, name="joint", smooth=True)


def build(prop):
    def x(v):
        return X0 + v

    for lod, sides in enumerate(SIDES):
        lods = (lod,)
        # The firebox: dressed stone, an iron door with embers behind its bars.
        if lod < 2:
            prop.box((x(0), 0.25, 0), (0.95, 0.5, 0.95), "stone_dark", grain="y", lods=lods, name="firebox")
            prop.box((x(0), 0.2, -0.476), (0.38, 0.24, 0.004), "ember", lods=lods, name="embers")
            # The door's frame round the embers: four iron bars.
            for (fx, fy), (w, h) in (((0, 0.335), (0.46, 0.03)), ((0, 0.065), (0.46, 0.03)), ((-0.215, 0.2), (0.03, 0.3)),
                                     ((0.215, 0.2), (0.03, 0.3))):
                prop.box((x(fx), fy, -0.484), (w, h, 0.016), "cast_iron", lods=lods, name="door_frame")
        else:
            prop.box((x(0), 0.25, 0), (0.95, 0.5, 0.95), "stone_dark", lods=lods, name="firebox")
        # The pot, the column and the helmet: copper, shaded round.
        prop.lathe([(POT[0][0], 0.5)] + POT, sides, "copper", centre=(x(0), 0, 0), caps=(False, True), lods=lods,
                   name="pot", smooth=lod < 2)
        if lod < 2:
            prop.lathe([(COLUMN[0], COLUMN[1]), (COLUMN[0], COLUMN[2])], sides, "copper", centre=(x(0), 0, 0), lods=lods,
                       name="column", smooth=True)
            prop.lathe(HELMET, sides, "copper", centre=(x(0), 0, 0), caps=(True, True), lods=lods, name="helmet",
                       smooth=True)
        else:
            prop.box((x(0), (COLUMN[1] + HELMET[-1][1]) / 2, 0), (0.3, HELMET[-1][1] - COLUMN[1], 0.3), "copper",
                     lods=lods, name="column")
        # The swan neck: up from the helmet, over and down to the condenser's top.
        cx, cr, cb, ct = CONDENSER
        a = (x(0.12), 1.88, 0)
        b = (x(0.4), 2.02, 0)
        c = (x(cx - 0.06), 2.02, 0)
        d = (x(cx), ct + 0.04, 0)
        psides = max(6, sides // 2)
        if lod < 2:
            for p, q in ((a, b), (b, c), (c, d)):
                pipe(prop, p, q, 0.035, "copper", lods, psides)
            for p in (b, c):
                joint(prop, p, 0.045, "copper", lods, psides)
        else:
            prop.box((x((0.12 + cx) / 2), 2.0, 0), (cx - 0.1, 0.08, 0.08), "copper", lods=lods, name="neck")
        # The condenser on four iron legs, two brass bands round it.
        prop.lathe([(cr, cb), (cr, ct), (cr * 0.6, ct + 0.06)], sides, "copper", centre=(x(cx), 0, 0), caps=(True, True),
                   lods=lods, name="condenser", smooth=lod < 2)
        if lod < 2:
            for y in (cb + 0.12, ct - 0.12):
                prop.lathe([(cr + 0.008, y - 0.02), (cr + 0.008, y + 0.02)], sides, "brass", centre=(x(cx), 0, 0),
                           lods=lods, name="band")
        for k in range(4):
            ang = math.pi / 4 + k * math.pi / 2
            lx, lz = (cr - 0.03) * math.cos(ang), (cr - 0.03) * math.sin(ang)
            prop.box((x(cx) + lx, cb / 2, lz), (0.035, cb, 0.035), "cast_iron", lods=lods if lod < 2 else (2,),
                     name="leg")
        # Far away the rest is gone; nearer, the details.
        if lod == 2:
            continue
        # The spirit's pipe from the condenser's foot into a small keg on the floor in front.
        keg_x, keg_z = cx, -0.42
        pipe(prop, (x(cx), cb + 0.05, -cr + 0.02), (x(cx), cb + 0.05, keg_z + 0.06), 0.015, "copper", lods, psides)
        pipe(prop, (x(cx), cb + 0.05, keg_z + 0.06), (x(cx), 0.3, keg_z + 0.06), 0.015, "copper", lods, psides)
        prop.lathe([(0.12, 0.0), (0.13, 0.13), (0.12, 0.26)], sides, "wood", centre=(x(keg_x), 0, keg_z), board=True,
                   caps=(True, True), lods=lods, name="keg")
        # The vent with its whistle, and the valve wheel on the pot's shoulder.
        pipe(prop, (x(-0.22), 1.02, 0.12), (x(-0.22), 1.45, 0.12), 0.02, "copper", lods, psides)
        prop.lathe([(0.03, 1.45), (0.03, 1.55), (0.015, 1.58)], psides, "brass", centre=(x(-0.22), 0, 0.12),
                   caps=(True, True), lods=lods, name="whistle")
        pipe(prop, (x(0.22), 1.0, -0.18), (x(0.22), 1.0, -0.36), 0.02, "copper", lods, psides)
        prop.lathe([(0.09, -0.008), (0.09, 0.008)], sides, "brass", centre=(x(0.22), 1.0, -0.37), rotate=(-90, 0, 0),
                   caps=(True, True), lods=lods, name="wheel")
        # Two gauges on the pot's front: brass rims, yellowed dials, black needles.
        if lod == 0:
            for gx, gy, angle in ((-0.18, 0.78, 35), (0.12, 0.9, -20)):
                z = -0.475
                prop.lathe([(0.075, -0.02), (0.075, 0.02)], 14, "brass", centre=(x(gx), gy, z), rotate=(-90, 0, 0),
                           caps=(False, True), lods=lods, name="gauge")
                prop.lathe([(0.062, 0.0), (0.062, 0.021)], 14, "dial", centre=(x(gx), gy, z), rotate=(-90, 0, 0),
                           caps=(False, True), lods=lods, name="dial")
                prop.box((x(gx) + 0.022 * math.sin(math.radians(angle)), gy + 0.022 * math.cos(math.radians(angle)),
                          z - 0.024), (0.006, 0.05, 0.004), "cast_iron", rotate=(0, 0, -angle), lods=lods, name="needle")
                pipe(prop, (x(gx), gy, z + 0.02), (x(gx), gy, z + 0.06), 0.012, "brass", lods, 6)
            # The bars across the embers, a latch.
            for k in range(5):
                prop.box((x(-0.16 + 0.08 * k), 0.2, -0.49), (0.022, 0.24, 0.016), "cast_iron", lods=lods, name="bar")
            prop.box((x(0.26), 0.2, -0.49), (0.05, 0.03, 0.03), "cast_iron", lods=lods, name="latch")
    prop.collide((x(0), 0.95, 0), (0.48, 0.95, 0.48))
    prop.collide((x(CONDENSER[0]), (CONDENSER[3] + 0.06) / 2, 0), (CONDENSER[1], (CONDENSER[3] + 0.06) / 2, CONDENSER[1]))
