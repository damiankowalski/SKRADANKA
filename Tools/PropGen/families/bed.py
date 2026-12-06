"""Beds, built in Blender (ENGINE = "blender"): a frame of boards, a stuffed mattress, a blanket laid over it and
hanging down its sides, and pillows with a hollow where a head lay. Modelled in their resting shape (no cloth
simulation). A plain plank bed with a headboard, a grand bed in dark wood with a footboard and two pillows, and a
straw pallet on the floor. The head is towards -Z (against a wall), the pivot the middle of the base."""

FAMILY = "bed"
BUDGET = "furniture"
ENGINE = "blender"
VARIANTS = {
    "plain": {"width": 0.9, "length": 1.95, "rails": 0.3, "mattress": 0.16, "frame": "wood", "head": 0.85, "foot": 0.0,
              "ticking": "ticking", "blanket": "wool_grey", "pillows": 1, "linen": "linen"},
    "grand": {"width": 1.5, "length": 2.05, "rails": 0.38, "mattress": 0.22, "frame": "wood_dark", "head": 1.3,
              "foot": 0.75, "ticking": "linen", "blanket": "wool_red", "pillows": 2, "linen": "linen"},
    "pallet": {"width": 0.8, "length": 1.9, "rails": 0.0, "mattress": 0.14, "frame": None, "head": 0.0, "foot": 0.0,
               "ticking": "burlap", "blanket": "wool_grey", "pillows": 1, "linen": "burlap"},
}

BOARD = 0.035     # head- and footboards' thickness
POST = 0.07       # the frame's posts
RAIL = 0.12       # the side rails' height
BEVEL = 0.006
PILLOW_ROOM = 0.5  # the blanket starts this far from the head
TUCK = 0.015       # the blanket's top reaches this far beyond where the mattress starts to round
DETAIL = [  # per level: mattress grid, pillow grid, blanket spacing, round the edge, down the fall
    {"mattress": (8, 12), "pillow": (6, 5), "spacing": 0.3, "bend": 2, "hang": 3},
    {"mattress": (4, 6), "pillow": (4, 3), "spacing": 0.6, "bend": 1, "hang": 2},
    None,
]


def build(kit, width, length, rails, mattress, frame, head, foot, ticking, blanket, pillows, linen):
    hw, hl = width / 2, length / 2
    footboard = foot > rails
    bottom, top = rails, rails + mattress
    # The mattress lies between the boards; the blanket's top stops short of where the mattress rounds by the bend's
    # radius, less TUCK, so its fall stands TUCK off the mattress.
    mx, mz = hw - 0.02, hl - 0.055
    radius = mattress * 0.3
    start = -hl + PILLOW_ROOM
    end = mz - 0.005 if footboard else mz - radius + TUCK
    blanket_half = mx - radius + TUCK
    if frame:
        # Without a footboard the foot's posts stand in under the mattress, clear of the blanket's fall.
        z_head, z_foot = -hl, hl if footboard else mz - 0.03
        inset = 0.02
        x_post = hw - POST / 2 - inset
        for z, tall in ((z_head + POST / 2, head), (z_foot - POST / 2, max(foot, rails))):
            for sx in (-1, 1):
                kit.block((sx * x_post, tall / 2, z), (POST, tall, POST), frame, bevel=BEVEL, lods=(0, 1, 2), name="post")
        span = 2 * x_post - POST
        kit.block((0, (head + rails) / 2 + 0.05, z_head + 0.015 + BOARD / 2), (span, head - rails - 0.1, BOARD), frame,
                  bevel=BEVEL, lods=(0, 1, 2), name="headboard")
        if footboard:
            kit.block((0, (foot + rails) / 2 + 0.03, z_foot - 0.015 - BOARD / 2), (span, foot - rails - 0.06, BOARD),
                      frame, bevel=BEVEL, lods=(0, 1, 2), name="footboard")
        inner = z_foot - z_head - 2 * POST
        for sx in (-1, 1):
            kit.block((sx * x_post, rails - RAIL / 2, (z_head + z_foot) / 2), (0.03, RAIL, inner), frame, bevel=BEVEL,
                      lods=(0, 1), name="rail")
        for z in (z_head + POST / 2, z_foot - POST / 2):
            kit.block((0, rails - RAIL / 2, z), (span, RAIL, 0.03), frame, bevel=BEVEL, lods=(0, 1), name="rail")
    # The blanket hangs down the sides to just above the rails' foot, and at the foot only without a footboard.
    fall = mattress + (RAIL * 0.8 if frame else 0.0)
    drops = (fall, fall, 0.0, 0.0 if footboard else fall)
    cover = (2 * blanket_half, end - start)
    for lod, detail in enumerate(DETAIL):
        lods = (lod,)
        if detail is None:
            kit.block((0, (bottom + top) / 2, 0), (2 * mx, mattress, 2 * mz), ticking, lods=lods, name="mattress")
            kit.drape(cover, top + 0.012, drops, blanket, radius=radius, spacing=10.0, bend=1, hang=1,
                      at=(0.0, (start + end) / 2), lods=lods, name="blanket", both=False)
            for n in range(pillows):
                x = (n - (pillows - 1) / 2) * (width / pillows)
                kit.block((x, top + 0.05, -mz + 0.2), (min(0.6, width / pillows - 0.08), 0.1, 0.36), linen, lods=lods,
                          name="pillow")
            continue
        kit.cushion((0, (bottom + top) / 2, 0), (2 * mx, mattress, 2 * mz), ticking, power=6.0,
                    grid=detail["mattress"], lods=lods, name="mattress")
        kit.drape(cover, top + 0.012, drops, blanket, radius=radius, folds=(0.03, 0.35), spacing=detail["spacing"],
                  bend=detail["bend"], hang=detail["hang"], at=(0.0, (start + end) / 2), lods=lods, name="blanket")
        # The blanket's top edge turned down over itself.
        kit.cushion((0, top + 0.024, start + 0.06), (cover[0] + 0.01, 0.025, 0.14), blanket, power=4.0,
                    grid=(detail["pillow"][0], 2), lods=lods, name="turndown")
        for n in range(pillows):
            x = (n - (pillows - 1) / 2) * (width / pillows)
            size = (min(0.6, width / pillows - 0.08), 0.14, 0.38)
            kit.cushion((x, top + size[1] / 2 - 0.02, -mz + 0.01 + size[2] / 2), size, linen, power=2.4,
                        grid=detail["pillow"], sag=0.03, lods=lods, name="pillow")
    # Collision: the bed up to the mattress's top, the boards above it.
    kit.collide((0, top / 2, 0), (hw, top / 2, hl))
    if head > top:
        kit.collide((0, (top + head) / 2, -hl + BOARD), (hw, (head - top) / 2, BOARD))
    if foot > top:
        kit.collide((0, (top + foot) / 2, hl - BOARD), (hw, (foot - top) / 2, BOARD))
