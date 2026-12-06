"""Books for tables, desks and the library's lecterns: leather covers over a block of pages set back from the
covers' edges, the spine towards the room. One book standing or lying, a stack of four, and one lying open (the
library's readables). The covers' colours are leather in four dyes; which book takes which comes from the seed."""

import math

from propgen.mesh import add, apply, rotation

FAMILY = "book"
BUDGET = "clutter"
VARIANTS = {
    "standing": {"kind": "standing", "size": (0.04, 0.24, 0.17)},
    "lying": {"kind": "lying", "size": (0.05, 0.28, 0.2)},
    "stack": {"kind": "stack", "size": (0.045, 0.26, 0.19)},
    "open": {"kind": "open", "size": (0.035, 0.3, 0.21)},
}

COVERS = ("leather", "leather_red", "leather_green", "leather_tan")
BOARD = 0.004   # a cover's board


def book(prop, centre, size, rotate, cover, lods_full=(0,), lods_block=(1, 2)):
    """A book `size` (thickness, height, depth) whose middle is at `centre`, upright before `rotate`: covers at
    -X and +X, the spine at -Z, the fore-edge at +Z."""
    t, h, d = size
    m = rotation(rotate)

    def part(offset, extent, material, lods, name):
        prop.box(add(centre, apply(m, offset)), extent, material, rotate=rotate, lods=lods, name=name)

    for sign in (-1, 1):
        part((sign * (t / 2 - BOARD / 2), 0, 0), (BOARD, h, d), cover, lods_full, "cover")
    part((0, 0, -d / 2 + BOARD / 2), (t - 2 * BOARD, h, BOARD), cover, lods_full, "spine")
    # The pages, set back 3 mm from the boards' edges at the top, the bottom and the fore-edge.
    part((0, 0, -0.0015 + BOARD / 2), (t - 2 * BOARD, h - 0.006, d - BOARD - 0.003), "paper", lods_full, "pages")
    if lods_block:
        part((0, 0, 0), (t, h, d), cover, lods_block, "book")


def build(prop, kind, size):
    t, h, d = size
    if kind == "standing":
        book(prop, (0, h / 2, 0), size, (0, 0, 0), prop.random.choice(COVERS))
    elif kind == "lying":
        # On its back cover: the thickness upright, the spine towards -Z.
        book(prop, (0, t / 2, 0), size, (0, 0, 90), prop.random.choice(COVERS))
    elif kind == "stack":
        y = 0.0
        for n in range(4):
            scale = 1.0 - 0.08 * n
            thick = t * (0.8 + 0.4 * prop.random.random())
            each = (thick, h * scale, d * scale)
            yaw = prop.random.uniform(-12, 12)
            book(prop, (0, y + thick / 2, 0), each, (0, yaw, 90), prop.random.choice(COVERS), (0,), (1,))
            y += thick
        prop.box((0, y / 2, 0), (h, y, d), "leather", lods=(2,), name="stack")
    else:
        # Open in the middle: two halves of the pages on the open covers, a little raised towards the spine.
        cover = prop.random.choice(COVERS)
        half = t / 2
        lift = d / 2 * math.sin(math.radians(4)) + 0.001  # the outer edges drop as the halves tilt
        for sign in (-1, 1):
            prop.box((sign * d / 2, lift + BOARD / 2, 0), (d, BOARD, h), cover, rotate=(0, 0, -sign * 4), lods=(0, 1, 2), name="cover")
            prop.box((sign * (d / 2 - 0.003), lift + BOARD + half / 2, 0), (d - 0.008, half, h - 0.01), "paper",
                     rotate=(0, 0, -sign * 4), lods=(0, 1), name="pages")
