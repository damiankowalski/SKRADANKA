"""Builds the demo characters from Quaternius's free packs (CC0) in Blender: an outfit, the head of a base body, hair
and the clips of the Universal Animation Library, one GLB per file in DemoProject/Assets/Models/Characters.

    python Tools/ImportCharacters.py <packs> [--blender <path to Blender>] [--only <file>.glb ...]

--only rebuilds just the named files (the others and their entries in Characters.json stay as they are).

<packs> is the folder the four free packs are unpacked in (any layout under it; files are found by name):
Universal Base Characters, Modular Character Outfits - Fantasy, Universal Animation Library 1 and 2 (the
"Standard" downloads from quaternius.com / itch.io). Blender 4.5 LTS runs in the background (default: the
application's usual place on macOS and Windows, or $BLENDER). See DemoProject/Assets/Models/Characters/README.md.

What it does, per file:

* the outfit's meshes on its 65-bone rig (Unreal names: pelvis, spine_01..03, Head, upperarm_l...), without the parts
  the file does not carry; the base body cut down to its head (the vertices weighted to Head and neck_01), its eyes
  and eyebrows; hair styles rigged to the head bone (Female.glb: the female body's head, its brows and its hair). Mesh nodes are named so characters pick parts with
  MeshComponent.HiddenNodes (Tools/BuildDemoProject.py);
* recolours the outfit's green cloth (the thief's umber with a black hood, the watch's livery), dulls the thief's
  leather and buckles and tints the hair, which the pack leaves white for tinting; textures are scaled down (outfits
  1024, skin and hair 512) and stored as JPEG, except textures with alpha;
* face shapes (shape keys, glTF morph targets; MeshComponent.Shapes in the engine): FACE_SHAPES, offset fields around
  the head's landmarks (nose, chin, eyes) on every part of the head, beard and hood included, with their normals
  (the face is first subdivided once, Catmull-Clark, so a cheek no longer reads as a flat triangle under a lamp);
* body shapes (BODY_SHAPES, add_body_shapes): Body_Stout pushes every skinned part away from its bones (BODY_STOUT),
  the belly most, so clothes stay over the body;
* material variants (glTF KHR_materials_variants, MeshComponent.Variant in the engine): other colourings of the same
  file, each a recoloured copy of the outfits' and hair's colour textures (VARIANT in CHARACTERS), added to the
  exported file by add_material_variants;
* cloaks (add_cloak: the thief's, the townsfolk's in Male.glb and Female.glb): modelled around the figure in the idle, skinned to the spine, clavicles, pelvis and
  thighs, moved back to the rest pose; it moves with the body and does not flutter; the maid's dress (add_dress) alike:
  two skirts (a green one to mid-calf over a cream one to the ankles) skinned to the pelvis and the thighs, a braided
  cord belt and a braid over the shoulder; its bodice and sleeves are copies of the female body (dress_from_body);
  the woman in white's clothes alike (blouse_from_body, add_blouse): a loose blouse, a long skirt under a sash and
  long wavy hair (Hair_Loose and a curtain of waves down the back, add_hair_curtain);
* headwear (add_headwear, HATS): a felt hat, a wool cap and a kettle helmet, surfaces of revolution round the head's
  own outline (its skull and the hair styles that go under them, measured above the eyes), rigid on the head bone;
  the hair under them trimmed (Hair_Under_<style>: the style cut above the hats' rims, so nothing pokes through);
* hair styles (add_hair_styles, E5): a tonsure (add_tonsure: a style's crown shaved) and ponytails and a braid down
  the back (add_tail: tubes hanging from a drawn-back style, banded, skinned as what they lie on, in its hair's material);
* bare hands (Female.glb): the peasant's gloves split off the sleeves into a part of their own (Peasant_Gloves) and the
  body's forearms and hands kept as another (Hands); the boots' shafts a part of their own (Peasant_Shafts);
* the clips in CLIPS under the game's names, plus three it authors: Look_Around (the idle with a slow head-and-chest
  sweep), Death_Pose (the death's last frame, held) and Run (from the jog); the running gaits are reworked
  for a person's contact and rhythm (RUNS, run_gait). Scripts/AI/Clips.lua is written with each gait's ground speed and
  contact (measured from the feet, contacts), which Scripts/Shared/Locomotion.lua plays them by.

The Blender part runs inside Blender (this same file); the rest is the Python standard library.
"""

import copy
import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUTPUT = ROOT / "DemoProject" / "Assets" / "Models" / "Characters"
CLIPS_LUA = ROOT / "DemoProject" / "Assets" / "Scripts" / "AI" / "Clips.lua"
BLENDER_PLACES = ["/Applications/Blender.app/Contents/MacOS/Blender",
                  r"C:\Program Files\Blender Foundation\Blender 4.5\blender.exe"]

# Game name -> the library's clip. Loops are played looping by the scripts; the rest once.
CLIPS = {
    "Idle": "Idle_Loop",
    "Walk": "Walk_Loop",
    "Walk_Formal": "Walk_Formal_Loop",   # the watch's patrol
    "Jog": "Jog_Fwd_Loop",
    "Sprint": "Sprint_Loop",
    "Crouch_Idle": "Crouch_Idle_Loop",
    "Crouch_Walk": "Crouch_Fwd_Loop",
    "Jump": "Jump_Loop",
    "Jump_Start": "Jump_Start",
    "Jump_Land": "Jump_Land",
    "Death": "Death01",
    "Interact": "Interact",
    "Catch": "Punch_Cross",              # a guard seizing the thief
    "Takedown": "Punch_Jab",             # the thief knocking someone out from behind
    "Shoot": "Pistol_Shoot",             # the hand crossbow
    "Idle_Lantern": "Idle_Lantern_Loop",
    "Idle_Torch": "Idle_Torch_Loop",
    "Idle_FoldArms": "Idle_FoldArms_Loop",
    "Idle_Talking": "Idle_Talking_Loop",
    "Walk_Carry": "Walk_Carry_Loop",
    "Sitting_Enter": "Sitting_Enter",
    "Sitting_Idle": "Sitting_Idle_Loop",
    "Sitting_Exit": "Sitting_Exit",
    "PickUp": "PickUp_Table",
    "Chest_Open": "Chest_Open",
    "Fixing_Kneeling": "Fixing_Kneeling",
    "Throw": "OverhandThrow",
    "ClimbUp": "ClimbUp_1m",
    "Roll": "Roll",
    "Hit_Chest": "Hit_Chest",
    "Hit_Head": "Hit_Head",
    "Sword_Idle": "Sword_Idle",
    "Sword_Attack": "Sword_Attack",
}
MOVING = {"Walk", "Walk_Formal", "Run", "Jog", "Sprint", "Crouch_Walk", "Walk_Carry"}  # clips whose ground speed counts
STEPPING = ("Walk", "Walk_Formal", "Crouch_Walk", "Walk_Carry")  # begun again at the left foot's strike, else as in the library
# The running gaits (run_gait), made from the library's clips, which leap (0.08-0.14 s of contact, the hips bobbing 13-23
# cm): each for one speed over the ground, with a person's contact and rhythm there (Dorn et al. 2012: 3.49 m/s 157
# steps a minute, 0.243 s of contact; 5.17 m/s 176 and 0.188 s). "frames": the cycle (two steps) at 24 a second;
# "contact": the part of the cycle a foot is down; "bob": the hips' rise and fall and "lift": the feet's height in the
# swing, parts of the source's; "front": the part of a foot's way on the ground that lies ahead of the hips; "swing":
# each bone's swing about its mean over the cycle, by the first factor whose name starts its name (the rest: whole).
RUN_SWING = (("clavicle", 0.6), ("upperarm", 0.6), ("lowerarm", 0.6), ("hand", 0.7), ("spine", 0.6), ("neck", 0.6),
             ("Head", 0.6), ("pelvis", 0.6))
RUNS = {
    # the thief's run (the owner, 2026-12-02: the jog looks like a sprint)
    "Run": {"source": "Jog", "speed": 3.0, "frames": 19, "contact": 0.336, "bob": 0.36, "lift": 0.62, "front": 0.46, "swing": RUN_SWING},
    # his sprint
    "Jog": {"source": "Jog", "speed": 5.0, "frames": 17, "contact": 0.281, "bob": 0.36, "lift": 0.85, "front": 0.46, "swing": ()},
    # a guard's chase
    "Sprint": {"source": "Sprint", "speed": 3.8, "frames": 18, "contact": 0.31, "bob": 0.5, "lift": 0.72, "front": 0.46, "swing": RUN_SWING},
}
LEG_REACH = 0.985  # of the leg's length: the most a running leg stretches on the ground (the hips come down for it)
FPS = 24  # Blender's own, which the library comes in at and the files go out at
LOOK_AROUND_CYCLES = 4
LOOK_YAW = math.radians(55.0)

OUTFIT_GREEN = (70.0, 175.0)    # hue range (degrees) of the outfits' green cloth
HAIR_COLOR = (0.16, 0.11, 0.075)

# Output file -> its parts. "outfits": (pack file, parts left out); "hair": hair styles; "green": what the outfit's
# green becomes (hue in degrees or None for grey, saturation and value factors); "variants": the file's material
# variants, name -> the colours that differ from the default look; "rest": saturation and value factors for the
# ranger texture's other colours (leather, buckles); "hood": the hood's own copy of that texture, its green made this
# colour; "cloak": a cloak modelled here (add_cloak: the hem's height, its colour in sRGB, the parts it is shaped around); "bare_hands": the part
# whose gloves come off into Peasant_Gloves, the body's hands (Hands) shown instead; "dress": the maid's dress
# (dress_from_body and add_dress: its colours in sRGB, the waist's, the belt's and the hems' heights, the braid's
# colour and end); "headwear": the hats of HATS the file carries and the hair styles that go under them (their
# outline fits the hats; Hair_Under_<style> is each cut above the rims); "blouse": the woman in white's clothes (blouse_from_body and add_blouse: the blouse's, the
# skirt's, the sash's and the hair's colours in sRGB, the waist's, the sash's, the hem's and the hair's heights); "skin": saturation and value factors making the female skin fairer; "boot_shafts": the part whose boots' shafts come off into Peasant_Shafts (hidden
# under the skirt: the shoes stay); "armour": E3's gambeson and breastplate over the ranger (add_armour: the colours in
# sRGB, the plate's lower edge, its top at the front and the back and under the arms, its metal); "styles": E5's hair
# styles, part name -> a tonsure ("from": the style shaved, "radius", "back": the patch's size and how far behind the
# top) or a tail ("cap": the style it grows from, "tie": where it is tied, 0 the cap's lowest point at the back, 1 its
# top; "end": its end's height; "radius"; "plaited": a braid; "over": what it rests on); "age": lines of age painted into the face's skin (age_face: how strongly);
#   "green": the ranger outfit's green, as above (the watch's livery: another house, another town);
#   "shirt": the peasant's undyed linen shirt dyed (hue in degrees, saturation, value factor);
#   "hair": the hair's tint (RGB factors on the pack's white hair).
# The default look stays the materials' own: the slate-blue livery, the undyed shirt, dark brown hair.
# What a cloak is shaped around (add_cloak): the ranger's outfit, and in the files that carry it the peasant's too, so
# one cloak fits either (the thief wears the first).
CLOAK_AROUND = ("Ranger_Body", "Ranger_Arms", "Ranger_Arms_Bracer", "Ranger_Legs", "Ranger_Body_Belt_1",
                "Ranger_Body_Belt_2")
PEASANT_AROUND = ("Peasant_Body", "Peasant_Arms", "Peasant_Legs", "Peasant_Gloves")
# How much of a cloak's hem follows the thighs, and how far from the middle a side is all its own thigh's (E4: half
# and 14 cm let the knees through the cloak four times as often).
CLOAK_FOLLOW, CLOAK_SPLIT = 0.85, 0.06
# What a ponytail or a braid rests on down the back (add_tail): the clothes' backs, whichever the file has (not the
# armour: it would hold the hair a hand off every shirt).
TAIL_OVER = ("Ranger_Body", "Peasant_Body", "Dress_Bodice", "Blouse_Body")
TAIL_BONES = ("Head", "neck_01", "spine_01", "spine_02", "spine_03", "clavicle_l", "clavicle_r", "pelvis")
CHARACTERS = {
    # The thief in dark, earthy colours (the owner, 2026-12-03: less visible in the shadows): umber cloth, the leather
    # and buckles dulled, a black hood and a black cloak. The cloak's colour is black wool's real albedo (about 0.03
    # linear, 0.2 sRGB): guards weigh the thief by what is drawn, and darker than that is darker than coal.
    "Thief.glb": {"outfits": [("Male_Ranger", ["Acc_Pauldron"])], "hair": [],
                  "green": (28.0, 0.32, 0.5), "rest": (0.7, 0.5), "hood": (None, 0.0, 0.2),
                  "cloak": {"hem": 0.42, "colour": (0.21, 0.195, 0.18)}},
    "Male.glb": {"outfits": [("Male_Ranger", []), ("Male_Peasant", [])],
                 "hair": ["Hair_SimpleParted", "Hair_Buzzed", "Hair_Beard"],
                 "headwear": {"hats": ["Hat_Felt", "Hat_Cap", "Helmet_Kettle"], "fit": ["Hair_SimpleParted", "Hair_Buzzed"]},
                 "cloak": {"hem": 0.42, "colour": (0.29, 0.25, 0.2), "around": CLOAK_AROUND + PEASANT_AROUND},
                 "styles": {"Hair_Tonsure": {"from": "Hair_Buzzed", "radius": 0.052, "back": 0.012},
                            "Hair_Ponytail": {"cap": "Hair_Buzzed", "tie": 0.15, "end": 1.4, "radius": 0.022,
                                              "plaited": False, "over": TAIL_OVER}},
                 "armour": {"gambeson": {"colour": (0.47, 0.4, 0.29)},
                            "breastplate": {"colour": (0.42, 0.43, 0.45), "metallic": 0.85, "roughness": 0.5, "low": 1.08,
                                            "top": 1.45, "sides": 1.32}},
                 "green": (212.0, 0.55, 0.8),
                 "variants": {
                     "Red": {"green": (354.0, 0.62, 0.72), "shirt": (8.0, 0.38, 0.85), "hair": (0.05, 0.04, 0.035)},
                     "Green": {"green": (105.0, 0.5, 0.62), "shirt": (85.0, 0.3, 0.85), "hair": (0.42, 0.19, 0.07)},
                     "Grey": {"green": (None, 0.0, 0.72), "shirt": (215.0, 0.25, 0.8), "hair": (0.38, 0.36, 0.34)},
                 }},
    # The women: the ranger's outfit (its hood, pauldrons) in the livery's colours and the peasant dress, on the female
    # body's head; the same colourings as Male.glb, so a script colours either file alike.
    # The maid (the owner, 2026-12-04, after a photo): a green linen dress to mid-calf with short sleeves and a V neck
    # trimmed in cream embroidery, over a cream underdress with long sleeves to the ankles, a rust cord belt tied in
    # front, a brown braid over the shoulder, bare hands (Hands; the gloves are Peasant_Gloves) and the shoes only (the
    # shafts are Peasant_Shafts); townswomen keep the gloves, the boots and the short tunic over leggings.
    "Female.glb": {"outfits": [("Female_Ranger", []), ("Female_Peasant", [])], "body": "Superhero_Female_FullBody",
                   "hair": ["Hair_Long", "Hair_Buns", "Hair_BuzzedFemale"],
                   "bare_hands": "Peasant_Arms", "boot_shafts": "Peasant_Feet",
                   "headwear": {"hats": ["Hat_Felt", "Hat_Cap"], "fit": ["Hair_Long", "Hair_BuzzedFemale"]},
                   "cloak": {"hem": 0.4, "colour": (0.25, 0.27, 0.23), "around": CLOAK_AROUND + PEASANT_AROUND},
                   "styles": {"Hair_Ponytail": {"cap": "Hair_BuzzedFemale", "tie": 0.55, "end": 1.26, "radius": 0.034,
                                                "plaited": False, "over": TAIL_OVER},
                              "Hair_Braid_Back": {"cap": "Hair_BuzzedFemale", "tie": 0.15, "end": 1.02, "radius": 0.03,
                                                  "plaited": True, "over": TAIL_OVER}},
                   "skin": (0.6, 1.22),
                   "dress": {"green": (0.2, 0.3, 0.28), "cream": (0.84, 0.79, 0.69), "trim": (0.8, 0.71, 0.52),
                             "trim_motif": (0.42, 0.36, 0.22), "belt": (0.5, 0.24, 0.14), "waist": 1.06,
                             "belt_at": 1.06, "belt_end": 0.55, "braid": (0.3, 0.2, 0.13), "braid_end": 1.2, "over_hem": 0.34, "under_hem": 0.07},
                   "blouse": {"white": (0.86, 0.84, 0.79), "skirt": (0.09, 0.075, 0.066), "sash": (0.04, 0.037, 0.036),
                              "hair": (0.36, 0.2, 0.11), "waist": 1.06, "sash_top": 1.11, "sash_low": 0.99, "hem": 0.05,
                              "hair_end": 1.1},
                   "green": (212.0, 0.55, 0.8),
                   "variants": {
                       "Red": {"green": (354.0, 0.62, 0.72), "shirt": (8.0, 0.38, 0.85), "hair": (0.05, 0.04, 0.035)},
                       "Green": {"green": (105.0, 0.5, 0.62), "shirt": (85.0, 0.3, 0.85), "hair": (0.42, 0.19, 0.07)},
                       "Grey": {"green": (None, 0.0, 0.72), "shirt": (215.0, 0.25, 0.8), "hair": (0.38, 0.36, 0.34)},
                   }},
    # The forest witch (the owner, 2026-12-05, after photo 3): her own file, the female body in her clothes (add_witch:
    # "witch", the colours in sRGB and the heights), the peasant's shoes under the long skirt (the legs only shape it),
    # bare hands, long hair grey-white ("hair_colour") and the skin pale and greyed.
    "Witch.glb": {"outfits": [("Female_Peasant", ["Body"])], "body": "Superhero_Female_FullBody", "hair": ["Hair_Long"],
                  "bare_hands": "Peasant_Arms", "boot_shafts": "Peasant_Feet", "hair_colour": (0.74, 0.72, 0.68),
                  "skin": (0.45, 1.12), "age": 1.0,
                  "witch": {"dress": (0.3, 0.3, 0.19), "burlap": (0.5, 0.42, 0.3), "skirt": (0.25, 0.25, 0.16),
                            "overskirt": (0.29, 0.25, 0.17), "cord": (0.2, 0.14, 0.09), "shawl": (0.17, 0.155, 0.14),
                            "hood": (0.36, 0.38, 0.32), "scarf": (0.48, 0.22, 0.12), "waist": 1.05, "hem": 0.04,
                            "over_hem": 0.36, "shawl_point": 0.98, "shawl_ends": 1.2, "hood_cape": 0.16,
                            "scarf_end": 1.24}},
}
CLIPS_FROM = "Male.glb"  # the file whose rig measures the clips' ground speeds (Scripts/AI/Clips.lua)
# What each variant colour recolours: the image whose name starts with this (its copy shows the variant).
# The face's shapes, every character file's (shape keys on the head's parts; MeshComponent.Shapes picks weights): wider
# jaw, a strong chin, a big nose, heavy brows, full or hollow cheeks, a wider or narrower head, a longer face.
FACE_SHAPES = ["Jaw_Wide", "Chin_Strong", "Nose_Big", "Brow_Heavy", "Cheeks_Full", "Cheeks_Hollow", "Head_Wide",
               "Head_Narrow", "Face_Long"]
