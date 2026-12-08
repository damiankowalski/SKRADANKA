"""Picture frames for the walls: four moulded rails around an opening, a raised lip at the inner edge, a step at the
outer edge and a board behind. The picture itself is not part of the frame: the scene hangs a thin canvas with the
picture's texture in the opening (Tools/BuildDemoProject.py add_picture, from `canvas` below), so one frame serves any
picture of its shape. The front faces -Z, the back (against the wall) is at +Z; the pivot is the middle of the bottom
edge, so a frame is hung by placing its pivot on the wall at the height of its bottom edge."""

FAMILY = "frame"
BUDGET = "clutter"
# canvas: the opening's width and height in metres, the shape of the pictures it takes (ArtStudio's kinds: portrait
# 832 x 1088, landscape 1216 x 832, painting 832 x 1024).
VARIANTS = {
    "portrait_gilt": {"canvas": (0.65, 0.85), "rail": 0.09, "material": "wood_ebony", "trim": "brass"},
    "landscape_dark": {"canvas": (1.1, 0.752), "rail": 0.08, "material": "wood_ebony", "trim": "brass"},
    "painting_oak": {"canvas": (0.6, 0.738), "rail": 0.07, "material": "wood", "trim": "wood_dark"},
}

DEPTH = 0.045  # the rails, front to back
LIP = 0.018  # the raised lip's width and how far it stands out in front of the rails
STEP = 0.014  # the outer step's width and height
BACK = 0.008  # the board behind the opening


def build(prop, canvas, rail, material, trim):
    cw, ch = canvas
    w, h = cw + 2 * rail, ch + 2 * rail
    front, back = -DEPTH / 2, DEPTH / 2
    middle = h / 2

    def rails(inset, width, z0, z1, part_material, lods, name):
        """Four rails of `width` whose outer edge is `inset` inside the frame's outline, from z0 to z1."""
        depth, z = z1 - z0, (z0 + z1) / 2
        outer_w, outer_h = w - 2 * inset, h - 2 * inset
        for sign in (-1, 1):
            # Top and bottom run the full width; the sides fit between them.
            prop.box((0, middle + sign * (outer_h / 2 - width / 2), z), (outer_w, width, depth), part_material,
                     grain="x", board=True, lods=lods, name=f"{name} {'top' if sign > 0 else 'bottom'}")
            prop.box((sign * (outer_w / 2 - width / 2), middle, z), (width, outer_h - 2 * width, depth), part_material,
                     grain="y", board=True, lods=lods, name=f"{name} side")

    rails(0.0, rail, front, back, material, (0, 1), "rail")
    rails(rail - LIP, LIP, front - LIP * 0.6, front, trim, (0,), "lip")
    rails(0.0, STEP, front - STEP * 0.5, front, trim, (0,), "step")
    prop.box((0, middle, back - BACK / 2), (cw, ch, BACK), material, grain="y", lods=(0, 1), name="back board")
    # Far away: the frame is a slab behind the canvas, which the scene hangs in front of the board.
    prop.box((0, middle, back - BACK / 2), (w, h, BACK), material, grain="y", lods=(2,), name="slab")
    prop.collide((0, middle, 0), (w / 2, h / 2, DEPTH / 2))
