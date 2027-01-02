"""Prop families: one module per family of objects (Tools/PropGen/README.md, "Families").

A family module has FAMILY (its name, the folder under Models/Props), BUDGET (a size class of config.json
"budgets"), VARIANTS ({variant: parameters}) and build(prop, **parameters), which adds the parts to a Prop with the
pivot at the middle of the base and may add collision boxes (one box around the prop when it adds none). A held prop
(a weapon, a lantern, a staff) says PIVOT = "grip": its pivot is where the hand closes. A family built in Blender says
ENGINE = "blender": its build(kit, **parameters) runs inside Blender (propgen/blender_kit.py).
"""

from . import (arch, bar, barrel, basket, beam, bed, bracket, bench, book, bookcase, bottle, bucket, candle, candlestick, cart, cask, chair, chest,
               cloth, column, crate, curtain, cutlery, door, fence, floor, frame, lantern, pottery, roof, sack, shelf, staff,
               sconce, stairs, still, stool, stove, table, tableware, tankard, timber, tool, vault, wall, weapon, weeds, wine_rack, ivy, planter,
               shutter, bones, burning, catacomb, grating, masonry, tomb, tunnel, manor, furnishing, garden, food, loot, library, chamber, taproom, taproom_stone, street_stone, street_cloth, manor_oak, manor_stone, manor_grounds, duel, duel_stone, duel_house, duel_house_stone)

FAMILIES = {module.FAMILY: module for module in (crate, barrel, chest, table, chair, stool, bench, shelf, wine_rack, door, pottery, bucket,
                                                          candlestick, book, bookcase, tableware, bottle, candle, cutlery, basket, tool, frame,
                                                          bed, cloth, sack, curtain,
                                                          wall, timber, beam, stairs, floor, roof, arch, vault, column, fence, bracket,
                                                          weapon, lantern, staff,
                                                          bar, cask, tankard, sconce, still, stove, weeds, ivy, planter, shutter, cart,
                                                          bones, burning, tomb, tunnel, catacomb, grating, masonry, manor, furnishing, garden, food, loot, library, chamber, taproom, taproom_stone, street_stone, street_cloth, manor_oak, manor_stone, manor_grounds, duel, duel_stone, duel_house, duel_house_stone)}