# The body's shapes (add_body_shapes), every character file's: Body_Stout, a heavy, round figure (the barmaid, the
# innkeeper). Per bone (the left's; the right mirrors it): metres a point moves away from the bone, how much more in
# front (x the share of the push pointing forward) and less behind, and how much the push fades from the bone's head
# to its tail (a thigh fuller at the hip than at the knee).
BODY_SHAPES = ["Body_Stout"]
BODY_STOUT = {"pelvis": (0.08, 1.5, 0.3, 0.0), "spine_01": (0.095, 2.2, 0.4, 0.0), "spine_02": (0.07, 1.6, 0.4, 0.0),
              "spine_03": (0.04, 1.0, 0.4, 0.0), "neck_01": (0.026, 0.5, 0.2, 0.0), "clavicle_l": (0.022, 0.0, 0.0, 0.0),
              "upperarm_l": (0.048, 0.0, 0.0, 0.4), "lowerarm_l": (0.022, 0.0, 0.0, 0.6),
              "thigh_l": (0.07, 0.3, 0.2, 0.7), "calf_l": (0.018, 0.0, 0.0, 0.8)}
VARIANT_IMAGES = {"green": "T_Ranger_BaseColor", "shirt": "T_Peasant_BaseColor", "hair": "T_Hair_"}  # hair: T_Hair_<n>_BaseColor
VARIANT_SEPARATOR = "~"  # a variant's images and materials: "<name>~<variant>"
BODY = "Superhero_Male_FullBody"  # the head's body unless a file names its own ("body")

# Headwear (E2, approved 2026-12-02; add_headwear): name -> where it sits and what it looks like. "rim": the inside of
# its lower edge, metres above the eyes; "profile": a closed loop (scale, offset, height, colour, smooth) round which
# the shape is turned: at each angle about the head's vertical axis the radius is scale x the head's outline there
# (skull and hair at the rim, "fit" in a file's "headwear") + offset metres, at height metres above the rim; it runs
# out along the brim's edge, over the top to the crown's pole and back down the inside; "smooth" shades the faces up to
# the next point smooth (a brim's edge is sharp); "colours": sRGB of each colour named in the profile; "metallic",
# "roughness".
HATS = {
    # A broad felt hat with a low, rounded crown and a dark band, the brim wide and dipping a little at its edge.
    "Hat_Felt": {"rim": 0.05, "roughness": 0.95, "metallic": 0.0,
                 "colours": {"felt": (0.23, 0.17, 0.12), "band": (0.1, 0.075, 0.06)},
                 "profile": [(1, 0.086, -0.014, "felt", False), (1, 0.082, -0.009, "felt", True),
                             (1, 0.045, -0.003, "felt", True), (1, 0.014, 0.003, "felt", True),
                             (1, 0.014, 0.007, "band", True), (1, 0.014, 0.026, "felt", True),
                             (0.99, 0.014, 0.050, "felt", True), (0.93, 0.012, 0.077, "felt", True),
                             (0.78, 0.010, 0.099, "felt", True), (0.5, 0.006, 0.112, "felt", True),
                             (0, 0, 0.117, "felt", True), (0.45, 0.0015, 0.107, "felt", True),
                             (0.75, 0.003, 0.093, "felt", True), (0.92, 0.004, 0.070, "felt", True),
                             (1, 0.004, 0.0, "felt", True), (1, 0.035, -0.006, "felt", True),
                             (1, 0.082, -0.018, "felt", False)]},
    # A close, rounded wool cap, madder red, with a rolled brim: the cook's, servants' and anyone's at work.
    "Hat_Cap": {"rim": 0.035, "roughness": 0.97, "metallic": 0.0,
                "colours": {"wool": (0.46, 0.22, 0.16), "roll": (0.38, 0.18, 0.13)},
                "profile": [(1, 0.010, -0.006, "roll", True), (1, 0.017, 0.002, "roll", True),
                            (1, 0.017, 0.018, "roll", True), (1, 0.011, 0.026, "wool", True),
                            (1, 0.016, 0.040, "wool", True), (0.96, 0.018, 0.062, "wool", True),
                            (0.84, 0.016, 0.083, "wool", True), (0.6, 0.011, 0.098, "wool", True),
                            (0.3, 0.006, 0.105, "wool", True), (0, 0, 0.107, "wool", True),
                            (0.28, 0.002, 0.098, "wool", True), (0.58, 0.004, 0.090, "wool", True),
                            (0.82, 0.005, 0.074, "wool", True), (0.95, 0.005, 0.050, "wool", True),
                            (1, 0.005, 0.025, "wool", True), (1, 0.004, -0.002, "roll", True)]},
    # The watch's kettle helmet: a steel bowl with a broad brim sloping down, its edge rolled.
    "Helmet_Kettle": {"rim": 0.06, "roughness": 0.42, "metallic": 0.9,
                      "colours": {"steel": (0.5, 0.51, 0.53)},
                      "profile": [(1, 0.064, -0.038, "steel", False), (1, 0.066, -0.032, "steel", True),
                                  (1, 0.040, -0.016, "steel", True), (1, 0.013, 0.0, "steel", True),
                                  (0.995, 0.013, 0.035, "steel", True), (0.92, 0.012, 0.072, "steel", True),
                                  (0.70, 0.010, 0.100, "steel", True), (0.35, 0.006, 0.115, "steel", True),
                                  (0, 0, 0.119, "steel", True), (0.33, 0.0025, 0.112, "steel", True),
                                  (0.68, 0.004, 0.094, "steel", True), (0.90, 0.005, 0.066, "steel", True),
                                  (0.99, 0.006, 0.030, "steel", True), (1, 0.006, -0.004, "steel", True),
                                  (1, 0.038, -0.021, "steel", True), (1, 0.061, -0.039, "steel", False)]},
}
HAIR_UNDER_ABOVE = 0.012  # Hair_Under_<style>: the style cut this far above the highest rim (inside every hat)


# ------------------------------------------------------------------------------------------------ outside Blender

def find_blender(given):
    for candidate in [given, os.environ.get("BLENDER")] + BLENDER_PLACES:
        if candidate and Path(candidate).is_file():
            return candidate
    return shutil.which("blender")


def add_material_variants(glb, variants):
    """A GLB's bytes with material variants added (glTF KHR_materials_variants). `variants`: [(name, {image name:
    (bytes, MIME type)})]. In each variant, every material whose base colour texture shows one of those images gets a
    copy showing the new image instead (other maps shared), and every primitive drawn with such a material maps the
    variant to the copy. Variants are listed in the given order; the file's own materials stay its default look."""
    json_length = struct.unpack_from("<I", glb, 12)[0]
    doc = json.loads(glb[20:20 + json_length])
    at = 20 + json_length
    bin_length = struct.unpack_from("<I", glb, at)[0]
    binary = bytearray(glb[at + 8:at + 8 + bin_length])
    images, textures, materials = doc["images"], doc["textures"], doc["materials"]
    own_materials = len(materials)
    mappings = {}  # own material -> [(variant index, its copy)]
    for index, (variant, replacements) in enumerate(variants):
        new_images, new_textures = {}, {}
        for m in range(own_materials):
            colour = materials[m].get("pbrMetallicRoughness", {}).get("baseColorTexture")
            if colour is None:
                continue
            texture = colour["index"]
            image_name = images[textures[texture]["source"]].get("name")
            if image_name not in replacements:
                continue
            if image_name not in new_images:  # once per image, however many textures show it
                data, mime = replacements[image_name]
                binary.extend(b"\0" * (-len(binary) % 4))
                doc["bufferViews"].append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(data)})
                binary.extend(data)
                images.append({"name": image_name + VARIANT_SEPARATOR + variant, "mimeType": mime,
                               "bufferView": len(doc["bufferViews"]) - 1})
                new_images[image_name] = len(images) - 1
            if texture not in new_textures:
                textures.append(dict(textures[texture], source=new_images[image_name]))
                new_textures[texture] = len(textures) - 1
            material = copy.deepcopy(materials[m])
            material["name"] = material.get("name", f"Material{m}") + VARIANT_SEPARATOR + variant
            material["pbrMetallicRoughness"]["baseColorTexture"]["index"] = new_textures[texture]
            materials.append(material)
            mappings.setdefault(m, []).append((index, len(materials) - 1))
    for mesh in doc.get("meshes", []):
        for primitive in mesh["primitives"]:
            swaps = mappings.get(primitive.get("material"))
            if swaps:
                primitive.setdefault("extensions", {})["KHR_materials_variants"] = {
                    "mappings": [{"material": material, "variants": [variant]} for variant, material in swaps]}
    doc.setdefault("extensions", {})["KHR_materials_variants"] = {"variants": [{"name": name} for name, _ in variants]}
    used = doc.setdefault("extensionsUsed", [])
    if "KHR_materials_variants" not in used:
        used.append("KHR_materials_variants")
    binary.extend(b"\0" * (-len(binary) % 4))
    doc["buffers"][0]["byteLength"] = len(binary)
    text = json.dumps(doc, separators=(",", ":")).encode("utf-8")
    text += b" " * (-len(text) % 4)
    total = 12 + 8 + len(text) + 8 + len(binary)
    return (struct.pack("<III", 0x46546C67, 2, total) + struct.pack("<II", len(text), 0x4E4F534A) + text
            + struct.pack("<II", len(binary), 0x004E4942) + bytes(binary))


def write_clips_lua(report):
    lines = ["-- Written by Tools/ImportCharacters.py: do not edit. The characters' clips (Models/Characters/*.glb) and",
             "-- each one's ground speed in m/s (how fast a foot on the ground moves back at playback rate 1; 0: in place) and",
             "-- contact (the part of the cycle each foot is down: the left from the clip's start, the right from its middle).",
             "-- Scripts/Shared/Locomotion.lua plays the moving ones.",
             "return {"]
    for name in sorted(report["clips"]):
        clip = report["clips"][name]
        contact = f', contact = {clip["contact"]:.2f}' if clip["ground_speed"] > 0 else ""
        lines.append(f'    {name} = {{ duration = {clip["duration"]:.3f}, ground_speed = {clip["ground_speed"]:.2f}{contact} }},')
    lines.append("}")
    CLIPS_LUA.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")


def main():
    args = sys.argv[1:]
    blender = None
    if "--blender" in args:
        at = args.index("--blender")
        blender = args[at + 1] if at + 1 < len(args) else None
        del args[at:at + 2]
    only = []
    while "--only" in args:  # rebuild just these files (the others and their report entries stay)
        at = args.index("--only")
        only += args[at + 1:at + 2]
        del args[at:at + 2]
    if len(args) != 1 or not Path(args[0]).is_dir() or any(name not in CHARACTERS for name in only):
        print(__doc__)
        return 2
    blender = find_blender(blender)
    if not blender:
        print("Blender not found: pass --blender <path> or set BLENDER")
        return 1
    report_path = OUTPUT / "Characters.json"
    command = [blender, "-b", "--factory-startup", "--python", str(Path(__file__).resolve()), "--",
               str(Path(args[0]).resolve()), str(report_path)] + only
    result = subprocess.run(command)
    if result.returncode != 0 or not report_path.is_file():
        print("Blender failed")
        return 1
    report = json.loads(report_path.read_text(encoding="utf-8"))
    write_clips_lua(report)
    for name, info in report["files"].items():
        print(f"{name}: {info['triangles']} triangles, {info['bytes'] / 1e6:.1f} MB, nodes {', '.join(info['nodes'])}, "
              f"variants {', '.join(info.get('variants', [])) or 'none'}")
    print(f"{len(report['clips'])} clips; {CLIPS_LUA.relative_to(ROOT)} written")
    return 0


# ------------------------------------------------------------------------------------------------ inside Blender

