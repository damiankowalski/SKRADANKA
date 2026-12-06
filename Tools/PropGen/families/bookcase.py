"""Bookcases for the library and the mayor's study: dark oak sides, shelves and a back, the shelves filled with rows of
books of mixed heights and dyes (a gap here and there, a book leaning into one). Each book is one box up close; a
shelf's books one block further away."""

FAMILY = "bookcase"
BUDGET = "furniture"
VARIANTS = {
    "tall": {"width": 0.92, "height": 1.95, "depth": 0.34, "shelves": 5, "filled": True},
    "tall_empty": {"width": 0.92, "height": 1.95, "depth": 0.34, "shelves": 5, "filled": False},
    "low": {"width": 0.92, "height": 0.95, "depth": 0.34, "shelves": 2, "filled": True},
}

BOARD = 0.025
PLINTH = 0.08
COVERS = ("leather", "leather_red", "leather_green", "leather_tan")


def build(prop, width, height, depth, shelves, filled):
    w, h, d = width, height, depth
    inner = w - 2 * BOARD
    for sign in (-1, 1):
        prop.box((sign * (w / 2 - BOARD / 2), h / 2, 0), (BOARD, h, d), "wood_dark", grain="y", lods=(0, 1, 2), name="side")
    prop.box((0, h - BOARD / 2, 0), (w, BOARD, d), "wood_dark", grain="x", lods=(0, 1, 2), name="top")
    prop.box((0, PLINTH / 2, -d / 2 + 0.03), (inner, PLINTH, 0.02), "wood_dark", grain="x", lods=(0, 1), name="plinth")
    prop.box((0, h / 2, d / 2 - 0.006), (inner, h - BOARD, 0.012), "wood_dark", grain="y", lods=(0, 1, 2), name="back")
    bottom = PLINTH
    spacing = (h - BOARD - bottom) / shelves
    levels = [bottom + spacing * n for n in range(shelves)]
    for y in levels:
        prop.box((0, y + BOARD / 2, 0), (inner, BOARD, d - 0.012), "wood_dark", grain="x", lods=(0, 1), name="shelf")
    if filled:
        for y in levels:
            floor = y + BOARD
            room = spacing - BOARD - 0.02
            x = -inner / 2 + 0.01
            end = inner / 2 - 0.01
            row_top = 0.0
            while x < end - 0.02:
                if prop.random.random() < 0.06:
                    x += prop.random.uniform(0.04, 0.1)     # a gap where a book was taken
                    continue
                t = prop.random.uniform(0.022, 0.055)
                if x + t > end:
                    break
                bh = min(room, prop.random.uniform(0.19, 0.3))
                bd = min(d - 0.05, bh * prop.random.uniform(0.68, 0.8))
                prop.box((x + t / 2, floor + bh / 2, -d / 2 + 0.03 + bd / 2), (t, bh, bd), prop.random.choice(COVERS),
                         grain="y", lods=(0,), name="book")
                row_top = max(row_top, bh)
                x += t + 0.002
            # Further away the row is one block.
            prop.box((0, floor + row_top * 0.45, -d / 2 + 0.03 + 0.1), (inner - 0.04, row_top * 0.9, 0.2), "leather_red",
                     lods=(1,), name="books")
    if filled:
        # Far away: the books as one block in the frame.
        prop.box((0, (PLINTH + h - BOARD) / 2, 0.02), (inner, h - BOARD - PLINTH, d - 0.06), "leather_red", lods=(2,),
                 name="books")
    prop.collide((0, h / 2, 0), (w / 2, h / 2, d / 2))
