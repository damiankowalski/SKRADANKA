"""Prop families: one module per family of objects (Tools/PropGen/README.md, "Families").

A family module has FAMILY (its name, the folder under Models/Props), BUDGET (a size class of config.json
"budgets"), VARIANTS ({variant: parameters}) and build(prop, **parameters), which adds the parts to a Prop with the
pivot at the middle of the base and may add collision boxes (one box around the prop when it adds none). A held prop
(a weapon, a lantern, a staff) says PIVOT = "grip": its pivot is where the hand closes. A family built in Blender says
ENGINE = "blender": its build(kit, **parameters) runs inside Blender (propgen/blender_kit.py).
"""

from . import (arch, barrel, beam, bench, bucket, candlestick, chair, chest, column, crate, door, fence, floor, lantern,
               pottery, roof, shelf, staff, stairs, stool, table, vault, wall, weapon, wine_rack)

FAMILIES = {module.FAMILY: module for module in (crate, barrel, chest, table, chair, stool, bench, shelf, wine_rack, door, pottery, bucket,
                                                          candlestick, wall, beam, stairs, floor, roof, arch, vault, column, fence, weapon, lantern, staff)}