def in_blender(packs, report_path, only=()):
    import bpy
    import numpy as np
    from mathutils import Matrix, Quaternion, Vector

    def find(name):
        hits = sorted(Path(packs).rglob(name))
        # The Godot/Unreal glTF exports carry the UE rig the clips are for.
        hits = [h for h in hits if "Unity" not in str(h) and "Blender" not in str(h)] or hits
        if not hits:
            raise SystemExit(f"{name} not found under {packs}")
        return str(hits[0])

    def imported(path):
        before = set(bpy.data.objects)
        bpy.ops.import_scene.gltf(filepath=path)
        return [o for o in bpy.data.objects if o not in before]

    def remove(objects):
        for o in list(objects):
            bpy.data.objects.remove(o, do_unlink=True)

    def attach(obj, rig):
        """Onto the rig, skinned: a part parented to a bone (hair "rigged to the head bone") gets that bone's weight on
        every vertex, so it follows the skeleton in the engine, which skins meshes rather than parenting them to joints."""
        world = obj.matrix_world.copy()
        bone = obj.parent_bone if obj.parent_type == 'BONE' else None
        obj.parent = rig
        obj.parent_type = 'OBJECT'
        obj.matrix_world = world
        if not any(m.type == 'ARMATURE' for m in obj.modifiers):
            group = obj.vertex_groups.get(bone or "Head") or obj.vertex_groups.new(name=bone or "Head")
            group.add(list(range(len(obj.data.vertices))), 1.0, 'REPLACE')
            obj.modifiers.new("Armature", 'ARMATURE')
        for m in obj.modifiers:
            if m.type == 'ARMATURE':
                m.object = rig

    def subdivide(mesh):
        if mesh.data.shape_keys:
            raise RuntimeError(f"{mesh.name}: shape keys before the subdivision")
        modifier = mesh.modifiers.new("Smooth", 'SUBSURF')
        modifier.levels = modifier.render_levels = 1
        modifier.boundary_smooth = 'PRESERVE_CORNERS'
        modifier.uv_smooth = 'PRESERVE_BOUNDARIES'
        # Applied first, to the rest pose: the vertex groups (the skin weights) are interpolated with it.
        with bpy.context.temp_override(object=mesh, active_object=mesh, selected_objects=[mesh]):
            bpy.ops.object.modifier_move_to_index(modifier=modifier.name, index=0)
            bpy.ops.object.modifier_apply(modifier=modifier.name)

    def head_only(mesh):
        import bmesh
        keep = {mesh.vertex_groups[n].index for n in ("Head", "neck_01") if n in mesh.vertex_groups}
        drop = [v.index for v in mesh.data.vertices if sum(g.weight for g in v.groups if g.group in keep) < 0.5]
        bm = bmesh.new()
        bm.from_mesh(mesh.data)
        bm.verts.ensure_lookup_table()
        bmesh.ops.delete(bm, geom=[bm.verts[i] for i in drop], context='VERTS')
        bm.to_mesh(mesh.data)
        bm.free()

    def frames(action):
        start, end = action.frame_range
        return int(round(start)), int(round(end))

    def use_action(rig, action):
        rig.animation_data.action = action
        if action and action.slots:
            rig.animation_data.action_slot = action.slots[0]

    # -------------------------------------------------------------- images

    def pixels(image):
        return np.array(image.pixels[:], dtype=np.float32).reshape(-1, 4)

    def hsv(rgb):
        high, low = rgb.max(axis=1), rgb.min(axis=1)
        delta = high - low
        safe = np.maximum(delta, 1e-6)
        r, g, b = rgb[:, 0], rgb[:, 1], rgb[:, 2]
        h = np.where(high == r, ((g - b) / safe) % 6, np.where(high == g, (b - r) / safe + 2, (r - g) / safe + 4)) * 60.0
        s = np.where(high > 0, delta / np.maximum(high, 1e-6), 0)
        return h, s, high

    def recolor(image, inside, hue, new_s, new_v):
        """Blends the pixels toward (hue, new_s, new_v) by `inside` (0-1 per pixel)."""
        rgba = pixels(image)
        rgb = rgba[:, :3]
        new_h = np.full_like(new_v, hue if hue is not None else 0.0)
        c = new_v * new_s
        x = c * (1 - np.abs((new_h / 60.0) % 2 - 1))
        m = new_v - c
        sector = (new_h // 60).astype(int) % 6
        table = np.stack([np.stack([c, x, np.zeros_like(c)], 1), np.stack([x, c, np.zeros_like(c)], 1),
                          np.stack([np.zeros_like(c), c, x], 1), np.stack([np.zeros_like(c), x, c], 1),
                          np.stack([x, np.zeros_like(c), c], 1), np.stack([c, np.zeros_like(c), x], 1)], 0)
        recolored = table[sector, np.arange(sector.size)] + m[:, None]
        rgba[:, :3] = rgb * (1 - inside[:, None]) + recolored * inside[:, None]
        image.pixels[:] = rgba.ravel()

    def green_mask(rgb):
        """The green cloth, softly: full inside the hue range, fading over 15 degrees and at low saturation."""
        h, s, v = hsv(rgb)
        lo, hi = OUTFIT_GREEN
        return np.clip(np.minimum(h - lo, hi - h) / 15.0 + 0.5, 0, 1) * np.clip((s - 0.08) / 0.12, 0, 1)

    def recolor_green(image, target):
        hue, saturation, value = target
        rgb = pixels(image)[:, :3]
        h, s, v = hsv(rgb)
        recolor(image, green_mask(rgb), hue, s * saturation, v * value)

    def dye_shirt(image, target):
        """The peasant's linen shirt (the texture's only pale, unsaturated cloth; the rest is brown wool and leather)."""
        hue, saturation, value = target
        h, s, v = hsv(pixels(image)[:, :3])
        inside = np.clip((0.3 - s) / 0.08, 0, 1) * np.clip((v - 0.45) / 0.08, 0, 1)
        recolor(image, inside, hue, np.full_like(s, saturation), v * value)

    def dull_rest(image, factors):
        """Everything but the green cloth (leather, buckles, stitching) less saturated and darker."""
        saturation, value = factors
        rgba = pixels(image)
        rgb = rgba[:, :3]
        keep = green_mask(rgb)[:, None]
        grey = rgb.max(axis=1, keepdims=True)
        dulled = (grey + (rgb - grey) * saturation) * value
        rgba[:, :3] = rgb * keep + dulled * (1 - keep)
        image.pixels[:] = rgba.ravel()

    def hood_image(image, target):
        """The hood's own copy of the outfit texture, its green cloth in the hood's colour."""
        hood = bpy.data.objects.get("Ranger_Head_Hood")
        if hood is None:
            return
        copy = image.copy()
        copy.name = "T_Hood_BaseColor"
        recolor_green(copy, target)
        for slot in hood.material_slots:
            material = slot.material.copy()
            material.name = slot.material.name + "_Hood"
            for node in material.node_tree.nodes:
                if node.type == 'TEX_IMAGE' and node.image == image:
                    node.image = copy
            slot.material = material

    def fairer(image, factors):
        """The skin fairer: less saturated (the first factor) and lighter (the second), the face, hands and neck alike."""
        saturation, value = factors
        rgba = pixels(image)
        grey = rgba[:, :3].mean(axis=1, keepdims=True)
        rgba[:, :3] = np.clip((grey + (rgba[:, :3] - grey) * saturation) * value, 0, 1)
        image.pixels[:] = rgba.ravel()

    def tint(image, color):
        rgba = pixels(image)
        rgba[:, :3] *= np.array(color, dtype=np.float32)
        image.pixels[:] = rgba.ravel()

    def finish_images(tmp):
        """Scaled down and saved as JPEG (PNG where alpha matters), so the exporter stores them that way."""
        for image in list(bpy.data.images):
            if image.size[0] == 0:
                continue
            if image.packed_file:
                image.unpack(method='USE_ORIGINAL')  # the pack's file next to the glTF: nothing is written there
            name = image.name.rsplit(".", 1)[0] if image.name.lower().endswith(".png") else image.name
            small = 1024 if image.size[0] >= 4096 else 512 if image.size[0] >= 2048 else image.size[0]
            if image.size[0] != small:
                image.scale(small, small)
            alpha = name.startswith("T_Hair")
            path = Path(tmp) / (name + (".png" if alpha else ".jpg"))
            image.filepath_raw = str(path)
            image.file_format = 'PNG' if alpha else 'JPEG'
            image.save(quality=88)
            image.name = name

    # -------------------------------------------------------------- faces

    # The face's shapes (shape keys, glTF morph targets; MeshComponent.Shapes in the engine): smooth offset fields around
    # landmarks found on the head, applied alike to everything on it (face, eyes, brows, hair, beard, hood), so a beard
    # follows a wider jaw. Weights combine into many faces.
    def smooth(x):
        x = np.clip(x, 0.0, 1.0)
        return x * x * (3 - 2 * x)

    def landmarks(head_points, eyes_centre_z):
        """From the head's vertices (world, Z up, -Y forward): the centre line's nose tip, the chin, the eyes, the top."""
        centre = head_points[np.abs(head_points[:, 0]) < 0.012]
        nose = centre[np.argmin(centre[:, 1])]
        forward = centre[centre[:, 1] < nose[1] + 0.045]
        chin_z = forward[:, 2].min()
        return {"nose": nose, "chin_z": chin_z, "eye_z": eyes_centre_z, "mouth_z": chin_z + (nose[2] - chin_z) * 0.45,
                "top_z": head_points[:, 2].max(), "half_width": np.abs(head_points[:, 0]).max(),
                "front_y": nose[1], "back_y": head_points[:, 1].max()}

    def blob(p, centre, radii):
        d = (p - np.asarray(centre)) / np.asarray(radii)
        return smooth(1.0 - np.sqrt((d * d).sum(1)))

    def face_offsets(p, L):
        """name -> offsets (N, 3) in world metres for points p (N, 3)."""
        x, y, z = p[:, 0], p[:, 1], p[:, 2]
        nose, chin, eye, mouth, top = L["nose"], L["chin_z"], L["eye_z"], L["mouth_z"], L["top_z"]
        hw = L["half_width"]
        # The head and nothing below the neck: full above the chin, gone 5 cm under it.
        # Nothing wider than the head: a pauldron or a collar on the shoulders stays put.
        within = smooth((hw * 1.5 - np.abs(x)) / (hw * 0.5))
        head = smooth((z - (chin - 0.05)) / 0.04) * within
        lower = smooth((eye - 0.01 - z) / (eye - 0.01 - mouth)) * head      # the lower face, fading in below the eyes
        front = smooth((nose[1] + 0.16 - y) / 0.12)                         # the front of the head
        zero = np.zeros_like(x)
        out = {}
        out["Jaw_Wide"] = np.stack([x * 0.16 * lower, zero, zero], 1)
        # Wide and soft, so a beard over the chin moves as the skin under it does; the lips stay.
        # (Its weight ignores depth: whatever lies in front of the chin, skin or beard, moves the same.)
        # Everything under the lips and in front of the neck: the chin and a beard's tip alike, the throat not.
        chin_front = smooth((nose[1] + 0.065 - y) / 0.02)
        chin_w = smooth(1.0 - np.abs(x) / 0.06) * smooth((mouth - 0.004 - z) / 0.012) * chin_front * head
        out["Chin_Strong"] = np.stack([zero, -0.012 * chin_w, -0.008 * chin_w], 1)
        nb = blob(p, (0, nose[1] + 0.012, nose[2] + 0.004), (0.022, 0.03, 0.03))
        base = np.array([0, nose[1] + 0.03, nose[2] + 0.006])
        out["Nose_Big"] = (p - base) * 0.75 * nb[:, None]
        brow = blob(p, (0, nose[1] + 0.025, eye + 0.02), (0.065, 0.045, 0.016))
        out["Brow_Heavy"] = np.stack([zero, -0.012 * brow, -0.003 * brow], 1)
        cheek = blob(np.stack([np.abs(x), zero, z], 1), (hw * 0.62, 0, (eye + mouth) / 2 - 0.004), (0.035, 1.0, 0.03)) * front
        side = np.sign(x)
        out["Cheeks_Full"] = np.stack([side * 0.014 * cheek, -0.006 * cheek, zero], 1)
        hollow = blob(np.stack([np.abs(x), zero, z], 1), (hw * 0.7, 0, mouth + 0.006), (0.03, 1.0, 0.025)) * front
        out["Cheeks_Hollow"] = np.stack([-side * 0.012 * hollow, 0.004 * hollow, zero], 1)
        out["Head_Wide"] = np.stack([x * 0.08 * head, zero, zero], 1)
        out["Head_Narrow"] = -out["Head_Wide"]
        below = np.clip(eye - z, 0, None)
        out["Face_Long"] = np.stack([zero, zero, -below * 0.12 * head * front], 1)
        return out

    def segment_distance(qx, qz, a, b):
        """Distance in the x-z plane from points (qx, qz) to the segment a-b (x, z)."""
        ax, az = a
        dx, dz = b[0] - ax, b[1] - az
        s = np.clip(((qx - ax) * dx + (qz - az) * dz) / (dx * dx + dz * dz), 0.0, 1.0)
        return np.hypot(qx - ax - s * dx, qz - az - s * dz)

    def age_lines(p, L, eye_x):
        """How much darker (0-1) the skin is at points p (N, 3; world, the rest pose) of an old face: crow's feet from
        the eyes' outer corners, shadows round sunken eyes, lines across the forehead, folds from the nose to the mouth's
        corners and on down to the chin, hollows under the cheekbones. Mirrored left and right."""
        x, y, z = np.abs(p[:, 0]), p[:, 1], p[:, 2]
        nose, chin, eye, mouth = L["nose"], L["chin_z"], L["eye_z"], L["mouth_z"]
        front = smooth((nose[1] + 0.09 - y) / 0.03)

        def line(d, width):
            return smooth(1.0 - d / width)
        dark = np.zeros(len(p))
        # Crow's feet: short lines fanning out from the outer corner.
        corner = (eye_x + 0.012, eye)
        r = np.hypot(x - corner[0], z - corner[1])
        phi = np.arctan2(z - corner[1], x - corner[0])
        fan = (np.abs(phi) < 0.9) & (r > 0.003) & (r < 0.024)
        dark += 0.32 * fan * smooth((np.cos(phi * 11.0) - 0.55) / 0.45) * smooth((0.024 - r) / 0.01)
        # Sunken eyes: a soft shadow round each, deeper below, and a bag's line under it.
        dark += 0.16 * smooth(1.0 - np.hypot((x - eye_x) / 0.026, (z - eye + 0.004) / 0.02))
        dark += 0.22 * line(np.abs(z - (eye - 0.016 - 0.12 * (x - eye_x) ** 2 * 40)), 0.0022) \
            * smooth(1.0 - np.abs(x - eye_x) / 0.016)
        # The forehead: three lines across, bowing up toward the temples.
        bow = z - 0.9 * x * x
        across = smooth((bow - eye - 0.028) / 0.006) * smooth((eye + 0.075 - bow) / 0.008) * smooth((0.055 - x) / 0.015)
        dark += 0.2 * across * smooth((np.cos(2 * math.pi * (bow - eye) / 0.012) - 0.7) / 0.3)
        # Between the brows: two short upright furrows.
        dark += 0.22 * line(np.abs(x - 0.006), 0.0018) * smooth((z - eye - 0.004) / 0.004) \
            * smooth((eye + 0.028 - z) / 0.006)
        # From the nose's wings to the mouth's corners, and on down to the chin (marionette lines).
        wing, lip, low = (0.019, nose[2] - 0.004), (0.03, mouth - 0.002), (0.028, chin + 0.014)
        dark += 0.38 * line(segment_distance(x, z, wing, lip), 0.0028)
        dark += 0.26 * line(segment_distance(x, z, lip, low), 0.0024)
        # Lines over the upper lip.
        dark += 0.14 * (smooth((z - mouth - 0.004) / 0.003) * smooth((mouth + 0.014 - z) / 0.003)
                        * smooth((0.02 - x) / 0.006) * smooth((np.cos(x * 2 * math.pi / 0.006) - 0.6) / 0.4))
        # Hollows under the cheekbones.
        dark += 0.12 * smooth(1.0 - np.hypot((x - eye_x - 0.006) / 0.022, (z - mouth - 0.016) / 0.016))
        within = smooth((z - chin + 0.01) / 0.01) * smooth((eye + 0.09 - z) / 0.01)
        return np.clip(dark * front * within, 0.0, 0.6)

    def age_face(face, eyes, strength):
        """Lines of age painted into the skin's colour image where the face's surface maps onto it (age_lines, each
        texel from the point of the face it shows), darker and a little redder; `strength` scales them."""
        image = next(n.image for n in face.active_material.node_tree.nodes if n.type == 'TEX_IMAGE'
                     and n.image is not None and "BaseColor" in n.image.name)
        width, height = image.size
        world = face.matrix_world
        mesh = face.data
        mesh.calc_loop_triangles()
        uv = mesh.uv_layers.active.data
        E = np.array([world @ v.co for v in eyes.data.vertices])
        marks = landmarks(np.array([world @ v.co for v in mesh.vertices]), float(E[:, 2].mean()))
        eye_x = float(np.abs(E[:, 0]).mean())
        rgba = pixels(image).reshape(height, width, 4)
        dark = np.zeros((height, width))
        for tri in mesh.loop_triangles:
            corners = np.array([world @ mesh.vertices[i].co for i in tri.vertices])
            if corners[:, 2].max() < marks["chin_z"] - 0.02 or corners[:, 1].min() > marks["nose"][1] + 0.1:
                continue
            q = np.array([uv[i].uv for i in tri.loops]) * (width, height)
            lo, hi = np.floor(q.min(0)).astype(int), np.ceil(q.max(0)).astype(int)
            xs, ys = np.meshgrid(np.arange(max(lo[0], 0), min(hi[0] + 1, width)),
                                 np.arange(max(lo[1], 0), min(hi[1] + 1, height)))
            if xs.size == 0:
                continue
            cx, cy = xs.ravel() + 0.5, ys.ravel() + 0.5
            (x0, y0), (x1, y1), (x2, y2) = q
            area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
            if abs(area) < 1e-9:
                continue
            b1 = ((cx - x0) * (y2 - y0) - (x2 - x0) * (cy - y0)) / area
            b2 = ((x1 - x0) * (cy - y0) - (cx - x0) * (y1 - y0)) / area
            inside = (b1 >= -0.02) & (b2 >= -0.02) & (b1 + b2 <= 1.02)
            if not inside.any():
                continue
            bary = np.stack([1 - b1 - b2, b1, b2], 1)[inside]
            d = age_lines(bary @ corners, marks, eye_x)
            px, py = xs.ravel()[inside], ys.ravel()[inside]
            dark[py, px] = np.maximum(dark[py, px], d)
        dark = (dark + np.roll(dark, 1, 0) + np.roll(dark, 1, 1) + np.roll(dark, -1, 0) + np.roll(dark, -1, 1)) / 5
        dark = np.clip(dark * strength, 0, 0.8)[:, :, None]
        rgba[:, :, :3] *= 1.0 - dark * np.array([0.82, 1.0, 1.0])
        image.pixels[:] = rgba.ravel()

    def add_face_shapes(meshes):
        """Shape keys FACE_SHAPES on every mesh the fields move (the head's parts), from the Face's landmarks."""
        def world_points(o):
            return np.array([o.matrix_world @ v.co for v in o.data.vertices], dtype=np.float64)
        face = next(o for o in meshes if o.name == "Face")
        eyes = next(o for o in meshes if o.name == "Eyes")
        marks = landmarks(world_points(face), world_points(eyes)[:, 2].mean())
        for o in meshes:
            if o.name in HATS:  # rigid: a wider head wears a wider hat, nothing else bends it
                x = world_points(o)[:, 0]
                zero = np.zeros_like(x)
                wide = np.stack([x * 0.08, zero, zero], 1)
                offsets = {"Head_Wide": wide, "Head_Narrow": -wide}
            else:
                offsets = face_offsets(world_points(o), marks)
            moved = {name: d for name, d in offsets.items() if np.abs(d).max() > 1e-4}
            if not moved:
                continue
            if not o.data.shape_keys:
                o.shape_key_add(name="Basis")
            inverse = o.matrix_world.to_3x3().inverted()
            for name in FACE_SHAPES:
                if name not in moved:
                    continue
                key = o.shape_key_add(name=name)
                d = moved[name]
                for i, v in enumerate(o.data.vertices):
                    key.data[i].co = v.co + inverse @ Vector(d[i])

    def add_body_shapes(meshes, rig):
        """Shape keys BODY_SHAPES on every skinned part: each point pushed away from the bones it is weighted to, by
        the bones' amounts in BODY_STOUT (front-heavy on the trunk: the belly, the bust), so the body and every layer
        of clothing over it move the same and stay in their order."""
        world = rig.matrix_world
        bones = {b.name: (np.array(world @ b.head_local), np.array(world @ b.tail_local)) for b in rig.data.bones
                 if b.name.replace("_r", "_l") in BODY_STOUT}
        for o in meshes:
            names = {g.index: g.name for g in o.vertex_groups}
            if not any(n in bones for n in names.values()):
                continue
            p = np.array([o.matrix_world @ v.co for v in o.data.vertices], dtype=np.float64)
            d = np.zeros_like(p)
            for i, v in enumerate(o.data.vertices):
                for g in v.groups:
                    bone = names.get(g.group)
                    if bone not in bones or g.weight <= 0.0:
                        continue
                    head, tail = bones[bone]
                    axis = tail - head
                    t = float(np.clip(np.dot(p[i] - head, axis) / np.dot(axis, axis), 0.0, 1.0))
                    out = p[i] - (head + t * axis)
                    r = float(np.linalg.norm(out))
                    if r < 1e-4:
                        continue
                    out /= r
                    amount, front, back, fade = BODY_STOUT[bone.replace("_r", "_l")]
                    amount *= 1.0 - fade * t
                    # The front is -y: the belly and bust swell more, the back less.
                    amount *= 1.0 + front * max(0.0, -out[1]) - back * max(0.0, out[1])
                    d[i] += g.weight * amount * out
            if np.abs(d).max() < 1e-4:
                continue
            if not o.data.shape_keys:
                o.shape_key_add(name="Basis")
            inverse = o.matrix_world.to_3x3().inverted()
            key = o.shape_key_add(name="Body_Stout")
            for i, v in enumerate(o.data.vertices):
                key.data[i].co = v.co + inverse @ Vector(d[i])

    # -------------------------------------------------------------- clips

    def load_library():
        for name in ("UAL1_Standard.glb", "UAL2_Standard.glb"):
            remove(imported(find(name)))
        wanted = set(CLIPS.values())
        for action in list(bpy.data.actions):
            if action.name not in wanted:
                bpy.data.actions.remove(action)
        for game, source in CLIPS.items():
            action = bpy.data.actions.get(source)
            if action is None:
                raise SystemExit(f"the library has no clip {source}")
            action.name = game
            action.use_fake_user = True

    def sample(rig, action, frame):
        use_action(rig, action)
        bpy.context.scene.frame_set(frame)
        return {b.name: (b.location.copy(), b.rotation_quaternion.copy()) for b in rig.pose.bones}

    def bake(rig, name, keys):
        """A new clip from {frame: {bone: (location, rotation)}}."""
        action = bpy.data.actions.new(name)
        action.use_fake_user = True
        use_action(rig, action)
        for frame, pose in keys.items():
            for bone in rig.pose.bones:
                location, rotation = pose[bone.name]
                bone.location = location
                bone.rotation_quaternion = rotation
                bone.keyframe_insert("location", frame=frame)
                bone.keyframe_insert("rotation_quaternion", frame=frame)
        return action

    def looped(rig, action):
        """A looping clip's poses, one a frame, without the last (the first again)."""
        start, end = frames(action)
        return [sample(rig, action, frame) for frame in range(start, end)]

    def between(poses, phase):
        """The pose at a phase (0-1, wrapping) of looped poses."""
        at = (phase % 1.0) * len(poses)
        a, b, t = poses[int(at) % len(poses)], poses[(int(at) + 1) % len(poses)], at - int(at)
        return {bone: (a[bone][0].lerp(b[bone][0], t), a[bone][1].slerp(b[bone][1], t)) for bone in a}

    def calmed(poses, factors):
        """Each bone's swing about its mean pose over the cycle scaled by the first factor whose name starts its name."""
        result = [dict(pose) for pose in poses]
        for bone in poses[0]:
            factor = next((f for prefix, f in factors if bone.startswith(prefix)), 1.0)
            if factor == 1.0:
                continue
            first, total, location = poses[0][bone][1], Quaternion((0, 0, 0, 0)), Vector((0, 0, 0))
            for pose in poses:
                rotation = pose[bone][1]
                total += rotation if rotation.dot(first) >= 0 else -rotation
                location += pose[bone][0]
            location, total = location / len(poses), total.normalized()
            for pose in result:
                pose[bone] = (location + (pose[bone][0] - location) * factor, total.slerp(pose[bone][1], factor))
        return result

    def joint(rig, bone):
        """A bone's rest frame in its parent's (or in the world, for one without)."""
        bone = rig.data.bones[bone]
        return bone.parent.matrix_local.inverted() @ bone.matrix_local if bone.parent else rig.matrix_world @ bone.matrix_local

    def placed(rig, pose, names):
        """World matrices of the named bones in a pose."""
        done = {}

        def world(name):
            if name not in done:
                parent = rig.data.bones[name].parent
                location, rotation = pose[name]
                local = joint(rig, name) @ Matrix.LocRotScale(location, rotation, None)
                done[name] = world(parent.name) @ local if parent else local
            return done[name]

        return {name: world(name) for name in names}

    def contacts(rig, poses):
        """For the left foot and the right: (the phase it comes down at, the part of the cycle it is down, the speed it
        moves back at meanwhile in cycles' metres, its ball's places through the cycle). Down: the ball of the foot within
        3 cm of its lowest, and moving back, the longest such stretch. The figure faces -Y."""
        count, result = len(poses), []
        for side in "lr":
            ball = [placed(rig, pose, [f"ball_{side}"])[f"ball_{side}"].translation for pose in poses]
            lowest = min(p.z for p in ball)
            back = [(ball[(i + 1) % count].y - ball[i - 1].y) * count / 2 for i in range(count)]
            down = [ball[i].z < lowest + 0.03 and back[i] > 0.2 for i in range(count)]
            best, length = 0, 0
            for i in range(count):
                n = 0
                while n < count and down[(i + n) % count]:
                    n += 1
                if n > length:
                    best, length = i, n
            speeds = sorted(back[(best + n) % count] for n in range(length))
            result.append((best / count, length / count, speeds[length // 2] if speeds else 0.0, ball))
        return result

    def from_strike(rig, name):
        """A looping clip begun again where its left foot comes down, so that every gait is in step with the others."""
        action = bpy.data.actions[name]
        poses = looped(rig, action)
        first = round(contacts(rig, poses)[0][0] * len(poses))
        bpy.data.actions.remove(action)
        bake(rig, name, {i: poses[(first + i) % len(poses)] for i in range(len(poses) + 1)})

    def run_gait(rig, poses, name, spec, floor):
        """A run for one speed from a looping clip's poses (RUNS): the trunk and the arms are the source's; on the ground
        the ball of each foot goes back at that speed exactly, on the floor (the ball's height standing), for as long as a
        person's; in the air it goes on from there and comes down again as fast; the foot's angle and height and the
        knee's side are the source's at the same moment of its step; the legs follow by two-bone IK."""
        feet = contacts(rig, poses)
        calm = calmed(poses, spec["swing"])
        count, down = spec["frames"], spec["contact"]
        seconds = count / FPS
        travel = spec["speed"] * down * seconds
        middle = feet[0][0] + feet[0][1] / 2  # the source's middle of the left foot's contact is the run's
        hips = [placed(rig, pose, ["pelvis"])["pelvis"].translation for pose in calm]
        level, ahead = sum(p.z for p in hips) / len(hips), sum(p.y for p in hips) / len(hips)

        def source_phase(step, foot):
            """The source's moment of a foot's step (0: it comes down): its contact stretched, its swing the rest, the pace
            changing smoothly between them."""
            start, part = feet[foot][0], feet[foot][1]
            knots = ((0.0, 0.0), (down, part), (1.0, 1.0))
            slow, fast = part / down, (1 - part) / (1 - down)
            slope = 2 * slow * fast / (slow + fast)
            (x0, y0), (x1, y1) = knots[:2] if step < down else knots[1:]
            t, width = (step - x0) / (x1 - x0), x1 - x0
            return start + (y0 * (2 * t ** 3 - 3 * t ** 2 + 1) + slope * width * (t ** 3 - 2 * t ** 2 + t)
                            + y1 * (3 * t ** 2 - 2 * t ** 3) + slope * width * (t ** 3 - t ** 2))

        def ball_at(step, foot, phase):
            """Where the ball of a foot is (world)."""
            places = feet[foot][3]

            def place(at):
                at = (at % 1.0) * len(places)
                return places[int(at) % len(places)].lerp(places[(int(at) + 1) % len(places)], at - int(at))

            front, rear = -travel * spec["front"], travel * (1 - spec["front"])
            if step < down:
                y, z = front + (rear - front) * step / down, floor
            else:
                t = (step - down) / (1 - down)
                pace = spec["speed"] * (1 - down) * seconds * 0.6
                y = (rear * (2 * t ** 3 - 3 * t ** 2 + 1) + pace * (t ** 3 - 2 * t ** 2 + t)
                     + front * (3 * t ** 2 - 2 * t ** 3) + pace * (t ** 3 - t ** 2))
                off, on = place(feet[foot][0] + feet[foot][1]).z, place(feet[foot][0]).z
                z = floor + spec["lift"] * max(0.0, place(phase).z - (off + (on - off) * t))
            return Vector((place(phase).x, ahead + y, z))

        def solve(lower):
            keys, reach = {}, 0.0
            for frame in range(count):
                u = frame / count
                pose = dict(between(calm, middle + u - down / 2))
                # The hips: less bob, and down as far as the legs need.
                pelvis = placed(rig, pose, ["pelvis"])["pelvis"]
                pelvis.translation.z = level + (pelvis.translation.z - level) * spec["bob"] - lower
                parent = rig.data.bones["pelvis"].parent
                above = placed(rig, pose, [parent.name])[parent.name] @ joint(rig, "pelvis") if parent else joint(rig, "pelvis")
                pose["pelvis"] = ((above.inverted() @ pelvis).to_translation(), pose["pelvis"][1])
                for foot, side in enumerate("lr"):
                    thigh, calf, ankle, toes = (f"{part}_{side}" for part in ("thigh", "calf", "foot", "ball"))
                    step = (u + 0.5 * foot) % 1.0
                    phase = source_phase(step, foot)
                    then = between(poses, phase)
                    was = placed(rig, then, [thigh, calf, ankle, toes])
                    ball = ball_at(step, foot, phase)
                    target = was[ankle].translation + ball - was[toes].translation
                    hip = (pelvis @ joint(rig, thigh) @ Matrix.Translation(pose[thigh][0])).translation
                    upper = (was[calf].translation - was[thigh].translation).length
                    shin = (was[ankle].translation - was[calf].translation).length
                    along = target - hip
                    if step < down:
                        reach = max(reach, along.length / (upper + shin))
                    distance = min(along.length, (upper + shin) * 0.998)
                    along.normalize()
                    # The knee bends the way the source's does.
                    bend = was[calf].translation - was[thigh].translation
                    line = (was[ankle].translation - was[thigh].translation).normalized()
                    bend = line.rotation_difference(along) @ (bend - line * bend.dot(line))
                    bend = (bend - along * bend.dot(along)).normalized()
                    near = (upper ** 2 - shin ** 2 + distance ** 2) / (2 * distance)
                    knee = hip + along * near + bend * math.sqrt(max(0.0, upper ** 2 - near ** 2))
                    end = hip + along * distance
                    turned = {}
                    for bone, a, b, tip in ((thigh, hip, knee, calf), (calf, knee, end, ankle)):
                        turn = (was[tip].translation - was[bone].translation).rotation_difference(b - a)
                        turned[bone] = turn @ was[bone].to_quaternion()
                    turned[ankle] = was[ankle].to_quaternion()
                    above = pelvis.to_quaternion()
                    for bone in (thigh, calf, ankle):
                        rest = above @ joint(rig, bone).to_quaternion()
                        pose[bone] = (then[bone][0], rest.inverted() @ turned[bone])
                        above = turned[bone]
                    pose[toes] = then[toes]
                keys[frame] = pose
            return keys, reach

        lower, keys = 0.0, None
        for _ in range(40):  # the hips down, half a centimetre at a time, until a foot on the ground is in reach
            keys, reach = solve(lower)
            if reach <= LEG_REACH:
                break
            lower += 0.005
        print(f"{name}: hips {lower * 100:.1f} cm lower, a leg on the ground stretched to {reach:.3f}")
        keys[count] = keys[0]
        old = bpy.data.actions.get(name)
        if old:
            bpy.data.actions.remove(old)
        bake(rig, name, keys)

    def author_clips(rig):
        idle = bpy.data.actions["Idle"]
        start, end = frames(idle)
        length = end - start
        total = length * LOOK_AROUND_CYCLES
        # The bones' axes for "turn about the world's up" (in their rest frames).
        up = {name: (rig.data.bones[name].matrix_local.to_3x3().inverted() @ Vector((0, 0, 1))).normalized()
              for name in ("spine_03", "neck_01", "Head")}
        share = {"spine_03": 0.35, "neck_01": 0.25, "Head": 0.4}
        keys = {}
        for frame in range(total + 1):
            pose = sample(rig, idle, start + frame % length if frame < total else start)
            # Look left, back, right, back: a slow sweep with holds at the ends.
            phase = frame / total * 2 * math.pi
            yaw = LOOK_YAW * math.sin(phase) * min(1.0, abs(math.sin(phase)) * 1.6)
            for bone, factor in share.items():
                location, rotation = pose[bone]
                pose[bone] = (location, Quaternion(up[bone], yaw * factor) @ rotation)
            keys[frame] = pose
        bake(rig, "Look_Around", keys)
        for name in STEPPING:
            from_strike(rig, name)
        floor = sum(placed(rig, sample(rig, idle, start), [f"ball_{s}"])[f"ball_{s}"].translation.z for s in "lr") / 2
        sources = {spec["source"]: looped(rig, bpy.data.actions[spec["source"]]) for spec in RUNS.values()}
        for name, spec in RUNS.items():
            run_gait(rig, sources[spec["source"]], name, spec, floor)
        death = bpy.data.actions["Death"]
        last = sample(rig, death, frames(death)[1])
        bake(rig, "Death_Pose", {0: last, 1: last})
        use_action(rig, None)

    def measure(rig, action):
        """Seconds; for a gait also the speed of a foot on the ground (m/s at rate 1, the ball of the foot while it is
        down) and the part of the cycle a foot is down."""
        start, end = frames(action)
        seconds = (end - start) / FPS
        if action.name not in MOVING:
            return {"duration": round(seconds, 3), "ground_speed": 0.0}
        feet = contacts(rig, looped(rig, action))
        for foot, begins in ((0, 0.0), (1, 0.5)):
            late = (feet[foot][0] - begins + 0.5) % 1.0 - 0.5
            if abs(late) > 0.09:
                raise RuntimeError(f"{action.name}: foot {foot} comes down {late:+.2f} of the cycle out of step")
        return {"duration": round(seconds, 3), "ground_speed": round((feet[0][2] + feet[1][2]) / 2 / seconds, 2),
                "contact": round(RUNS[action.name]["contact"] if action.name in RUNS else min(feet[0][1], feet[1][1]), 2)}

    # -------------------------------------------------------------- one file

    # -------------------------------------------------------------- the cloak

    # A cloak over the back and sides, open at the front, from the neck to below the knees. It is shaped around the
    # figure in its idle (where the arms hang; the parts of its spec's "around"), hangs straight below its widest and
    # flares a little toward the hem, is skinned to the spine, clavicles, pelvis and thighs (below the hips it follows
    # the thighs most of the way, each side its own, so the legs swing it rather than through it), and is then moved
    # back to the rest pose by inverting that skinning. No cloth simulation: it moves with the body and does not flutter.


    def cloak_weights(p, follow=0.5, split=0.14):
        """Bone weights of a point on the cloak, from where it hangs in the idle (the figure facing -Y): below the hips
        `follow` of it moves with the thighs, each side with its own (`split`: how far from the middle a side is all
        its thigh's)."""
        x, z = p.x, p.z
        levels = [(1.42, "spine_03"), (1.30, "spine_03"), (1.18, "spine_02"), (1.07, "spine_01"), (0.97, "pelvis")]
        w = {}
        if z >= levels[0][0]:
            w["spine_03"] = 1.0
        elif z <= levels[-1][0]:
            w["pelvis"] = 1.0
        else:
            for (z0, b0), (z1, b1) in zip(levels, levels[1:]):
                if z1 <= z <= z0:
                    t = (z0 - z) / (z0 - z1)
                    w[b0] = w.get(b0, 0.0) + 1 - t
                    w[b1] = w.get(b1, 0.0) + t
                    break
        # The shoulders carry the top over the clavicles.
        side = float(smooth((abs(x) - 0.07) / 0.12) * smooth((z - 1.32) / 0.12)) * 0.6
        if side > 0:
            w = {b: v * (1 - side) for b, v in w.items()}
            w["clavicle_l" if x > 0 else "clavicle_r"] = side
        # Below the hips the hem follows the thighs halfway (the back's centre their average).
        legs = float(smooth((0.95 - z) / 0.45)) * follow
        if legs > 0:
            w = {b: v * (1 - legs) for b, v in w.items()}
            left = 0.5 + 0.5 * max(-1.0, min(1.0, x / split))
            w["thigh_l"] = legs * left
            w["thigh_r"] = legs * (1 - left)
        total = sum(w.values())
        return {b: v / total for b, v in w.items()}

    def posed_points(rig, names):
        """World positions (N, 3) of the named meshes' vertices in the idle's first frame (the idle left playing)."""
        scene = bpy.context.scene
        idle = bpy.data.actions["Idle"]
        use_action(rig, idle)
        scene.frame_set(frames(idle)[0])
        depsgraph = bpy.context.evaluated_depsgraph_get()
        points = []
        for name in names:
            o = bpy.data.objects.get(name)
            if o is None:
                continue
            evaluated = o.evaluated_get(depsgraph)
            mesh = evaluated.to_mesh()
            points += [tuple(evaluated.matrix_world @ v.co) for v in mesh.vertices]
            evaluated.to_mesh_clear()
        return np.array(points)

    def posed_weights(rig, names, bones):
        """The named meshes' vertices where they lie in the idle's first frame (N, 3) and each one's weights on `bones`
        ({bone: weight}, summing to 1; vertices on none of them left out). Leaves the idle playing."""
        scene = bpy.context.scene
        idle = bpy.data.actions["Idle"]
        use_action(rig, idle)
        scene.frame_set(frames(idle)[0])
        depsgraph = bpy.context.evaluated_depsgraph_get()
        points, weights = [], []
        for name in names:
            o = bpy.data.objects.get(name)
            if o is None:
                continue
            groups = {g.index: g.name for g in o.vertex_groups}
            evaluated = o.evaluated_get(depsgraph)
            mesh = evaluated.to_mesh()
            for v, source in zip(mesh.vertices, o.data.vertices):
                w = {groups[g.group]: g.weight for g in source.groups if g.weight > 0 and groups[g.group] in bones}
                total = sum(w.values())
                if total > 0:
                    points.append(tuple(evaluated.matrix_world @ v.co))
                    weights.append({bone: x / total for bone, x in w.items()})
            evaluated.to_mesh_clear()
        return np.array(points), weights

    def hang(P, cy, zs, thetas, sign, window=9.0):
        """Radii (rings, columns) of a garment hanging around points P: at each height and angle the farthest point
        (angles from +Y when sign is 1, from -Y when -1, about the vertical axis through (0, cy)), never tucking in below
        its widest, then smoothed."""
        ang = np.degrees(np.arctan2(P[:, 0], sign * (P[:, 1] - cy)))
        rad = np.hypot(P[:, 0], P[:, 1] - cy)
        rings, columns = thetas.shape
        radii = np.zeros((rings, columns))
        for i, z in enumerate(zs):
            band = np.abs(P[:, 2] - z) < 0.035
            for j, th in enumerate(thetas[i]):
                near = band & (np.abs((ang - th + 180) % 360 - 180) < window)
                radii[i, j] = rad[near].max() if near.any() else 0.0
        for i in range(1, rings):  # hanging: it does not tuck in below its widest
            radii[i] = np.maximum(radii[i], radii[i - 1])
        return radii

    def shell(name, zs, thetas, radii, cy, sign, thickness, closed, uv_of):
        """A thin shell, so both sides show (the engine culls back faces): zs the rings' heights (rings,) or every
        vertex's (rings, columns); the outer sheet, the inner one `thickness`
        closer to the vertical axis, and the edges between them (the sides unless `closed` all the way round, the top
        and the bottom), built in a fixed order so the file is the same on every run. uv_of(column, ring) -> (u, v);
        a closed sheet's last cells reach column `columns` (the first again, its u at the far end)."""
        import bmesh
        rings, columns = radii.shape
        bm = bmesh.new()
        uv = bm.loops.layers.uv.new("UVMap")

        heights = np.broadcast_to(np.asarray(zs)[:, None] if np.ndim(zs) == 1 else zs, (rings, columns))

        def sheet(inset):
            return [[bm.verts.new(((radii[i, j] - inset) * math.sin(math.radians(thetas[i, j])),
                                   cy + sign * (radii[i, j] - inset) * math.cos(math.radians(thetas[i, j])),
                                   heights[i, j]))
                     for j in range(columns)] for i in range(rings)]

        outer, inner = sheet(0.0), sheet(thickness)

        def quad(corners, cells, smooth_shaded=False):
            face = bm.faces.new(corners)
            face.smooth = smooth_shaded  # the sheets smooth, the edges sharp
            for loop, (a, b) in zip(face.loops, cells):
                loop[uv].uv = uv_of(a, b)

        span = columns if closed else columns - 1
        for i in range(rings - 1):
            for j in range(span):
                cells = ((j, i), (j, i + 1), (j + 1, i + 1), (j + 1, i))
                quad([outer[b][a % columns] for a, b in cells], cells, True)
                quad([inner[b][a % columns] for a, b in reversed(cells)], tuple(reversed(cells)), True)
        if not closed:
            for i in range(rings - 1):  # the sides
                quad((outer[i][0], inner[i][0], inner[i + 1][0], outer[i + 1][0]), ((0, i), (0, i), (0, i + 1), (0, i + 1)))
                last = columns - 1
                quad((outer[i + 1][last], inner[i + 1][last], inner[i][last], outer[i][last]),
                     ((last, i + 1), (last, i + 1), (last, i), (last, i)))
        for j in range(span):  # the top and the bottom
            k = (j + 1) % columns
            quad((outer[0][k], inner[0][k], inner[0][j], outer[0][j]), ((j + 1, 0), (j + 1, 0), (j, 0), (j, 0)))
            low = rings - 1
            quad((outer[low][j], inner[low][j], inner[low][k], outer[low][k]),
                 ((j, low), (j, low), (j + 1, low), (j + 1, low)))
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)  # a closed shell: every face outward
        bmesh.ops.triangulate(bm, faces=bm.faces[:], quad_method='FIXED')
        mesh = bpy.data.meshes.new(name)
        bm.to_mesh(mesh)
        bm.free()
        garment = bpy.data.objects.new(name, mesh)
        bpy.context.scene.collection.objects.link(garment)
        return garment

    def skin_to_rest(garment, rig, weights_of):
        """Skinned where it hangs in the pose the rig holds (the idle), then moved back to the rest pose by inverting
        that skinning: rest = (sum of w * deform)^-1 @ posed. Leaves the rig without an action."""
        mesh = garment.data
        world = rig.matrix_world
        deform = {b.name: world @ rig.pose.bones[b.name].matrix @ b.matrix_local.inverted() @ world.inverted()
                  for b in rig.data.bones}
        groups = {}
        for v in mesh.vertices:
            weights = weights_of(v.co)
            blend = Matrix(((0.0,) * 4,) * 4)
            for bone, weight in weights.items():
                blend = blend + deform[bone] * weight
                if bone not in groups:
                    groups[bone] = garment.vertex_groups.new(name=bone)
                groups[bone].add([v.index], weight, 'REPLACE')
            v.co = blend.inverted() @ v.co
        use_action(rig, None)
        garment.parent = rig
        garment.matrix_parent_inverse = rig.matrix_world.inverted()
        garment.modifiers.new("Armature", 'ARMATURE').object = rig

    def wool(garment, material_name, image_name, rgb, tmp):
        """Its material: the colour image `rgb` (rows from the bottom, sRGB 0-1) as cloth (material())."""
        garment.data.materials.append(material(material_name, image_name, rgb, tmp))

    def add_cloak(rig, spec, tmp, rings=44, columns=48, margin=0.025, flare=0.05, thickness=0.012):
        P = posed_points(rig, spec.get("around", CLOAK_AROUND))
        cy = float(np.median(P[(P[:, 2] > 1.0) & (P[:, 2] < 1.45), 1]))
        top = (rig.matrix_world @ rig.pose.bones["neck_01"].head).z
        hem = spec["hem"]
        zs = np.linspace(top, hem, rings)
        # Angles from the back (+Y) about the body's vertical axis: 125 degrees each way at the collar, 100 at the hem.
        u = np.linspace(-1, 1, columns)
        thetas = np.array([u * (125.0 - 25.0 * smooth((top - z) / (top - hem) * 2.5)) for z in zs])
        raw = hang(P, cy, zs, thetas, 1)
        radii = raw.copy()
        for _ in range(8):  # smoothed, but never inside the figure (smoothing alone would cut into the shoulders)
            radii[:, 1:-1] = (radii[:, :-2] + 2 * radii[:, 1:-1] + radii[:, 2:]) / 4
            radii[1:-1] = (radii[:-2] + 2 * radii[1:-1] + radii[2:]) / 4
            radii = np.maximum(radii, raw)
        radii += margin + flare * np.maximum((top - zs)[:, None] - 0.15, 0)
        cloak = shell("Cloak", zs, thetas, radii, cy, 1, thickness, False,
                      lambda a, b: (a / (columns - 1) * 2.0, 1.0 - b / (rings - 1) * 2.0))
        skin_to_rest(cloak, rig, lambda q: cloak_weights(q, CLOAK_FOLLOW, CLOAK_SPLIT))
        size = 256
        wool(cloak, "M_Cloak", "T_Cloak_BaseColor", np.broadcast_to(np.array(spec["colour"]), (size, size, 3)), tmp)
        return cloak

    # -------------------------------------------------------------- the maid's dress

    # The maid as the owner's photo has her (2026-12-04): a green linen dress to mid-calf, fitted, with short sleeves
    # and a V neck edged with a cream embroidered band, over a cream linen underdress with long sleeves to the wrists
    # and a skirt to the ankles; a braided rust cord at the waist, tied in front, its ends hanging to the knees.
    # The fitted parts are the female body's own surface (its torso, arms, chest) pushed out along the normals, so they
    # keep its skinning and move exactly as the body does; the skirts are shells round the legs (skirt) and the belt is
    # a tube. No cloth simulation.
    DRESS_LEGS = ("Peasant_Legs", "Peasant_Feet")

    def skirt_weights(p, cy):
        """Bone weights of a point on a skirt, from where it hangs in the idle (the figure facing -Y, its middle at
        y = cy): the pelvis, and below the hips the thighs more and more (each side its own, the front and back centres
        both), at the hem 85% in front, where the knees push it when she crouches, runs or jumps, and 30% behind."""
        front = 0.5 + 0.5 * max(-1.0, min(1.0, (cy - p.y) / 0.12))
        legs = float(smooth((0.95 - p.z) / 0.4)) * (0.3 + 0.68 * front)
        left = 0.5 + 0.5 * max(-1.0, min(1.0, p.x / 0.07))
        w = {"pelvis": 1.0 - legs}
        if legs > 0:
            w["thigh_l"] = legs * left
            w["thigh_r"] = legs * (1 - left)
        return {b: v for b, v in w.items() if v > 0}

    def material(name, image_name, rgb, tmp, roughness=0.95, grain=0.1, metallic=0.0):
        """A rough, not metallic material showing the colour image `rgb` (rows from the bottom, sRGB 0-1) with a faint
        weave and noise over it, so the folds read."""
        height, width = rgb.shape[:2]
        noise = np.random.default_rng(7).normal(0, 1, (height, width))
        for _ in range(2):
            noise = (noise + np.roll(noise, 1, 0) + np.roll(noise, 1, 1)) / 3
        across, down = np.sin(np.arange(width) * math.pi / 2), np.sin(np.arange(height) * math.pi / 2)
        shade = 1.0 + grain * noise / noise.std() + 0.25 * grain * across[None, :] * down[:, None]
        rgb = np.clip(rgb * shade[:, :, None], 0, 1)
        image = bpy.data.images.new(image_name, width, height)
        image.pixels[:] = np.concatenate([rgb, np.ones((height, width, 1))], axis=2).astype(np.float32).ravel()
        image.filepath_raw = str(Path(tmp) / (image_name + ".jpg"))
        image.file_format = 'JPEG'
        image.save(quality=88)
        result = bpy.data.materials.new(name)
        result.use_nodes = True
        bsdf = result.node_tree.nodes["Principled BSDF"]
        texture = result.node_tree.nodes.new("ShaderNodeTexImage")
        texture.image = image
        result.node_tree.links.new(texture.outputs["Color"], bsdf.inputs["Base Color"])
        bsdf.inputs["Roughness"].default_value = roughness
        bsdf.inputs["Metallic"].default_value = metallic
        return result

    def plain(colour, size=256):
        return np.broadcast_to(np.asarray(colour, dtype=np.float64), (size, size, 3)).copy()

    def copy_part(obj, name, keep, planes=()):
        """A copy of `obj` named `name`, first cut along `planes` ((point, normal) in world space, so its edges run
        straight there), keeping only the faces keep(face, centre) is true for (a bmesh face, its centre in world space);
        `obj` stays whole."""
        import bmesh
        part = obj.copy()
        part.data = obj.data.copy()
        part.name = name
        part.data.name = name
        for collection in obj.users_collection:
            collection.objects.link(part)
        world = part.matrix_world
        back, normals = world.inverted(), world.to_3x3().inverted().transposed()
        bm = bmesh.new()
        bm.from_mesh(part.data)
        for point, normal in planes:
            bmesh.ops.bisect_plane(bm, geom=bm.verts[:] + bm.edges[:] + bm.faces[:], plane_co=back @ Vector(point),
                                   plane_no=(normals @ Vector(normal)).normalized())
        bmesh.ops.delete(bm, geom=[f for f in bm.faces if not keep(f, world @ f.calc_center_median())], context='FACES')
        bm.to_mesh(part.data)
        bm.free()
        part.data.materials.clear()
        return part

    def push_out(part, amount_of, weld=False):
        """Every vertex moved out along its normal by amount_of(world position) metres (the rest pose). `weld`: vertices
        at one place (a mesh's hard edges and seams) move along their mean normal, so the surface does not open there."""
        world = part.matrix_world
        turn, back = world.to_3x3(), world.inverted()
        moves = [(world @ v.co, (turn @ v.normal).normalized()) for v in part.data.vertices]
        if weld:
            mean = {}
            for at, normal in moves:
                key = tuple(round(c, 4) for c in at)
                mean[key] = mean.get(key, Vector((0, 0, 0))) + normal
            moves = [(at, mean[tuple(round(c, 4) for c in at)].normalized()) for at, _ in moves]
        for v, (at, normal) in zip(part.data.vertices, moves):
            v.co = back @ (at + normal * amount_of(at))

    V_TIP, V_SLOPE, V_HALF = 1.32, 2.2, 0.07  # the V neck: its tip's height, how steeply it rises, its half width
    TRIM = 0.035  # the V neck's band: how far below its edge it reaches
    SHORT_SLEEVE, WRIST, HIPS = 0.27, 0.635, 0.84  # where the bodice's sleeves, the long sleeves and the bodice end

    NECK_TOP = V_TIP + V_SLOPE * V_HALF  # the neckline's height round the neck, where the V's sides end

    def neckline(x):
        """The V neck's height at x on the front of the bodice (the rest pose); None outside the V."""
        return V_TIP + V_SLOPE * abs(x) if abs(x) < V_HALF else None

    def on_neck(c):
        """Above the neckline round the neck, front and back (the shoulders' tops outside it stay)."""
        return c.z > NECK_TOP and abs(c.x) < 0.12

    def v_planes(drop=0.0):
        """The two planes along the V neck's sides, `drop` metres lower."""
        return [((0.0, 0.0, V_TIP - drop), (-V_SLOPE, 0.0, 1.0)), ((0.0, 0.0, V_TIP - drop), (V_SLOPE, 0.0, 1.0))]

    def dress_from_body(body, spec, tmp):
        """The fitted parts, copied from the female body before it is cut down to its head: the bodice with its short
        sleeves (green, the V neck's band cream), the underdress's long sleeves (cream) and the skin the V neck shows.
        Their edges are cut straight along planes first (the body is low in polygons)."""
        def bodice_face(face, c):
            if c.z < HIPS or abs(c.x) > SHORT_SLEEVE or on_neck(c):
                return False
            return not (c.y < 0 and neckline(c.x) is not None and c.z > neckline(c.x))

        ends = [((x, 0, 0), (1, 0, 0)) for x in (SHORT_SLEEVE, -SHORT_SLEEVE)] + [((0, 0, HIPS), (0, 0, 1))]
        necks = [((0, 0, NECK_TOP), (0, 0, 1)), ((0, 0, NECK_TOP - TRIM), (0, 0, 1))]
        bodice = copy_part(body, "Dress_Bodice", bodice_face, v_planes() + v_planes(TRIM) + necks + ends)
        green = material("M_Dress_Green", "T_Dress_Green_BaseColor", plain(spec["green"]), tmp, grain=0.05)
        size = 128
        u, v = np.meshgrid((np.arange(size) + 0.5) / size, (np.arange(size) + 0.5) / size)
        motif = (np.sin(u * 2 * math.pi * 8) * np.sin(v * 2 * math.pi * 8) > 0.55).astype(np.float64)[:, :, None]
        band = plain(spec["trim"], size) * (1 - motif) + np.asarray(spec["trim_motif"])[None, None, :] * motif
        trim = material("M_Dress_Trim", "T_Dress_Trim_BaseColor", band, tmp, grain=0.04)
        bodice.data.materials.append(green)
        bodice.data.materials.append(trim)
        world = bodice.matrix_world
        for p in bodice.data.polygons:  # the band along the V neck and round the neck (cut along its lower edges)
            c = world @ p.center
            in_v = c.y < 0 and abs(c.x) < V_HALF + 0.01 and c.z > V_TIP - TRIM + V_SLOPE * abs(c.x)
            p.material_index = 1 if in_v or (c.z > NECK_TOP - TRIM and abs(c.x) < 0.12) else 0
        # Close over the body, the short sleeves flaring out over the long ones, a little ease over the hips.
        push_out(bodice, lambda p: 0.01 + 0.018 * float(smooth((abs(p.x) - 0.16) / 0.11))
                 + 0.008 * float(smooth((1.0 - p.z) / 0.15)))

        cuffs = [((x, 0, 0), (1, 0, 0)) for x in (0.13, -0.13, WRIST, -WRIST)]
        sleeves = copy_part(body, "Dress_Sleeves", lambda f, c: 0.13 < abs(c.x) < WRIST and c.z > 1.2, cuffs)
        push_out(sleeves, lambda p: 0.006 + 0.01 * float(smooth((abs(p.x) - 0.5) / 0.13)))
        cream = material("M_Dress_Cream", "T_Dress_Cream_BaseColor", plain(spec["cream"]), tmp, grain=0.04)
        sleeves.data.materials.append(cream)

        head_groups = {body.vertex_groups[n].index for n in ("Head", "neck_01") if n in body.vertex_groups}
        on_head = [sum(g.weight for g in v.groups if g.group in head_groups) >= 0.5 for v in body.data.vertices]

        def skin_face(face, c):  # the chest in the V neck and the neck below the head part (Face), which keeps the
            # faces wholly on the head: this one the rest, so they meet (no cuts: the copy keeps the body's indices)
            return ((c.y < 0 and abs(c.x) < V_HALF + 0.04 and c.z > V_TIP - 0.04) or (on_neck(c) or c.z > NECK_TOP - 0.03
                    and abs(c.x) < 0.12)) and c.z < 1.6 and not all(on_head[v.index] for v in face.verts)

        skin = copy_part(body, "Dress_Skin", skin_face)
        skin.data.materials.append(body.data.materials[0])
        return [bodice, sleeves, skin]

    def skirt(rig, name, around, top, hem, margin, flare, under=None, rings=34, columns=48, thickness=0.008):
        """A skirt all the way round from `top` to `hem` (m), shaped round the named meshes in the idle (hanging
        straight below its widest, flaring toward the hem), skinned with skirt_weights. With `under` (another skirt's
        radius_at) it keeps 1.5 cm clear of that one. Returns the skirt and its radius_at(heights) -> radii per column."""
        P = posed_points(rig, around)
        hips = P[(P[:, 2] > 0.8) & (P[:, 2] < 1.0)]
        cy = float(np.median(hips[:, 1]))
        zs = np.linspace(top, hem, rings)
        # Angles from the front (-Y) about the body's vertical axis, all the way round; the seam at the back.
        thetas = np.tile(np.linspace(-180.0, 180.0, columns, endpoint=False) + 180.0 / columns, (rings, 1))
        radii = hang(P, cy, zs, thetas, -1, window=360.0 / columns)
        for _ in range(6):  # smoothed round the ring (it closes) and down
            radii = (np.roll(radii, 1, 1) + 2 * radii + np.roll(radii, -1, 1)) / 4
            radii[1:-1] = (radii[:-2] + 2 * radii[1:-1] + radii[2:]) / 4
        radii = np.maximum.accumulate(radii, axis=0)
        radii += margin * smooth((top - zs)[:, None] / 0.12) + 0.004 + flare * np.maximum((top - zs)[:, None] - 0.1, 0)
        if under is not None:
            radii = np.maximum(radii, under(zs) + 0.015)
        garment = shell(name, zs, thetas, radii, cy, -1, thickness, True,
                        lambda a, b: (a / columns, 1.0 - b / (rings - 1)))
        skin_to_rest(garment, rig, lambda p: skirt_weights(p, cy))

        def radius_at(heights):
            return np.stack([np.interp(heights, zs[::-1], radii[::-1, j]) for j in range(columns)], 1)
        return garment, radius_at, cy, columns

    def tube(name, path, radius, closed, sides=8):
        """A round tube along `path` (world points), closed into a ring or capped at both ends."""
        import bmesh
        bm = bmesh.new()
        uv = bm.loops.layers.uv.new("UVMap")
        n = len(path)
        rings = []
        for i, p in enumerate(path):
            ahead = path[(i + 1) % n] if closed or i + 1 < n else p
            behind = path[i - 1] if closed or i > 0 else p
            t = (Vector(ahead) - Vector(behind)).normalized()
            reference = Vector((1, 0, 0)) if abs(t.z) > 0.9 else Vector((0, 0, 1))
            a = t.cross(reference).normalized()
            b = t.cross(a)
            rings.append([bm.verts.new(Vector(p) + radius * (math.cos(k * 2 * math.pi / sides) * a
                                                             + math.sin(k * 2 * math.pi / sides) * b))
                          for k in range(sides)])
        segments = n if closed else n - 1
        for i in range(segments):
            j = (i + 1) % n
            for k in range(sides):
                m = (k + 1) % sides
                face = bm.faces.new((rings[i][k], rings[j][k], rings[j][m], rings[i][m]))
                face.smooth = True
                for loop, (s, r) in zip(face.loops, ((i, k), (i + 1, k), (i + 1, k + 1), (i, k + 1))):
                    loop[uv].uv = (s / segments * 8.0, r / sides)
        if not closed:
            for ring in (rings[0], rings[-1]):
                face = bm.faces.new(ring)
                for loop in face.loops:
                    loop[uv].uv = (0.0, 0.0)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        mesh = bpy.data.meshes.new(name)
        bm.to_mesh(mesh)
        bm.free()
        garment = bpy.data.objects.new(name, mesh)
        bpy.context.scene.collection.objects.link(garment)
        return garment

    def add_braid(rig, spec, tmp, rings=40, sides=10):
        """A braid from behind the left ear over the left shoulder down onto the chest, laid on the bodice in the idle
        (where the shoulders hang): a tube swelling and narrowing as its plaits cross, skinned to the head at the top,
        the neck and the left clavicle over the shoulder and the chest below, then moved back to the rest pose."""
        import bmesh
        B = posed_points(rig, ("Dress_Bodice",))
        head = rig.matrix_world @ rig.pose.bones["Head"].head  # the rest pose has it at (0, 0.011, 1.55)
        neck = (rig.matrix_world @ rig.pose.bones["neck_01"].head).z
        guide = [head + Vector(d) for d in ((0.06, 0.024, 0.09), (0.085, -0.001, 0.02), (0.105, -0.036, -0.04))]
        for z in np.linspace(neck - 0.015, neck - 0.015 - (1.47 - spec["braid_end"]), 7):
            x = 0.11 + 0.01 * (1.47 - z) / 0.25
            near = B[(np.abs(B[:, 0] - x) < 0.02) & (np.abs(B[:, 2] - z) < 0.02)]
            y = (near[:, 1].min() if len(near) else guide[-1].y) - 0.014
            guide.append(Vector((x, min(y, guide[-1].y + 0.01), z)))
        # The guide resampled evenly along its length.
        lengths = np.cumsum([0.0] + [(b - a).length for a, b in zip(guide, guide[1:])])
        path = []
        for t in np.linspace(0, lengths[-1], rings):
            k = min(int(np.searchsorted(lengths, t, side="right")) - 1, len(guide) - 2)
            f = (t - lengths[k]) / (lengths[k + 1] - lengths[k])
            path.append(guide[k].lerp(guide[k + 1], f))
        bm = bmesh.new()
        uv = bm.loops.layers.uv.new("UVMap")
        ring_verts = []
        for i, p in enumerate(path):
            t = (path[min(i + 1, rings - 1)] - path[max(i - 1, 0)]).normalized()
            a = t.cross(Vector((0, 1, 0))).normalized()
            b = t.cross(a)
            along = i / (rings - 1)
            radius = (0.021 - 0.007 * along) * (0.8 + 0.2 * abs(math.sin(i * math.pi / 3)))
            radius = 0.004 if i == rings - 1 else radius
            ring_verts.append([bm.verts.new(p + radius * (math.cos(k * 2 * math.pi / sides) * a
                                                          + math.sin(k * 2 * math.pi / sides) * b))
                               for k in range(sides)])
        for i in range(rings - 1):
            for k in range(sides):
                m = (k + 1) % sides
                face = bm.faces.new((ring_verts[i][k], ring_verts[i + 1][k], ring_verts[i + 1][m], ring_verts[i][m]))
                face.smooth = True
                for loop, (s_, r_) in zip(face.loops, ((i, k), (i + 1, k), (i + 1, k + 1), (i, k + 1))):
                    loop[uv].uv = (s_ / (rings - 1) * 6.0, r_ / sides)
        top = bm.faces.new(ring_verts[0])
        for loop in top.loops:
            loop[uv].uv = (0.0, 0.0)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        mesh = bpy.data.meshes.new("Hair_Braid")
        bm.to_mesh(mesh)
        bm.free()
        braid = bpy.data.objects.new("Hair_Braid", mesh)
        bpy.context.scene.collection.objects.link(braid)
        def braid_weights(p):  # the head above the shoulders, the chest below
            up = float(smooth((p.z - (neck - 0.015)) / 0.08))
            return {b: w for b, w in (("Head", up * up), ("neck_01", up * (1 - up)), ("clavicle_l", up * (1 - up)),
                                      ("spine_03", (1 - up) * (1 - up))) if w > 0}
        skin_to_rest(braid, rig, braid_weights)
        size = 128
        u, w = np.meshgrid((np.arange(size) + 0.5) / size, (np.arange(size) + 0.5) / size)
        strands = 0.7 + 0.3 * np.abs(np.sin((u * 4 + w) * 2 * math.pi))  # the plaits winding round
        braid.data.materials.append(material("M_Hair_Braid", "T_Braid_BaseColor",
                                             plain(spec["braid"], size) * strands[:, :, None], tmp, roughness=0.7))
        return braid

    def add_dress(rig, spec, tmp):
        """The skirts (cream to the ankles, green over it to mid-calf) and the belt, round the figure in the idle."""
        cream = bpy.data.materials["M_Dress_Cream"]
        green = bpy.data.materials["M_Dress_Green"]
        add_braid(rig, spec, tmp)
        under, under_at, _, _ = skirt(rig, "Dress_Underskirt", DRESS_LEGS, spec["waist"] - 0.08, spec["under_hem"],
                                      0.02, 0.05)
        under.data.materials.append(cream)
        over, over_at, cy, columns = skirt(rig, "Dress_Overskirt", DRESS_LEGS + ("Dress_Bodice",), spec["waist"],
                                           spec["over_hem"], 0.015, 0.06, under=under_at)
        over.data.materials.append(green)

        # The belt: a cord round the bodice at the waist, a knot in front and two ends hanging over the skirt.
        P = posed_points(rig, ("Dress_Bodice",))
        at = spec["belt_at"]
        band = P[np.abs(P[:, 2] - at) < 0.02]
        angles = np.degrees(np.arctan2(band[:, 0], -(band[:, 1] - cy)))
        reach = np.hypot(band[:, 0], band[:, 1] - cy)
        ring = []
        for th in np.linspace(-180.0, 180.0, 48, endpoint=False):
            near = np.abs((angles - th + 180) % 360 - 180) < 12
            r = (reach[near].max() if near.any() else reach.max()) + 0.006
            ring.append((r * math.sin(math.radians(th)), cy - r * math.cos(math.radians(th)), at))
        cord = 0.0055
        parts = [tube("Belt_Ring", ring, cord, True)]
        knot_y = min(p[1] for p in ring) - 0.008
        front = columns // 2  # the skirt's columns run round from the back: the front's in the middle
        for side, sway in ((-1, 0.0), (1, 0.01)):
            path = []
            for z in np.linspace(at - 0.01, spec["belt_end"], 16):
                if z > spec["waist"] - 0.03:
                    y = knot_y
                else:
                    y = cy - float(over_at(np.array([z]))[0, front]) - 0.007
                path.append((side * (0.012 + sway * (at - z)), min(y, knot_y), z))
            parts.append(tube(f"Belt_End{side}", path, cord, False))
        knot = tube("Belt_Knot", [(-0.016, knot_y, at), (0.0, knot_y - 0.006, at + 0.004), (0.016, knot_y, at)], 0.011,
                    False)
        parts.append(knot)
        for part in parts[1:]:
            part.select_set(True)
        bpy.ops.object.select_all(action='DESELECT')
        for part in parts:
            part.select_set(True)
        bpy.context.view_layer.objects.active = parts[0]
        bpy.ops.object.join()
        belt = parts[0]
        belt.name = belt.data.name = "Dress_Belt"
        posed_points(rig, ())  # the idle again: the weights below are where the belt lies in it

        def belt_weights(p):
            if p.z > spec["waist"] - 0.03:
                return {"pelvis": 0.5, "spine_01": 0.5}
            return skirt_weights(p, cy)
        skin_to_rest(belt, rig, belt_weights)
        size = 128
        u, v = np.meshgrid((np.arange(size) + 0.5) / size, (np.arange(size) + 0.5) / size)
        braid = 0.75 + 0.25 * np.sin((u * 6 + v) * 2 * math.pi)  # strands winding round
        belt.data.materials.append(material("M_Dress_Belt", "T_Dress_Belt_BaseColor",
                                            plain(spec["belt"], size) * braid[:, :, None], tmp))

    # -------------------------------------------------------------- the woman in the white blouse

    # After the owner's second photo (2026-12-04): a loose white linen blouse with a round neck and full sleeves
    # gathered at the wrists, tucked into a long black skirt under a wide black sash, and long wavy chestnut hair down
    # her back. The blouse is the female body's surface pushed out (like the maid's bodice), the skirt and the sash are
    # shells (skirt), the hair the pack's long hair recoloured with a curtain of waves hanging from it down the back.
    BLOUSE_NECK, BLOUSE_LOW = 1.455, 0.9  # the blouse's round neck and where it ends, tucked into the skirt

    def blouse_from_body(body, spec, tmp):
        """The blouse, copied from the female body before it is cut down to its head: the body from the hips to a round
        neck, the sleeves from the shoulders to the wrists, full in the middle and gathered at the cuffs."""
        white = material("M_Blouse_White", "T_Blouse_White_BaseColor", plain(spec["white"]), tmp, grain=0.06)
        planes = [((0, 0, BLOUSE_NECK), (0, 0, 1)), ((0, 0, BLOUSE_LOW), (0, 0, 1))]
        planes += [((x, 0, 0), (1, 0, 0)) for x in (0.13, -0.13)]
        top = copy_part(body, "Blouse_Body", lambda f, c: BLOUSE_LOW < c.z and abs(c.x) < 0.13
                        and not (c.z > BLOUSE_NECK and abs(c.x) < 0.12), planes)
        top.data.materials.append(white)
        # Loose: it blouses out above the sash.
        push_out(top, lambda p: 0.012 + 0.016 * float(smooth((p.z - 0.98) / 0.06) * smooth((1.2 - p.z) / 0.08)))
        cuffs = [((x, 0, 0), (1, 0, 0)) for x in (0.13, -0.13, WRIST, -WRIST)]
        sleeves = copy_part(body, "Blouse_Sleeves", lambda f, c: 0.13 < abs(c.x) < WRIST and c.z > 1.2, cuffs)
        sleeves.data.materials.append(white)
        push_out(sleeves, lambda p: 0.01 + 0.022 * float(smooth((abs(p.x) - 0.15) / 0.14)
                                                         * smooth((WRIST - 0.03 - abs(p.x)) / 0.08)))
        return [top, sleeves]

    def add_hair_curtain(rig, spec, tmp, rings=30, columns=36, thickness=0.012):
        """The long hair: the pack's Hair_Long copied in her own colour (Hair_Loose) and a curtain of waves hanging from
        under it down the back to `hair_end` (Hair_Loose_Back), laid over the head, the neck and the blouse in the idle,
        skinned to the head above the shoulders and to the chest below."""
        cap = bpy.data.objects["Hair_Long"]
        loose = cap.copy()
        loose.data = cap.data.copy()
        loose.name = loose.data.name = "Hair_Loose"
        for collection in cap.users_collection:
            collection.objects.link(loose)
        size = 128
        u, w = np.meshgrid((np.arange(size) + 0.5) / size, (np.arange(size) + 0.5) / size)
        strands = 0.8 + 0.2 * np.abs(np.sin(u * 2 * math.pi * 6 + 0.6 * np.sin(w * 2 * math.pi * 3)))
        hair = material("M_Hair_Loose", "T_Hair_Loose_BaseColor", plain(spec["hair"], size) * strands[:, :, None],
                        tmp, roughness=0.7, grain=0.05)
        loose.data.materials.clear()
        loose.data.materials.append(hair)

        P = posed_points(rig, ("Face", "Hair_Loose", "Blouse_Body"))
        head = rig.matrix_world @ rig.pose.bones["Head"].head
        neck = (rig.matrix_world @ rig.pose.bones["neck_01"].head).z
        cy = float(head.y)
        top, end = head.z + 0.1, spec["hair_end"]
        zs = np.linspace(top, end, rings)
        # Angles from the back (+Y): round the head to its sides at the top, the back only below the shoulders.
        span = 100.0 - 55.0 * smooth((neck - zs) / 0.1) - 12.0 * smooth((neck - 0.15 - zs) / (neck - 0.15 - end))
        u = np.linspace(-1, 1, columns)
        waves = 4.0 * np.sin(2 * math.pi * (zs[:, None] - end) / 0.11 + u[None, :] * 9.0)  # the waves sway sideways
        thetas = u[None, :] * span[:, None] + waves * smooth((neck + 0.05 - zs) / 0.1)[:, None]
        radii = hang(P, cy, zs, thetas, 1, window=12.0)
        for _ in range(3):
            radii[:, 1:-1] = (radii[:, :-2] + 2 * radii[:, 1:-1] + radii[:, 2:]) / 4
            radii[1:-1] = (radii[:-2] + 2 * radii[1:-1] + radii[2:]) / 4
        clumps = 0.006 * np.abs(np.sin(u * math.pi * 5))  # locks: ridges down the curtain
        radii += 0.004 + clumps[None, :] + 0.012 * smooth((neck - zs) / 0.2)[:, None]
        curtain = shell("Hair_Loose_Back", zs, thetas, radii, cy, 1, thickness, False,
                        lambda a, b: (a / (columns - 1), 1.0 - b / (rings - 1)))
        for v in curtain.data.vertices:  # the ends uneven, lock by lock, and shorter at the sides
            low = float(smooth((end + 0.14 - v.co.z) / 0.14))
            v.co.z += low * (0.03 * (0.5 + 0.5 * math.sin(v.co.x * 70.0)) + 0.5 * v.co.x * v.co.x / 0.02 * 0.06)

        def hair_weights(p):  # the head above the neck, the chest and the shoulders below
            up = float(smooth((p.z - (neck - 0.02)) / 0.1))
            side = max(-1.0, min(1.0, p.x / 0.1))
            w = {"Head": up * up, "neck_01": up * (1 - up), "spine_03": (1 - up) * (0.6 + 0.4 * (1 - abs(side)))}
            if side > 0:
                w["clavicle_l"] = (1 - up) * 0.4 * side
            elif side < 0:
                w["clavicle_r"] = (1 - up) * 0.4 * -side
            total = sum(w.values())
            return {b: v / total for b, v in w.items() if v > 0}
        skin_to_rest(curtain, rig, hair_weights)
        curtain.data.materials.append(hair)
        return loose, curtain

    def add_blouse(rig, spec, tmp):
        """The long black skirt over the stockings and the blouse's hem, the sash round its waist and the long hair."""
        skirt_part, skirt_at, _, _ = skirt(rig, "Blouse_Skirt", DRESS_LEGS + ("Blouse_Body",), spec["waist"],
                                           spec["hem"], 0.03, 0.05)
        skirt_part.data.materials.append(material("M_Blouse_Skirt", "T_Blouse_Skirt_BaseColor", plain(spec["skirt"]),
                                                  tmp, grain=0.12))
        sash, _, _, _ = skirt(rig, "Blouse_Sash", ("Blouse_Body", "Blouse_Skirt"), spec["sash_top"], spec["sash_low"],
                              0.0, 0.0, rings=8, thickness=0.006)
        sash.data.materials.append(material("M_Blouse_Sash", "T_Blouse_Sash_BaseColor", plain(spec["sash"]), tmp,
                                            roughness=0.6, grain=0.08))
        add_hair_curtain(rig, spec, tmp)

    # -------------------------------------------------------------- the forest witch

    # After the owner's photo 3 (2026-12-05): an old woman in layers of worn wool and linen. An olive dress with long
    # sleeves ending in frayed burlap cuffs, a long skirt to the ground under a shorter, ragged overskirt, a dark knitted
    # shawl over the shoulders, a deep grey-green hood over long grey hair, a rust scarf wound round the neck and knotted
    # in front. Her own file (Witch.glb): her hair grey, her skin pale and greyed. The fitted dress is the female body's
    # surface pushed out (like the maid's bodice); the skirts, the shawl and the hood are shells (shell), the scarf
    # tubes. No cloth simulation.
    WITCH_NECK = 1.465  # the dress's round neck

    def weave(colour, size=128, threads=16, contrast=0.22, streaks=0.0):
        """A coarse woven colour image: threads across and down, and dark streaks (fraying) when `streaks`."""
        u, v = np.meshgrid((np.arange(size) + 0.5) / size, (np.arange(size) + 0.5) / size)
        cloth = 1.0 - contrast * 0.5 * (np.abs(np.sin(u * math.pi * threads)) + np.abs(np.sin(v * math.pi * threads)))
        if streaks:
            noise = np.random.default_rng(11).random(size)
            cloth = cloth * (1.0 - streaks * (noise[None, :] > 0.82))
        return plain(colour, size) * cloth[:, :, None]

    def witch_from_body(body, spec, tmp):
        """The dress's fitted top, copied from the female body before it is cut down to its head: the body from the
        hips to a round neck and the long sleeves, loose and wider toward the wrists, and burlap cuffs over their ends."""
        planes = [((0, 0, WITCH_NECK), (0, 0, 1)), ((0, 0, HIPS), (0, 0, 1))]
        planes += [((x, 0, 0), (1, 0, 0)) for x in (WRIST, -WRIST, WRIST - 0.075, -WRIST + 0.075)]
        planes += [((x, 0, 0), (1, 0, 0)) for x in (0.13, -0.13)]
        cloth = material("M_Witch_Dress", "T_Witch_Dress_BaseColor", weave(spec["dress"], threads=24, contrast=0.12),
                         tmp, grain=0.07)
        dress = copy_part(body, "Witch_Dress", lambda f, c: HIPS < c.z < WITCH_NECK and abs(c.x) < 0.13, planes)
        dress.data.materials.append(cloth)
        push_out(dress, lambda p: 0.012 + 0.008 * float(smooth((1.0 - p.z) / 0.15)))
        sleeves = copy_part(body, "Witch_Sleeves", lambda f, c: 0.13 <= abs(c.x) < WRIST - 0.075 and c.z > 1.2, planes)
        sleeves.data.materials.append(cloth)
        push_out(sleeves, lambda p: 0.012 + 0.02 * float(smooth((abs(p.x) - 0.2) / 0.3)))
        cuffs = copy_part(body, "Witch_Cuffs", lambda f, c: WRIST - 0.075 <= abs(c.x) < WRIST and c.z > 1.2, planes)
        cuffs.data.materials.append(material("M_Witch_Burlap", "T_Witch_Burlap_BaseColor",
                                             weave(spec["burlap"], threads=10, contrast=0.35, streaks=0.35), tmp,
                                             grain=0.1))
        push_out(cuffs, lambda p: 0.028 + 0.008 * float(smooth((abs(p.x) - WRIST + 0.06) / 0.06)))
        return [dress, sleeves, cuffs]

    def reach(P, cy, Z, T, sign, window, band=0.035, hanging=True):
        """Radii (rings, columns) of a garment round points P at every vertex's height Z and angle T (degrees from +Y
        when sign is 1, from -Y when -1): the farthest point near each, never tucking in below its widest."""
        ang = np.degrees(np.arctan2(P[:, 0], sign * (P[:, 1] - cy)))
        rad = np.hypot(P[:, 0], P[:, 1] - cy)
        radii = np.zeros(Z.shape)
        for i in range(Z.shape[0]):
            for j in range(Z.shape[1]):
                near = (np.abs(P[:, 2] - Z[i, j]) < band) & (np.abs((ang - T[i, j] + 180) % 360 - 180) < window)
                radii[i, j] = rad[near].max() if near.any() else 0.0
        return np.maximum.accumulate(radii, axis=0) if hanging else radii

    def add_witch_shawl(rig, spec, tmp, rings=26, columns=40, thickness=0.01):
        """A triangular shawl over the shoulders: its point low on the back, its ends hanging down in front."""
        P = posed_points(rig, ("Witch_Dress", "Witch_Sleeves", "Hair_Long"))
        cy = float(np.median(P[(P[:, 2] > 1.0) & (P[:, 2] < 1.45), 1]))
        neck = (rig.matrix_world @ rig.pose.bones["neck_01"].head).z
        u = np.linspace(-1, 1, columns)
        top = neck - 0.01 - 0.07 * np.abs(u) ** 2
        hem = spec["shawl_point"] + (spec["shawl_ends"] - spec["shawl_point"]) * np.abs(u) ** 1.4
        Z = top[None, :] + (hem - top)[None, :] * np.linspace(0, 1, rings)[:, None]
        T = np.broadcast_to(u * 155.0, (rings, columns))
        radii = reach(P, cy, Z, T, 1, 9.0)
        for _ in range(4):
            radii[:, 1:-1] = (radii[:, :-2] + 2 * radii[:, 1:-1] + radii[:, 2:]) / 4
            radii[1:-1] = (radii[:-2] + 2 * radii[1:-1] + radii[2:]) / 4
        radii = np.maximum.accumulate(radii, axis=0) + 0.016 + 0.03 * np.linspace(0, 1, rings)[:, None]
        shawl = shell("Witch_Shawl", Z, T, radii, cy, 1, thickness, False,
                      lambda a, b: (a / (columns - 1) * 3.0, 1.0 - b / (rings - 1) * 2.0))
        skin_to_rest(shawl, rig, cloak_weights)
        shawl.data.materials.append(material("M_Witch_Shawl", "T_Witch_Shawl_BaseColor",
                                             weave(spec["shawl"], threads=20, contrast=0.3), tmp, grain=0.07))
        return shawl

    def add_witch_hood(rig, spec, tmp, rings=40, columns=44, thickness=0.009):
        """A deep hood: a dome over the head and the hair, open round the face (its edge over the brow, down the
        cheeks, under the chin), falling into a short cape over the shawl's top, skinned like long hair."""
        P = posed_points(rig, ("Face", "Hair_Long", "Witch_Shawl", "Witch_Dress"))
        head = rig.matrix_world @ rig.pose.bones["Head"].head
        neck = (rig.matrix_world @ rig.pose.bones["neck_01"].head).z
        eyes = float(posed_points(rig, ("Eyes",))[:, 2].mean())
        cy = float(head.y) + 0.01
        centre = eyes + 0.03  # the dome's centre: round the skull and the hair over it
        crown = P[P[:, 2] > centre]
        dome = float(np.sqrt(crown[:, 0] ** 2 + (crown[:, 1] - cy) ** 2 + (crown[:, 2] - centre) ** 2).max()) + 0.014
        top, bottom = centre + dome, neck - spec["hood_cape"]
        zs = top - (top - bottom) * np.linspace(0, 1, rings) ** 1.15
        # Open round the face: the half-angle of the gap in front, by height (0: closed over the crown).
        heights = np.array([eyes + 0.11, eyes + 0.07, eyes, eyes - 0.08, eyes - 0.14, neck - 0.04, bottom])
        gaps = np.array([0.0, 52.0, 64.0, 58.0, 40.0, 30.0, 24.0])
        gap = np.interp(zs, heights[::-1], gaps[::-1])
        u = np.linspace(-1, 1, columns)
        T = u[None, :] * (180.0 - gap)[:, None]
        Z = np.broadcast_to(zs[:, None], (rings, columns))
        radii = reach(P, cy, Z, T, 1, 360.0 / columns * 1.5) + 0.02
        above = zs > centre
        radii[above] = np.sqrt(np.maximum(dome ** 2 - (zs[above] - centre) ** 2, 0.0))[:, None]
        radii[0] = thickness + 0.003
        radii = np.maximum.accumulate(radii, axis=0)
        for _ in range(3):
            radii[:, 1:-1] = (radii[:, :-2] + 2 * radii[:, 1:-1] + radii[:, 2:]) / 4
            radii[2:-1] = (radii[1:-2] + 2 * radii[2:-1] + radii[3:]) / 4
        radii = np.maximum.accumulate(radii, axis=0)
        radii += 0.012 * smooth((neck - zs) / 0.15)[:, None]  # the cape stands off the shawl
        hood = shell("Witch_Hood", Z, T, radii, cy, 1, thickness, False,
                     lambda a, b: (a / (columns - 1) * 2.0, 1.0 - b / (rings - 1) * 2.0))

        def hood_weights(p):  # the head above the neck, the chest and the shoulders below (like long hair)
            up = float(smooth((p.z - (neck - 0.02)) / 0.1))
            side = max(-1.0, min(1.0, p.x / 0.1))
            w = {"Head": up * up, "neck_01": up * (1 - up), "spine_03": (1 - up) * (0.6 + 0.4 * (1 - abs(side)))}
            if side > 0:
                w["clavicle_l"] = (1 - up) * 0.4 * side
            elif side < 0:
                w["clavicle_r"] = (1 - up) * 0.4 * -side
            total = sum(w.values())
            return {b: v / total for b, v in w.items() if v > 0}
        skin_to_rest(hood, rig, hood_weights)
        hood.data.materials.append(material("M_Witch_Hood", "T_Witch_Hood_BaseColor",
                                            weave(spec["hood"], threads=18, contrast=0.16), tmp, grain=0.06))
        return hood

    def add_witch_scarf(rig, spec, tmp):
        """A rust wool scarf wound twice round the neck inside the hood, knotted in front, two ends hanging down."""
        neck = (rig.matrix_world @ rig.pose.bones["neck_01"].head).z
        N = posed_points(rig, ("Face",))
        D = posed_points(rig, ("Witch_Dress", "Witch_Shawl"))
        cy = float(np.median(N[np.abs(N[:, 2] - neck) < 0.03, 1]))
        parts = []
        for k, (z, thick) in enumerate(((neck - 0.005, 0.017), (neck - 0.04, 0.019))):
            band = N[np.abs(N[:, 2] - z) < 0.025]
            r = float(np.hypot(band[:, 0], band[:, 1] - cy).max()) + thick + 0.004 if len(band) else 0.07
            ring = [(r * math.sin(a) * 1.05, cy - r * math.cos(a), z + 0.008 * math.sin(2 * a + k))
                    for a in np.linspace(-math.pi, math.pi, 28, endpoint=False)]
            parts.append(tube(f"Scarf_Ring{k}", ring, thick, True, sides=10))
        knot_y = min(p[1] for p in ring) - 0.012
        knot_z = neck - 0.05
        parts.append(tube("Scarf_Knot", [(0.0, knot_y + 0.004, knot_z + 0.018), (0.014, knot_y - 0.008, knot_z),
                                         (0.004, knot_y, knot_z - 0.02)], 0.022, False, sides=10))
        for side, length in ((-1, spec["scarf_end"]), (1, spec["scarf_end"] + 0.07)):
            path = []
            for z in np.linspace(knot_z - 0.01, length, 10):
                x = side * (0.012 + 0.03 * (knot_z - z))
                near = D[(np.abs(D[:, 0] - x) < 0.03) & (np.abs(D[:, 2] - z) < 0.03)]
                y = (near[:, 1].min() if len(near) else knot_y) - 0.016
                path.append((x, min(y, knot_y + 0.01), z))
            parts.append(tube(f"Scarf_End{side}", path, 0.016, False, sides=8))
        bpy.ops.object.select_all(action='DESELECT')
        for part in parts:
            part.select_set(True)
        bpy.context.view_layer.objects.active = parts[0]
        bpy.ops.object.join()
        scarf = parts[0]
        scarf.name = scarf.data.name = "Witch_Scarf"
        posed_points(rig, ())  # the idle again: the weights below are where the scarf lies in it
        for v in scarf.data.vertices:  # flattened a little front to back: wool, not rope
            v.co.y = cy + (v.co.y - cy) * 0.92

        def scarf_weights(p):
            up = float(smooth((p.z - (neck - 0.09)) / 0.06))
            return {b: w for b, w in (("neck_01", up), ("spine_03", 1 - up)) if w > 0}
        skin_to_rest(scarf, rig, scarf_weights)
        scarf.data.materials.append(material("M_Witch_Scarf", "T_Witch_Scarf_BaseColor",
                                             weave(spec["scarf"], threads=12, contrast=0.3), tmp, grain=0.12))
        return scarf

    def add_witch(rig, spec, tmp):
        """The long skirt, the ragged overskirt, a cord at the waist, the shawl, the hood and the scarf."""
        under, under_at, cy, columns = skirt(rig, "Witch_Skirt", DRESS_LEGS + ("Witch_Dress",), spec["waist"],
                                             spec["hem"], 0.03, 0.06)
        under.data.materials.append(material("M_Witch_Skirt", "T_Witch_Skirt_BaseColor",
                                             weave(spec["skirt"], threads=24, contrast=0.12), tmp, grain=0.07))
        over, _, _, _ = skirt(rig, "Witch_Overskirt", DRESS_LEGS + ("Witch_Dress",), spec["waist"] + 0.01,
                              spec["over_hem"], 0.03, 0.07, under=under_at)
        # A ragged hem: torn and worn uneven, longer and shorter tongues all round (both sheets alike).
        for v in over.data.vertices:
            low = float(smooth((spec["over_hem"] + 0.12 - v.co.z) / 0.12))
            if low > 0:
                a = math.atan2(v.co.x, cy - v.co.y)
                v.co.z += low * (0.035 * (0.5 + 0.5 * math.sin(a * 7.0 + 1.3)) + 0.015 * math.sin(a * 23.0))
        over.data.materials.append(material("M_Witch_Overskirt", "T_Witch_Overskirt_BaseColor",
                                            weave(spec["overskirt"], threads=20, contrast=0.18, streaks=0.2), tmp,
                                            grain=0.08))
        cord, _, _, _ = skirt(rig, "Witch_Cord", ("Witch_Dress", "Witch_Overskirt"), spec["waist"] + 0.02,
                              spec["waist"] - 0.005, 0.0, 0.0, rings=4, thickness=0.008)
        cord.data.materials.append(material("M_Witch_Cord", "T_Witch_Cord_BaseColor", weave(spec["cord"], threads=6),
                                            tmp, grain=0.1))
        add_witch_shawl(rig, spec, tmp)
        add_witch_hood(rig, spec, tmp)
        add_witch_scarf(rig, spec, tmp)

    # -------------------------------------------------------------- hair styles (E5)

    def tail_tube(name, path, radii, sides=10, oval=(1.0, 1.0)):
        """A tube along `path` (world points), its radius radii[i] at each point (times oval[0] sideways and oval[1]
        front to back, for a hanging tube), capped at both ends; UVs along it and round it (the hair textures are an
        even colour: anywhere on them shows hair)."""
        import bmesh
        bm = bmesh.new()
        uv = bm.loops.layers.uv.new("UVMap")
        n = len(path)
        rings = []
        for i, p in enumerate(path):
            t = (Vector(path[min(i + 1, n - 1)]) - Vector(path[max(i - 1, 0)])).normalized()
            a = t.cross(Vector((1, 0, 0)) if abs(t.x) < 0.9 else Vector((0, 1, 0))).normalized()
            b = t.cross(a)
            rings.append([bm.verts.new(Vector(p) + radii[i] * (oval[1] * math.cos(k * 2 * math.pi / sides) * a
                                                               + oval[0] * math.sin(k * 2 * math.pi / sides) * b))
                          for k in range(sides)])
        for i in range(n - 1):
            for k in range(sides):
                m = (k + 1) % sides
                face = bm.faces.new((rings[i][k], rings[i + 1][k], rings[i + 1][m], rings[i][m]))
                face.smooth = True
                for loop, (s, r) in zip(face.loops, ((i, k), (i + 1, k), (i + 1, k + 1), (i, k + 1))):
                    loop[uv].uv = (r / sides, s / (n - 1))
        for ring in (rings[0], rings[-1]):
            face = bm.faces.new(ring)
            for loop in face.loops:
                loop[uv].uv = (0.5, 0.5)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        mesh = bpy.data.meshes.new(name)
        bm.to_mesh(mesh)
        bm.free()
        obj = bpy.data.objects.new(name, mesh)
        bpy.context.scene.collection.objects.link(obj)
        return obj

    def add_tail(rig, name, style, outfits, tmp, rings=36):
        """A ponytail or a braid (`style`: its cap, where it is tied, its end, plaited or not) hanging from the back of
        the head over the back in the idle: tied at `tie` (0: the cap's lowest point at the back, 1: its top) by a leather
        band, falling straight and resting on the back of whatever the outfits wear, skinned to the head where it is
        tied, then the neck and the spine; drawn with its cap's material, so the colourings dye it with the hair."""
        cap = bpy.data.objects[style["cap"]]
        C = posed_points(rig, (style["cap"],))
        S = posed_points(rig, ("Face", style["cap"]) + tuple(outfits))
        back = C[np.abs(C[:, 0]) < 0.03]
        low, top = float(back[:, 2].min()), float(C[:, 2].max())
        tie_z = low + style["tie"] * (top - low)
        near = back[np.abs(back[:, 2] - tie_z) < 0.015]
        tie_y = float(near[:, 1].max())
        r0 = style["radius"]

        def surface(z):  # the farthest back of the head, the hair and the clothes at height z, in the middle
            band = S[(np.abs(S[:, 0]) < 0.04) & (np.abs(S[:, 2] - z) < 0.02)]
            return float(band[:, 1].max()) if len(band) else -1.0

        guide = [Vector((0.0, tie_y - 0.004, tie_z)), Vector((0.0, tie_y + 0.012, tie_z - 0.012)),
                 Vector((0.0, tie_y + r0 + 0.012, tie_z - 0.04))]
        zs = np.linspace(tie_z - 0.07, style["end"], 12)
        depth = r0 * (1.0 if style["plaited"] else 0.8)  # half its thickness front to back (a braid's strands round)
        floor = np.array([surface(z) + depth + 0.008 for z in zs])  # off the back by its own thickness
        ys = []
        for f in floor:  # hanging straight down from the tie (barely moving in) until it rests on the back
            ys.append(max(f, (ys[-1] if ys else guide[-1].y) - 0.002))
        ys = np.array(ys)
        for _ in range(6):  # smoothed (the back's folds are not the hair's), never into the back
            ys[1:-1] = np.maximum((ys[:-2] + 2 * ys[1:-1] + ys[2:]) / 4, floor[1:-1])
        guide += [Vector((0.0, float(y), float(z))) for y, z in zip(ys, zs)]
        lengths = np.cumsum([0.0] + [(b - a).length for a, b in zip(guide, guide[1:])])
        path = []
        for d in np.linspace(0, lengths[-1], rings):
            k = min(int(np.searchsorted(lengths, d, side="right")) - 1, len(guide) - 2)
            f = (d - lengths[k]) / (lengths[k + 1] - lengths[k])
            path.append(guide[k].lerp(guide[k + 1], f))
        hair_material = cap.data.materials[0]
        band_material = bpy.data.materials.get("M_Hair_Band") or material(
            "M_Hair_Band", "T_Hair_Band_BaseColor", plain((0.24, 0.15, 0.09), 32), tmp, roughness=0.6)

        def frame(i, points):
            t = (Vector(points[min(i + 1, len(points) - 1)]) - Vector(points[max(i - 1, 0)])).normalized()
            a = t.cross(Vector((1, 0, 0)) if abs(t.x) < 0.9 else Vector((0, 1, 0))).normalized()
            return t, a, t.cross(a)

        def band(label, i, radius):  # a leather band round the hair at path[i]
            _, a, b = frame(i, path)
            ring = [path[i] + radius * (math.cos(k * math.pi / 6) * a + math.sin(k * math.pi / 6) * b) for k in range(12)]
            obj = tube(name + label, ring, 0.0035, True, sides=6)
            obj.data.materials.append(band_material)
            return obj

        parts = []
        if style["plaited"]:
            # Three strands crossing round the middle (a turn every `pitch`), thinner toward the band at the end, and a
            # short tuft below it.
            pitch = 0.08
            along = np.linspace(0, lengths[-1], rings)
            start = 3  # from just below the band at the tie
            for k in range(3):
                strand, widths = [], []
                for i in range(start, rings):
                    s = i / (rings - 1)
                    _, a, b = frame(i, path)
                    phase = 2 * math.pi * (along[i] / pitch + k / 3.0)
                    spread = r0 * 0.5 * (1.0 - 0.35 * s)
                    strand.append(path[i] + spread * (0.6 * math.cos(phase) * a + math.sin(phase) * b))
                    widths.append(r0 * 0.62 * (1.0 - 0.35 * s))
                part = tail_tube(f"{name}_Strand{k}", strand, widths, sides=8)
                part.data.materials.append(hair_material)
                parts.append(part)
            head_part = tail_tube(name + "_Root", path[:start + 1], [r0 * 0.5, r0 * 0.8, r0, r0][:start + 1])
            head_part.data.materials.append(hair_material)
            parts.append(head_part)
            end, t_end = path[-1], (path[-1] - path[-2]).normalized()
            tuft = [end + t_end * d for d in np.linspace(0.0, 0.07, 6)]
            tuft_part = tail_tube(name + "_Tuft", tuft, [r0 * 0.4, r0 * 0.55, r0 * 0.7, r0 * 0.65, r0 * 0.45, 0.003])
            tuft_part.data.materials.append(hair_material)
            parts += [tuft_part, band("_Band", 1, r0 * 0.6), band("_EndBand", rings - 1, r0 * 0.45)]
        else:
            # Gathered at the tie, full just below it, tapering to the end; wider than deep, as hair hangs.
            radii = []
            for i in range(rings):
                s = i / (rings - 1)
                r = r0 * (0.4 + 0.6 * float(smooth(s / 0.1))) * (1.0 - 0.62 * s ** 1.8)
                radii.append(0.004 if i == rings - 1 else max(r, 0.005))
            body = tail_tube(name + "_Body", path, radii, sides=12, oval=(1.3, 0.8))
            body.data.materials.append(hair_material)
            parts += [body, band("_Band", 1, radii[1] * 1.3 + 0.002)]
        bpy.ops.object.select_all(action='DESELECT')
        for part in parts:
            part.select_set(True)
        bpy.context.view_layer.objects.active = parts[0]
        bpy.ops.object.join()
        tail = parts[0]
        tail.name = tail.data.name = name
        # Skinned as what it lies on: each vertex takes the weights of the six vertices of the head, the hair and the
        # clothes nearest it in the idle, averaged (their head's, neck's, spine's, clavicles' and pelvis's alone: the
        # hair does not swing with an arm), so it moves with the nape, the collar and the back under it.
        at, weights = posed_weights(rig, ("Face", style["cap"]) + tuple(outfits), TAIL_BONES)

        def tail_weights(p):
            blend = {}
            for nearest in np.argsort(((at - np.array(p)) ** 2).sum(1))[:6]:
                for bone, w in weights[nearest].items():
                    blend[bone] = blend.get(bone, 0.0) + w / 6
            return blend
        skin_to_rest(tail, rig, tail_weights)
        return tail

    def add_tonsure(name, style):
        """The monk's tonsure: `style["from"]` with a round patch shaved off its crown (`radius`, about the crown, a
        little behind its top)."""
        hair = bpy.data.objects[style["from"]]
        H = rest_points([style["from"]])
        crown = H[np.argmax(H[:, 2])] + np.array([0.0, style["back"], -0.01])
        radius = style["radius"]
        part = copy_part(hair, name, lambda face, c: float(np.linalg.norm(np.array(c) - crown)) > radius)
        for m in hair.data.materials:
            part.data.materials.append(m)
        return part

    def add_hair_styles(rig, spec, tmp):
        made = []
        for name, style in spec.items():
            if "from" in style:
                made.append(add_tonsure(name, style))
            else:
                outfits = [o for o in style["over"] if o in bpy.data.objects]
                made.append(add_tail(rig, name, style, outfits, tmp))
        return made

    # -------------------------------------------------------------- armour (E3)

    # E3, approved 2026-12-05: armour over the watch's livery. Both are the ranger's own surface copied and pushed out
    # (copy_part, push_out), so they keep its skinning and move with the body in every clip without cutting into it:
    # Armour_Gambeson, a quilted padded jacket in place of the tunic (the whole of it, collar and skirt, so nothing of
    # the tunic shows through: a look wearing it hides Ranger_Body) with sleeves to the elbows, its UVs wrapped round
    # the body (wrap_uv) so the quilting runs evenly. Armour_Breastplate is a smooth steel shell round the torso, front
    # and back from the collar to the waist and lower under the arms, a ridge down the front, its lower edge flaring
    # over the belts; skinned as the torso under it (the spine and the pelvis), so it twists with the body.
    ARMOUR_NECK, ARMOUR_ELBOW = 1.455, 0.47

    def wrap_uv(part, tile):
        """UVs from the rest pose: round the torso (the angle about the vertical axis by the height) and round the arms
        (the angle about the arm by the distance along it), `tile` metres per repeat. A face's corners take the angle
        nearest its centre's, so none spans the seam behind."""
        world = part.matrix_world
        layer = part.data.uv_layers.active.data

        def near(angle, centre):
            return angle + 2 * math.pi * round((centre - angle) / (2 * math.pi))
        for poly in part.data.polygons:
            c = world @ poly.center
            torso = abs(c.x) < 0.2
            middle = math.atan2(c.x, -c.y) if torso else math.atan2(c.z - 1.45, c.y)
            for li in poly.loop_indices:
                p = world @ part.data.vertices[part.data.loops[li].vertex_index].co
                if torso:
                    layer[li].uv = (near(math.atan2(p.x, -p.y), middle) * 0.16 / tile, p.z / tile)
                else:
                    layer[li].uv = (near(math.atan2(p.z - 1.45, p.y), middle) * 0.06 / tile, abs(p.x) / tile)

    def quilting(colour, size=128, diamonds=4):
        """A quilted cloth's colour image: diamonds of stitching, each puffed (lighter in its middle)."""
        u, v = np.meshgrid((np.arange(size) + 0.5) / size, (np.arange(size) + 0.5) / size)
        a = np.abs(np.sin(math.pi * diamonds * (u + v)))
        b = np.abs(np.sin(math.pi * diamonds * (u - v)))
        stitch = np.minimum(a, b)
        shade = 0.72 + 0.28 * np.sqrt(stitch)
        shade = np.where(stitch < 0.06, 0.55, shade)
        return plain(colour, size) * shade[:, :, None]

    def add_armour(spec, tmp):
        body, arms = bpy.data.objects["Ranger_Body"], bpy.data.objects["Ranger_Arms"]
        made = []
        if "gambeson" in spec:
            g = spec["gambeson"]
            jacket = copy_part(body, "Armour_Gambeson", lambda f, c: True)
            sleeves = copy_part(arms, "Armour_Gambeson_Sleeves", lambda f, c: abs(c.x) < ARMOUR_ELBOW,
                                [((x, 0, 0), (1, 0, 0)) for x in (ARMOUR_ELBOW, -ARMOUR_ELBOW)])
            cloth = material("M_Armour_Gambeson", "T_Armour_Gambeson_BaseColor", quilting(g["colour"]), tmp, grain=0.05)
            push_out(jacket, lambda p: 0.004 + 0.012 * float(smooth((ARMOUR_NECK - p.z) / 0.04))
                     + 0.005 * float(smooth((1.3 - p.z) / 0.2)), weld=True)
            push_out(sleeves, lambda p: 0.014, weld=True)
            for part in (jacket, sleeves):
                wrap_uv(part, 0.24)
                part.data.materials.append(cloth)
            bpy.ops.object.select_all(action='DESELECT')
            jacket.select_set(True)
            sleeves.select_set(True)
            bpy.context.view_layer.objects.active = jacket
            bpy.ops.object.join()
            made.append(jacket)
        if "breastplate" in spec:
            made.append(add_breastplate(spec["breastplate"], tmp))
        return made

    def add_breastplate(b, tmp, rings=20, columns=48, thickness=0.006):
        rig = bpy.data.objects["Armature"]
        P = rest_points(["Ranger_Body", "Ranger_Body_Belt_1", "Ranger_Body_Belt_2"])
        P = P[np.abs(P[:, 0]) < 0.2]
        cy = float(np.median(P[(P[:, 2] > 1.1) & (P[:, 2] < 1.4), 1]))
        # Angles from the front (-Y), all the way round; the top high at the front and the back, low under the arms.
        T = np.tile(np.linspace(-180.0, 180.0, columns, endpoint=False) + 180.0 / columns, (rings, 1))
        across = np.cos(np.radians(T[0])) ** 2
        top = b["sides"] + (b["top"] - b["sides"]) * across
        Z = top[None, :] + (b["low"] - top)[None, :] * np.linspace(0, 1, rings)[:, None]
        radii = reach(P, cy, Z, T, -1, 360.0 / columns * 1.5, band=0.03, hanging=False)
        for _ in range(10):  # smooth: plate, not cloth
            radii = (np.roll(radii, 1, 1) + 2 * radii + np.roll(radii, -1, 1)) / 4
            radii[1:-1] = (radii[:-2] + 2 * radii[1:-1] + radii[2:]) / 4
        front = np.cos(np.radians(T)) > 0
        ridge = 0.01 * smooth(1.0 - np.abs(T) / 14.0) * front
        flare = 0.014 * smooth((b["low"] + 0.06 - Z) / 0.06)
        # Room under the arms: the chest's sides move most when the shoulders swing (a sword's cut), so the plate stands
        # off them more there than at the front and the back.
        sides = 0.015 * np.sin(np.radians(T)) ** 2 * smooth((Z - 1.15) / 0.1)
        radii = radii + 0.02 + ridge + flare + sides
        plate = shell("Armour_Breastplate", Z, T, radii, cy, -1, thickness, True,
                      lambda a, r: (a / columns, 1.0 - r / (rings - 1)))
        # Skinned as the torso under it: each vertex takes the spine's and the pelvis's weights of the tunic's vertices
        # nearest it (the eight nearest, averaged, so the plate stays smooth; the arms' left out, so it does not bend with
        # them), so it twists with the body in every clip.
        body = bpy.data.objects["Ranger_Body"]
        names = {g.index: g.name for g in body.vertex_groups}
        world = body.matrix_world
        torso = []
        for v in body.data.vertices:
            weights = {names[g.group]: g.weight for g in v.groups
                       if names[g.group].startswith("spine") or names[g.group] == "pelvis"}
            total = sum(weights.values())
            if total > 0.5:
                torso.append((np.array(world @ v.co), {b: w / total for b, w in weights.items()}))
        at = np.array([p for p, _ in torso])
        for v in plate.data.vertices:
            blend = {}
            for nearest in np.argsort(((at - np.array(v.co)) ** 2).sum(1))[:8]:
                for bone, w in torso[nearest][1].items():
                    blend[bone] = blend.get(bone, 0.0) + w / 8
            for bone, w in blend.items():
                group = plate.vertex_groups.get(bone) or plate.vertex_groups.new(name=bone)
                group.add([v.index], w, 'REPLACE')
        plate.parent = rig
        plate.matrix_parent_inverse = rig.matrix_world.inverted()
        plate.modifiers.new("Armature", 'ARMATURE').object = rig
        plate.data.materials.append(material("M_Armour_Steel", "T_Armour_Steel_BaseColor", plain(b["colour"]), tmp,
                                             roughness=b["roughness"], grain=0.015, metallic=b["metallic"]))
        return plate

    # -------------------------------------------------------------- headwear

    def rest_points(names):
        """World positions (N, 3) of the named meshes' vertices in the rest pose."""
        points = []
        for name in names:
            o = bpy.data.objects.get(name)
            if o is not None:
                points += [tuple(o.matrix_world @ v.co) for v in o.data.vertices]
        return np.array(points)

    def head_outline(P, cy, low, high, columns):
        """The head's radius (columns,) about the vertical axis through (0, cy) at each angle (0: the front, -Y; turning
        toward +X): the farthest of points P between the heights low and high, smoothed round the head."""
        ang = np.degrees(np.arctan2(P[:, 0], cy - P[:, 1]))
        rad = np.hypot(P[:, 0], P[:, 1] - cy)
        band = (P[:, 2] >= low) & (P[:, 2] <= high)
        step = 360.0 / columns
        outline = np.zeros(columns)
        for j in range(columns):
            near = band & (np.abs((ang - j * step + 180) % 360 - 180) < step * 1.5)
            outline[j] = rad[near].max() if near.any() else 0.0
        for j in np.nonzero(outline == 0)[0]:  # nothing there: its neighbours'
            outline[j] = max(outline[j - 1], outline[(j + 1) % columns])
        for _ in range(3):
            outline = (np.roll(outline, 1) + 2 * outline + np.roll(outline, -1)) / 4
        return outline

    def profile_v(profile, radius):
        """v (rings + 1,) along a closed profile, by its length at a typical radius (the last is the first again: 1)."""
        points = [(s * radius + o, h) for s, o, h, _, _ in profile]
        lengths = [math.dist(points[i], points[(i + 1) % len(points)]) for i in range(len(points))]
        total = sum(lengths)
        return [sum(lengths[:i]) / total for i in range(len(points) + 1)]

    def lathe(name, outline, cy, base, profile):
        """A closed surface turned round the vertical axis through (0, cy): ring i of the profile (scale, offset,
        height, colour, smooth) at radius scale * outline + offset, height base + height. A ring of scale and offset 0
        is the pole (its vertices merge). u runs round, v along the profile by length (profile_v)."""
        import bmesh
        columns = len(outline)
        rings = len(profile)
        v_of = profile_v(profile, float(outline.mean()))
        bm = bmesh.new()
        uv = bm.loops.layers.uv.new("UVMap")
        verts = []
        for s, o, h, _, _ in profile:
            ring = []
            for j in range(columns):
                theta = 2 * math.pi * j / columns
                r = s * outline[j] + o
                ring.append(bm.verts.new((r * math.sin(theta), cy - r * math.cos(theta), base + h)))
            verts.append(ring)
        for i in range(rings):
            k = i + 1
            for j in range(columns):
                cells = ((j, i), (j + 1, i), (j + 1, k), (j, k))
                face = bm.faces.new([verts[b % rings][a % columns] for a, b in cells])
                face.smooth = profile[i][4]
                for loop, (a, b) in zip(face.loops, cells):
                    loop[uv].uv = (a / columns, v_of[b])
        bmesh.ops.remove_doubles(bm, verts=bm.verts[:], dist=1e-6)  # the poles
        bmesh.ops.dissolve_degenerate(bm, edges=bm.edges[:], dist=1e-6)
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        bmesh.ops.triangulate(bm, faces=bm.faces[:], quad_method='FIXED')
        mesh = bpy.data.meshes.new(name)
        bm.to_mesh(mesh)
        bm.free()
        obj = bpy.data.objects.new(name, mesh)
        bpy.context.scene.collection.objects.link(obj)
        return obj

    def hat_image(spec, radius, size=256):
        """The hat's colour image (rows from the bottom): each profile segment's rows in its colour."""
        v_of = profile_v(spec["profile"], radius)
        rgb = np.zeros((size, size, 3))
        for i, (_, _, _, colour, _) in enumerate(spec["profile"]):
            rgb[int(v_of[i] * size):int(math.ceil(v_of[i + 1] * size))] = spec["colours"][colour]
        return rgb

    def add_headwear(rig, spec, tmp, columns=48):
        """The file's hats (HATS) round its head's outline, rigid on the head bone, and Hair_Under_<style>: each style
        that goes under them cut above the highest rim."""
        eyes = float(rest_points(["Eyes"])[:, 2].mean())
        skull = rest_points(["Face"])
        fit = np.concatenate([skull, rest_points(spec["fit"])])
        made = []
        for name in spec["hats"]:
            hat = HATS[name]
            rim = eyes + hat["rim"]
            at_rim = skull[np.abs(skull[:, 2] - rim) < 0.01]
            cy = float((at_rim[:, 1].min() + at_rim[:, 1].max()) / 2)
            outline = head_outline(fit, cy, rim - 0.005, rim + 0.06, columns)
            obj = lathe(name, outline, cy, rim, hat["profile"])
            obj.data.materials.append(material("M_" + name, "T_" + name + "_BaseColor",
                                               hat_image(hat, float(outline.mean())), tmp, roughness=hat["roughness"],
                                               grain=0.015 if hat["metallic"] else 0.1, metallic=hat["metallic"]))
            attach(obj, rig)  # every vertex on the head bone
            made.append(obj)
        cut = eyes + max(HATS[name]["rim"] for name in spec["hats"]) + HAIR_UNDER_ABOVE
        for style in spec["fit"]:
            hair = bpy.data.objects[style]
            under = copy_part(hair, "Hair_Under_" + style.split("_", 1)[1], lambda face, c: c.z < cut,
                              planes=(((0.0, 0.0, cut), (0.0, 0.0, 1.0)),))
            for m in hair.data.materials:  # copy_part leaves the materials out; the faces keep their indices
                under.data.materials.append(m)
            made.append(under)
        return made

    # -------------------------------------------------------------- bare hands

    def island_faces(mesh):
        """The mesh's faces grouped by connectivity (sets of face indices)."""
        neighbours = {}
        for p in mesh.polygons:
            for key in p.edge_keys:
                neighbours.setdefault(key, []).append(p.index)
        groups, seen = [], set()
        for p in mesh.polygons:
            if p.index in seen:
                continue
            group, stack = set(), [p.index]
            seen.add(p.index)
            while stack:
                f = stack.pop()
                group.add(f)
                for key in mesh.polygons[f].edge_keys:
                    for g in neighbours[key]:
                        if g not in seen:
                            seen.add(g)
                            stack.append(g)
            groups.append(group)
        return groups

    def split_off(obj, name, keep):
        """A copy of `obj` named `name` with the faces keep(face) is true for; `obj` keeps the others."""
        import bmesh
        part = obj.copy()
        part.data = obj.data.copy()
        part.name = name
        part.data.name = name
        for collection in obj.users_collection:
            collection.objects.link(part)
        for o, wanted in ((part, True), (obj, False)):
            bm = bmesh.new()
            bm.from_mesh(o.data)
            bm.faces.ensure_lookup_table()
            gone = [f for f in bm.faces if keep(f.index) != wanted]
            bmesh.ops.delete(bm, geom=gone, context='FACES')
            bm.to_mesh(o.data)
            bm.free()
        return part

    def split_shafts(feet, name, above=0.2):
        """The boots' shafts (and their straps and turned-down tops) into a part of their own: every face of `feet`
        wholly above `above` (m), so the shoes stay. Under a long skirt the shafts would show through it where the
        knees come forward (the run lifts them high)."""
        world = feet.matrix_world
        height = [(world @ v.co).z for v in feet.data.vertices]
        split_off(feet, name, lambda f: min(height[i] for i in feet.data.polygons[f].vertices) > above)

    def split_gloves(arms, rig, name):
        """The gloves (with their cuffs and buckles) off the sleeves into a part of their own: every island of `arms`
        lying wholly beyond the elbows (the rest pose holds the arms out along X). Returns the nearest the gloves come
        to the shoulders (|x|), where a bare forearm has to start."""
        elbow = abs((rig.matrix_world @ rig.data.bones["lowerarm_l"].head_local).x)
        world = arms.matrix_world
        reach = np.array([abs((world @ v.co).x) for v in arms.data.vertices])
        glove = set()
        for group in island_faces(arms.data):
            vertices = {i for f in group for i in arms.data.polygons[f].vertices}
            if min(reach[list(vertices)]) > elbow:
                glove |= group
        if not glove:
            raise SystemExit(f"{arms.name} has no gloves beyond the elbows")
        start = min(reach[i] for f in glove for i in arms.data.polygons[f].vertices)
        split_off(arms, name, lambda f: f in glove)
        return start

    def hands_of(body, start, overlap=0.03):
        """The body's forearms and hands from `overlap` inside the sleeves' ends (|x| > start - overlap in the rest
        pose), as a part of their own: bare hands where the gloves were."""
        world = body.matrix_world
        reach = [abs((world @ v.co).x) for v in body.data.vertices]
        return split_off(body, "Hands",
                         lambda f: min(reach[i] for i in body.data.polygons[f].vertices) > start - overlap)

    def build(name, spec, out_dir, tmp):
        bpy.ops.wm.read_factory_settings(use_empty=True)
        rig = None
        for outfit, leave_out in spec["outfits"]:
            objects = imported(find(outfit + ".gltf"))
            this_rig = next(o for o in objects if o.type == 'ARMATURE')
            if rig is None:
                rig = this_rig
                rig.name = "Armature"
            prefix = outfit.split("_", 1)[1]  # Male_Ranger -> Ranger
            for o in objects:
                if o.type != 'MESH':
                    continue
                part = o.name.split("_", 2)[2] if o.name.count("_") >= 2 else o.name
                if o.name.startswith("Icosphere") or part in leave_out:
                    bpy.data.objects.remove(o, do_unlink=True)
                    continue
                o.name = f"{prefix}_{part}"
                attach(o, rig)
            if this_rig is not rig:
                remove([this_rig])
            remove([o for o in bpy.data.objects if o.name.startswith("Icosphere")])
        gloves_start = None
        if "bare_hands" in spec:
            gloves_start = split_gloves(bpy.data.objects[spec["bare_hands"]], rig, "Peasant_Gloves")
        if "boot_shafts" in spec:
            split_shafts(bpy.data.objects[spec["boot_shafts"]], "Peasant_Shafts")
        body = imported(find(spec.get("body", BODY) + ".gltf"))
        for o in body:
            if o.type != 'MESH' or o.name.startswith("Icosphere"):
                continue
            if o.name.lower().startswith("superhero"):
                if "dress" in spec:
                    for part in dress_from_body(o, spec["dress"], tmp):
                        attach(part, rig)
                if "blouse" in spec:
                    for part in blouse_from_body(o, spec["blouse"], tmp):
                        attach(part, rig)
                if "witch" in spec:
                    for part in witch_from_body(o, spec["witch"], tmp):
                        attach(part, rig)
                if gloves_start is not None:
                    attach(hands_of(o, gloves_start), rig)
                head_only(o)
                o.name = "Face"
            attach(o, rig)
        remove([o for o in body if o.type == 'ARMATURE' or o.name.startswith("Icosphere")])
        for style in spec["hair"]:
            hair = imported(find(style + ".gltf"))
            for o in hair:
                if o.type == 'MESH' and not o.name.startswith("Icosphere"):
                    o.name = style
                    attach(o, rig)
            remove([o for o in hair if o.type == 'ARMATURE' or o.name.startswith("Icosphere")])

        # One image per texture (each hair file brings its own copy), loaded so its pixels can change.
        for image in sorted(bpy.data.images, key=lambda i: i.name):
            base = re.sub(r"\.\d{3}$", "", image.name)
            first = bpy.data.images.get(base)
            if first is not None and first is not image:
                image.user_remap(first)
                bpy.data.images.remove(image)
        loaded = []
        for image in bpy.data.images:
            try:
                image.pixels[0]
            except (IndexError, RuntimeError):
                continue
            if image.size[0] > 0:
                loaded.append(image)
        # Variants first, from the pack's own colours: copies the exporter leaves out (no material uses them).
        changes = {"green": recolor_green, "shirt": dye_shirt, "hair": tint}
        variant_images = {}  # variant -> [(the image's exported name, its copy)]
        for variant, colours in spec.get("variants", {}).items():
            for key, target in colours.items():
                # Every image the colour covers (Female.glb's hair styles use two hair textures).
                for image in [i for i in loaded if i.name.startswith(VARIANT_IMAGES[key]) and "BaseColor" in i.name]:
                    stem = image.name[:-4] if image.name.lower().endswith(".png") else image.name
                    duplicate = image.copy()
                    duplicate.name = stem + VARIANT_SEPARATOR + variant
                    changes[key](duplicate, target)
                    variant_images.setdefault(variant, []).append((stem, duplicate))
        for image in loaded:
            if image.name.startswith("T_Ranger_BaseColor") and "rest" in spec:
                dull_rest(image, spec["rest"])
            if image.name.startswith("T_Ranger_BaseColor") and "hood" in spec:
                hood_image(image, spec["hood"])
            if image.name.startswith("T_Ranger_BaseColor") and "green" in spec:
                recolor_green(image, spec["green"])
            elif image.name.startswith("T_Hair") and "BaseColor" in image.name:
                tint(image, spec.get("hair_colour", HAIR_COLOR))
            elif image.name.startswith("T_Superhero_Female") and "BaseColor" in image.name and "skin" in spec:
                fairer(image, spec["skin"])
        if "age" in spec:
            age_face(bpy.data.objects["Face"], bpy.data.objects["Eyes"], spec["age"])
        finish_images(tmp)

        load_library()
        rig.animation_data_create()
        author_clips(rig)
        if "cloak" in spec:
            add_cloak(rig, spec["cloak"], tmp)
        if "dress" in spec:
            add_dress(rig, spec["dress"], tmp)
        if "blouse" in spec:
            add_blouse(rig, spec["blouse"], tmp)
        if "headwear" in spec:
            add_headwear(rig, spec["headwear"], tmp)
        if "witch" in spec:
            add_witch(rig, spec["witch"], tmp)
        if "armour" in spec:
            add_armour(spec["armour"], tmp)
        if "styles" in spec:
            add_hair_styles(rig, spec["styles"], tmp)
        clips = {}
        for action in sorted(bpy.data.actions, key=lambda a: a.name):
            clips[action.name] = measure(rig, action)
        use_action(rig, None)
        for action in sorted(bpy.data.actions, key=lambda a: a.name):
            track = rig.animation_data.nla_tracks.new()
            track.name = action.name
            track.strips.new(action.name, int(action.frame_range[0]), action)
            track.mute = True

        meshes = [o for o in bpy.data.objects if o.type == 'MESH']
        # The pack's head is low-poly (a cheek reads as a flat triangle under a lamp): one Catmull-Clark level on the
        # face, before its shapes, so they are authored on the smooth surface (Roadmap, smoother character heads).
        for o in meshes:
            if o.name == "Face":
                subdivide(o)
        add_face_shapes([o for o in meshes if o.name != "Cloak" and o.name != "Hands"
                        and not o.name.startswith(("Dress", "Blouse", "Hair_Loose_Back", "Witch", "Armour", "Hair_Ponytail", "Hair_Braid_Back"))])
        add_body_shapes([o for o in meshes if o.name not in HATS], rig)
        triangles = sum(len(p.vertices) - 2 for o in meshes for p in o.data.polygons)
        path = Path(out_dir) / name
        bpy.ops.export_scene.gltf(filepath=str(path), export_format='GLB', export_animation_mode='NLA_TRACKS',
                                  export_force_sampling=True, export_frame_step=1, export_optimize_animation_size=True,
                                  export_morph=True, export_morph_normal=True, export_morph_animation=False,
                                  export_image_format='AUTO', export_cameras=False,
                                  export_lights=False, export_extras=False)
        if variant_images:
            mime = {".png": "image/png", ".jpg": "image/jpeg"}
            variants = [(variant, {stem: (Path(image.filepath_raw).read_bytes(), mime[Path(image.filepath_raw).suffix])
                                   for stem, image in images})
                        for variant, images in variant_images.items()]
            path.write_bytes(add_material_variants(path.read_bytes(), variants))
        return clips, {"triangles": triangles, "bytes": path.stat().st_size, "nodes": sorted(o.name for o in meshes),
                       "variants": list(spec.get("variants", {}))}

    import tempfile
    report = {"files": {}, "clips": {}}
    if only and Path(report_path).is_file():
        report = json.loads(Path(report_path).read_text(encoding="utf-8"))
    with tempfile.TemporaryDirectory() as tmp:
        for name, spec in CHARACTERS.items():
            if only and name not in only:
                continue
            clips, info = build(name, spec, Path(report_path).parent, tmp)
            report["files"][name] = info
            if name == CLIPS_FROM:
                report["clips"] = clips
    Path(report_path).write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8")


if __name__ == "__main__":
    try:
        import bpy  # noqa: F401  (inside Blender)
    except ImportError:
        sys.exit(main())
    rest = sys.argv[sys.argv.index("--") + 1:]
    in_blender(rest[0], rest[1], rest[2:])
