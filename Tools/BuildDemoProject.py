"""Generates the DemoProject content: scenes, prefabs and procedural sound effects.

The Lua scripts and the HDRI are hand-made assets checked in as-is; everything produced here is
deterministic so regenerating yields identical files. Run from anywhere:

    python Tools/BuildDemoProject.py
"""

import json
import math
import random
import re
import struct
import zlib
import wave
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent / "PropGen"))
from families import catacomb, duel, duel_house, duel_house_stone, duel_stone, manor, manor_grounds, manor_oak, manor_stone, sconce, taproom, taproom_stone  # noqa: E402  (the catacombs', the manor's and the tavern's plans, shared with their models; a sconce's wicks)
from propgen import facade as facade_kit  # noqa: E402  (the facade dressing kit)

ROOT = Path(__file__).resolve().parent.parent / "DemoProject"
ASSETS = ROOT / "Assets"


class Document:
    """Builds a Penumbra scene/prefab document with stable, sequential entity ids."""

    def __init__(self, fmt, first_id=1000):
        self.format = fmt
        self.entities = []
        self.next_id = first_id

    def add(self, name, parent=None, **components):
        entity_id = str(self.next_id)
        self.next_id += 1
        record = {"ID": entity_id, "Components": {"Tag": {"Tag": name}}}
        if parent is not None:
            record["Parent"] = parent
        record["Components"].update(components)
        self.entities.append(record)
        return entity_id

    def set_component(self, entity_id, name, value):
        """Adds (or replaces) a component on an entity already added."""
        for record in self.entities:
            if record["ID"] == entity_id:
                record["Components"][name] = value
                return
        raise KeyError(entity_id)

    def name_of(self, entity_id):
        """The Tag of the entity with that id (None when there is none)."""
        for record in self.entities:
            if record["ID"] == entity_id:
                return record["Components"]["Tag"]["Tag"]
        return None

    def save(self, path):
        path = ASSETS / path
        path.parent.mkdir(parents=True, exist_ok=True)
        document = {"Format": self.format, "Version": 1, "Entities": self.entities}
        path.write_text(json.dumps(document, indent=2) + "\n", encoding="utf-8")


def transform(position=(0, 0, 0), rotation=(0, 0, 0), scale=(1, 1, 1)):
    return {"Translation": list(position), "Rotation": list(rotation), "Scale": list(scale)}


def material(color, roughness=0.8, metallic=0.0, emissive=0.0, emissive_color=(1, 1, 1), translucent=False):
    return {"BaseColor": list(color) + ([1.0] if len(color) == 3 else []), "Roughness": roughness, "Metallic": metallic,
            "EmissiveIntensity": emissive, "EmissiveColor": list(emissive_color), "Translucent": translucent}


def box(doc, name, position, size, color, parent=None, emissive=0.0, emissive_color=(1, 1, 1), collider=True, roughness=0.85,
        surface=None, mat=None):
    components = {
        "Transform": transform(position, scale=size),
        "Mesh": {"Mesh": "builtin:cube"},
        "Material": mat or material(color, roughness=roughness, emissive=emissive, emissive_color=emissive_color),
    }
    if collider:
        components["BoxCollider"] = {"HalfExtents": [0.5, 0.5, 0.5]}
    if surface:
        components["Surface"] = SURFACES[surface]
    return doc.add(name, parent, **components)


# Floor materials and how they change footsteps and impacts (loudness levels, 0-10 scale; see
# Scripts/AI/Noises.lua). Floors are thin collider boxes laid over the ground.
SURFACES = {
    "Stone": {"Material": "Stone", "NoiseModifier": 0.0},
    "Carpet": {"Material": "Carpet", "NoiseModifier": -2.0},
    "Grass": {"Material": "Grass", "NoiseModifier": -1.0},
    "Moss": {"Material": "Moss", "NoiseModifier": -3.0},
    "Wood": {"Material": "Wood", "NoiseModifier": 0.5},
    "Gravel": {"Material": "Gravel", "NoiseModifier": 0.0},  # as loud as stone for now (AudioGen brief: noise levels unchanged)
    "Metal": {"Material": "Metal", "NoiseModifier": 2.5},
}
SURFACE_COLORS = {"Carpet": (0.35, 0.08, 0.07), "Grass": (0.12, 0.2, 0.08), "Moss": (0.1, 0.17, 0.09),
                  "Wood": (0.32, 0.22, 0.13), "Metal": (0.3, 0.32, 0.34), "Gravel": (0.34, 0.31, 0.27)}


def floor_patch(doc, name, surface, center, size):
    """A walkable floor of another material, 2 cm thick, over the ground."""
    x, z = center
    w, d = size
    return box(doc, name, (x, 0.01, z), (w, 0.02, d), SURFACE_COLORS[surface], surface=surface,
               roughness=0.35 if surface == "Metal" else 0.9)


def noisy_object(doc, name, position, size, material, loudness, sound, color):
    """A small dynamic object that makes noise when it falls or is knocked over."""
    return doc.add(name, Transform=transform(position, scale=size), Mesh={"Mesh": "builtin:cylinder" if material == "Metal" else "builtin:cube"},
                   Material=material_of(color, material), BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]},
                   RigidBody={"Type": "Dynamic", "Mass": 2.0 if material == "Metal" else 4.0, "Friction": 0.5},
                   Surface={"Material": material, "NoiseModifier": SURFACES[material]["NoiseModifier"],
                            "ImpactLoudness": loudness, "ImpactSound": sound})


def material_of(color, surface):
    return material(color, roughness=0.3 if surface == "Metal" else 0.85, metallic=0.8 if surface == "Metal" else 0.0)


# --------------------------------------------------------------------------------------------
# Prefabs
# --------------------------------------------------------------------------------------------

def flame_shadows(always):
    """A flame's shadow map: at every quality level, or from High up only (PointLightComponent::HighShadows)."""
    return {"CastShadows": True} if always else {"CastShadows": False, "HighShadows": True}


def torch_prefab_entities(doc, position=(0, 0, 0), parent=None, shadows=False, name="Torch", light=None):
    """Wall torch: a post plus a flame child (flickering light, emissive, continuous fire)."""
    post = doc.add(name, parent,
                   Transform=transform(position),
                   StimResponse={"Rules": [
                       {"Stim": "Water", "Threshold": 0.3, "Once": False, "Actions": [
                           {"Type": "DisableLights"},
                           {"Type": "PlaySound", "Asset": "Audio/Hiss.wav", "Value": 0.7},
                           {"Type": "SpawnPrefab", "Asset": "Prefabs/Steam.pprefab"}]},
                       {"Stim": "Fire", "Threshold": 0.3, "Once": False, "Actions": [
                           {"Type": "EnableLights"}]}]})
    doc.add("Pole", post, Transform=transform((0, 0.6, 0), scale=(0.08, 1.2, 0.08)),
            Mesh={"Mesh": "builtin:cylinder", **({"CastShadows": False} if light else {})}, Material=material((0.25, 0.16, 0.1)),
            BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]})
    doc.add("Wrap", post, Transform=transform((0, 1.22, 0), scale=(0.13, 0.16, 0.13)),
            Mesh={"Mesh": "builtin:cylinder", "CastShadows": False}, Material=material((0.08, 0.06, 0.04), roughness=1.0))
    doc.add("Flame", post, Transform=transform((0, 1.28, 0)),
            Flame={"Height": 0.5, "Radius": 0.11, "Intensity": 4.5},
            PointLight={"Color": [1.0, 0.55, 0.25], "Intensity": 11.0, "Range": 10.0, "Flicker": 0.18, **flame_shadows(shadows), **(light or {})},
            StimSource={"Stim": "Fire", "Delivery": "Continuous", "Radius": 0.5, "Intensity": 1.0},
            # A generous sensor around the flame: arrows aimed at it register a hit (sensors never block sight).
            SphereCollider={"Radius": 1.2}, RigidBody={"Type": "Static", "IsTrigger": True})
    return post


def arrow_target(emissive=0.0):
    """Guards can see an arrow in flight: a thin shaft judged by the same contrast model as the player
    (a burning one glows). Seen, it sends them to where it was shot from."""
    return {"Kind": "Projectile", "SilhouettePoints": [[0, 0, -0.3], [0, 0, 0], [0, 0, 0.3]], "Radius": 0.04,
            "Reflectance": 0.25, "Emissive": emissive}


def bolt(doc, arrow, color, emissive, light=None):
    """The crossbow bolt's look (it flies along -Z): a wooden shaft, an iron head and two crossed
    fletchings in the bolt's colour. The fletchings glow a little so the flight can be followed in
    the dark. Visual only: the arrow's physics is the small sphere on the root."""
    wood = material((0.32, 0.22, 0.12), roughness=0.9)
    doc.add("Shaft", arrow, Transform=transform(rotation=(90, 0, 0), scale=(0.022, 0.55, 0.022)),
            Mesh={"Mesh": "builtin:cylinder", "CastShadows": False}, Material=wood)
    doc.add("Head", arrow, Transform=transform((0, 0, -0.3), scale=(0.04, 0.04, 0.09)),
            Mesh={"Mesh": "builtin:sphere", "CastShadows": False}, Material=material((0.55, 0.55, 0.58), roughness=0.35, metallic=0.9))
    fletching = material(color, emissive=emissive, emissive_color=color)
    for index, size in enumerate(((0.1, 0.006, 0.13), (0.006, 0.1, 0.13))):
        doc.add(f"Fletching{index + 1}", arrow, Transform=transform((0, 0, 0.21), scale=size),
                Mesh={"Mesh": "builtin:cube", "CastShadows": False}, Material=fletching)
    if light:
        doc.add("Glow", arrow, Transform=transform((0, 0, -0.3)),
                PointLight={"Color": list(light), "Intensity": 4.0, "Range": 5.0, "Flicker": 0.2})


def build_prefabs():
    doc = Document("PenumbraPrefab")
    torch_prefab_entities(doc)
    doc.save("Prefabs/Torch.pprefab")

    # The plain bolt (Pierce: it wounds only what it hits, no splash), the water and the fire bolt (Scripts/Arrow.lua;
    # `burst`: the sound of the special bolt's glass vial, Noises.bursts; none: the struck surface's sound).
    for name, stim, color, light, splash, burst in (("PlainArrow", "Pierce", (0.6, 0.6, 0.6), None, 0.0, ""),
                                                    ("WaterArrow", "Water", (0.3, 0.6, 1.0), None, 1.0, "Water"),
                                                    ("FireArrow", "Fire", (1.0, 0.45, 0.1), (1.0, 0.5, 0.2), 1.0, "Fire")):
        doc = Document("PenumbraPrefab")
        arrow = doc.add(name,
                        Transform=transform(scale=(1, 1, 1)),
                        SphereCollider={"Radius": 0.06},
                        RigidBody={"Type": "Dynamic", "Mass": 0.1, "GravityFactor": 0.3, "ContinuousCollision": True,
                                   "TransparentToSight": True},
                        StimSource={"Stim": stim, "Delivery": "Contact", "Intensity": 1.0, "Radius": splash, "DestroyOnContact": True},
                        PerceptionTarget=arrow_target(emissive=1.5 if light else 0.0),
                        Script={"Script": "Scripts/Arrow.lua", "Properties": {"burst": burst}})
        bolt(doc, arrow, color, 4.0 if light else 1.5, light)
        doc.save(f"Prefabs/{name}.pprefab")

    # Gas arrow: bursts into a sleeping-gas cloud where it lands (Scripts/GasArrow.lua).
    doc = Document("PenumbraPrefab")
    arrow = doc.add("GasArrow", Transform=transform(), SphereCollider={"Radius": 0.06},
                    RigidBody={"Type": "Dynamic", "Mass": 0.1, "GravityFactor": 0.3, "ContinuousCollision": True,
                               "TransparentToSight": True},
                    PerceptionTarget=arrow_target(emissive=0.3),
                    Script={"Script": "Scripts/GasArrow.lua"})
    bolt(doc, arrow, (0.4, 0.9, 0.3), 1.5)
    doc.save("Prefabs/GasArrow.pprefab")
    # Moss arrow: a patch of moss where it lands on a floor (Scripts/MossArrow.lua).
    doc = Document("PenumbraPrefab")
    arrow = doc.add("MossArrow", Transform=transform(), SphereCollider={"Radius": 0.06},
                    RigidBody={"Type": "Dynamic", "Mass": 0.1, "GravityFactor": 0.3, "ContinuousCollision": True,
                               "TransparentToSight": True},
                    PerceptionTarget=arrow_target(),
                    Script={"Script": "Scripts/MossArrow.lua"})
    bolt(doc, arrow, (0.3, 0.5, 0.2), 0.8)
    doc.save("Prefabs/MossArrow.pprefab")
    # The patch: a 2 m disc of moss, 2 cm thick, footsteps on it near silent. Kinematic, so it does
    # not trigger a navmesh rebuild; transparent to sight like any floor covering.
    doc = Document("PenumbraPrefab")
    doc.add("MossPatch", Transform=transform(scale=(2.0, 0.02, 2.0)),
            Mesh={"Mesh": "builtin:cylinder"}, Material=material(SURFACE_COLORS["Moss"], roughness=1.0),
            BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]},
            RigidBody={"Type": "Kinematic", "TransparentToSight": True},
            Surface=SURFACES["Moss"])
    doc.save("Prefabs/MossPatch.pprefab")

    # The cloud: a continuous Gas stim for a few seconds (NPCs with a Gas -> Knockout rule fall
    # asleep in it) and a soft greenish mist with no edge: a sphere fog volume, drawn by the volumetric
    # fog and seen through by guards the same way (Scene/FogUtils.h). Through its middle it hides as
    # much as the smoke it replaces (optical depth 1.5: half the density over the 5 m chord is lost to
    # the soft falloff, so twice the density); its faint glow shows it in the dark. It fades in, thins
    # over its last two seconds and is gone (the stim with it) after six.
    doc = Document("PenumbraPrefab")
    doc.add("GasCloud", Transform=transform(),
            StimSource={"Stim": "Gas", "Delivery": "Continuous", "Radius": 2.5, "Intensity": 1.0},
            FogVolume={"Mode": "Add", "Shape": "Sphere", "HalfExtents": [2.5, 1.8, 2.5], "Density": 0.6,
                       "EdgeFade": 1.8, "Color": [0.55, 1.0, 0.45], "Glow": 0.08, "Lifetime": 6.0})
    doc.save("Prefabs/GasCloud.pprefab")

    doc = Document("PenumbraPrefab")
    doc.add("PowderKeg",
            Transform=transform(scale=(0.7, 0.9, 0.7)),
            Mesh={"Mesh": "builtin:cylinder"}, Material=material((0.35, 0.2, 0.1)),
            BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]},
            StimResponse={"Rules": [{"Stim": "Fire", "Threshold": 0.5, "Once": True, "Actions": [
                {"Type": "EmitStim", "Asset": "Fire", "Value": 1.0, "Radius": 3.5},
                {"Type": "RadialImpulse", "Value": 40.0, "Radius": 5.0},
                {"Type": "EmitNoise", "Value": 10.0, "Asset": "Explosion"},
                {"Type": "PlaySound", "Asset": "Audio/Explosion.wav", "Value": 1.0},
                {"Type": "SpawnPrefab", "Asset": "Prefabs/Smoke.pprefab"},
                {"Type": "Destroy"}]}]})
    doc.save("Prefabs/PowderKeg.pprefab")

    for name, radius, density, lifetime in (("Smoke", 3.0, 0.9, 12.0), ("Steam", 1.2, 0.6, 3.0)):
        doc = Document("PenumbraPrefab")
        doc.add(name, Transform=transform(), SmokeVolume={"Radius": radius, "Density": density, "Lifetime": lifetime})
        doc.save(f"Prefabs/{name}.pprefab")


# --------------------------------------------------------------------------------------------
# Characters
# --------------------------------------------------------------------------------------------

# Skinned, animated characters (Quaternius, CC0; see Models/Characters/README.md): one file carries several
# outfits, hair styles and parts, each character hides the ones it does not wear. Thief.glb: the thief in the
# ranger's outfit in dark, earthy colours, a black hood and a black cloak. Male.glb: the ranger's outfit in the watch's livery (with a pauldron and a hood) and the
# peasant's clothes, three hair styles and a beard. Female.glb: the ranger's outfit (pauldrons, a hood) and the
# peasant's dress, three hair styles. Headwear (Male.glb and Female.glb, modelled by ImportCharacters.py): a felt hat
# (Hat_Felt), a wool cap (Hat_Cap) and, on the men, the watch's kettle helmet (Helmet_Kettle); under them the hair is
# Hair_Under_<style> (the style trimmed below the hats' rims) instead of the style itself.
MALE_PARTS = ["Ranger_Acc_Pauldron", "Ranger_Arms", "Ranger_Arms_Bracer", "Ranger_Body", "Ranger_Body_Belt_1",
              "Ranger_Body_Belt_2", "Ranger_Feet_Boots", "Ranger_Head_Hood", "Ranger_Legs", "Peasant_Arms", "Peasant_Body",
              "Peasant_Feet", "Peasant_Legs", "Hair_SimpleParted", "Hair_Buzzed", "Hair_Beard", "Hat_Felt", "Hat_Cap",
              "Helmet_Kettle", "Hair_Under_SimpleParted", "Hair_Under_Buzzed", "Armour_Gambeson", "Armour_Breastplate", "Cloak", "Hair_Tonsure",
              "Hair_Ponytail"]


def male(*wearing):
    """Male.glb showing the parts whose names start with one of `wearing` (and the face, always)."""
    return ("Male.glb", [part for part in MALE_PARTS if not part.startswith(wearing)])


THIEF_PARTS = ["Cloak", "Ranger_Arms", "Ranger_Arms_Bracer", "Ranger_Body", "Ranger_Body_Belt_1", "Ranger_Body_Belt_2",
               "Ranger_Feet_Boots", "Ranger_Head_Hood", "Ranger_Legs"]
THIEF = ("Thief.glb", [])
# A watchman: a quilted gambeson in place of the livery's tunic (E3), the livery's sleeves, the watch's kettle helmet over short hair, a beard.
WATCHMAN = male("Ranger_Arms", "Ranger_Feet", "Ranger_Legs", "Helmet_Kettle", "Hair_Under_SimpleParted", "Hair_Beard",
                "Armour_Gambeson")
# The sergeant of the watch: a steel breastplate over the livery (E3), the pauldron and the hood up.
KNIGHT = male("Ranger_Acc", "Ranger_Arms", "Ranger_Body", "Ranger_Feet", "Ranger_Legs", "Ranger_Head_Hood",
              "Armour_Breastplate")
# The cook, servants and the innkeeper: peasant's clothes, a red wool cap over buzzed hair.
COOK = male("Peasant", "Hat_Cap", "Hair_Under_Buzzed")
# A townsman in a felt hat.
TOWNSMAN_HAT = male("Peasant", "Hat_Felt", "Hair_Under_SimpleParted")
FEMALE_PARTS = ["Ranger_Acc_Pauldrons", "Ranger_Arms", "Ranger_Arms_Bracer", "Ranger_Body", "Ranger_Body_Belt_1",
                "Ranger_Body_Belt_2", "Ranger_Feet", "Ranger_Head_Hood", "Ranger_Legs", "Peasant_Arms", "Peasant_Gloves",
                "Peasant_Body", "Peasant_Feet", "Peasant_Shafts", "Peasant_Legs", "Hands", "Dress_Bodice", "Dress_Sleeves",
                "Dress_Skin", "Dress_Overskirt", "Dress_Underskirt", "Dress_Belt", "Blouse_Body", "Blouse_Sleeves",
                "Blouse_Skirt", "Blouse_Sash", "Hair_Long", "Hair_Braid", "Hair_Loose", "Hair_Loose_Back", "Hair_Buns",
                "Hair_BuzzedFemale", "Hat_Felt", "Hat_Cap", "Hair_Under_Long", "Hair_Under_BuzzedFemale", "Cloak", "Hair_Ponytail",
                "Hair_Braid_Back"]


def female(*wearing):
    """Female.glb showing the parts whose names start with one of `wearing` (and the face, always)."""
    return ("Female.glb", [part for part in FEMALE_PARTS if not part.startswith(wearing)])


# The maid as the owner's photo has her (2026-12-04): a green linen dress to mid-calf over a cream underdress to the
# ankles, a braided cord at the waist, bare hands, shoes, long hair and a braid over the shoulder. The townswomen: the
# peasant's tunic over leggings, gloves and boots; a woman at the tavern lets her hair down.
MAID = female("Dress", "Hands", "Peasant_Feet", "Peasant_Legs", "Hair_Long", "Hair_Braid")
TOWNSWOMAN = female("Peasant", "Hair_Long")
# The woman in white, after the owner's second photo (2026-12-04): a loose white linen blouse with full sleeves, a long
# black skirt under a wide black sash, stockings and shoes, long wavy chestnut hair down her back (the neck's skin is
# the maid's dress's, which the blouse covers but for the neck).
WOMAN_IN_WHITE = female("Blouse", "Hands", "Peasant_Feet", "Peasant_Legs", "Hair_Loose", "Dress_Skin")
# E5's hair styles: a lay brother's tonsure (the short crop, its crown shaved), a townswoman's braid down the back
# (her hair drawn back, plaited, a leather band at each end) and the ponytails (drawn back, tied with a band).
LAY_BROTHER = male("Peasant", "Hair_Tonsure")
# The tavern's barmaid (the owner, 2026-12-16): stout (the Body_Stout shape, her face "barmaid"), the peasant's tunic
# with bare hands, her hair up in buns.
BARMAID = female("Peasant_Arms", "Peasant_Body", "Peasant_Feet", "Peasant_Shafts", "Peasant_Legs", "Hands", "Hair_Buns")
BRAIDED_TOWNSWOMAN = female("Peasant", "Hair_BuzzedFemale", "Hair_Braid_Back")
# The forest witch, after the owner's photo 3 (2026-12-05): her own file (Witch.glb, ImportCharacters.py add_witch), an
# olive dress with burlap cuffs, a long skirt under a ragged overskirt, a dark shawl, a deep grey-green hood over grey
# hair, a rust scarf; bare hands, shoes. She carries her staff with its glowing lantern (kit_of).
WITCH_PARTS = ["Peasant_Arms", "Peasant_Gloves", "Peasant_Feet", "Peasant_Shafts", "Peasant_Legs", "Hands", "Hair_Long",
               "Witch_Dress", "Witch_Sleeves", "Witch_Cuffs", "Witch_Skirt", "Witch_Overskirt", "Witch_Cord", "Witch_Shawl", "Witch_Hood",
               "Witch_Scarf"]
WITCH = ("Witch.glb", [part for part in WITCH_PARTS
                       if not part.startswith(("Witch", "Hands", "Hair_Long", "Peasant_Feet", "Peasant_Legs"))])
# Every character file's parts (Mesh.HiddenNodes hides the ones a look does not wear).
PARTS = {"Male.glb": MALE_PARTS, "Female.glb": FEMALE_PARTS, "Thief.glb": THIEF_PARTS, "Witch.glb": WITCH_PARTS}
# Hoods over the peasant's clothes: townsfolk out at night.
# Townsfolk out at night: the hood up and a wool cloak to below the knees (E4).
HOODED_TOWNSMAN = male("Peasant", "Ranger_Head_Hood", "Cloak")
HOODED_TOWNSWOMAN = female("Peasant", "Ranger_Head_Hood", "Cloak")

# The wardrobe: every look a character file can be dressed in (the character lab's Wardrobe tab), name -> character.
# Written to Scripts/AI/Wardrobe.lua as, per file, its parts and each look's shown parts.
WARDROBE = {
    "thief": THIEF,
    "thief, cloak off": ("Thief.glb", ["Cloak"]),
    "watchman": WATCHMAN,
    "watchman, no gambeson": male("Ranger_Arms", "Ranger_Body", "Ranger_Feet", "Ranger_Legs", "Helmet_Kettle",
                                  "Hair_Under_SimpleParted", "Hair_Beard"),
    "watchman, bare-headed": male("Ranger_Arms", "Ranger_Body", "Ranger_Feet", "Ranger_Legs", "Hair_SimpleParted",
                                  "Hair_Beard"),
    "sergeant": KNIGHT,
    "cook": COOK,
    "townsman, hooded": HOODED_TOWNSMAN,
    "townsman, hooded, no cloak": male("Peasant", "Ranger_Head_Hood"),
    "townsman, felt hat": TOWNSMAN_HAT,
    "ranger": male("Ranger_Arms", "Ranger_Body", "Ranger_Feet", "Ranger_Legs", "Hair_SimpleParted"),
    "maid": MAID,
    "townswoman": TOWNSWOMAN,
    "woman in white": WOMAN_IN_WHITE,
    "townswoman, braid down the back": BRAIDED_TOWNSWOMAN,
    "townswoman, ponytail": female("Peasant", "Hair_BuzzedFemale", "Hair_Ponytail"),
    "townsman, ponytail": male("Peasant", "Hair_Buzzed", "Hair_Ponytail"),
    "lay brother": LAY_BROTHER,
    "townswoman, hooded": HOODED_TOWNSWOMAN,
    "townswoman, hooded, no cloak": female("Peasant", "Ranger_Head_Hood"),
    "townswoman, felt hat": female("Peasant", "Hat_Felt", "Hair_Under_Long"),
    "townswoman, cap": female("Peasant", "Hat_Cap", "Hair_Under_Long"),
    "huntress": female("Ranger_Arms", "Ranger_Body", "Ranger_Feet", "Ranger_Legs", "Hair_Buns"),
    "huntress, hooded": female("Ranger", "Hair_BuzzedFemale"),
    "barmaid": BARMAID,
    "witch": WITCH,
    "witch, hood down": ("Witch.glb", WITCH[1] + ["Witch_Hood"]),
}

# The cast: every character of the game, one entry each (the character gallery: Tools/AssetLibrary's Characters tab,
# the character lab's Cast tab and its second row, docs/art/characters). A character is a look (what it wears), a
# face (Scripts/AI/Faces.lua: the one it shows in the gallery; in the levels every extra gets the face face_of gives
# its name), what it carries (kit_of, a lantern) and free attributes, which the owner adds as the game needs them
# ({"name": "value"}: shown in the gallery and the lab, written to Scripts/AI/Cast.lua for scripts). Changing a look
# here changes it in every level that uses it; the gallery's pictures follow after Turnarounds.jsonl is run.
CAST = [
    {"id": "thief", "name": "the thief", "look": THIEF, "face": "plain",
     "role": "The player: a master thief in dark, earthy clothes, a black hood and a black cloak.",
     "source": "Quaternius ranger (CC0), recoloured and cloaked by script (#67)", "attributes": {}},
    {"id": "watchman", "name": "a watchman", "look": WATCHMAN, "face": "broad", "lantern": True,
     "role": "The town watch on patrol: a quilted gambeson over the slate-blue livery, a kettle helmet, a sword, a "
             "lantern at night.",
     "source": "Quaternius ranger (CC0) in the livery's colours; the helmet (E2) and the gambeson (E3) modelled by script",
     "attributes": {}},
    {"id": "sergeant", "name": "the sergeant of the watch", "look": KNIGHT, "face": "stern",
     "role": "Leads the watch: a steel breastplate over the livery, a pauldron and the hood up, a sword.",
     "source": "Quaternius ranger (CC0) in the livery's colours; the breastplate modelled by script (E3)", "attributes": {}},
    {"id": "cook", "name": "the cook", "look": COOK, "face": "heavy",
     "role": "The manor's cook in a red wool cap; servants, scullions and innkeepers wear the same.",
     "source": "Quaternius peasant (CC0); the cap modelled by script (E2)", "attributes": {}},
    {"id": "maid", "name": "the maid", "look": MAID, "face": "round",
     "role": "The manor's maid: a green linen dress over a cream one, a cord belt, a braid.",
     "source": "The owner's photo 1 (2026-12-04), modelled by script (#70)", "attributes": {}},
    {"id": "townswoman", "name": "a townswoman", "look": TOWNSWOMAN, "face": "gaunt",
     "role": "Townsfolk: the peasant's tunic over leggings, gloves and boots, long hair.",
     "source": "Quaternius peasant (CC0) on the female body", "attributes": {}},
    {"id": "townsman_hooded", "name": "a townsman, hooded", "look": HOODED_TOWNSMAN, "face": "beaky",
     "role": "Townsfolk out at night, the hood up, a brown wool cloak to below the knees.",
     "source": "Quaternius peasant and ranger hood (CC0); the cloak modelled by script (E4)", "attributes": {}},
    {"id": "townswoman_hooded", "name": "a townswoman, hooded", "look": HOODED_TOWNSWOMAN, "face": "plain",
     "role": "Townsfolk out at night, the hood up, a moss-grey wool cloak to below the knees.",
     "source": "Quaternius peasant and ranger hood (CC0) on the female body; the cloak modelled by script (E4)",
     "attributes": {}},
    {"id": "townsman_hat", "name": "a townsman in a felt hat", "look": TOWNSMAN_HAT, "face": "gaunt",
     "role": "Not in a level yet: townsfolk by day, the peasant's clothes and a broad felt hat.",
     "source": "Quaternius peasant (CC0); the hat modelled by script (E2)", "attributes": {}},
    {"id": "woman_in_white", "name": "the woman in white", "look": WOMAN_IN_WHITE, "face": "plain",
     "role": "Not in a level yet: a loose white blouse, a long black skirt under a sash, long wavy hair.",
     "source": "The owner's photo 2 (2026-12-04), modelled by script (#71)", "attributes": {}},
    {"id": "witch", "name": "the forest witch", "look": WITCH, "face": "crone",
     "role": "Not in a level yet: an old woman of the woods in a deep hood, a shawl and ragged skirts, a staff with a "
             "glowing lantern.",
     "source": "The owner's photo 3 (2026-12-05), modelled by script; the staff by PropGen", "attributes": {}},
    {"id": "lay_brother", "name": "a lay brother", "look": LAY_BROTHER, "face": "gaunt",
     "role": "Not in a level yet: a monastery's lay brother in plain clothes, the crown of his head shaved (a tonsure).",
     "source": "Quaternius peasant and short crop (CC0); the tonsure cut by script (E5)", "attributes": {}},
    {"id": "barmaid", "name": "the barmaid", "look": BARMAID, "face": "barmaid",
     "role": "Keeps the tavern's bar: a stout, rosy woman in the peasant's tunic, her hair up, her sleeves rolled.",
     "source": "Quaternius peasant (CC0) on the female body; the stout body shaped by script (Body_Stout)",
     "attributes": {}},
    {"id": "townswoman_braid", "name": "a townswoman with a braid", "look": BRAIDED_TOWNSWOMAN, "face": "plain",
     "role": "Not in a level yet: townsfolk, her hair drawn back into a braid down her back, tied with leather.",
     "source": "Quaternius peasant (CC0) on the female body; the braid modelled by script (E5)", "attributes": {}},
]
CAST_ROW_Z = -12.0  # the character lab's second row, the cast, behind the figures
CAST_SPACING = 2.5
# The gallery's pictures: the figure turned to each yaw (180 faces the camera), shot from the front, 2:3.
CAST_VIEWS = (("front", 180.0), ("three_quarter", 135.0), ("side", 90.0), ("back", 0.0))
CAST_SHOT = {"width": 400, "height": 600, "fov": 30.0, "distance": 4.2, "height_m": 0.95}


STUDIO_SPACING = 6.0  # the character studio: far enough apart that no neighbour stands in a picture


def cast_x(index):
    return (index - (len(CAST) - 1) / 2) * CAST_SPACING


def build_character_studio():
    """The character studio (Scenes/CharacterStudio.pscene): where the gallery's pictures are taken
    (docs/art/characters/Turnarounds.jsonl). Every cast member as in the lab's second row, 6 m apart, under a warm key
    light, a cool fill and a rim light, on stone, no fog, no player and no panel in the picture."""
    doc = Document("PenumbraScene")
    add_environment(doc, ambient=0.1, map_intensity=0.4, fog=0.0, moon=0.2)
    width = STUDIO_SPACING * len(CAST) + 10
    box(doc, "Ground", (width / 2 - 8, -0.5, 0), (width, 1, 20), (0.3, 0.3, 0.32), surface="Stone")
    # A dark backdrop behind them: the night sky's bright lamps would bloom over the figures.
    box(doc, "Backdrop", (width / 2 - 8, 4.0, -3.0), (width, 9, 0.5), (0.06, 0.06, 0.07))
    for index, member in enumerate(CAST):
        x = index * STUDIO_SPACING
        figure = doc.add(f"Studio_{member['id']}", Transform=transform((x, 0, 0), (0, 180, 0)))
        character_model(doc, figure, member["look"], lantern=member.get("lantern", False), face=member["face"])
        for name, offset, colour, intensity in (("Key", (-1.6, 2.6, 2.2), (1.0, 0.9, 0.78), 14.0),
                                                ("Fill", (1.8, 1.4, 1.8), (0.75, 0.82, 1.0), 5.0),
                                                ("Rim", (0.4, 2.4, -2.0), (0.9, 0.9, 1.0), 9.0)):
            doc.add(f"Studio_{member['id']}_{name}", Transform=transform((x + offset[0], offset[1], offset[2])),
                    PointLight={"Color": list(colour), "Intensity": intensity, "Range": 6.0, "Flicker": 0.0,
                                "CastShadows": name == "Key"})
    doc.add("Camera", Transform=transform((0, 1.0, 4.2)), Camera={"VerticalFOV": 30.0, "NearClip": 0.05, "FarClip": 200.0})
    doc.save("Scenes/CharacterStudio.pscene")


def cast_kit(member):
    """What a cast member carries, as words for the gallery."""
    where = {"hip_r": "right hip", "hip_l": "left hip", "staff": "right hand"}
    kit = [f"{prop.replace('_', ' ')} ({where.get(socket, socket)})" for prop, socket in kit_of(member["look"])]
    return kit + (["lantern (held up)"] if member.get("lantern") else [])


def cast_usage():
    """{cast id: ["Scenes/<scene>: <entity>", ...]}: where every look stands in the levels (the labs, the studio and the stress test left out)."""
    looks = {(member["look"][0], tuple(sorted(member["look"][1]))): member["id"] for member in CAST}
    used = {member["id"]: [] for member in CAST}
    for path in sorted((ASSETS / "Scenes").glob("*.pscene")):
        if path.stem.endswith(("Lab", "Studio")) or path.stem in ("FeatureTest", "Stress"):
            continue
        entities = json.loads(path.read_text(encoding="utf-8"))["Entities"]
        names = {e["ID"]: e["Components"]["Tag"]["Tag"] for e in entities}
        for entity in entities:
            mesh = entity["Components"].get("Mesh", {})
            if not mesh.get("Mesh", "").startswith("Models/Characters/"):
                continue
            key = (mesh["Mesh"].split("/")[-1], tuple(sorted(mesh.get("HiddenNodes", []))))
            if key in looks:
                used[looks[key]].append(f"Scenes/{path.name}: {names.get(entity.get('Parent'), '?')}")
    return used


def lua_string(text):
    return '"' + str(text).replace("\\", "\\\\").replace('"', '\\"') + '"'


def write_cast():
    """The cast for the lab (Scripts/AI/Cast.lua), for the asset library (docs/art/characters/cast.json) and the
    engine commands that shoot every cast member from four sides (docs/art/characters/Turnarounds.jsonl)."""
    used = cast_usage()
    art = ROOT.parent / "docs" / "art" / "characters"
    art.mkdir(parents=True, exist_ok=True)
    records = []
    for index, member in enumerate(CAST):
        file, hidden = member["look"]
        parts = PARTS[file]
        records.append({
            "id": member["id"], "name": member["name"], "role": member["role"], "file": file,
            "wears": [part for part in parts if part not in hidden], "face": member["face"], "kit": cast_kit(member),
            "source": member["source"], "attributes": member["attributes"], "used_in": used[member["id"]],
            "lab": {"entity": f"Cast_{member['id']}", "position": [cast_x(index), 0.0, CAST_ROW_Z]},
            "studio": {"entity": f"Studio_{member['id']}", "position": [index * STUDIO_SPACING, 0.0, 0.0]},
            "views": {view: f"docs/art/characters/turnarounds/{member['id']}_{view}.png" for view, _ in CAST_VIEWS}})
    (art / "cast.json").write_text(json.dumps({"cast": records}, indent=2) + "\n", encoding="utf-8")

    lines = ["-- Written by Tools/BuildDemoProject.py (CAST): do not edit. Every character of the game, in order: what it",
             "-- wears, its face, what it carries, where it stands in the levels and the owner's attributes.", "return {"]
    for record in records:
        attributes = ", ".join(f"{{ {lua_string(k)}, {lua_string(v)} }}" for k, v in record["attributes"].items())
        lines += [f"    {{ id = {lua_string(record['id'])}, name = {lua_string(record['name'])}, file = {lua_string(record['file'])},",
                  f"      entity = {lua_string(record['lab']['entity'])}, face = {lua_string(record['face'])},",
                  f"      role = {lua_string(record['role'])},",
                  f"      source = {lua_string(record['source'])},",
                  "      kit = { " + ", ".join(lua_string(k) for k in record["kit"]) + " },",
                  "      used_in = { " + ", ".join(lua_string(u) for u in record["used_in"]) + " },",
                  "      attributes = {" + (f" {attributes} " if attributes else "") + "} },"]
    lines.append("}")
    (ASSETS / "Scripts" / "AI" / "Cast.lua").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")

    shot = CAST_SHOT
    commands = ["# The character gallery's pictures (Tools/BuildDemoProject.py writes this file; do not edit): every cast",
                "# member in the character studio (Scenes/CharacterStudio.pscene), turned to four sides.",
                "# PenumbraEditor --headless --exec docs/art/characters/Turnarounds.jsonl --project DemoProject",
                json.dumps({"cmd": "scene.open", "path": "Scenes/CharacterStudio.pscene"}),
                json.dumps({"cmd": "play"}),
                json.dumps({"cmd": "simulate", "frames": 30})]
    for record in records:
        x, _, z = record["studio"]["position"]
        camera = {"position": [x, shot["height_m"], z + shot["distance"]], "target": [x, shot["height_m"], z], "fov": shot["fov"]}
        for view, yaw in CAST_VIEWS:
            commands += [json.dumps({"cmd": "entity.set", "name": record["studio"]["entity"],
                                     "components": {"Transform": {"Rotation": [0.0, yaw, 0.0]}}}),
                         json.dumps({"cmd": "simulate", "frames": 2}),
                         json.dumps({"cmd": "render.screenshot", "path": record["views"][view], "width": shot["width"],
                                     "height": shot["height"], "camera": camera})]
        commands.append(json.dumps({"cmd": "entity.set", "name": record["studio"]["entity"],
                                    "components": {"Transform": {"Rotation": [0.0, 180.0, 0.0]}}}))
    (art / "Turnarounds.jsonl").write_text("\n".join(commands) + "\n", encoding="utf-8")


def write_wardrobe_lua():
    parts = PARTS
    lines = ["-- Written by Tools/BuildDemoProject.py (WARDROBE): do not edit. Per character file: its parts (mesh nodes a",
             "-- character shows or hides, Mesh.HiddenNodes) and the looks it can wear, each the parts it shows.", "return {"]
    for file in sorted(parts):
        lines.append(f'    ["{file}"] = {{')
        lines.append("        parts = { " + ", ".join(f'"{part}"' for part in parts[file]) + " },")
        lines.append("        looks = {")
        for look in sorted(WARDROBE):
            model, hidden = WARDROBE[look]
            if model == file:
                shown = ", ".join(f'"{part}"' for part in parts[file] if part not in hidden)
                lines.append(f'            ["{look}"] = {{ {shown} }},')
        lines.append("        },")
        lines.append("    },")
    lines.append("}")
    (ASSETS / "Scripts" / "AI" / "Wardrobe.lua").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")


# Faces: weights of the character files' face shapes (morph targets, Tools/ImportCharacters.py FACE_SHAPES). Each
# character gets one by its entity's name (face_of), so every guard and servant looks a little different and the same
# in every build; the thief keeps his own. Written to Scripts/AI/Faces.lua (the character lab's Faces tab).
FACES = {
    "plain": {},
    "broad": {"Jaw_Wide": 0.8, "Head_Wide": 0.5, "Brow_Heavy": 0.4},
    "gaunt": {"Cheeks_Hollow": 1.0, "Face_Long": 0.7, "Head_Narrow": 0.5, "Nose_Big": 0.3},
    "heavy": {"Cheeks_Full": 1.0, "Jaw_Wide": 0.5, "Nose_Big": 0.5},
    "stern": {"Chin_Strong": 1.0, "Brow_Heavy": 0.8, "Face_Long": 0.3},
    "beaky": {"Nose_Big": 1.0, "Head_Narrow": 0.4, "Chin_Strong": 0.4},
    "round": {"Cheeks_Full": 0.7, "Head_Wide": 0.8, "Chin_Strong": -0.3},
    # The barmaid's own: a stout body (Body_Stout) under a full, round face.
    "barmaid": {"Body_Stout": 1.0, "Cheeks_Full": 1.0, "Jaw_Wide": 0.6, "Head_Wide": 0.4, "Chin_Strong": -0.3},
    "crone": {"Cheeks_Hollow": 1.0, "Nose_Big": 1.0, "Chin_Strong": 0.8, "Face_Long": 0.7, "Head_Narrow": 0.3,
              "Brow_Heavy": 0.5},
}
FACE_NAMES = sorted(FACES)
OWN_FACES = {"crone", "barmaid"}  # one character's own face, never handed to an extra
EXTRA_FACES = [name for name in FACE_NAMES if name not in OWN_FACES]


def face_of(name):
    """A face for an entity's name, the same in every build."""
    return EXTRA_FACES[zlib.crc32(name.encode("utf-8")) % len(EXTRA_FACES)]


def write_faces_lua():
    lines = ["-- Written by Tools/BuildDemoProject.py (FACES): do not edit. Faces: weights of the characters' face shapes",
             "-- (Mesh.Shapes, morph targets of Models/Characters/*.glb, Tools/ImportCharacters.py FACE_SHAPES).", "return {"]
    for name in FACE_NAMES:
        weights = ", ".join(f"{shape} = {format(weight, 'g')}" for shape, weight in FACES[name].items())
        lines.append(f"    {name} = {{ {weights} }}," if weights else f"    {name} = {{}},")
    lines.append("}")
    (ASSETS / "Scripts" / "AI" / "Faces.lua").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")


# What characters carry (Models/Props/weapon, lantern: PropGen, pivot at the grip, the grip along +Y) and where: a
# socket is a bone, an offset in the bone's frame (metres) and a rotation (Euler degrees, X then Y then Z). The hands'
# Y runs along the fingers and Z is the fist's axis; the pelvis and the chest have X to the left, Y up, Z forward.
# "plumb": only the bone's position is followed (a lantern hangs straight down). Written to Scripts/AI/Sockets.lua for
# the game's scripts (Scripts/AI/Props.lua), so scenes and scripts hold props the same way.
SOCKETS = {
    "hand_r": {"bone": "hand_r", "offset": (-0.03, 0.085, 0.01), "rotation": (90, 0, 0)},
    "lantern": {"bone": "middle_01_r", "offset": (0, -0.01, 0), "rotation": (0, 0, 0), "plumb": True},
    "hip_l": {"bone": "pelvis", "offset": (0.19, 0.0, 0.1), "rotation": (-83.1, -62.4, -90)},
    "hip_r": {"bone": "pelvis", "offset": (-0.18, -0.02, 0.06), "rotation": (95.8, 78.3, -90)},
    "back": {"bone": "spine_03", "offset": (0.02, 0.0, -0.21), "rotation": (90, 0, -20)},
    "staff": {"bone": "middle_01_r", "offset": (0, 0, 0), "rotation": (0, 0, 0), "plumb": True},
}
CARRIED = {
    "crossbow": "Models/Props/weapon/weapon_crossbow.glb",
    "blackjack": "Models/Props/weapon/weapon_blackjack.glb",
    "sword": "Models/Props/weapon/weapon_sword.glb",
    "sword_sheathed": "Models/Props/weapon/weapon_sword_sheathed.glb",
    "lantern": "Models/Props/lantern/lantern_hand.glb",
    "staff": "Models/Props/staff/staff_witch.glb",
}
# The lantern's light: a spot from the middle of its panes, the way the carrier faces (the model's +Z) and a little
# down; the watch's beam, as it was when it hung from the guard himself.
LANTERN_LIGHT = {"offset": (0, -0.16, 0), "rotation": (-15, 180, 0),
                 "light": {"Color": [1.0, 0.85, 0.6], "Intensity": 30.0, "Range": 14.0, "InnerAngle": 18.0,
                           "OuterAngle": 32.0, "CastShadows": True}}
# The staff's lantern: a soft warm glow from its orb (Tools/PropGen/families/staff.py: 0.78 m above the grip, 0.03 for
# the cup and the orb's radius 0.045), all round, enough to light her face under the hood.
STAFF_LIGHT = {"offset": (0, 0.855, 0),
               "light": {"Color": [1.0, 0.72, 0.38], "Intensity": 2.5, "Range": 4.0, "Flicker": 0.15,
                         "CastShadows": False}}
# The arm that holds a lantern up while the legs walk: the Animator's layer (Idle_Lantern from the right collarbone).
LANTERN_ARM = {"LayerClip": "Idle_Lantern", "LayerBone": "clavicle_r", "LayerWeight": 1.0, "LayerSpeed": 1.0}


def carry(doc, model, prop, socket, name=None):
    """A prop of CARRIED in a socket of SOCKETS on a character's model; a lantern brings its light."""
    spec = SOCKETS[socket]
    entity = doc.add(name or prop.split("_")[0].capitalize(), model,
                     Transform=transform(spec["offset"], spec["rotation"]),
                     Mesh={"Mesh": CARRIED[prop], "CastShadows": prop != "lantern"},
                     BoneAttachment={"Bone": spec["bone"], "FollowRotation": not spec.get("plumb", False)})
    if prop == "lantern":
        doc.add("Light", entity, Transform=transform(LANTERN_LIGHT["offset"], LANTERN_LIGHT["rotation"]),
                SpotLight=dict(LANTERN_LIGHT["light"]))
    if prop == "staff":
        doc.add("Light", entity, Transform=transform(STAFF_LIGHT["offset"]), PointLight=dict(STAFF_LIGHT["light"]))
    return entity


def write_sockets_lua():
    def vec(v):
        return f"vec3({', '.join(format(float(c), 'g') for c in v)})"
    lines = ["-- Written by Tools/BuildDemoProject.py (SOCKETS, CARRIED, LANTERN_LIGHT): do not edit. Where characters carry",
             "-- their props (Scripts/AI/Props.lua): a bone, an offset in the bone's frame, a rotation (Euler degrees);",
             "-- plumb: the bone's position only (a lantern hangs straight down).",
             "return {", "    sockets = {"]
    for name in sorted(SOCKETS):
        spec = SOCKETS[name]
        plumb = ", plumb = true" if spec.get("plumb") else ""
        lines.append(f'        {name} = {{ bone = "{spec["bone"]}", offset = {vec(spec["offset"])}, '
                     f'rotation = {vec(spec["rotation"])}{plumb} }},')
    lines += ["    },", "    meshes = {"]
    for name in sorted(CARRIED):
        lines.append(f'        {name} = "{CARRIED[name]}",')
    light = LANTERN_LIGHT["light"]
    lines += ["    },", "    lantern_light = {",
              f'        offset = {vec(LANTERN_LIGHT["offset"])}, rotation = {vec(LANTERN_LIGHT["rotation"])},',
              "        light = { " + ", ".join(f"{k} = {{ {', '.join(format(c, 'g') for c in v)} }}" if isinstance(v, list)
                                         else f"{k} = {str(v).lower() if isinstance(v, bool) else format(v, 'g')}"
                                         for k, v in light.items()) + " },",
              "    },",
              "    lantern_arm = { " + ", ".join(f'{k} = {json.dumps(v)}' for k, v in LANTERN_ARM.items()) + " },",
              "}"]
    (ASSETS / "Scripts" / "AI" / "Sockets.lua").write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")


def kit_of(character):
    """What a character carries by default: the thief his crossbow on his back and his blackjack at his hip, the
    watch their swords, the witch her staff; the cook, servants and townsfolk nothing."""
    if character == THIEF:
        return [("crossbow", "back"), ("blackjack", "hip_r")]
    if character in (WATCHMAN, KNIGHT):
        return [("sword_sheathed", "hip_l")]
    if character == WITCH:
        return [("staff", "staff")]
    return []


def character_model(doc, parent, character, lantern=False, kit=None, face=None, clip="Idle", speed=1.0):
    """The visible body: faces -Z like the entity (glTF models face +Z) and is 1.8 m tall. It carries its kit
    (kit_of) and, with `lantern`, a lit lantern held up in the right hand (the arm's layer). Its face (FACES) is `face`
    or, for anyone but the thief, the one face_of gives the parent's name. It plays `clip` at `speed`."""
    model, hidden = character
    animator = {"Clip": clip, "BlendDuration": 0.2}
    if speed != 1.0:
        animator["Speed"] = speed
    if lantern:
        animator.update(LANTERN_ARM)
    if face is None:
        face = "plain" if character == THIEF else face_of(doc.name_of(parent))
    mesh = {"Mesh": f"Models/Characters/{model}", "HiddenNodes": hidden}
    if FACES[face]:
        mesh["Shapes"] = [{"Name": shape, "Weight": weight} for shape, weight in FACES[face].items()]
    entity = doc.add("Model", parent, Transform=transform(rotation=(0, 180, 0)), Mesh=mesh, Animator=animator)
    for prop, socket in (kit_of(character) if kit is None else kit):
        carry(doc, entity, prop, socket)
    if lantern:
        carry(doc, entity, "lantern", "lantern")
    return entity


def add_player(doc, position, yaw=0.0):
    player = doc.add("Player",
                     Transform=transform(position, (0, yaw, 0)),
                     CharacterController={"Radius": 0.3, "Height": 1.8},
                     # Guards weigh his clothes as drawn: the mean albedo of the model he wears (cloak, hood, leather);
                     # 0.25 stays the light gem's reference.
                     PerceptionTarget={"Reflectance": 0.25, "ReflectanceFromModel": True},
                     AudioListener={},
                     FogOfWar={},  # he sees a cone in front and a little circle around him (docs/FogOfWar.md)
                     Script={"Script": "Scripts/Player.lua"})
    character_model(doc, player, THIEF)
    return player


def add_guard(doc, name, position, yaw, waypoints, lantern=False, character=WATCHMAN, **properties):
    guard = doc.add(name,
                    Transform=transform(position, (0, yaw, 0)),
                    CharacterController={"Radius": 0.3, "Height": 1.8},
                    Perception={},
                    StimResponse=NPC_RESPONSES,
                    Ragdoll={},  # knocked out or killed, the body goes limp (physics)
                    Script={"Script": "Scripts/Guard.lua", "Properties": {"waypoints": ",".join(waypoints), **properties}})
    character_model(doc, guard, character, lantern=lantern)
    return guard


# How NPCs take arrows and gas: sleeping gas knocks them out (Prefabs/GasCloud.pprefab); fire hurts
# (two fire arrows kill), a plain bolt wounds (three kill; the owner, 2026-12-02) and, like a water arrow, both tell
# them they were shot at from where it came.
NPC_RESPONSES = {"Rules": [
    {"Stim": "Pierce", "Threshold": 0.5, "Once": False, "Actions": [{"Type": "Damage", "Value": 35.0}, {"Type": "Alarm"}]},
    {"Stim": "Gas", "Threshold": 0.3, "Once": True, "Actions": [{"Type": "Knockout"}]},
    {"Stim": "Fire", "Threshold": 0.5, "Once": False, "Actions": [{"Type": "Damage", "Value": 75.0}, {"Type": "Alarm"}]},
    {"Stim": "Water", "Threshold": 0.5, "Once": False, "Actions": [{"Type": "Alarm"}]},
]}


GOLD, SILVER = (1.0, 0.78, 0.32), (0.8, 0.82, 0.85)


def add_loot(doc, name, position, size, label, value, color=GOLD, mesh="builtin:cylinder", parent=None, item="",
             pickpocket=False):
    """Something to steal (Scripts/Loot.lua). Precious metal catches a faint glint even in the dark.
    Loot on a belt (pickpocket) has no collider: the thief's hands find it on the NPC (Player.lua)."""
    components = {
        "Transform": transform(position, scale=size),
        "Mesh": {"Mesh": mesh, "CastShadows": False},
        "Material": material(color, roughness=0.3 if color != LEATHER else 0.9, metallic=0.0 if color == LEATHER else 1.0,
                             emissive=0.0 if color == LEATHER else 0.25, emissive_color=color),
        "Script": {"Script": "Scripts/Loot.lua", "Properties": {"label": label, "value": float(value), "item": item,
                                                                  "pickpocket": pickpocket}},
    }
    if not pickpocket:
        components["BoxCollider"] = {"HalfExtents": [0.5, 0.5, 0.5]}
    return doc.add(name, parent, **components)


LEATHER = (0.33, 0.2, 0.1)


def add_purse(doc, npc, value, side=1.0, name="Purse"):
    """A purse on an NPC's belt, at the hip behind him."""
    return add_loot(doc, name, (0.22 * side, 0.95, 0.12), (0.14, 0.16, 0.12), "purse", value, color=LEATHER,
                    mesh="builtin:sphere", parent=npc, pickpocket=True)


def add_servant(doc, name, position, yaw, waypoints, bell="Bell", bell_reach=None, character=COOK):
    """A servant doing chores between waypoints; alarmed, he runs to the bell (Scripts/Servant.lua), which calls
    every guard, or those within bell_reach metres of it."""
    properties = {"waypoints": ",".join(waypoints), "bell": bell}
    if bell_reach is not None:
        properties["bell_reach"] = bell_reach
    servant = doc.add(name, Transform=transform(position, (0, yaw, 0)), CharacterController={"Radius": 0.3, "Height": 1.8},
                      Perception={"FieldOfView": 140.0}, StimResponse=NPC_RESPONSES, Ragdoll={},
                      Script={"Script": "Scripts/Servant.lua", "Properties": properties})
    character_model(doc, servant, character)
    return servant


def add_bell(doc, position, name="Bell"):
    """An alarm bell on a post: ringing it calls every guard (Scripts/Servant.lua)."""
    bell = doc.add(name, Transform=transform(position), BoxCollider={"HalfExtents": [0.15, 1.2, 0.15], "Offset": [0, 1.2, 0]})
    doc.add("Post", bell, Transform=transform((0, 1.2, 0), scale=(0.15, 2.4, 0.15)), Mesh={"Mesh": "builtin:cube"},
            Material=material((0.3, 0.2, 0.12)))
    doc.add("BellBody", bell, Transform=transform((0, 2.3, 0.2), scale=(0.35, 0.4, 0.35)), Mesh={"Mesh": "builtin:cylinder"},
            Material=material((0.6, 0.45, 0.15), roughness=0.3, metallic=0.9))
    return bell


# The plank doors' colour as perception reads it: the mean linear albedo of their board sheets (Tools/PropGen config.json:
# wood planks_1000, wood_dark planks_1002), measured as for the walls (docs/Perception.md, "Dressed as drawn").
DOOR_ALBEDO = {"wood": (0.174, 0.110, 0.061), "wood_dark": (0.108, 0.105, 0.093)}


def door_variant(width, locked=False, back=False):
    """The plank door (Tools/PropGen/families/door.py) made for a leaf this wide: 1.4 m leaves the house door, 1.2 m
    ones the inner door (dark boards when locked: cellars, storerooms), the second leaf of a pair its mirror."""
    if width >= 1.3:
        return "house"
    if back:
        return "inner_back"
    return "inner_dark" if locked else "inner"


def add_door(doc, name, hinge, yaw, width=1.2, height=2.2, label="door", locked=False, key="", key_label="key", pins=6,
             back=False, script=True):
    """A hinged door (Scripts/World/Door.lua) standing at its hinge; the closed panel runs along the
    entity's +X. The panel is a plank door from PropGen (door_variant), its front facing the entity's -Z
    (`back`: the second leaf of a pair, turned half round, keeps its front on the same side as the first),
    fitted to the leaf; it is kinematic (the navmesh runs through the doorway) and lets sound through muffled
    (Surface.SoundLoss). The Lock child marks the ring pull, where the lockpicking bar stands. Without `script` another
    one moves it (the duel's, Scripts/Pvp/Doors.lua)."""
    components = {"Script": {"Script": "Scripts/World/Door.lua", "Properties": {
        "label": label, "width": width, "locked": locked, "key": key, "key_label": key_label, "pins": pins}}} if script else {}
    door = doc.add(name, Transform=transform(hinge, rotation=(0, yaw, 0)), **components)
    variant = door_variant(width, locked, back)
    provenance = prop_provenance("door", variant)
    size = [high - low for low, high in zip(provenance["bounds"]["min"], provenance["bounds"]["max"])]
    # The panel is the leaf's slab as it always was (8 cm thick, 2 cm short of the far jamb): its collision is what
    # guards, the thief and the lamps' shadow rays meet, and its colour is the model's as drawn (the oak boards'
    # mean albedo; perception reads the surface it hits). The model hangs in it, fitted to the leaf.
    panel_size = (width - 0.02, height, 0.08)
    panel = doc.add("Panel", door, Transform=transform((width / 2, height / 2, 0), scale=panel_size),
                    Material=material(DOOR_ALBEDO[provenance["parameters"]["material"]], roughness=0.9),
                    BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]}, RigidBody={"Type": "Kinematic"},
                    Surface={"Material": "Wood", "NoiseModifier": 0.5, "SoundLoss": 2.5})
    doc.add("Leaf", panel, Transform=transform((0, -0.5, 0), scale=(panel_size[0] / size[0] / panel_size[0],
                                                                      height / size[1] / panel_size[1], 1.0 / panel_size[2])),
            Mesh={"Mesh": f"{PROPS}/door/{provenance['files']['lod0']}"})
    doc.add("Lock", door, Transform=transform((width - 0.16, 0.95, 0)))
    return door


def add_light_switch(doc, name, position, yaw, lamps, label):
    """A wall switch for some lamps; its forward (-Z) side faces the room it is used from."""
    switch = doc.add(name, Transform=transform(position, rotation=(0, yaw, 0)),
                     Script={"Script": "Scripts/World/LightSwitch.lua", "Properties": {"lamps": ",".join(lamps), "label": label}})
    doc.add("Plate", switch, Transform=transform(scale=(0.14, 0.2, 0.03)), Mesh={"Mesh": "builtin:cube"},
            Material=material((0.55, 0.45, 0.3), roughness=0.4, metallic=0.6), BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]})
    # The Lever pivots at the plate's centre (the script tips it about X); its shape is a child so
    # rotating it does not skew the mesh.
    lever = doc.add("Lever", switch, Transform=transform((0, 0, -0.02)))
    doc.add("Handle", lever, Transform=transform((0, 0, -0.05), scale=(0.035, 0.035, 0.1)),
            Mesh={"Mesh": "builtin:cube", "CastShadows": False}, Material=material((0.15, 0.12, 0.1)))
    return switch


def add_cook(doc, name, position, yaw, zone_center, radius=14.0):
    """A cook busy at his station; the kitchen event zone around him makes the noises of his work
    (Scripts/World/EventZone.lua, odds in Scripts/World/Events.lua)."""
    cook = doc.add(name, Transform=transform(position, (0, yaw, 0)),
                   CapsuleCollider={"Radius": 0.3, "HalfHeight": 0.6, "Offset": [0, 0.9, 0]})
    character_model(doc, cook, COOK)
    doc.add("KitchenZone", Transform=transform(zone_center),
            Script={"Script": "Scripts/World/EventZone.lua", "Properties": {"set": "Kitchen", "radius": radius, "actor": name}})
    return cook


def add_world_events(doc, windows=(), dogs_position=(0, 1, 30)):
    """Storm and dogs (Scripts/World/WorldEvents.lua): a directional light for the lightning flashes
    (off between them) and the rain loop."""
    doc.add("Lightning", Transform=transform(rotation=(-60, 30, 0)),
            DirectionalLight={"Color": [0.75, 0.82, 1.0], "Intensity": 0.0, "CastShadows": True, "Enabled": False})
    # A generated rain the owner accepted (Tools/AudioGen), else the procedural one.
    rain = (generated_clips("Rain") or ["Audio/Rain.wav"])[0]
    doc.add("Rain", Transform=transform(), AudioSource={"Clip": rain, "Loop": True, "Spatial": False, "Volume": 0.35})
    doc.add("World", Transform=transform(),
            Script={"Script": "Scripts/World/WorldEvents.lua",
                    "Properties": {"windows": ",".join(windows), "dogs_position": list(dogs_position)}})


ENVIRONMENT_PRESETS = ROOT.parent / "Penumbra" / "presets" / "EnvironmentPresets.json"


def environment_preset(name):
    """An engine environment preset's Environment values (Penumbra/presets/EnvironmentPresets.json, the engine's own)."""
    with open(ENVIRONMENT_PRESETS, encoding="utf-8") as file:
        return dict(json.load(file)[name]["Environment"])


def add_environment(doc, ambient=0.006, map_intensity=0.12, fog=0.01, moon=0.08, fog_scattering=None, occlusion=None, grading=None,
                    preset=None, moon_rotation=(-35, 140, 0)):
    if preset is not None:  # a place built on an engine preset: its values, the night sky; the rest at their defaults
        doc.add("Environment", Transform=transform(),
                Environment={"EnvironmentMap": "Environment/NightSky_1k.hdr", **environment_preset(preset)})
        doc.add("Moon", Transform=transform(rotation=moon_rotation),
                DirectionalLight={"Color": [0.55, 0.65, 1.0], "Intensity": moon, "CastShadows": True, "ShadowSoftness": 1.5})
        return
    environment = {"EnvironmentMap": "Environment/NightSky_1k.hdr", "EnvironmentIntensity": map_intensity,
                   "SkyboxIntensity": 0.6, "AmbientColor": [ambient, ambient, ambient * 1.4], "Exposure": 1.4,
                   "FogDensity": fog, "FogColor": [0.02, 0.025, 0.035], "SSAOEnabled": True, "BloomIntensity": 0.05}
    if fog_scattering is not None:
        environment["FogScattering"] = fog_scattering  # how much lamp light the fog sends to the eye (docs/Fog.md)
    if occlusion is not None:
        environment.update(occlusion)  # SSAORadius, SSAOIntensity, SSAOFineRadius, SSAODirect
    if grading is not None:
        environment.update(grading)  # ShadowTint, HighlightTint, Saturation, Contrast, Vignette, Grain
    doc.add("Environment", Transform=transform(), Environment=environment)
    doc.add("Moon", Transform=transform(rotation=moon_rotation),
            DirectionalLight={"Color": [0.55, 0.65, 1.0], "Intensity": moon, "CastShadows": True, "ShadowSoftness": 1.5})


# --------------------------------------------------------------------------------------------
# Levels
# --------------------------------------------------------------------------------------------

def build_stealth_level():
    """Night courtyard: dark corners, a brightly lit hall whose doorway silhouettes intruders,
    torches to douse, powder kegs by the gate and two patrolling guards."""
    doc = Document("PenumbraScene")
    add_environment(doc)
    doc.add("Camera", Transform=transform((0, 3, 8)), Camera={"VerticalFOV": 65.0, "NearClip": 0.05, "FarClip": 300.0})

    stone, dark_stone, wood = (0.32, 0.31, 0.3), (0.18, 0.18, 0.19), (0.3, 0.2, 0.12)
    box(doc, "Ground", (0, -0.5, 0), (40, 1, 40), (0.22, 0.22, 0.21))
    # Outer walls
    for name, position, size in (("WallNorth", (0, 2.5, -20), (40, 5, 1)), ("WallSouth", (0, 2.5, 20), (40, 5, 1)),
                                 ("WallEast", (20, 2.5, 0), (1, 5, 40)), ("WallWest", (-20, 2.5, 0), (1, 5, 40))):
        box(doc, name, position, size, dark_stone)

    # The great hall (north-east): bright interior, open doorway facing the courtyard.
    box(doc, "HallBack", (10, 3, -16), (12, 6, 0.6), stone)
    box(doc, "HallSideWest", (4.3, 3, -12), (0.6, 6, 8), stone)
    box(doc, "HallSideEast", (15.7, 3, -12), (0.6, 6, 8), stone)
    box(doc, "HallFrontLeft", (6.5, 3, -8), (4.6, 6, 0.6), stone)
    box(doc, "HallFrontRight", (13.5, 3, -8), (4.6, 6, 0.6), stone)
    box(doc, "HallLintel", (10, 5, -8), (2.4, 2, 0.6), stone)
    box(doc, "HallRoof", (10, 6.2, -12), (12, 0.4, 8.6), dark_stone)
    for i, x in enumerate((7, 10, 13)):
        lamp = doc.add(f"HallLight{i}", Transform=transform((x, 4.5, -12)),
                       PointLight={"Color": [1.0, 0.85, 0.65], "Intensity": 60.0, "Range": 12.0, "CastShadows": True})
        doc.add("Lantern", lamp, Transform=transform((0, 0.3, 0), scale=(0.3, 0.4, 0.3)),
                Mesh={"Mesh": "builtin:cube", "CastShadows": False},
                Material=material((1.0, 0.9, 0.7), emissive=6.0, emissive_color=(1.0, 0.85, 0.6)))
    # The switch for the hall lamps, just inside the doorway (Scripts/World/LightSwitch.lua).
    add_light_switch(doc, "HallSwitch", (8.3, 1.3, -8.33), 0, ["HallLight0", "HallLight1", "HallLight2"], "hall lamps")
    box(doc, "HallTapestry", (10, 3, -15.6), (6, 3.5, 0.1), (0.7, 0.55, 0.35), collider=False)

    # A lit window on the west wall: a second silhouette trap.
    box(doc, "Window", (-19.4, 2.5, -6), (0.1, 2.0, 1.6), (0.9, 0.8, 0.6), emissive=3.0, emissive_color=(1.0, 0.8, 0.5), collider=False)

    # Cover: crates and a cart.
    random.seed(7)
    for i, (x, z) in enumerate(((-8, 4), (-7, 5.2), (2, -2), (3.2, -2.4), (-12, -10), (12, 6), (-3, 12), (6, 13))):
        box(doc, f"Crate{i}", (x, 0.5, z), (1, 1, 1), wood, roughness=0.9)
    box(doc, "Cart", (-2, 0.6, -6), (3, 1.2, 1.6), wood)

    # Torches along the walls. Every lamp that can reach past a wall casts shadows, or it would light the rooms
    # behind it (the renderer gives the shadow maps to the lamps reaching the view; the guards always see walls).
    for x, z in ((-18.8, 6), (-6, -18.8), (18.8, 10), (0, 18.8), (8, -7.2)):
        torch_prefab_entities(doc, (x, 0, z), shadows=True)

    # Powder kegs stacked by the gate guardhouse.
    for i, (x, z) in enumerate(((15, 15), (16, 15.6), (15.4, 16.6))):
        doc.add("PowderKeg", Transform=transform((x, 0.45, z), scale=(0.7, 0.9, 0.7)),
                Mesh={"Mesh": "builtin:cylinder"}, Material=material((0.35, 0.2, 0.1)),
                BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]},
                StimResponse={"Rules": [{"Stim": "Fire", "Threshold": 0.5, "Once": True, "Actions": [
                    {"Type": "EmitStim", "Asset": "Fire", "Value": 1.0, "Radius": 3.5},
                    {"Type": "RadialImpulse", "Value": 40.0, "Radius": 5.0},
                    {"Type": "EmitNoise", "Value": 10.0, "Asset": "Explosion"},
                    {"Type": "PlaySound", "Asset": "Audio/Explosion.wav", "Value": 1.0},
                    {"Type": "SpawnPrefab", "Asset": "Prefabs/Smoke.pprefab"},
                    {"Type": "Destroy"}]}]})

    # The cellar (north-west, against the outer wall): a dark storeroom behind a locked door. The
    # captain's key opens it; without it the lock can be picked. GuardA looks in on his round.
    box(doc, "CellarWest", (-13, 1.5, -16.75), (0.4, 3, 5.5), stone)
    box(doc, "CellarEast", (-7.5, 1.5, -16.75), (0.4, 3, 5.5), stone)
    box(doc, "CellarFrontLeft", (-12.025, 1.5, -14), (2.35, 3, 0.4), stone)
    box(doc, "CellarFrontRight", (-8.475, 1.5, -14), (2.35, 3, 0.4), stone)
    box(doc, "CellarLintel", (-10.25, 2.6, -14), (1.2, 0.8, 0.4), stone)
    box(doc, "CellarRoof", (-10.25, 3.1, -16.75), (6.1, 0.2, 5.9), dark_stone)
    add_door(doc, "CellarDoor", (-10.85, 0, -14), 0, label="cellar door", locked=True, key="CellarKey", key_label="cellar key")

    # The level's fog stays outside the hall and the cellar (Clear fog volumes, docs/Fog.md): each box reaches 1 m
    # into the walls, floor and roof, so the fog fades out inside them, and ends at the front wall's outer face,
    # so in the doorway it creeps 1 m into the room.
    doc.add("HallFogClear", Transform=transform((10, 3, -12.2)),
            FogVolume={"Mode": "Clear", "HalfExtents": [6.4, 4.0, 4.5], "EdgeFade": 1.0})
    doc.add("CellarFogClear", Transform=transform((-10.25, 1.5, -17.05)),
            FogVolume={"Mode": "Clear", "HalfExtents": [3.55, 2.5, 3.25], "EdgeFade": 1.0})

    # Patrol waypoints and guards.
    for name, position in (("WP_A1", (-10, 0, -4)), ("WP_A2", (8, 0, -5)), ("WP_A3", (8, 0, 4)), ("WP_A4", (-10, 0, 6)),
                           ("WP_A5", (-10.25, 0, -17.5)), ("WP_B1", (14, 0, 12)), ("WP_B2", (14, 0, -4))):
        doc.add(name, Transform=transform(position))
    guard_a = add_guard(doc, "GuardA", (-10, 0.05, -4), 90, ["WP_A1", "WP_A2", "WP_A3", "WP_A4", "WP_A5"])
    guard_b = add_guard(doc, "GuardB", (14, 0.05, 12), 180, ["WP_B1", "WP_B2"], lantern=True, character=KNIGHT)

    # Floors that change how loud footsteps are, and a bucket waiting to be knocked off a crate.
    floor_patch(doc, "HallCarpet", "Carpet", (10, -12), (10.6, 7.2))
    floor_patch(doc, "Grate", "Metal", (0, 5), (3, 3))
    floor_patch(doc, "Lawn", "Grass", (-12, 11), (6, 5))
    noisy_object(doc, "Bucket", (-8, 1.2, 4), (0.3, 0.4, 0.3), "Metal", 9.0, "Audio/Clang.wav", (0.45, 0.45, 0.48))
    doc.add("Navigation", Transform=transform(), NavMesh={})

    # Life in the house: the cook at work in the hall, a storm now and then, dogs beyond the walls.
    add_cook(doc, "Cook", (13, 0.05, -14.6), 180, (10, 0, -12))
    for name, position in (("WP_S1", (6, 0, -10)), ("WP_S2", (14, 0, -10)), ("WP_S3", (10, 0, -5))):
        doc.add(name, Transform=transform(position))
    add_servant(doc, "Servant", (6, 0.05, -10), 90, ["WP_S1", "WP_S2", "WP_S3"])
    add_bell(doc, (11, 0, 16.5))
    add_world_events(doc, windows=("Window",), dogs_position=(0, 1, 28))

    # The exit gate (south-east corner) and the player start (dark north-west corner).
    doc.add("Gate", Transform=transform((17, 1.5, 18)), BoxCollider={"HalfExtents": [1.5, 1.5, 1.0]},
            RigidBody={"Type": "Static", "IsTrigger": True}, Script={"Script": "Scripts/Goal.lua"})
    box(doc, "GateArch", (17, 4.2, 19.2), (4, 0.6, 0.6), stone)
    add_player(doc, (-17, 0.05, -17), yaw=-135)
    doc.add("Ambience", Transform=transform((0, 3, 0)),
            AudioSource={"Clip": "Audio/Wind.wav", "Loop": True, "PlayOnStart": True, "Spatial": False, "Volume": 0.25})

    # The mission (Scripts/Missions/Manor.lua): silver in the hall, odds and ends in the courtyard,
    # purses on the guards' belts and the cellar key on the captain's (GuardB).
    doc.add("Mission", Transform=transform(), Script={"Script": "Scripts/MissionControl.lua",
                                                      "Properties": {"mission": "Scripts/Missions/Manor"}})
    box(doc, "HallTable", (10, 0.45, -13), (3, 0.9, 1.2), wood, surface="Wood")
    add_loot(doc, "GoldGoblet", (9.2, 1.02, -13), (0.12, 0.24, 0.12), "gold goblet", 150)
    add_loot(doc, "SilverPlate", (10.2, 0.915, -13.1), (0.4, 0.03, 0.4), "silver plate", 75, color=SILVER)
    add_loot(doc, "Candlestick", (11.0, 1.1, -12.8), (0.08, 0.4, 0.08), "candlestick", 100, color=SILVER)
    box(doc, "Chest", (7, 0.35, -15.2), (1.0, 0.7, 0.6), wood, surface="Wood")
    add_loot(doc, "JewelBox", (7, 0.8, -15.2), (0.4, 0.2, 0.3), "jewel box", 200, mesh="builtin:cube")
    add_loot(doc, "Coins", (-12, 1.04, -10), (0.2, 0.08, 0.2), "stack of coins", 50)
    add_loot(doc, "SilverRing", (-2, 1.22, -6), (0.08, 0.03, 0.08), "silver ring", 50, color=SILVER)
    add_loot(doc, "Emerald", (12, 1.06, 6), (0.1, 0.12, 0.1), "emerald", 125, color=(0.2, 0.85, 0.45), mesh="builtin:sphere")
    # In the cellar: the lord's wine and a strongbox.
    box(doc, "CellarShelf", (-12.3, 0.5, -18.5), (1.0, 1.0, 1.4), wood, surface="Wood")
    add_loot(doc, "Wine", (-12.3, 1.15, -18.2), (0.09, 0.3, 0.09), "bottle of old wine", 75, color=(0.25, 0.05, 0.08))
    add_loot(doc, "Strongbox", (-8.4, 0.2, -18.6), (0.5, 0.4, 0.35), "strongbox", 175, mesh="builtin:cube", color=(0.3, 0.3, 0.32))
    add_purse(doc, guard_a, 75)
    add_purse(doc, guard_b, 100)
    add_loot(doc, "CellarKey", (-0.22, 0.95, 0.12), (0.04, 0.14, 0.02), "cellar key", 0, color=(0.55, 0.5, 0.4),
             mesh="builtin:cube", parent=guard_b, item="CellarKey", pickpocket=True)
    doc.save("Scenes/Stealth.pscene")


def build_menu():
    """Title screen: the briefing and the choice of difficulty (Scripts/Menu.lua) over a dim wall
    lit by a torch."""
    doc = Document("PenumbraScene")
    add_environment(doc, ambient=0.01, map_intensity=0.05, fog=0.0, moon=0.02)
    doc.add("Camera", Transform=transform((0, 1.6, 4)), Camera={"VerticalFOV": 60.0})
    box(doc, "Ground", (0, -0.5, 0), (20, 1, 20), (0.2, 0.19, 0.18))
    box(doc, "Wall", (0, 3, -2), (20, 6, 0.6), (0.3, 0.29, 0.28))
    torch_prefab_entities(doc, (2.5, 0, -1.5))
    doc.add("Menu", Transform=transform(), Script={"Script": "Scripts/Menu.lua",
                                                    "Properties": {"missions": "Scripts/Missions/Leftovers,Scripts/Missions/Manor"}})
    doc.save("Scenes/Menu.pscene")


def campfire(doc, position):
    """Ring of stones, a few logs, a big flame and a strong flickering shadow-casting light."""
    fire = doc.add("Campfire", Transform=transform(position),
                   StimResponse={"Rules": [
                       {"Stim": "Water", "Threshold": 0.3, "Once": False, "Actions": [
                           {"Type": "DisableLights"}, {"Type": "PlaySound", "Asset": "Audio/Hiss.wav", "Value": 0.8},
                           {"Type": "SpawnPrefab", "Asset": "Prefabs/Steam.pprefab"}]},
                       {"Stim": "Fire", "Threshold": 0.3, "Once": False, "Actions": [{"Type": "EnableLights"}]}]})
    for i in range(8):
        angle = i / 8 * 6.283
        doc.add(f"Stone{i}", fire, Transform=transform((0.55 * math.cos(angle), 0.08, 0.55 * math.sin(angle)), scale=(0.22, 0.16, 0.2)),
                Mesh={"Mesh": "builtin:sphere"}, Material=material((0.25, 0.24, 0.23)))
    for i, yaw in enumerate((0, 60, 120)):
        doc.add(f"Log{i}", fire, Transform=transform((0, 0.12, 0), (0, yaw, 80), scale=(0.12, 0.8, 0.12)),
                Mesh={"Mesh": "builtin:cylinder", "CastShadows": False}, Material=material((0.12, 0.07, 0.04), roughness=1.0))
    doc.add("Flame", fire, Transform=transform((0, 0.15, 0)),
            Flame={"Height": 1.1, "Radius": 0.32, "Intensity": 8.0, "Speed": 0.9},
            PointLight={"Color": [1.0, 0.55, 0.25], "Intensity": 45.0, "Range": 14.0, "Flicker": 0.2, "CastShadows": True},
            StimSource={"Stim": "Fire", "Delivery": "Continuous", "Radius": 0.8, "Intensity": 1.0},
            SphereCollider={"Radius": 0.9}, RigidBody={"Type": "Static", "IsTrigger": True})
    return fire


# Where to stand in PerceptionLab to try the fog glow (x, z); PenumbraTests/src/LevelTests.cpp checks them.
FOG_SPOT_EAST = (6.0, -1.0)
FOG_SPOT_WEST = (-7.0, 0.4)


def build_perception_lab():
    """One guard, one campfire, one player: the place to tune and understand NPC vision.
    A small walled yard so firelight falls on walls as well as the floor; a polished stone
    patch near the fire, a dark corner, pillars for cover, a lit doorway behind the guard's
    field of view for silhouette tests, and two patches of lit mist for the fog's glow."""
    doc = Document("PenumbraScene")
    add_environment(doc, ambient=0.004, map_intensity=0.08, fog=0.0, moon=0.04)
    doc.add("Camera", Transform=transform((0, 3, 8)), Camera={"VerticalFOV": 65.0})

    stone = (0.3, 0.29, 0.28)
    box(doc, "Ground", (0, -0.5, 0), (24, 1, 20), (0.2, 0.19, 0.18))
    for name, position, size in (("WallNorth", (0, 2, -10), (24, 4, 0.6)), ("WallSouth", (0, 2, 10), (24, 4, 0.6)),
                                 ("WallEast", (12, 2, 0), (0.6, 4, 20)), ("WallWest", (-12, 2, 0), (0.6, 4, 20))):
        box(doc, name, position, size, stone)
    # Polished stone (marble) floor patch around the fire: bright when lit.
    box(doc, "Marble", (0, 0.01, 2), (5, 0.02, 4), (0.85, 0.83, 0.8), collider=False, roughness=0.25)
    # Pillars for cover.
    for i, (x, z) in enumerate(((-4, -2), (4, -2), (-6, 5), (6, 5))):
        box(doc, f"Pillar{i}", (x, 1.5, z), (0.7, 3, 0.7), stone)
    # A lit doorway in the west wall: a bright opening to silhouette the player against.
    box(doc, "Doorway", (-11.6, 1.4, 6), (0.2, 2.8, 1.6), (0.9, 0.75, 0.5), emissive=2.5, emissive_color=(1.0, 0.75, 0.45), collider=False)

    campfire(doc, (0, 0, 2))
    torch_prefab_entities(doc, (-11.2, 0, -6))
    torch_prefab_entities(doc, (11.2, 0, -6))

    # Fog glow (docs/Perception.md, "Fog"): two places to try it, both in the guard's view (clear of the pillars).
    # East: a bank of mist with a cold lamp in it, out of reach of the walls. Stand at FOG_SPOT_EAST, in front of
    # the bank: a dark figure against glowing fog, seen sooner than when fog only dimmed him.
    doc.add("FogBankEast", Transform=transform((8.6, 1.2, 2.0)),
            FogVolume={"HalfExtents": [1.4, 1.4, 1.4], "Density": 0.3, "EdgeFade": 0.6})
    doc.add("FogLampBehind", Transform=transform((8.8, 1.5, 2.2)),
            PointLight={"Color": [0.55, 0.8, 1.0], "Intensity": 12.0, "Range": 2.2, "Flicker": 0.0, "CastShadows": False})
    # West: a puff of mist with a warm lamp in it, between the guard and the lit doorway. Stand at FOG_SPOT_WEST,
    # against the doorway: the glow in between hides what the doorway would give away (switch the lamp off to see).
    doc.add("FogPuffWest", Transform=transform((-3.5, 1.2, -3.8)),
            FogVolume={"HalfExtents": [1.2, 1.4, 1.2], "Density": 0.06, "EdgeFade": 0.6})
    doc.add("FogLampBetween", Transform=transform((-3.5, 1.5, -3.8)),
            PointLight={"Color": [1.0, 0.6, 0.3], "Intensity": 10.0, "Range": 2.0, "Flicker": 0.0, "CastShadows": False})

    guard = doc.add("Guard", Transform=transform((0, 0.05, -8), (0, 180, 0)),  # facing the yard
                    CharacterController={"Radius": 0.3, "Height": 1.8}, Perception={},
                    Script={"Script": "Scripts/Sentry.lua"})
    character_model(doc, guard, WATCHMAN)
    add_player(doc, (-9, 0.05, 8), yaw=-135)
    doc.add("Debug", Transform=transform(), Script={"Script": "Scripts/PerceptionDebug.lua"})
    doc.save("Scenes/PerceptionLab.pscene")


def build_ai_lab():
    """Guard behaviour lab: a patrolling guard, two rooms joined by doorways (sound goes around
    corners, guards walk the navmesh), floors of every material and noisy objects on a table.
    The player's noise probe (- / = and G) makes test noises of any loudness; the HUD shows the
    guard's reaction, what caused it and how long it will last."""
    doc = Document("PenumbraScene")
    add_environment(doc, ambient=0.006, map_intensity=0.1, fog=0.0, moon=0.06)
    doc.add("Camera", Transform=transform((0, 3, 8)), Camera={"VerticalFOV": 65.0})
    doc.add("Navigation", Transform=transform(), NavMesh={})

    stone, dark = (0.3, 0.29, 0.28), (0.2, 0.2, 0.21)
    box(doc, "Ground", (0, -0.5, 0), (30, 1, 24), (0.22, 0.21, 0.2), surface="Stone")
    for name, position, size in (("WallNorth", (0, 2, -12), (30, 4, 0.6)), ("WallSouth", (0, 2, 12), (30, 4, 0.6)),
                                 ("WallEast", (15, 2, 0), (0.6, 4, 24)), ("WallWest", (-15, 2, 0), (0.6, 4, 24))):
        box(doc, name, position, size, dark)

    # The house: two rooms (carpet west, wooden floor east) with doors to the yard and between them.
    for name, position, size in (("HouseFrontWest", (-9.5, 2, -2), (5, 4, 0.4)), ("HouseFrontMiddle", (0, 2, -2), (10, 4, 0.4)),
                                 ("HouseFrontEast", (9.5, 2, -2), (5, 4, 0.4)), ("HouseSideWest", (-12, 2, -7), (0.4, 4, 10)),
                                 ("HouseSideEast", (12, 2, -7), (0.4, 4, 10)), ("PartitionNorth", (0, 2, -10), (0.4, 4, 4)),
                                 ("PartitionSouth", (0, 2, -4), (0.4, 4, 4))):
        box(doc, name, position, size, stone)
    floor_patch(doc, "WestRoomCarpet", "Carpet", (-6, -7), (11.6, 9.6))
    floor_patch(doc, "EastRoomFloor", "Wood", (6, -7), (11.6, 9.6))

    # Yard floors: a metal grate, a lawn and a moss patch next to plain cobbles.
    floor_patch(doc, "Grate", "Metal", (-8, 6), (4, 4))
    floor_patch(doc, "Lawn", "Grass", (8, 6), (6, 6))
    floor_patch(doc, "Moss", "Moss", (0, 8), (3, 3))

    # A window in the west room's back wall glows with every lightning flash.
    box(doc, "Window", (-6, 2.2, -11.65), (1.6, 1.4, 0.1), (0.6, 0.65, 0.8), emissive=0.2, emissive_color=(0.7, 0.8, 1.0),
        collider=False)
    # The east room is a kitchen: the cook works at the table.
    add_cook(doc, "Cook", (8.3, 0.05, -6), 90, (6, 0, -7))  # at the table, facing it
    add_world_events(doc, windows=("Window",), dogs_position=(0, 1, 20))

    # A table in the east room with a metal bucket and a wooden box to knock off.
    box(doc, "Table", (6, 0.45, -6), (2.0, 0.9, 1.0), (0.3, 0.2, 0.12), surface="Wood")
    noisy_object(doc, "Bucket", (6.6, 1.12, -6), (0.3, 0.4, 0.3), "Metal", 9.0, "Audio/Clang.wav", (0.45, 0.45, 0.48))
    noisy_object(doc, "WoodenBox", (5.4, 1.07, -6), (0.3, 0.3, 0.3), "Wood", 5.0, "Audio/Thud.wav", (0.4, 0.28, 0.15))
    for i, (x, z) in enumerate(((-4, 4), (4, 1), (-11, -10))):
        box(doc, f"Crate{i}", (x, 0.5, z), (1, 1, 1), (0.3, 0.2, 0.12), surface="Wood")

    # Light: torches by the doors and in the east room; the west room stays dark.
    for x, z in ((-4.4, -1.3), (4.4, -1.3), (11.3, -9)):  # beside the doors, not in them
        torch_prefab_entities(doc, (x, 0, z))

    for name, position in (("WP_1", (-10, 0, 8)), ("WP_2", (10, 0, 8)), ("WP_3", (6, 0, -4)), ("WP_4", (-6, 0, -9))):
        doc.add(name, Transform=transform(position))
    add_guard(doc, "Guard", (-10, 0.05, 8), 90, ["WP_1", "WP_2", "WP_3", "WP_4"], catch_scene="Scenes/AILab.pscene")
    # A second guard walks the yard (shouts carry between them), a servant tidies the west room.
    for name, position in (("WP_5", (12, 0, 10)), ("WP_6", (12, 0, 1)), ("WP_7", (-2, 0, 1)),
                           ("WP_S1", (-9, 0, -5)), ("WP_S2", (-3, 0, -9))):
        doc.add(name, Transform=transform(position))
    add_guard(doc, "Guard2", (12, 0.05, 10), 180, ["WP_5", "WP_6", "WP_7"], catch_scene="Scenes/AILab.pscene", character=KNIGHT)
    add_servant(doc, "Servant", (-9, 0.05, -5), 90, ["WP_S1", "WP_S2"])
    add_bell(doc, (-13.5, 0, 0))
    add_player(doc, (-13, 0.05, 10), yaw=-135)
    doc.add("Debug", Transform=transform(), Script={"Script": "Scripts/PerceptionDebug.lua"})
    doc.save("Scenes/AILab.pscene")


def duel_fitted(doc, name, model, centre, size, yaw=0.0, floor=0.0):
    """A model made to fill a box of the level: `size` in the level's axes, the model turned by a right angle."""
    bounds = prop_provenance(*model)["bounds"]
    turned = round(yaw / 90) % 2 == 1
    wide, deep = (size[2], size[0]) if turned else (size[0], size[2])
    low, high = bounds["min"], bounds["max"]
    scale = [wide / (high[0] - low[0]), size[1] / (high[1] - low[1]), deep / (high[2] - low[2])]
    turn = math.radians(yaw)
    mx, mz = (low[0] + high[0]) / 2 * scale[0], (low[2] + high[2]) / 2 * scale[2]  # its middle, off its pivot
    entity = mesh_only(doc, name, model, (round(centre[0] - mx * math.cos(turn) - mz * math.sin(turn), 4), floor,
                                          round(centre[1] + mx * math.sin(turn) - mz * math.cos(turn), 4)), yaw, variation=PROP_VARIATION.get(model[0], 0.0))
    doc.entities[-1]["Components"]["Transform"]["Scale"] = [round(v, 4) for v in scale]
    return entity


def duel_furniture(doc, name, place, look):
    """A box of the level, (x, z, width, height, depth), that stops bodies, light and eyes, drawn by furniture. `look`: the model, how
    many of it stand side by side along the box, whether a second row stands back to back with the first (else its front looks
    along `yaw`), the colour it gives back."""
    x, z, w, h, d = place
    model, count, double, yaw, albedo = look
    doc.add(name, Transform=transform((x, h / 2, z), scale=(w, h, d)), Material=material(DUEL_ALBEDO[albedo], roughness=0.9),
            BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]})
    along_x = w >= d
    long, deep = (w, d) if along_x else (d, w)
    if double:  # nothing shows through between the two
        core = (long - 0.06, h - 0.1, 0.05)
        doc.add(f"{name}Core", Transform=transform((x, h / 2 - 0.03, z), scale=core if along_x else core[::-1]), Mesh={"Mesh": "builtin:cube"},
                Material=material(MANOR_ALBEDO["wood_ebony"], roughness=0.9))
    for row in range(2 if double else 1):
        for k in range(count):
            along = -long / 2 + long * (k + 0.5) / count
            across = (deep / 4 if row else -deep / 4) if double else 0.0
            turn = yaw + 180.0 * row
            size = (long / count - 0.004, h, deep / 2 - 0.01 if double else deep)
            duel_fitted(doc, f"{name}Look{row * count + k + 1}", model, (x + along, z + across) if along_x else (x + across, z + along),
                        size if along_x else size[::-1], turn)


def duel_picture(doc, picture, position, yaw):
    """A picture on the wall that nothing bumps into."""
    first = len(doc.entities)
    add_picture(doc, picture, position, yaw, name=f"Picture_{picture}_{first}")
    doc.entities[first:] = [e for e in doc.entities[first:] if "BoxCollider" not in e["Components"]]


# The duel's moon: which window, how strong. As over the manor's floors (GROUND_MOON), but with shadows: nobody can put it out.
DUEL_MOON = (("x", -22.0, -10.5, 36.0), ("z", -16.0, -0.5, 72.0), ("z", -16.0, 13.5, 64.0), ("x", -22.0, 3.4, 64.0), ("x", 22.0, 1.0, 68.0),
             ("z", 16.0, 2.5, 48.0), ("z", 16.0, 11.5, 68.0))
# The islands in the middle of the big rooms, as the tables are: (x, z, width, height, depth), look (duel_furniture's), and what lies on
# them, off their middle: (model, x, z, yaw). Low, or higher than a jump from a low one.
DUEL_ISLANDS = (
    ((-17.0, -12.5, 0.8, 2.2, 2.2), (("library", "case_b"), 1, True, 90.0, "books"), ((("book", "stack"), 0.0, 0.3, 20),)),
    ((-14.2, -12.5, 0.7, 1.1, 0.7), (("library", "globe"), 1, False, 0.0, "wood"), ()),
    ((0.2, -8.2, 4.4, 0.8, 1.0), (("table", "feast"), 2, False, 0.0, "wood"),
     ((("tableware", "platter"), -1.0, 0.0, 0), (("food", "roast"), -1.0, 0.0, 30), (("bottle", "wine"), 0.42, 0.06, 0),
      (("tableware", "platter"), 1.15, 0.0, 40), (("food", "cheese"), 1.15, 0.0, 0), (("pottery", "jug"), -0.42, 0.04, 70), (("food", "apples"), 1.75, 0.02, 0), (("bottle", "tall"), -1.65, 0.05, 0),
      # a place laid before each chair, two of them left in a hurry
      (("tableware", "trencher"), -1.4, -0.33, 5), (("cutlery", "knife"), -1.2, -0.32, 85), (("tankard", "pewter"), -1.62, -0.22, 200),
      (("tableware", "trencher"), 0.0, -0.33, -4), (("cutlery", "spoon"), 0.2, -0.33, 95), (("pottery", "mug"), 0.24, -0.16, 30), (("food", "loaf"), -0.02, -0.33, 40),
      (("tableware", "trencher"), 1.4, -0.33, 8), (("cutlery", "knife"), 1.6, -0.31, 100), (("tankard", "pewter"), 1.62, -0.18, 60),
      (("tableware", "trencher"), -0.7, 0.33, 2), (("cutlery", "knife"), -0.9, 0.32, 80), (("pottery", "mug"), -0.94, 0.17, 120),
      (("tableware", "trencher"), 0.8, 0.33, -6), (("cutlery", "spoon"), 0.6, 0.33, 92), (("tankard", "pewter"), 0.57, 0.16, 310))),
    ((15.0, -14.0, 1.5, 0.95, 0.7), (("duel", "case"), 1, False, 0.0, "wood_dark"), ((("weapon", "sword"), -0.05, 0.0, "flat"),)),
    ((12.2, -8.8, 0.7, 0.95, 1.5), (("duel", "case"), 1, False, 90.0, "wood_dark"), ((("tomb", "reliquary"), 0.0, -0.4, 90), (("bones", "skull"), 0.0, 0.35, 60))),
    ((-14.6, 2.1, 1.6, 0.8, 0.8), (("table", "kitchen"), 1, False, 0.0, "wood"), ((("basket", "bread"), -0.4, 0.0, 0), (("pottery", "bowl"), 0.3, 0.1, 0))),
    ((3.2, -2.2, 2.1, 1.7, 2.1), (("garden", "fountain"), 1, False, 0.0, "ashlar"), ()),
    ((12.4, 1.0, 1.6, 0.8, 0.8), (("table", "kitchen"), 1, False, 0.0, "wood"), ((("tankard", "pewter"), -0.4, 0.1, 30), (("food", "loaf"), 0.3, 0.0, 10), (("cutlery", "knife"), 0.0, -0.15, 70))),
    ((-13.6, 9.2, 1.7, 2.2, 1.0), (("still", "copper"), 1, False, 0.0, "copper"), ()),
    ((4.3, 11.05, 3.0, 0.95, 0.86), (("furnishing", "settee"), 1, False, 180.0, "carpet_red"), ()),
    ((10.8, 11.2, 0.4, 0.46, 2.4), (("bench", "long"), 1, False, 90.0, "wood"), ()),
    ((17.2, 11.3, 2.4, 0.46, 0.4), (("bench", "long"), 1, False, 0.0, "wood"), ()))
# The chairs at the duel's tables: model, (x, z), the way its back looks (0: south). Low enough to see over, nobody's cover.
DUEL_CHAIRS = (
    (("chair", "slatted"), (-1.2, -8.93), 184.0), (("chair", "slatted"), (0.2, -8.95), 176.0), (("chair", "slatted"), (1.6, -8.93), 181.0),
    (("chair", "slatted"), (-0.5, -7.47), 3.0), (("chair", "slatted"), (1.0, -7.42), -12.0),
    (("chair", "library"), (-15.0, -7.25), 6.0), (("chair", "library"), (13.0, -12.25), 180.0), (("chair", "library"), (-3.5, 10.75), -8.0),
    (("stool", "tavern"), (-14.6, -0.7), 10.0), (("stool", "tavern"), (-13.5, -0.68), 40.0), (("stool", "tavern"), (-15.0, 2.75), 25.0), (("stool", "tavern"), (12.1, 1.65), 60.0),
    (("chair", "plain"), (16.2, 0.1), -84.0), (("chair", "plain"), (17.8, 0.95), 92.0))
# What stands along the duel's walls: room, wall, the middle along it, model, the colour it gives back, and whether its long side
# runs along the wall though the model's front is a short one. Bodies, light and eyes meet a box of its size.
DUEL_ALONG = (
    ("Library", "west", -13.0, ("library", "case_c"), "books"), ("Library", "north", -11.4, ("library", "case_a"), "books"),
    ("Library", "south", -12.0, ("furnishing", "chamber_fireplace"), "ashlar"), ("Library", "south", -9.4, ("library", "globe"), "wood"),
    ("Library", "west", -8.5, ("library", "reading_desk"), "wood"), ("Library", "south", -14.3, ("library", "wing_chair"), "carpet_red"),
    ("Library", "north", -15.4, ("chest", "dowry"), "wood"),
    ("Hall", "north", -3.7, ("furnishing", "sideboard"), "wood_ebony"), ("Hall", "west", -8.9, ("furnishing", "settee"), "carpet_red"),
    ("Hall", "east", -12.6, ("furnishing", "fireplace"), "ashlar"), ("Hall", "south", 0.8, ("bench", "long"), "wood"),
    ("Hall", "south", -5.6, ("planter", "tub"), "leaves"), ("Hall", "north", 1.4, ("chair", "library"), "wood"),
    ("Treasury", "north", 17.3, ("library", "case_b"), "books"), ("Treasury", "north", 11.1, ("furnishing", "cabinet"), "wood_ebony"),
    ("Treasury", "east", -11.8, ("furnishing", "wardrobe"), "wood_dark"), ("Treasury", "south", 9.6, ("chest", "dowry"), "wood"),
    ("Treasury", "south", 11.9, ("library", "wing_chair"), "carpet_red"), ("Treasury", "south", 19.3, ("chest", "travel"), "wood"),
    ("Treasury", "west", -12.9, ("furnishing", "nightstand"), "wood_ebony"),
    ("Kitchen", "north", -12.0, ("furnishing", "hearth"), "wood_dark"), ("Kitchen", "north", -9.3, ("shelf", "kitchen"), "wood"),
    ("Kitchen", "west", -2.9, ("barrel", "wine"), "wood"), ("Kitchen", "west", -2.1, ("barrel", "wine"), "wood"),
    ("Kitchen", "south", -15.6, ("shelf", "cellar"), "wood"), ("Kitchen", "south", -17.3, ("barrel", "water"), "wood"),
    ("Kitchen", "south", -18.1, ("sack", "grain"), "linen"), ("Kitchen", "north", -14.4, ("basket", "laundry"), "wood"),
    # Oil for the guard's lamp, far from what the thief is after (duel_oil): a keg with a lantern on it.
    ("Kitchen", "south", -14.3, ("barrel", "keg"), "wood"), ("Guardroom", "south", 14.2, ("barrel", "keg"), "wood"), ("Entry", "west", 7.7, ("barrel", "keg"), "wood"),
    ("Courtyard", "north", 0.5, ("bench", "long"), "wood"), ("Courtyard", "north", -1.3, ("planter", "tub"), "leaves"),
    ("Courtyard", "north", 2.3, ("planter", "tub"), "leaves"), ("Courtyard", "south", -2.4, ("bench", "long"), "wood"),
    ("Courtyard", "south", -4.3, ("planter", "tub"), "leaves"), ("Courtyard", "east", 4.4, ("barrel", "water"), "wood"),
    ("Courtyard", "south", 0.3, ("planter", "tub"), "leaves"), ("Courtyard", "west", -4.9, ("planter", "pot"), "leaves"),
    ("Guardroom", "north", 13.3, ("stove", "box"), "wood_dark"), ("Guardroom", "north", 11.2, ("bench", "long"), "wood"),
    ("Guardroom", "north", 19.5, ("bed", "plain"), "linen", True), ("Guardroom", "south", 17.0, ("furnishing", "wardrobe"), "wood_dark"),
    ("Guardroom", "south", 19.2, ("chest", "travel"), "wood"), ("Guardroom", "south", 9.6, ("shelf", "cellar"), "wood"),
    ("Guardroom", "south", 15.2, ("chair", "plain"), "wood"),
    ("Cellar", "west", 7.0, ("barrel", "wine"), "wood"), ("Cellar", "west", 7.8, ("barrel", "wine"), "wood"), ("Cellar", "west", 8.6, ("barrel", "wine"), "wood"),
    ("Cellar", "south", -17.4, ("cask", "great"), "wood"), ("Cellar", "south", -15.7, ("cask", "great"), "wood"),
    ("Cellar", "north", -17.6, ("wine_rack", "wall"), "wood"), ("Cellar", "north", -16.0, ("wine_rack", "wall"), "wood"),
    ("Cellar", "east", 9.2, ("shelf", "cellar"), "wood"), ("Cellar", "west", 11.6, ("crate", "large"), "wood"), ("Cellar", "west", 12.5, ("crate", "banded"), "wood"),
    ("Entry", "north", -0.6, ("furnishing", "fireplace"), "ashlar"), ("Entry", "west", 9.4, ("furnishing", "settee"), "carpet_red"),
    ("Entry", "east", 12.5, ("chest", "dowry"), "wood"), ("Entry", "south", -0.6, ("bench", "long"), "wood"),
    ("Entry", "south", -2.6, ("furnishing", "coat_stand"), "wood_dark"), ("Entry", "north", -5.0, ("planter", "tub"), "leaves"),
    ("Chapel", "south", 14.6, ("masonry", "sarcophagus"), "ashlar", True), ("Chapel", "west", 11.6, ("bench", "long"), "wood"),
    ("Chapel", "west", 14.0, ("bench", "short"), "wood"), ("Chapel", "north", 17.6, ("bench", "long"), "wood"),
    ("Chapel", "east", 8.8, ("library", "reading_desk"), "wood"), ("Chapel", "north", 9.6, ("furnishing", "cabinet"), "wood_ebony"),
    ("Chapel", "east", 12.6, ("planter", "pot"), "leaves"))


def duel_along(doc, keep, blocks, plan=duel, pieces=DUEL_ALONG):
    """Stands furniture against the walls (`pieces`, as DUEL_ALONG) of a plan's rooms. `keep`: ((x, z), metres) that stay free; `blocks`: what
    stands in the rooms, (x, z, width, depth), to be walked round. Returns the tops by number."""
    tops, taken = [], []
    for i, (room, wall, along, model, albedo, *turned) in enumerate(pieces, 1):
        low, high = (prop_provenance(*model)["bounds"][k] for k in ("min", "max"))
        wide, tall, deep = (high[k] - low[k] for k in range(3))
        yaw = {"south": 0.0, "north": 180.0, "west": -90.0, "east": 90.0}[wall]
        if turned:
            wide, deep, yaw = deep, wide, yaw + 90.0
        x0, z0, x1, z1 = plan.rect(room)
        out = 0.2 + 0.055 + deep / 2  # clear of the skirting and the stones
        x, z = {"south": (along, z1 - out), "north": (along, z0 + out), "west": (x0 + out, along), "east": (x1 - out, along)}[wall]
        across_x = wall in ("south", "north")
        w, d = (wide, deep) if across_x else (deep, wide)
        for (px, pz), free in keep:
            gap = math.hypot(max(abs(px - x) - w / 2, 0.0), max(abs(pz - z) - d / 2, 0.0))
            assert gap >= free, f"{model} in the {room} stands {gap:.2f} m from ({px}, {pz}), not {free}"
        for ox, oz, ow, od in taken:
            assert abs(ox - x) >= (ow + w) / 2 - 0.01 or abs(oz - z) >= (od + d) / 2 - 0.01, f"{model} in the {room} stands in another piece"
        for bx, bz, bw, bd in blocks:
            gap = math.hypot(max(abs(bx - x) - (bw + w) / 2, 0.0), max(abs(bz - z) - (bd + d) / 2, 0.0))
            assert gap >= 0.95, f"only {gap:.2f} m between {model} in the {room} and what stands at ({bx}, {bz})"
        taken.append((x, z, w, d))
        stop = min(tall, plan.HEIGHTS[room]) if tall < 1.3 else max(min(tall, plan.HEIGHTS[room]), 2.3)  # what is not low cannot be jumped on from what is
        doc.add(f"Along{i}", Transform=transform((round(x, 3), round(stop / 2, 3), round(z, 3)), scale=(round(w, 3), round(stop, 3), round(d, 3))),
                Material=material({**DUEL_ALBEDO, "wood_dark": (0.05, 0.045, 0.04)}.get(albedo, (0.1, 0.07, 0.04)), roughness=0.9), BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]})
        centre = [(low[k] + high[k]) / 2 for k in range(3)]
        a = math.radians(yaw)
        mesh_only(doc, f"Along{i}Look", model, (round(x - centre[0] * math.cos(a) - centre[2] * math.sin(a), 3), round(-low[1], 3),
                                                round(z + centre[0] * math.sin(a) - centre[2] * math.cos(a), 3)), yaw)
        tops.append((room, model, x, z, tall, yaw))
    return tops


def duel_solid(doc, name, position, size, albedo):
    """What bodies, light and eyes meet; something else draws it."""
    doc.add(name, Transform=transform(tuple(round(c, 4) for c in position), scale=tuple(round(c, 4) for c in size)),
            Material=material(albedo, roughness=0.9), BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]})


def duel_lights(doc, torches, lamps):
    """The flames on stands (x, z, reach) and the electric lamps (x, z, reach, its switch's x, z and yaw)."""
    for i, (x, z, reach) in enumerate(torches):
        post = torch_prefab_entities(doc, (x, 0, z), shadows=True, name=f"Torch{i + 1}",
                                     light={"Range": reach * DUEL_REACH, "Intensity": DUEL_TORCH, "Flicker": 0.12, "SourceRadius": DUEL_SOURCE})
        parts = {e["Components"]["Tag"]["Tag"]: e for e in doc.entities if e.get("Parent") == post}
        drawn_elsewhere(parts["Pole"], (0.05, 0.05, 0.05))
        doc.entities.remove(parts["Wrap"])
        mesh_only(doc, "Stand", ("duel", "torch_stand"), (0, 0, 0), parent=post, shadows=False)
    for i, (x, z, reach, sx, sz, yaw) in enumerate(lamps):
        lamp = doc.add(f"Lamp{i + 1}", Transform=transform((x, 0, z)))
        doc.add("Post", lamp, Transform=transform((0, 0.8, 0), scale=(0.07, 1.6, 0.07)), Material=material((0.35, 0.24, 0.1), roughness=0.4), BoxCollider={})
        mesh_only(doc, "Stand", ("duel", "lamp_stand"), (0, 0, 0), parent=lamp, shadows=False)
        doc.add("Bulb", lamp, Transform=transform((0, 1.75, 0), scale=(0.22, 0.24, 0.22)), Mesh={"Mesh": "builtin:sphere", "CastShadows": False},
                Material=material((1.0, 0.9, 0.7), emissive=6.0, emissive_color=(1.0, 0.8, 0.5)),
                PointLight={"Color": [1.0, 0.8, 0.52], "Intensity": DUEL_LAMP, "Range": reach * DUEL_REACH, "CastShadows": True, "SourceRadius": DUEL_SOURCE})
        plate = doc.add(f"Switch{i + 1}", Transform=transform((sx, 1.25, sz), rotation=(0, yaw, 0)))
        doc.add("Plate", plate, Transform=transform(scale=(0.16, 0.22, 0.04)), Mesh={"Mesh": "builtin:cube"},
                Material=material((0.55, 0.45, 0.3), roughness=0.4, metallic=0.6))
        doc.add("Handle", plate, Transform=transform((0, 0, -0.05), scale=(0.035, 0.035, 0.1)), Mesh={"Mesh": "builtin:cube", "CastShadows": False},
                Material=material((0.15, 0.12, 0.1)))
        # A spark behind glass, so that it can be found in the dark: too small to light anything.
        doc.add("Spark", plate, Transform=transform((0, 0.075, -0.025), scale=(0.02, 0.02, 0.02)), Mesh={"Mesh": "builtin:cube", "CastShadows": False},
                Material=material((1.0, 0.5, 0.2), emissive=0.2, emissive_color=(1.0, 0.5, 0.2)))


def duel_landmarks(doc, doorways, height):
    """Doorway1.. over each doorway (x, z, is its wall along x, width), and the studs beside it."""
    thick = duel.WALL
    for i, (x, z, along_x, wide) in enumerate(doorways):
        doc.add(f"Doorway{i + 1}", Transform=transform((x, height, z), rotation=(0, 0 if along_x else 90, 0)))
        for side in (-1, 1):
            for face in (-1, 1):
                along, across = side * (wide / 2 + 0.06), face * (thick / 2 + 0.036)
                at = (x + along, 0.3, z + across) if along_x else (x + across, 0.3, z + along)
                doc.add(f"Stud{i + 1}", Transform=transform(at, scale=(0.035, 0.035, 0.02) if along_x else (0.02, 0.035, 0.035)),
                        Mesh={"Mesh": "builtin:sphere", "CastShadows": False},
                        Material=material((0.3, 0.2, 0.1), roughness=0.5, emissive=0.03, emissive_color=(1.0, 0.62, 0.3)))


def duel_oil(doc, along, targets):
    """Fuel1.. before every keg that stands along a wall; a cold lantern on it says what it is for."""
    oil = 0
    for room, (family, variant), x, z, tall, yaw in along:
        if (family, variant) != ("barrel", "keg"):
            continue
        oil += 1
        ahead = (-math.sin(math.radians(yaw)), -math.cos(math.radians(yaw)))
        doc.add(f"Fuel{oil}", Transform=transform((round(x + ahead[0] * 0.55, 3), 0, round(z + ahead[1] * 0.55, 3))))
        mesh_only(doc, f"Fuel{oil}Lantern", ("lantern", "cold"), (x, round(tall + 0.262, 3), z), yaw + 20, shadows=False)
        for target in targets:
            assert math.dist((x, z), target) > 8.0, f"oil in the {room} beside what the thief is after"
    assert oil == 3, "the guard needs his oil"


def duel_fires(doc, along, fires, heights):
    """Fire1.. in the hearths along the walls of the rooms that `fires` names."""
    hearths = [(room, fires[room], x, z, yaw, prop_provenance(*model)["bounds"]) for room, model, x, z, _, yaw in along
               if room in fires and model[1] in ("fireplace", "hearth")]
    assert len(hearths) == len(fires), "a fire without a hearth"
    for i, (room, (strength, reach), x, z, yaw, bounds) in enumerate(hearths, 1):
        ahead = (-math.sin(math.radians(yaw)), -math.cos(math.radians(yaw)))
        out = (bounds["max"][2] - bounds["min"][2]) / 2 + 0.2
        fire = doc.add(f"Fire{i}", Transform=transform((round(x + ahead[0] * out, 3), 0, round(z + ahead[1] * out, 3)), (0, yaw, 0)),
                       AudioSource={"Clip": "Audio/Generated/Fire_02.wav", "Loop": True, "PlayOnStart": True, "Spatial": True, "Volume": 0.5,
                                    "MinDistance": 1.0, "MaxDistance": 9.0})
        doc.add("Flame", fire, Transform=transform((0, 0.24, out)), Flame={"Height": 0.5, "Radius": 0.26, "Intensity": 6.0})
        doc.add("Light", fire, Transform=transform((0, 0.6, 0)),
                PointLight={"Color": [1.0, 0.46, 0.17], "Intensity": strength, "Range": reach, "Flicker": 0.2, "CastShadows": True, "SourceRadius": DUEL_SOURCE})
        doc.add(f"Smoke{i}", Transform=transform((round(x + ahead[0] * (out + 1.0), 3), round(heights[room] - 0.9, 3), round(z + ahead[1] * (out + 1.0), 3))),
                FogVolume={"HalfExtents": [2.6, 0.8, 1.6] if abs(ahead[1]) > 0.5 else [1.6, 0.8, 2.6], "Density": DUEL_SMOKE, "EdgeFade": 0.5, "Color": [1.0, 0.9, 0.8]})
        doc.add("Glow", fire, Transform=transform((0, 0.45, 0.08)),  # in front of the hearth: its box is solid
                PointLight={"Color": [1.0, 0.42, 0.14], "Intensity": 1.6, "Range": 1.3, "Flicker": 0.3, "CastShadows": False})


def duel_players(doc, guard, thief):
    """Where each of them starts, (x, z, yaw), and who stands in for him."""
    for name, x, z, yaw, character in (("Guard", *guard, WATCHMAN), ("Thief", *thief, THIEF)):
        doc.add(f"Spawn{name}", Transform=transform((x, 0, z), (0, yaw, 0)))
        entity = doc.add(name, Transform=transform((x, 0.02, z), (0, yaw, 0)), CharacterController={"Radius": 0.3, "Height": 1.8})
        character_model(doc, entity, character)
    doc.add("Duel", Transform=transform(), Script={"Script": "Scripts/Pvp/Duel.lua"})


def build_duel_lab():
    """Two players, a guard and a thief, over the network (docs/Multiplayer.md): nine rooms in three rows, every two
    neighbours joined by a doorway that does not face the next one, six of them with a door. Only the torches, the lamps, the fires, the candles and the moon give light, straight and
    off the walls (Room, Open), and what they do not reach is black (BlackFloor). Not the game's map: the place to play the rules.
    Plain boxes are what bodies, light and eyes meet; Tools/PropGen's `duel` rooms and the manor's furniture draw them.
    Scripts/Pvp/World.lua finds its places by their names."""
    doc = Document("PenumbraScene")
    doc.add("Environment", Transform=transform(), Environment={
        "EnvironmentIntensity": 0.0, "SkyboxIntensity": 0.0, "AmbientColor": [0.0, 0.0, 0.0], "Exposure": 1.4, "FogDensity": DUEL_HAZE,
        "FogColor": [0.0, 0.0, 0.0], "SSAOEnabled": True, "BloomIntensity": 0.05, "BlackFloor": DUEL_BLACK})  # Exposure: Scripts/Pvp/Rules.lua sets it
    doc.add("Camera", Transform=transform((0, 30, 24), (-55, 0, 0)), Camera={"VerticalFOV": 65.0, "NearClip": 0.05, "FarClip": 300.0})
    doc.add("NavMesh", Transform=transform(), NavMesh={})
    thick = duel.WALL

    def solid(name, position, size, albedo):
        duel_solid(doc, name, position, size, albedo)

    def wall_colour(room):
        style = duel.STYLES[room]
        wall, foot = DUEL_ALBEDO[style["wall"]], DUEL_ALBEDO[style.get("wainscot", style["wall"])]
        share = style.get("dado", 0.0) / duel.HEIGHTS[room]
        return tuple(round(a * (1 - share) + b * share, 3) for a, b in zip(wall, foot))

    # Every room: its floor and ceiling, its light, its look.
    for number, room in enumerate(duel.NAMES, 1):
        x0, z0, x1, z1 = duel.rect(room)
        x, z = duel.origin(room)
        height = duel.HEIGHTS[room]
        low = (x0 - (1.0 if x0 == duel.COLUMNS[0] else 0.0), z0 - (1.0 if z0 == duel.ROWS[0] else 0.0))
        high = (x1 + (1.0 if x1 == duel.COLUMNS[-1] else 0.0), z1 + (1.0 if z1 == duel.ROWS[-1] else 0.0))
        middle, size = [(a + b) / 2 for a, b in zip(low, high)], [b - a for a, b in zip(low, high)]
        style = duel.STYLES[room]
        solid(f"Ground{number}", (middle[0], -0.5, middle[1]), (size[0], 1, size[1]), DUEL_ALBEDO[style["floor"]])
        solid(f"Ceiling{number}", (middle[0], height + 0.1, middle[1]), (size[0], 0.2, size[1]), DUEL_ALBEDO[style["ceiling"]])
        doc.add(f"Room{number}", Transform=transform((x, 0, z)))
        # Its walls give the lamps' light back, out through the doorways too (docs/Rendering.md, "Open rooms").
        doc.add(f"Bounds{number}", Transform=transform((x, height / 2, z)), Room={
            "HalfExtents": [(x1 - x0) / 2, height / 2, (z1 - z0) / 2], "SkyLight": 0.0, "Bounce": DUEL_BOUNCE, "Open": True,
            "Grime": 0.45, "GrimeReach": 0.7})
        key = room.lower()
        mesh_only(doc, f"{room}Look", ("duel", f"room_{key}"), (x, 0, z), shadows=False)
        mesh_only(doc, f"{room}Ceiling", ("duel", f"ceiling_{key}"), (x, height - duel.DROP, z), shadows=False)
        if room in duel.PANELLED:
            mesh_only(doc, f"{room}Panels", ("duel", f"panels_{key}"), (x, 0.2, z), shadows=False)
    for variant, spec in duel_stone.VARIANTS.items():
        x, z = duel_stone.origin(duel, **spec)
        mesh_only(doc, f"Stone_{variant}", ("duel_stone", variant), (round(x, 4), 0, round(z, 4)), shadows=False)

    # The walls: between the doorways from the floor up, over each a lintel; as two leaves, each the colour of the room it faces.
    count = 0
    lines = [("x", line, duel.ROWS) for line in duel.COLUMNS] + [("z", line, duel.COLUMNS) for line in duel.ROWS]
    doorways = []

    def room_at(x, z):
        return next((n for n in duel.NAMES if duel.rect(n)[0] < x < duel.rect(n)[2] and duel.rect(n)[1] < z < duel.rect(n)[3]), None)

    def leaves(name, axis, line, a, b, low):
        sides = [room_at(line + side, (a + b) / 2) if axis == "x" else room_at((a + b) / 2, line + side) for side in (-1, 1)]
        top = max(duel.HEIGHTS[room] for room in sides if room)  # up to the higher one's ceiling
        for side, room in zip((-1, 1), sides):
            at, along = line + side * thick / 4, (a + b) / 2
            position = (at, (low + top) / 2, along) if axis == "x" else (along, (low + top) / 2, at)
            size = (thick / 2, top - low, b - a) if axis == "x" else (b - a, top - low, thick / 2)
            solid(f"{name}_{'ab'[side > 0]}", position, size, wall_colour(room) if room else MANOR_ALBEDO["front_rubble"])
        # What casts the wall's shadow: the drawn rooms are seen from inside only. Behind
        # the windows' panes.
        wide, tall, a, b = thick - 0.24, top - low - 0.02, a + 0.01, b - 0.01
        doc.add(f"{name}Shade", Transform=transform((line, (low + top) / 2, (a + b) / 2) if axis == "x" else ((a + b) / 2, (low + top) / 2, line),
                                                       scale=(wide, tall, round(b - a, 4)) if axis == "x" else (round(b - a, 4), tall, wide)),
                Mesh={"Mesh": "builtin:cube"}, Material=material((0.02, 0.018, 0.016), roughness=1.0))

    for axis, line, cuts in lines:
        for start, end in zip(cuts, cuts[1:]):
            at = start
            for low, high, _, top in sorted(duel.doorways(axis, line, start, end)) + [(end, end, 0.0, 0.0)]:
                count += 1
                leaves(f"Wall{count}", axis, line, at, low, 0.0)
                if high > low:
                    leaves(f"Lintel{count}", axis, line, low, high, top)
                    place = (line, (low + high) / 2) if axis == "x" else ((low + high) / 2, line)
                    place = min(duel.DOORS + tuple((ox, oz) for ox, oz, *_ in duel.OPENINGS), key=lambda p: math.dist(p, place))
                    doorways.append((*place, axis == "z", round(high - low, 4)))
                    if place in duel.DOORS:
                        hinge = (round(low, 4), 0, line) if axis == "z" else (line, 0, round(low, 4))
                        add_door(doc, f"Door{duel.DOORS.index(place) + 1}", hinge, 0 if axis == "z" else -90, width=duel.DOOR[0], height=duel.DOOR[1], script=False)
                    at = high

    # Floors that sound different, with the quiet way seldom the short one. The rest is stone.
    for i, (surface, x, z, w, d) in enumerate((("Carpet", -15.0, -12.8, 9.0, 3.0), ("Wood", 14.5, -9.0, 9.0, 4.5), ("Gravel", -14.5, 0.5, 5.0, 8.5),
                                               ("Grass", 3.0, -2.5, 5.0, 3.5), ("Metal", 13.0, 0.0, 3.0, 7.5), ("Wood", -14.5, 10.5, 4.0, 8.0),
                                               ("Carpet", 15.4, 13.5, 8.2, 2.5), ("Moss", 5.2, 9.0, 2.5, 4.0))):
        floor_patch(doc, f"Floor{i + 1}", surface, (x, z), (w, d))
        texture, tint, metres = DUEL_FLOORS[surface]
        doc.entities[-1]["Components"]["Material"] = tiled_material(texture, tint, (d / metres, w / metres) if metres else (d / 2.2, w / 3.0))
        doc.entities[-1]["Components"]["Mesh"]["CastShadows"] = False

    # Things to go round and to hide behind: (x, z, width, height, depth). The low ones carry loot and can be
    # jumped on; the others are higher than a jump from one of them, so nobody stands above a sword.
    tables = ((-15.0, -8.0, 2.4, 0.8, 1.0), (-4.0, -9.5, 1.0, 0.8, 2.4), (13.0, -11.5, 2.4, 0.8, 1.0), (-14.0, -1.5, 2.6, 0.8, 1.2),
              (17.0, 0.5, 1.2, 0.8, 2.4), (-17.5, 10.0, 1.0, 0.8, 2.4), (-3.5, 10.0, 2.4, 0.8, 1.0), (13.5, 11.0, 1.0, 0.8, 2.0))
    looks = ((("furnishing", "desk"), 1, False, 0.0, "wood_ebony"), (("bar", "counter"), 1, False, 90.0, "wood"),
             (("furnishing", "desk"), 1, False, 180.0, "wood_ebony"), (("furnishing", "work_table"), 1, False, 0.0, "wood"),
             (("furnishing", "work_table"), 1, False, 90.0, "wood"), (("crate", "large"), 3, False, 90.0, "wood"),
             (("furnishing", "desk"), 1, False, 0.0, "wood_ebony"), (("masonry", "sarcophagus"), 1, False, 0.0, "ashlar"))
    for i, (place, look) in enumerate(zip(tables, looks)):
        duel_furniture(doc, f"Table{i + 1}", place, look)
    covers = (((-11.0, -11.0, 0.8, 2.2, 3.0), (("library", "case_a"), 2, True, 90.0, "books")),
              ((17.5, -9.0, 0.8, 2.2, 3.0), (("library", "case_b"), 2, True, 90.0, "books")),
              ((-18.0, 3.0, 2.6, 2.2, 0.8), (("taproom", "dresser"), 2, True, 0.0, "wood")),
              ((11.5, -2.5, 2.6, 2.2, 0.8), (("furnishing", "cabinet"), 1, True, 0.0, "wood_ebony")),
              ((-12.5, 13.0, 2.6, 2.2, 0.8), (("wine_rack", "wall"), 2, True, 0.0, "wood")),
              ((17.0, 8.5, 2.6, 2.2, 0.8), (("library", "case_c"), 2, True, 0.0, "books")))
    for i, (place, look) in enumerate(covers):
        duel_furniture(doc, f"Cover{i + 1}", place, look)
    for i, (place, look, things) in enumerate(DUEL_ISLANDS):
        duel_furniture(doc, f"Island{i + 1}", place, look)
        for k, (model, x, z, yaw) in enumerate(things):
            flat = yaw == "flat"  # a sword on its side
            mesh_only(doc, f"Island{i + 1}Top{k + 1}", model, (place[0] + x - (0.4 if flat else 0.0), place[3] + (0.02 if flat else 0.0), place[1] + z), 0.0 if flat else yaw, shadows=False)
            if flat:
                doc.entities[-1]["Components"]["Transform"]["Rotation"] = [90.0, 90.0, 0.0]
    ring = prop_provenance("furnishing", "chandelier")["bounds"]["max"][1]
    chandelier = mesh_only(doc, "Chandelier", ("furnishing", "chandelier"), (0.2, round(duel.HEIGHTS["Hall"] - duel.DROP - ring, 3), -8.2), shadows=False)
    crown = prop_provenance("furnishing", "chandelier")["parameters"]
    for index in range(crown["candles"]):
        a = 2 * math.pi * (index + 0.5) / crown["candles"]
        doc.add("Flame", chandelier, Transform=transform((round(crown["radius"] * math.cos(a), 3), 0.195, round(crown["radius"] * math.sin(a), 3))),
                Flame={"Height": 0.075, "Radius": 0.015, "Intensity": 4.0})
    for i, yaw in enumerate((-35.0, 0.0, 35.0)):  # over the guardroom's stove
        mesh_only(doc, f"WallSword{i + 1}", ("weapon", "sword"), (11.2 + 0.3 * (i - 1), 1.6, -5.24), 180.0, shadows=False)
        doc.entities[-1]["Components"]["Transform"]["Rotation"] = [0.0, 180.0, yaw]
    for i, (x, z) in enumerate(((3.0, -11.0), (-3.0, -1.0), (3.0, 1.2), (1.5, 9.0))):
        solid(f"Pillar{i + 1}", (x, 1.3, z), (1.2, 2.6, 1.2), MANOR_ALBEDO["ashlar"])
        duel_fitted(doc, f"Pillar{i + 1}Look", ("column", "pier"), (x, z), (1.2, duel.HEIGHTS[room_at(x, z)], 1.2))

    # Light: Torch1.. (a flame the thief can put out and the guard can light again), Lamp1.. (electric; Switch1.. on the wall of the
    # same number turns it off and on, and it can be smashed). The rest of the map is dark.
    duel_lights(doc, DUEL_TORCHES, DUEL_LAMPS)

    # The candles that burn: Candle1.., their holders on a table, their place on the floor beside it.
    for i, (x, y, z, strength, reach, holder) in enumerate(DUEL_CANDLES, 1):
        candle = doc.add(f"Candle{i}", Transform=transform((x, 0, z)))
        if holder == "chandelier":  # it has its own flames
            tall = 0.0
        else:
            model = ("candlestick" if holder == "table" else "candle", holder)
            tall = prop_provenance(*model)["bounds"]["max"][1]
            mesh_only(doc, "Holder", model, (0, y, 0), parent=candle, shadows=False)
            doc.add("Flame", candle, Transform=transform((0, y + tall + 0.005, 0)), Flame={"Height": 0.08, "Radius": 0.016, "Intensity": 4.0})
        doc.add("Light", candle, Transform=transform((0, y + tall + 0.12, 0)),
                PointLight={"Color": [1.0, 0.68, 0.36], "Intensity": strength, "Range": reach, "Flicker": 0.12, "CastShadows": True, "SourceRadius": 0.4})

    # The moon through some of the windows; every pane shows the night, and stands out behind whoever passes it (Sight.lua: Window1..).
    top = manor.WINDOW[2] + manor.WINDOW[1]
    for i, (axis, line, along) in enumerate(duel.WINDOWS, 1):
        at = round(line - math.copysign(thick / 2 + 0.05, line), 3)  # just inside: the wall's collider is solid behind the pane
        doc.add(f"Window{i}", Transform=transform((at, manor.WINDOW[2] + manor.WINDOW[1] / 2, along) if axis == "x" else (along, manor.WINDOW[2] + manor.WINDOW[1] / 2, at),
                                                   (0, 90.0 if axis == "x" else 0.0, 0)))
    for i, (axis, line, along, strength) in enumerate(DUEL_MOON, 1):
        assert (axis, line, along) in duel.WINDOWS, f"no window for moon {i}"
        at = round(line - math.copysign(thick / 2 + 0.06, line), 3)
        yaw = (90.0 if line > 0 else -90.0) if axis == "x" else (0.0 if line > 0 else 180.0)
        doc.add(f"Moon{i}", Transform=transform((at, top - 0.1, along) if axis == "x" else (along, top - 0.1, at), (-52, yaw, 0)),
                SpotLight={"Color": UPPER_MOON["Color"], "Intensity": strength, "Range": 6.0, "InnerAngle": 12.0, "OuterAngle": 34.0, "CastShadows": True})

    # Mist where the moon comes in, smoke before the hearths' mouths (docs/Fog.md; the server's eyes see through and against it too).
    for i, (axis, line, along, _) in enumerate(DUEL_MOON, 1):
        inward = -math.copysign(1.5, line)
        at = (line + inward, 1.3, along) if axis == "x" else (along, 1.3, line + inward)
        doc.add(f"Mist{i}", Transform=transform(at), FogVolume={"HalfExtents": [1.4, 1.3, 1.1] if axis == "x" else [1.1, 1.3, 1.4], "Density": DUEL_SHAFTS, "EdgeFade": 0.6})

    # Faint landmarks, so that the dark can be walked: a small brass stud low on either side of every doorway, on both faces of the
    # wall, that catches a little light of its own. They light nothing.
    duel_landmarks(doc, doorways, min(duel.HEIGHTS.values()) - 0.1)

    for i, (prop, x, z) in enumerate((("candelabrum", -20.0, -14.0), ("jewel_box", 19.5, -13.5), ("ledger", 19.5, 13.5))):
        solid(f"Pedestal{i + 1}", (x, 0.45, z), (0.6, 0.9, 0.6), MANOR_ALBEDO["ashlar"])
        mesh_only(doc, f"Pedestal{i + 1}Look", ("duel", "pedestal"), (x, 0, z))
        mesh_only(doc, f"Target{i + 1}", ("loot", prop), (x, 0.9, z))  # no collider: it is gone once taken
    for i, (x, z, yaw) in enumerate(((-21.3, 0.0, 90), (21.3, 4.0, -90), (-21.3, 14.4, 90), (6.0, -15.4, 0))):
        add_prop(doc, "chest", "strongbox", (x, 0, z), yaw, name=f"Stash{i + 1}", variation=0.0)
    for i, (x, z, yaw) in enumerate(((-5.0, 15.76, 0), (21.76, -3.0, 90))):
        duel_fitted(doc, f"ExitDoor{i + 1}", ("door", "house"), (x, z), (1.4, 2.2, 0.08) if yaw == 0 else (0.08, 2.2, 1.4), yaw)
        for side in (-1, 1):  # its frame, blue as an exit's is
            along = side * 0.77
            box(doc, f"ExitFrame{i + 1}", (x + along, 1.12, z) if yaw == 0 else (x, 1.12, z + along), (0.14, 2.24, 0.12) if yaw == 0 else (0.12, 2.24, 0.14), (0.06, 0.1, 0.2), collider=False)
        box(doc, f"ExitFrame{i + 1}", (x, 2.31, z), (1.68, 0.14, 0.12) if yaw == 0 else (0.12, 0.14, 1.68), (0.06, 0.1, 0.2), collider=False)
        doc.add(f"Exit{i + 1}", Transform=transform((21.0, 0, z) if yaw else (x, 0, 15.0)))

    # On the walls and the floors: what tells one room from another. Nothing to bump into.
    for picture, position, yaw in (("ancestor_founder", (-20.2, 1.4, -5.7), 0.0), ("town_map", (-7.7, 1.4, -8.4), 90.0), ("mayor_portrait", (7.7, 1.45, -13.0), -90.0),
                                   ("heron_river", (11.0, 1.4, -5.7), 0.0), ("ancestor_lady", (21.8, 1.4, -6.8), 90.0), ("manor_vineyard", (-7.3, 1.45, 8.0), -90.0),
                                   ("feast_still_life", (7.3, 1.45, 12.5), 90.0), ("town_map", (7.7, 1.4, -1.5), -90.0)):
        assert all(math.dist(position[::2], way[:2]) > way[3] / 2 + 0.6 for way in doorways), f"{picture} hangs in a doorway"
        duel_picture(doc, picture, position, yaw)
    # Curtains at the windows of the rooms with panelling; ivy, straw and herbs where they belong.
    reach = thick / 2 + 0.09
    for i, (axis, line, along) in enumerate(duel.WINDOWS):
        inward = -math.copysign(reach, line)
        at = (line + inward, along) if axis == "x" else (along, line + inward)
        room = min(duel.NAMES, key=lambda name: math.dist(at, duel.origin(name)))
        if "wainscot" in duel.STYLES[room]:
            yaw = (90.0 if line > 0 else -90.0) if axis == "x" else (0.0 if line > 0 else 180.0)
            mesh_only(doc, f"Curtain{i + 1}", ("curtain", "tied"), (at[0], 0.42, at[1]), yaw, shadows=False)
    # The ivy covers no way through, or it would hide somebody whom the server takes to be in sight.
    for i, (variant, x, z, yaw) in enumerate((("tall", 0.6, -5.21, 180.0), ("patch", 7.21, 4.2, 90.0), ("patch", -2.6, 5.21, 0.0), ("corner", -6.2, -5.21, 180.0))):
        assert all(math.dist((x, z), way[:2]) > way[3] / 2 + 1.1 for way in doorways), f"ivy {i + 1} hangs in a doorway"
        mesh_only(doc, f"Ivy{i + 1}", ("ivy", variant), (x, -0.95 if variant == "tall" else -0.5 if variant == "patch" else 0.0, z), yaw, shadows=False)
    for i, (variant, x, z, yaw) in enumerate((("tuft", 1.3, -4.0, 20.0), ("tuft_dry", 5.0, -1.2, 75.0), ("tuft", 4.6, -3.7, 130.0), ("tuft", 2.0, -1.4, 200.0), ("tuft_dry", 3.3, -3.0, 310.0),
                                              ("straw", -16.5, 7.0, 15.0), ("straw", -19.8, 11.8, 80.0), ("straw", -12.0, 11.2, 140.0), ("straw", -18.5, -3.0, 40.0), ("straw", 18.6, 2.4, 100.0))):
        mesh_only(doc, f"Strewn{i + 1}", ("weeds", variant), (x, 0.0, z), yaw, shadows=False)
    # In the middle of the tables, between the places for loot and nothing like it, and on top of what is too high to climb.
    clutter = ((("book", "open"), -15.0, 0.8, -8.05, 170.0), (("book", "stack"), -14.6, 0.8, -7.8, 25.0), 
               (("tankard", "wood"), -4.15, 0.8, -9.3, 40.0), (("bottle", "squat"), -3.85, 0.8, -9.6, 0.0), (("tankard", "wood"), -4.0, 0.8, -9.8, 190.0),
               (("book", "stack"), 13.35, 0.8, -11.65, 70.0), (("book", "open"), 13.0, 0.8, -11.35, 5.0),
               (("food", "loaf"), -14.2, 0.8, -1.4, 20.0), (("food", "cheese"), -13.75, 0.8, -1.65, 0.0), (("pottery", "bowl"), -14.0, 0.8, -1.2, 0.0), (("cutlery", "knife"), -14.15, 0.8, -1.7, 35.0),
               (("tankard", "wood"), 17.15, 0.8, 0.3, 80.0), (("bottle", "wine"), 16.85, 0.8, 0.6, 0.0), (("food", "ham"), 17.05, 0.8, 0.75, 110.0),
               (("sack", "flour"), -17.5, 0.8, 10.0, 80.0), (("book", "lying"), -3.6, 0.8, 9.85, 30.0), (("bottle", "squat"), -3.9, 0.8, 10.2, 0.0),
               (("basket", "round"), -18.6, 2.2, 3.0, 0.0), (("pottery", "storage_jar"), -17.4, 2.2, 3.0, 0.0), (("basket", "laundry"), 11.9, 2.2, -2.5, 0.0),
               (("pottery", "jug"), -13.3, 2.2, 13.0, 0.0), (("basket", "round"), -11.8, 2.2, 13.0, 40.0), (("book", "stack"), 17.7, 2.2, 8.5, 60.0), (("book", "stack"), -11.0, 2.2, -11.8, 15.0))
    for i, (model, x, y, z, yaw) in enumerate(clutter):
        mesh_only(doc, f"Clutter{i + 1}", model, (x, y, z), yaw, shadows=y > 1.0)
    for i, (x, z) in enumerate(((-17.0, -1.2), (-15.0, 1.6), (-12.0, -2.6))):
        mesh_only(doc, f"Herbs{i + 1}", ("taproom", "herbs"), (x, round(duel.HEIGHTS["Kitchen"] - 0.21 - 0.8, 3), z), 90.0, shadows=False)
    soot = {**TAVERN_SOOT, "Strength": 0.75}
    for i, (x, y, z, half) in enumerate(((3.6, 2.3, -15.75, (0.5, 0.7, 0.15)), (-19.0, 2.3, -5.25, (0.5, 0.7, 0.15)), (-7.25, 2.3, 0.3, (0.15, 0.7, 0.5)),
                                         (7.25, 2.3, -2.6, (0.15, 0.7, 0.5)), (-14.0, 2.3, 5.75, (0.5, 0.7, 0.15)), (-10.9, 2.3, 15.75, (0.5, 0.7, 0.15)),
                                         (13.0, 2.3, 5.75, (0.5, 0.7, 0.15)))):
        doc.add(f"TorchSoot{i + 1}", Transform=transform((x, y, z)), Decal={**soot, "HalfExtents": list(half)})
    damp = {"Color": [0.02, 0.03, 0.016], "Strength": 0.7, "Softness": 0.6, "Breakup": 0.75, "NoiseScale": 0.3, "Wetness": 0.6}
    for i, (x, z, hx, hy, hz) in enumerate(((-21.8, 8.6, 0.3, 0.7, 1.6), (-16.5, 15.8, 1.8, 0.6, 0.3), (-7.7, 9.8, 0.3, 0.7, 1.5), (-1.0, -5.3, 1.2, 0.6, 0.3),
                                             (0.6, 5.3, 1.3, 0.6, 0.3), (-21.8, -2.4, 0.3, 0.5, 1.2))):
        doc.add(f"Damp{i + 1}", Transform=transform((x, hy * 0.7, z)), Decal={**damp, "HalfExtents": [hx, hy, hz]})
    wear = {"Color": [0.04, 0.032, 0.025], "Strength": 0.4, "Softness": 0.8, "Breakup": 0.6, "NoiseScale": 0.25}
    for i, (x, z, along_x, wide) in enumerate(doorways):
        doc.add(f"Wear{i + 1}", Transform=transform((x, 0, z)), Decal={**wear, "HalfExtents": [wide / 2, 0.05, 1.3] if along_x else [1.3, 0.05, wide / 2]})

    # Where small loot may lie: on every table, twice, and in corners. A round draws twenty of them.
    spots = [(x + side * (w / 2 - 0.35 if w > d else 0), h, z + side * (d / 2 - 0.35 if d >= w else 0))
             for x, z, w, h, d in tables for side in (-1, 1)]
    spots += [(x, 0.0, z) for x, z in ((-21.0, -7.0), (-9.0, -15.0), (-6.5, -15.0), (6.6, -6.6), (9.0, -15.0), (21.0, -7.0), (-21.0, -4.5),
                                       (-9.0, 4.6), (-6.5, 4.5), (6.5, -4.5), (9.0, -4.6), (20.9, -0.5), (-9.0, 7.0), (-9.0, 15.0),
                                       (6.5, 15.0), (-6.5, 7.0), (9.0, 15.0), (21.0, 7.0))]
    for i, position in enumerate(spots):
        doc.add(f"LootSpot{i + 1}", Transform=transform(position))

    # Furniture along the walls, out of the way of everything that is used or walked through.
    keep = [((x, z), wide / 2 + 0.35) for x, z, _, wide in doorways] + [(spot[::2], 0.45) for spot in spots if spot[1] == 0.0]
    keep += [((x, z), 0.45) for x, z, _ in DUEL_TORCHES] + [((x, z), 0.45) for x, z, *_ in DUEL_LAMPS] + [((sx, sz), 0.5) for *_, sx, sz, _ in DUEL_LAMPS]
    keep += [((-21.3, 0.0), 0.9), ((21.3, 4.0), 0.9), ((-21.3, 14.4), 0.9), ((6.0, -15.4), 0.9), ((-5.0, 15.0), 1.1), ((21.0, -3.0), 0.8),
             ((-20.0, -14.0), 0.9), ((19.5, -13.5), 0.9), ((19.5, 13.5), 0.9), ((0.0, -13.5), 0.8), ((4.5, 13.5), 0.8)]
    blocks = [(x, z, w, d) for x, z, w, _, d in tables + tuple(place for place, _ in covers) + tuple(place for place, *_ in DUEL_ISLANDS)] + [(x, z, 1.2, 1.2) for x, z in ((3.0, -11.0), (-3.0, -1.0), (3.0, 1.2), (1.5, 9.0))]
    for i, (x, z, w, _, d) in enumerate([place for place, *_ in DUEL_ISLANDS]):
        rest = blocks[:len(tables) + len(covers)] + blocks[len(tables) + len(covers) + len(DUEL_ISLANDS):]
        for (px, pz), free in keep:
            assert math.hypot(max(abs(px - x) - w / 2, 0.0), max(abs(pz - z) - d / 2, 0.0)) >= free, f"island {i + 1} stands by ({px}, {pz})"
        for bx, bz, bw, bd in rest:
            gap = math.hypot(max(abs(bx - x) - (bw + w) / 2, 0.0), max(abs(bz - z) - (bd + d) / 2, 0.0))
            assert gap >= 0.95, f"only {gap:.2f} m between island {i + 1} and what stands at ({bx}, {bz})"
    for i, (model, (x, z), yaw) in enumerate(DUEL_CHAIRS, 1):
        low, high = (prop_provenance(*model)["bounds"][k] for k in ("min", "max"))
        for (px, pz), free in keep:
            assert math.dist((x, z), (px, pz)) >= free + 0.25, f"chair {i} stands by ({px}, {pz})"
        gaps = sorted(math.hypot(max(abs(bx - x) - bw / 2, 0.0), max(abs(bz - z) - bd / 2, 0.0)) for bx, bz, bw, bd in blocks)
        assert gaps[0] >= 0.15 and gaps[1] >= 1.1, f"chair {i} stands in the way: {gaps[:2]}"
        seat = 0.46 if model[0] == "chair" else high[1]
        doc.add(f"Chair{i}", Transform=transform((x, seat / 2, z), (0, yaw, 0), (0.42, seat, 0.42) if model[0] == "chair" else (0.34, seat, 0.34)),
                Material=material(DUEL_ALBEDO["wood"], roughness=0.9), BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]})
        mesh_only(doc, f"Chair{i}Look", model, (x, 0, z), yaw)
    along = duel_along(doc, keep, blocks)
    dressed = {"sideboard": (("candlestick", "table", -1.6, 0), ("pottery", "jug", -0.9, 40), ("bottle", "wine", -0.2, 0), ("bottle", "wine", 0.0, 90), ("food", "ham", 0.7, 20), ("candlestick", "table", 1.6, 0)),
               "cabinet": (("pottery", "storage_jar", -0.5, 0), ("book", "stack", 0.4, 20)), "hearth": (), "barrel": (), "dowry": (("cloth", "blanket_folded", 0.2, 5),),
               "nightstand": (("candle", "chamberstick", 0.0, 0),), "sarcophagus": (("candle", "cluster", 0.0, 0),), "great": (), "travel": (("sack", "flour", 0.0, 90),), "keg": ()}
    for i, (room, (family, variant), x, z, tall, yaw) in enumerate(along):
        for k, (what, kind, aside, turn) in enumerate(dressed.get(variant, ())):
            a = math.radians(yaw)
            mesh_only(doc, f"Along{i + 1}Top{k + 1}", (what, kind), (round(x + aside * math.cos(a), 3), round(tall, 3), round(z - aside * math.sin(a), 3)), yaw + turn, shadows=False)

    # The oil: Fuel1.. on the floor before a keg; a cold lantern on it says what it is for.
    duel_oil(doc, along, ((-20.0, -14.0), (19.5, -13.5), (19.5, 13.5)))

    # The fires: Fire1.. on the floor before a hearth, the flame in it, the light at its mouth (from inside it would only burn the firebox white).
    duel_fires(doc, along, DUEL_FIRES, duel.HEIGHTS)

    duel_players(doc, (0, -13.5, 180), (4.5, 13.5, 0))
    doc.save("Scenes/DuelLab.pscene")


# The duel's second map. Places are metres from the garden's north-west corner, x to the east, y to the south (duel_house.at turns them
# into the level's). Lights as DUEL_TORCHES and DUEL_LAMPS: how far each reaches; a lamp's switch, the way it faces.
HOUSE_TORCHES = ((22, 20, 6.0), (29.3, 21.4, 3.6), (40, 18.5, 4.0), (45.6, 24.6, 3.6), (52, 17.4, 5.0), (26, 28.4, 4.8), (38.6, 31.5, 3.8), (56.6, 35.6, 4.2), (29, 38.3, 4.3),
                 (46.8, 39.6, 2.6), (37, 46.5, 3.0), (64.6, 39.0, 4.8), (36, 51, 6.0), (33, 58, 6.5), (70.4, 44.2, 3.6))
HOUSE_LAMPS = ((13, 30, 4.0, 15.78, 29.35, 90), (50.6, 28.6, 6.0, 51.78, 32.0, 90), (63, 29, 5.5, 65.8, 27.22, 180), (66.4, 23.4, 5.2, 58.22, 24.6, -90),
               (53.5, 43, 4.0, 48.22, 43.8, -90), (57.4, 50.6, 3.8, 56.6, 48.24, 180))
HOUSE_FIRES = {"Kitchen": (11.0, 5.2), "Library": (9.0, 4.6), "Salon": (7.0, 4.0)}
# The night sky's own light, in the garden and the courtyard alone: one finds his way by it, and stays black. Its colour is about what the map
# gives an upright body, for who reckons with one value (Light.lua).
HOUSE_SKY, HOUSE_SKY_COLOR = 0.8, [0.2, 0.16, 0.1]
HOUSE_PLATE = 5.0  # the vault's floor: its picture is nearly black
HOUSE_MOON = 0.6  # the moon over the garden and the courtyard: who crosses the lawn is a shape, who keeps to a wall's shadow is none
HOUSE_TARGETS = (("candelabrum", 26, 41), ("jewel_box", 62, 46), ("ledger", 63, 17.6))
HOUSE_STASHES = ((3, 5, 90), (89, 3, -90), (3, 61, 90), (89, 61, -90))
HOUSE_START = {"guard": (43, 44.5, 180), "thief": (31.5, 3.5, 180)}
# Hedges to hide behind: where they begin and end, and how high they are. And clipped yews, which throw the moon's longest shadows.
HOUSE_HEDGES = ((34, 8, 46, 8, 2.8), (56, 8, 68, 8, 2.8), (12, 12, 24, 12, 2.8), (76, 14, 76, 28, 2.8), (8, 44.5, 18, 44.5, 1.4), (85.6, 38, 91.6, 38, 2.8), (17, 50, 17, 58, 2.8), (41, 54, 51, 54, 1.4),
                (60, 55, 74, 55, 1.4), (72, 45.6, 72, 51.6, 1.4))
HOUSE_YEWS = ((28.4, 53.4), (37.6, 53.4), (28.4, 60.4), (37.6, 60.4), (24, 58), (68.5, 60.4), (80, 51), (86, 57), (6, 12), (23, 5), (51, 4.4), (73, 5), (84, 10), (83, 22), (72.4, 20), (79.6, 27.2), (75.4, 25.2),
              (4.4, 27), (5, 39), (11, 55), (72.6, 36), (19.4, 36), (88, 30), (62, 11.6), (30.5, 9.6))
# What stands in the rooms, as DUEL_ISLANDS: (x, y, width, height, depth), look (duel_furniture's), what lies on it, off its middle.
HOUSE_ISLANDS = (
    ((31.2, 24.0, 2.6, 0.8, 1.2), (("furnishing", "work_table"), 1, False, 0.0, "wood"),
     ((("food", "loaf"), -0.2, 0.0, 20), (("food", "cheese"), 0.25, -0.25, 0), (("pottery", "bowl"), 0.1, 0.3, 0), (("cutlery", "knife"), -0.35, -0.3, 35))),
    ((26.9, 18.8, 0.8, 2.2, 2.6), (("taproom", "dresser"), 2, True, 90.0, "wood"), ((("basket", "round"), 0.0, 0.6, 0), (("pottery", "storage_jar"), 0.0, -0.6, 0))),
    ((41.0, 21.9, 4.4, 0.8, 1.0), (("table", "feast"), 2, False, 0.0, "wood"),
     ((("tableware", "platter"), -1.0, 0.0, 0), (("food", "roast"), -1.0, 0.0, 30), (("bottle", "wine"), 0.42, 0.06, 0), (("tableware", "platter"), 1.1, 0.0, 40), (("food", "cheese"), 1.1, 0.0, 0),
      (("pottery", "jug"), -0.42, 0.04, 70), (("candlestick", "table"), 0.0, 0.0, 0), (("tableware", "trencher"), -1.4, -0.33, 5), (("tankard", "pewter"), -1.62, -0.22, 200),
      (("tableware", "trencher"), 0.0, -0.33, -4), (("pottery", "mug"), 0.24, -0.16, 30), (("tableware", "trencher"), 1.4, -0.33, 8), (("tankard", "pewter"), 1.62, -0.18, 60),
      (("tableware", "trencher"), -0.7, 0.33, 2), (("tableware", "trencher"), 0.8, 0.33, -6), (("cutlery", "spoon"), 0.6, 0.33, 92))),
    ((40.4, 24.9, 2.4, 2.2, 0.8), (("furnishing", "cabinet"), 1, True, 0.0, "wood_ebony"), ((("pottery", "storage_jar"), -0.5, 0.0, 0), (("book", "stack"), 0.5, 0.0, 20))),
    ((50.0, 20.2, 0.8, 2.2, 3.0), (("library", "case_a"), 2, True, 90.0, "books"), ((("book", "stack"), 0.0, -0.8, 15),)),
    ((52.4, 23.6, 3.0, 2.2, 0.8), (("library", "case_b"), 2, True, 0.0, "books"), ((("book", "stack"), 0.8, 0.0, 60),)),
    ((55.4, 20.4, 2.4, 0.8, 1.0), (("furnishing", "desk"), 1, False, 0.0, "wood_ebony"), ((("book", "open"), 0.0, 0.0, 170), (("book", "stack"), 0.4, 0.2, 25), (("library", "desk_lamp"), -0.35, -0.2, 0))),
    ((61.6, 21.0, 2.4, 0.8, 1.0), (("furnishing", "desk"), 1, False, 180.0, "wood_ebony"), ((("book", "open"), 0.0, 0.1, 5), (("book", "stack"), 0.4, -0.2, 70))),
    ((64.8, 20.4, 0.8, 2.2, 2.2), (("library", "case_c"), 1, True, 90.0, "books"), ((("book", "stack"), 0.0, 0.3, 20),)),
    ((29.7, 33.4, 2.8, 2.4, 1.5), (("still", "copper"), 1, False, 0.0, "copper"), ()),
    ((26.4, 34.9, 1.0, 0.8, 1.6), (("crate", "large"), 2, False, 90.0, "wood"), ()),
    ((36.6, 29.6, 0.9, 2.6, 0.9), (("column", "pier"), 1, False, 0.0, "ashlar"), ()),
    ((36.6, 33.4, 0.9, 2.6, 0.9), (("column", "pier"), 1, False, 0.0, "ashlar"), ()),
    ((46.0, 32.5, 1.3, 3.0, 1.3), (("duel_house", "steam_clock"), 1, False, 0.0, "copper"), ()),
    ((42.8, 30.0, 1.6, 0.8, 0.8), (("crate", "large"), 2, False, 0.0, "wood"), ()),
    ((48.8, 35.8, 2.4, 0.46, 0.4), (("bench", "long"), 1, False, 0.0, "wood"), ()),
    ((43.0, 34.8, 0.4, 0.46, 2.4), (("bench", "long"), 1, False, 90.0, "wood"), ()),
    ((54.9, 32.6, 0.9, 2.6, 0.9), (("column", "pier"), 1, False, 0.0, "ashlar"), ()),
    ((61.6, 31.6, 2.6, 2.2, 0.9), (("furnishing", "wardrobe"), 1, True, 0.0, "wood_ebony"), ((("basket", "laundry"), -0.5, 0.0, 0), (("cloth", "blanket_folded"), 0.5, 0.0, 10))),
    ((64.6, 34.4, 0.9, 2.2, 2.6), (("furnishing", "wardrobe"), 1, True, 90.0, "wood_ebony"), ((("basket", "round"), 0.0, 0.5, 0),)),
    ((31.6, 41.0, 0.8, 2.2, 2.4), (("furnishing", "cabinet"), 1, True, 90.0, "wood_ebony"), ((("chest", "dowry"), 0.0, 0.0, 90),)),
    ((28.6, 42.6, 1.5, 0.95, 0.7), (("duel", "case"), 1, False, 0.0, "wood_dark"), ((("tomb", "reliquary"), -0.35, 0.0, 0), (("bones", "skull"), 0.35, 0.0, 30))),
    ((28.6, 45.4, 1.5, 0.95, 0.7), (("duel", "case"), 1, False, 0.0, "wood_dark"), ((("weapon", "sword"), -0.05, 0.0, "flat"),)),
    ((44.2, 41.6, 1.0, 0.8, 2.4), (("bar", "counter"), 1, False, 90.0, "wood"), ((("tankard", "wood"), -0.15, 0.1, 40), (("bottle", "squat"), 0.15, -0.1, 0), (("candlestick", "table"), 0.0, 0.3, 0))),
    ((40.6, 42.0, 1.2, 2.6, 1.2), (("column", "pier"), 1, False, 0.0, "ashlar"), ()),
    ((40.6, 45.6, 1.2, 2.6, 1.2), (("column", "pier"), 1, False, 0.0, "ashlar"), ()),
    ((51.6, 44.8, 3.0, 0.95, 0.86), (("furnishing", "settee"), 1, False, 180.0, "carpet_red"), ()),
    ((51.6, 42.9, 1.6, 0.8, 0.8), (("table", "kitchen"), 1, False, 0.0, "wood"), ((("tankard", "pewter"), 0.0, 0.1, 30), (("bottle", "wine"), 0.2, -0.1, 0))),
    ((56.2, 42.0, 0.8, 2.2, 2.4), (("library", "case_c"), 1, True, 90.0, "books"), ((("pottery", "jug"), 0.0, 0.3, 0),)),
    ((62.2, 42.4, 2.4, 2.2, 0.8), (("furnishing", "wardrobe"), 1, True, 0.0, "wood_ebony"), ((("basket", "laundry"), 0.4, 0.0, 0),)))
# Chairs: model, (x, y), the way the back looks.
HOUSE_CHAIRS = (
    (("chair", "slatted"), (39.6, 21.17), 184.0), (("chair", "slatted"), (41.0, 21.15), 176.0), (("chair", "slatted"), (42.4, 21.17), 181.0),
    (("chair", "slatted"), (40.3, 22.63), 3.0), (("chair", "slatted"), (41.8, 22.68), -12.0), (("chair", "library"), (55.4, 21.15), 6.0),
    (("chair", "library"), (61.6, 20.25), 180.0), (("stool", "tavern"), (30.6, 24.85), 10.0), (("stool", "tavern"), (31.9, 23.15), 40.0))
# Along the walls, as DUEL_ALONG, but where along it stands only roughly: duel_house_along finds the nearest free place.
HOUSE_ALONG = (
    ("Kitchen", "north", 29.8, ("furnishing", "hearth"), "wood_dark"), ("Kitchen", "north", 33.9, ("shelf", "kitchen"), "wood"), ("Kitchen", "east", 24.0, ("barrel", "wine"), "wood"),
    ("Kitchen", "east", 24.8, ("barrel", "wine"), "wood"), ("Kitchen", "south", 33.0, ("barrel", "keg"), "wood"), ("Kitchen", "south", 26.0, ("shelf", "cellar"), "wood"),
    ("Kitchen", "west", 23.6, ("barrel", "water"), "wood"), ("Kitchen", "west", 24.6, ("sack", "grain"), "linen"), ("Kitchen", "east", 17.4, ("basket", "laundry"), "wood"),
    ("Dining room", "north", 38.0, ("furnishing", "sideboard"), "wood_ebony"), ("Dining room", "west", 23.6, ("planter", "tub"), "leaves"), ("Dining room", "east", 19.5, ("furnishing", "cabinet"), "wood_ebony"),
    ("Dining room", "north", 45.5, ("chair", "library"), "wood"), ("Dining room", "south", 46.0, ("planter", "tub"), "leaves"),
    ("Library", "east", 18.8, ("library", "case_c"), "books"), ("Library", "north", 48.6, ("library", "case_a"), "books"), ("Library", "west", 19.4, ("library", "case_b"), "books"),
    ("Library", "south", 51.0, ("furnishing", "fireplace"), "ashlar"), ("Library", "south", 49.0, ("library", "wing_chair"), "carpet_red"), ("Library", "west", 25.6, ("library", "globe"), "wood"),
    ("Library", "north", 56.6, ("library", "reading_desk"), "wood"), ("Library", "east", 25.6, ("chest", "dowry"), "wood"),
    ("Office", "north", 60.0, ("furnishing", "cabinet"), "wood_ebony"), ("Office", "west", 19.0, ("library", "case_b"), "books"), ("Office", "south", 60.6, ("library", "wing_chair"), "carpet_red"),
    ("Office", "south", 67.0, ("chest", "travel"), "wood"), ("Office", "west", 26.0, ("furnishing", "nightstand"), "wood_ebony"), ("Office", "north", 66.8, ("library", "globe"), "wood"),
    ("Boiler room", "north", 32.0, ("shelf", "cellar"), "wood"), ("Boiler room", "south", 27.4, ("barrel", "water"), "wood"), ("Boiler room", "south", 28.3, ("barrel", "water"), "wood"), ("Boiler room", "east", 33.5, ("crate", "banded"), "wood"),
    ("Boiler room", "east", 34.6, ("barrel", "water"), "wood"), ("Boiler room", "west", 29.6, ("stove", "box"), "wood_dark"), ("Boiler room", "south", 33.2, ("sack", "grain"), "linen"),
    ("West gallery", "west", 28.2, ("chair", "library"), "wood"), ("West gallery", "west", 34.2, ("chest", "dowry"), "wood"), ("West gallery", "east", 30.0, ("bench", "long"), "wood"),
    ("West gallery", "east", 33.0, ("planter", "tub"), "leaves"), ("West gallery", "west", 36.6, ("furnishing", "coat_stand"), "wood_dark"),
    ("Courtyard", "north", 42.0, ("planter", "tub"), "leaves"), ("Courtyard", "north", 47.0, ("bench", "long"), "wood"), ("Courtyard", "north", 49.4, ("planter", "tub"), "leaves"),
    ("Courtyard", "west", 31.0, ("planter", "tub"), "leaves"), ("Courtyard", "east", 34.4, ("barrel", "water"), "wood"), ("Courtyard", "south", 42.0, ("planter", "tub"), "leaves"),
    ("Courtyard", "south", 48.2, ("planter", "tub"), "leaves"), ("Courtyard", "south", 50.5, ("planter", "pot"), "leaves"),
    ("East gallery", "west", 34.0, ("bench", "long"), "wood"), ("East gallery", "east", 29.4, ("library", "case_a"), "books"), ("East gallery", "west", 36.6, ("chest", "travel"), "wood"),
    ("East gallery", "east", 36.8, ("planter", "pot"), "leaves"), ("East gallery", "north", 57.3, ("chair", "plain"), "wood"),
    ("Wardrobe", "west", 30.0, ("chamber", "dressing_table"), "wood"), ("Wardrobe", "north", 60.6, ("chamber", "clothes_horse"), "linen"), ("Wardrobe", "east", 35.0, ("furnishing", "wardrobe"), "wood_dark"),
    ("Wardrobe", "south", 59.4, ("chest", "travel"), "wood"), ("Wardrobe", "south", 66.5, ("barrel", "keg"), "wood"), ("Wardrobe", "east", 28.6, ("chest", "dowry"), "wood"),
    ("Wardrobe", "south", 65.0, ("chamber", "washstand"), "wood"),
    ("Vault", "north", 26.0, ("furnishing", "cabinet"), "wood_ebony"), ("Vault", "west", 45.6, ("chest", "dowry"), "wood"), ("Vault", "south", 27.0, ("library", "case_b"), "books"),
    ("Vault", "south", 31.0, ("chest", "travel"), "wood"), ("Vault", "east", 39.6, ("wine_rack", "wall"), "wood"), ("Vault", "east", 46.6, ("chest", "travel"), "wood"),
    ("Hall", "south", 43.4, ("furnishing", "sideboard"), "wood_ebony"), ("Hall", "west", 40.4, ("furnishing", "settee"), "carpet_red"), ("Hall", "east", 45.0, ("bench", "long"), "wood"),
    ("Hall", "south", 46.9, ("barrel", "keg"), "wood"), ("Hall", "west", 46.6, ("planter", "tub"), "leaves"), ("Hall", "north", 41.6, ("bench", "long"), "wood"), ("Hall", "south", 35.4, ("furnishing", "coat_stand"), "wood_dark"),
    ("Salon", "north", 50.6, ("furnishing", "fireplace"), "ashlar"), ("Salon", "south", 52.0, ("furnishing", "cabinet"), "wood_ebony"), ("Salon", "west", 46.4, ("library", "wing_chair"), "carpet_red"),
    ("Salon", "east", 41.0, ("library", "case_a"), "books"), ("Salon", "north", 57.4, ("planter", "tub"), "leaves"), ("Salon", "south", 57.8, ("library", "globe"), "wood"), ("Salon", "west", 39.6, ("chair", "library"), "wood"),
    ("Bedroom", "south", 65.4, ("chamber", "four_poster"), "linen"), ("Bedroom", "south", 63.6, ("furnishing", "nightstand"), "wood_ebony"), ("Bedroom", "east", 40.6, ("chamber", "dressing_table"), "wood"),
    ("Bedroom", "west", 40.6, ("library", "case_c"), "books"), ("Bedroom", "west", 42.9, ("chair", "library"), "wood"), ("Bedroom", "north", 66.6, ("chest", "dowry"), "wood"))
HOUSE_ALBEDO = {"roof": (0.05, 0.045, 0.04)}


def duel_house_along(keep, blocks):
    """HOUSE_ALONG with every piece at the free place nearest to the one asked for, as duel_along wants them: the level's metres."""
    plan, pieces, taken = duel_house, [], []
    for room, wall, where, model, albedo, *turned in HOUSE_ALONG:
        low, high = (prop_provenance(*model)["bounds"][k] for k in ("min", "max"))
        wide, deep = high[0] - low[0], high[2] - low[2]
        if turned:
            wide, deep = deep, wide
        x0, z0, x1, z1 = plan.rect(room)
        across_x = wall in ("south", "north")
        wanted = plan.at(where, 0)[0] if across_x else plan.at(0, where)[1]
        first, last = ((x0, x1) if across_x else (z0, z1))
        out = 0.2 + 0.055 + deep / 2
        best = None
        for step in range(int((last - first) * 20)):
            along = round(first + step / 20, 2)
            if along - wide / 2 < first + 0.26 or along + wide / 2 > last - 0.26 or best is not None and abs(along - wanted) >= abs(best - wanted):
                continue
            x, z = {"south": (along, z1 - out), "north": (along, z0 + out), "west": (x0 + out, along), "east": (x1 - out, along)}[wall]
            w, d = (wide, deep) if across_x else (deep, wide)

            def gap(px, pz, pw=0.0, pd=0.0):
                return math.hypot(max(abs(px - x) - (pw + w) / 2, 0.0), max(abs(pz - z) - (pd + d) / 2, 0.0))

            if all(gap(*place) >= free for place, free in keep) and all(gap(*piece) > 0.02 for piece in taken) and all(gap(*block) >= 0.95 for block in blocks):
                best, spot = along, (x, z, w, d)
        assert best is not None and abs(best - wanted) < 3.0, f"no place for {model} along the {wall} wall of the {room}: {best} for {wanted}"
        taken.append(spot)
        pieces.append((room, wall, best, model, albedo, *turned))
    return pieces


def build_duel_house():
    """The duel's second map (docs/Multiplayer.md, "The house"): thirteen rooms round a courtyard open to the sky, in a garden of 92 by 64 m.
    Made as build_duel_lab is: plain boxes that bodies, light and eyes meet, drawn by Tools/PropGen's `duel_house` and the manor's furniture."""
    plan, at = duel_house, duel_house.at
    doc = Document("PenumbraScene")
    doc.add("Environment", Transform=transform(), Environment={
        "EnvironmentMap": "Environment/NightSky_1k.hdr", "EnvironmentIntensity": HOUSE_SKY, "SkyboxIntensity": 0.25, "AmbientColor": HOUSE_SKY_COLOR, "Exposure": 1.4,
        "FogDensity": DUEL_HAZE, "FogColor": [0.0, 0.0, 0.0], "SSAOEnabled": True, "BloomIntensity": 0.05, "BlackFloor": DUEL_BLACK})
    doc.add("Camera", Transform=transform((0, 50, 40), (-55, 0, 0)), Camera={"VerticalFOV": 65.0, "NearClip": 0.05, "FarClip": 300.0})
    doc.add("NavMesh", Transform=transform(), NavMesh={})
    doc.add("Moon", Transform=transform(rotation=(-21, 148, 0)),
            DirectionalLight={"Color": [0.55, 0.65, 1.0], "Intensity": HOUSE_MOON, "CastShadows": True, "ShadowSoftness": 1.5})
    thick = plan.WALL
    hx0, hz0, hx1, hz1 = (*at(*plan.HOUSE[:2]), *at(*plan.HOUSE[2:]))

    def wall_colour(room):
        style = plan.STYLES[room]
        wall, foot = DUEL_ALBEDO[style["wall"]], DUEL_ALBEDO[style.get("wainscot", style["wall"])]
        share = style.get("dado", 0.0) / plan.HEIGHTS[room]
        return tuple(round(a * (1 - share) + b * share, 3) for a, b in zip(wall, foot))

    def tiled(name, position, size, texture, tint, metres, faces="top", **more):
        """A box drawn with a tiled texture, and met as it is drawn."""
        across, along = {"top": (size[2], size[0]), "x": (size[1], size[2]), "z": (size[1], size[0])}[faces]
        mat = tiled_material(texture, tint, ((across, along) if faces == "top" else (along, across))) if metres is None else tiled_material(
            texture, tint, (across / metres, along / metres) if faces == "top" else (along / metres, across / metres))
        doc.add(name, Transform=transform(tuple(round(c, 4) for c in position), scale=tuple(round(c, 4) for c in size)), Mesh={"Mesh": "builtin:cube"},
                Material=mat, BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]}, **more)

    # The garden's ground in four pieces round the house; the rooms have their own.
    for name, x0, y0, x1, y1 in (("North", 0, 0, 92, 15.8), ("South", 0, 48.2, 92, 64), ("West", 0, 15.8, 23.8, 48.2), ("East", 68.2, 15.8, 92, 48.2)):
        (ax, az), (bx, bz) = at(x0, y0), at(x1, y1)
        tiled(f"Lawn{name}", ((ax + bx) / 2, -0.5, (az + bz) / 2), (bx - ax, 1, bz - az), "Textures/Grass/grass_1000", 3.0, 2.5,
              Surface=dict(SURFACES["Grass"]))

    # Every room: its floor, its ceiling, its light, its look. Room1..: its size, and its name in a child's.
    extra = {"Greenhouse": plan.GREENHOUSE, "Stable": plan.STABLE, "Garden": (*at(0, 0), *at(*plan.SIZE))}
    for number, room in enumerate((*plan.NAMES, *extra), 1):
        x0, z0, x1, z1 = extra[room] if room in extra else plan.rect(room)
        entity = doc.add(f"Room{number}", Transform=transform(((x0 + x1) / 2, 0, (z0 + z1) / 2), scale=(x1 - x0, 1, z1 - z0)))
        doc.add(room, entity, Transform=transform())
    for number, room in enumerate(plan.NAMES, 1):
        x0, z0, x1, z1 = plan.rect(room)
        x, z = plan.origin(room)
        height, style, key = plan.HEIGHTS[room], plan.STYLES[room], plan.key(room)
        low = (x0 - (0.2 if x0 == hx0 else 0.0), z0 - (0.2 if z0 == hz0 else 0.0))
        high = (x1 + (0.2 if x1 == hx1 else 0.0), z1 + (0.2 if z1 == hz1 else 0.0))
        middle, size = [(a + b) / 2 for a, b in zip(low, high)], [b - a for a, b in zip(low, high)]
        duel_solid(doc, f"Ground{number}", (middle[0], -0.5, middle[1]), (size[0], 1, size[1]), DUEL_ALBEDO[style["floor"]])
        mesh_only(doc, f"{key}_look", ("duel_house", f"room_{key}"), (x, 0, z), shadows=False)
        if room in plan.ROOFED:
            duel_solid(doc, f"Ceiling{number}", (middle[0], height + 0.1, middle[1]), (size[0], 0.2, size[1]), DUEL_ALBEDO[style["ceiling"]])
            mesh_only(doc, f"{key}_ceiling", ("duel_house", f"ceiling_{key}"), (x, height - plan.DROP, z), shadows=False)
            doc.add(f"Roof{number}", Transform=transform((middle[0], plan.TOP - 0.05, middle[1]), scale=(size[0], 0.1, size[1])), Mesh={"Mesh": "builtin:cube"},
                    Material=material(HOUSE_ALBEDO["roof"], roughness=1.0))  # keeps the moon out
            doc.add(f"Bounds{number}", Transform=transform((x, height / 2, z)), Room={
                "HalfExtents": [(x1 - x0) / 2, height / 2, (z1 - z0) / 2], "SkyLight": 0.0, "Bounce": DUEL_BOUNCE, "Open": True, "Grime": 0.45, "GrimeReach": 0.7})
        if room in plan.PANELLED:
            mesh_only(doc, f"{key}_panels", ("duel_house", f"panels_{key}"), (x, 0.2, z), shadows=False)
    for variant, spec in duel_house_stone.VARIANTS.items():
        x, z = duel_house_stone.origin(plan, **spec)
        mesh_only(doc, f"Stone_{variant}", ("duel_house_stone", variant), (round(x, 4), 0, round(z, 4)), shadows=False)
    for side in plan.SIDES:
        x, z = plan.origin(side)
        mesh_only(doc, f"Front_{side}", ("duel_house", f"front_{side}"), (round(x, 4), 0, round(z, 4)), shadows=False)

    # The walls, as in the other map: two leaves, each the colour of what it faces, and what casts their shadow between them.
    def room_at(x, z):
        return next((n for n in plan.NAMES if plan.rect(n)[0] < x < plan.rect(n)[2] and plan.rect(n)[1] < z < plan.rect(n)[3]), None)

    count, doorways = 0, []

    def leaves(name, axis, line, a, b, low, high=None):
        sides = [room_at(line + side, (a + b) / 2) if axis == "x" else room_at((a + b) / 2, line + side) for side in (-1, 1)]
        top = high if high is not None else max(plan.HEIGHTS[room] if room else plan.TOP for room in sides)
        for side, room in zip((-1, 1), sides):
            where, along = line + side * thick / 4, (a + b) / 2
            position = (where, (low + top) / 2, along) if axis == "x" else (along, (low + top) / 2, where)
            size = (thick / 2, top - low, b - a) if axis == "x" else (b - a, top - low, thick / 2)
            duel_solid(doc, f"{name}_{'ab'[side > 0]}", position, size, wall_colour(room) if room else MANOR_ALBEDO["front_rubble"])
        wide, tall, a, b = thick - 0.24, top - low - 0.02, a + 0.01, b - 0.01
        doc.add(f"{name}Shade", Transform=transform((line, (low + top) / 2, (a + b) / 2) if axis == "x" else ((a + b) / 2, (low + top) / 2, line),
                                                    scale=(wide, round(tall, 4), round(b - a, 4)) if axis == "x" else (round(b - a, 4), round(tall, 4), wide)),
                Mesh={"Mesh": "builtin:cube"}, Material=material((0.02, 0.018, 0.016), roughness=1.0))

    edges = {("x", x) for name in plan.NAMES for x in plan.rect(name)[::2]} | {("z", z) for name in plan.NAMES for z in plan.rect(name)[1::2]}
    for axis, line in sorted(edges):
        cuts = sorted({c for name in plan.NAMES for lines, ends in ((plan.rect(name)[::2], plan.rect(name)[1::2]), (plan.rect(name)[1::2], plan.rect(name)[::2]))[axis == "z":][:1]
                       if line in lines for c in ends})
        for start, end in zip(cuts, cuts[1:]):
            middle = (start + end) / 2
            if not any(room_at(*((line + side, middle) if axis == "x" else (middle, line + side))) for side in (-1, 1)):
                continue
            here = start
            for low, high, foot, top in plan.openings(axis, line, start, end) + [(end, end, 0.0, None)]:
                count += 1
                # A wall along x reaches round the house's corners.
                leaves(f"Wall{count}", axis, line, here - (thick / 2 if axis == "z" and here == hx0 else 0.0), low + (thick / 2 if axis == "z" and low == hx1 else 0.0), 0.0)
                here = high
                if top is None:
                    continue
                leaves(f"Lintel{count}", axis, line, low, high, top)
                if foot > 0.0:
                    leaves(f"Sill{count}", axis, line, low, high, 0.0, foot)
                    continue
                along = (low + high) / 2
                place = (line, along) if axis == "x" else (along, line)
                if top == plan.DUCT[2]:
                    continue
                doorways.append((*place, axis == "z", round(high - low, 4)))
                leaf = next((i for i, (on, x, z) in enumerate(plan.DOORS, 1) if on == axis and math.dist((x, z), place) < 0.01), None)
                if leaf:
                    hinge = (round(low, 4), 0, line) if axis == "z" else (line, 0, round(low, 4))
                    add_door(doc, f"Door{leaf}", hinge, 0 if axis == "z" else -90, width=plan.DOOR[0], height=plan.DOOR[1], script=False)
    assert len(doorways) == len(plan.DOORS) + len(plan.ARCHES), "a doorway without a wall"

    # The duct into the vault: a low passage of stone along the garden's side of the wall. Duct1: where only the thief goes.
    dx, dz = at(24, 42)
    for name, position, size in (("DuctNorth", (dx - 1.7, 0.625, dz - 0.6), (3.0, 1.25, 0.3)), ("DuctSouth", (dx - 1.7, 0.625, dz + 0.6), (3.0, 1.25, 0.3)),
                                 ("DuctTop", (dx - 1.7, 1.35, dz), (3.0, 0.2, 1.5))):
        tiled(name, position, size, "Textures/MossyStone/mossy_stone_1002", 0.72, 1.5, "top" if name == "DuctTop" else "z")
    doc.add("Duct1", Transform=transform((dx - 1.5, 0.6, dz), scale=(3.6, 1.2, 1.1)))

    # Floors that sound different: loud gravel in the courtyard, metal in the vault, a runner in the west gallery, boards that creak in the east one.
    patches = [("Gravel", 46, 32.5, 11.4, 10.4, 1.5), ("Metal", 28.6, 42.6, 6.6, 7.6, None), ("Carpet", 37.6, 32.5, 3.4, 9.6, None), ("Wood", 55, 32.5, 5.4, 10.4, 1.5),
               ("Carpet", 53.0, 43.4, 6.0, 4.6, None), ("Carpet", 41.0, 21.9, 7.0, 3.6, None), ("Carpet", 64.0, 43.9, 3.4, 2.6, None),
               ("Moss", 12, 28.5, 7.2, 8.2, None), ("Gravel", 33, 56.2, 2.4, 15.4, None), ("Gravel", 36.9, 50.2, 5.4, 2.2, None), ("Gravel", 88.4, 34.5, 7.0, 2.0, None)]
    for i, (surface, x, y, w, d, noise) in enumerate(patches, 1):
        floor_patch(doc, f"Floor{i}", surface, at(x, y), (w, d))
        texture, tint, metres = DUEL_FLOORS[surface]
        parts = doc.entities[-1]["Components"]
        parts["Material"] = tiled_material(texture, tint, (d / metres, w / metres) if metres else (d / 2.2, w / 3.0))
        parts["Mesh"]["CastShadows"] = False
        if surface == "Metal":
            parts["Material"].update(Metallic=0.1, BaseColor=[HOUSE_PLATE] * 3 + [1.0])  # dark bare metal was a black hole in a dim room
        if noise is not None:
            parts["Surface"] = {**parts["Surface"], "NoiseModifier": noise}  # its own: the table is every scene's

    # What stands in the rooms.
    islands = [((*at(x, y), w, h, d), look, things) for (x, y, w, h, d), look, things in HOUSE_ISLANDS]
    for i, ((x, z, w, h, d), look, things) in enumerate(islands, 1):
        duel_furniture(doc, f"Island{i}", (x, z, w, h, d), look)
        for k, (model, ox, oz, yaw) in enumerate(things, 1):
            flat = yaw == "flat"
            mesh_only(doc, f"Island{i}Top{k}", model, (x + ox - (0.4 if flat else 0.0), h + (0.02 if flat else 0.0), z + oz), 0.0 if flat else yaw, shadows=False)
            if flat:
                doc.entities[-1]["Components"]["Transform"]["Rotation"] = [90.0, 90.0, 0.0]
    torches = [(*at(x, y), reach) for x, y, reach in HOUSE_TORCHES]
    lamps = [(*at(x, y), reach, *at(sx, sy), yaw) for x, y, reach, sx, sy, yaw in HOUSE_LAMPS]
    duel_lights(doc, torches, lamps)
    for i, (axis, line, along) in enumerate(plan.WINDOWS, 1):
        mid = manor.WINDOW[2] + manor.WINDOW[1] / 2
        inward = -1 if line > 0 else 1
        doc.add(f"Window{i}", Transform=transform((line + inward * (thick / 2 + 0.05), mid, along) if axis == "x" else (along, mid, line + inward * (thick / 2 + 0.05)),
                                                   (0, 90.0 if axis == "x" else 0.0, 0)))
        room = room_at(line + inward, along) if axis == "x" else room_at(along, line + inward)
        if "wainscot" in plan.STYLES[room]:
            yaw = (90.0 if line > 0 else -90.0) if axis == "x" else (0.0 if line > 0 else 180.0)
            off = inward * (thick / 2 + 0.09)
            mesh_only(doc, f"Curtain{i}", ("curtain", "tied"), (line + off, 0.42, along) if axis == "x" else (along, 0.42, line + off), yaw, shadows=False)

    # The greenhouse: a low wall, oak posts and rafters, its panes long gone. And the stable: boards, a shingled roof, no light at all.
    green, stable = plan.GREENHOUSE, plan.STABLE
    oak, rubble, boards = ("Textures/Planks/planks_1000", 0.4, 1.2), ("Textures/MossyStone/mossy_stone_1002", 0.8, 1.5), ("Textures/Planks/planks_1000", 0.55, 1.4)

    def ring(name, rect, gaps, height, look, wide):
        """Walls round a rectangle, with gaps (side, middle, width)."""
        x0, z0, x1, z1 = rect
        n = 0
        for side, axis, line, a, b in (("north", "z", z0, x0, x1), ("south", "z", z1, x0, x1), ("west", "x", x0, z0, z1), ("east", "x", x1, z0, z1)):
            for low, high in manor.spans(a, b, [(m - w / 2, m + w / 2) for s, m, w in gaps if s == side]):
                n += 1
                size = (high - low, height, wide) if axis == "z" else (wide, height, high - low)
                tiled(f"{name}Wall{n}", ((low + high) / 2, height / 2, line) if axis == "z" else (line, height / 2, (low + high) / 2), size, *look, axis)

    gx, gz = at(12, 28)
    ring("Greenhouse", green, (("north", gx, 1.6), ("east", gz, 1.6)), 0.9, rubble, 0.3)
    tiled("GreenhousePier", (*at(15.9, 0)[:1], 1.2, at(0, 29.35)[1]), (0.24, 2.4, 0.7), *rubble, "x")
    for k in range(5):
        x = green[0] + (green[2] - green[0]) * k / 4
        for z in (green[1], green[3]):
            box(doc, "GreenhousePost", (x, 1.6, z), (0.12, 1.4, 0.12), (0.06, 0.05, 0.04), collider=False)
        for side in (-1, 1):
            half = (green[3] - green[1]) / 2
            box(doc, "GreenhouseRafter", (x, 2.85, (green[1] + green[3]) / 2 + side * half / 2), (0.08, 0.1, math.hypot(half, 1.1)), (0.06, 0.05, 0.04), collider=False)
            doc.entities[-1]["Components"]["Transform"]["Rotation"] = [round(side * math.degrees(math.atan2(1.1, half)), 3), 0.0, 0.0]
    for z in (green[1], (green[1] + green[3]) / 2, green[3]):
        box(doc, "GreenhouseBeam", ((green[0] + green[2]) / 2, 2.3 if abs(z - (green[1] + green[3]) / 2) > 1 else 3.4, z), (green[2] - green[0], 0.1, 0.1), (0.06, 0.05, 0.04), collider=False)
    sx, sz = at(81, 38)
    ring("Stable", stable, (("west", sz, 2.2), ("south", sx, 2.2)), 2.8, boards, 0.2)
    tiled("StableRoof", ((stable[0] + stable[2]) / 2, 2.95, (stable[1] + stable[3]) / 2), (stable[2] - stable[0] + 1.0, 0.2, stable[3] - stable[1] + 1.0), "Textures/Roof/roof_tiles_1003", 0.8, 2.0)
    outside = []  # low things in the garden and its houses: (x, y, width, height, depth, look)
    outside += [(10.2, 28.6, 1.0, 0.8, 4.2, (("furnishing", "work_table"), 2, False, 90.0, "wood")), (13.6, 32.0, 2.6, 0.8, 0.9, (("furnishing", "work_table"), 1, False, 0.0, "wood")),
                (79.0, 36.0, 0.2, 1.3, 3.4, None), (82.0, 36.0, 0.2, 1.3, 3.4, None), (78.0, 41.4, 1.2, 1.1, 2.4, (("cart", "leftovers"), 1, False, 0.0, "wood")),
                (83.6, 41.4, 1.6, 0.8, 0.9, (("crate", "large"), 2, False, 0.0, "wood")), (21.6, 23.6, 1.6, 0.75, 0.8, (("barrel", "water"), 2, False, 0.0, "wood")),
                (50.6, 49.0, 2.4, 0.46, 0.4, (("bench", "long"), 1, False, 0.0, "wood")), (80, 56.5, 2.4, 1.9, 2.4, (("garden", "fountain"), 1, False, 0.0, "ashlar")),
                (70.0, 30.0, 1.6, 0.8, 0.8, (("crate", "large"), 2, False, 0.0, "wood")), (34.6, 14.6, 2.4, 0.46, 0.4, (("bench", "long"), 1, False, 0.0, "wood")),
                (60.0, 14.4, 1.6, 0.8, 0.8, (("crate", "large"), 2, False, 0.0, "wood"))]
    for i, (x, y, w, h, d, look) in enumerate(outside, 1):
        if look:
            duel_furniture(doc, f"Outside{i}", (*at(x, y), w, h, d), look)
        else:
            tiled(f"Outside{i}", (at(x, y)[0], h / 2, at(x, y)[1]), (w, h, d), *boards, "x" if w < d else "z")
    for i, (x0, y0, x1, y1, high) in enumerate(HOUSE_HEDGES, 1):
        along_x = y0 == y1
        long = (x1 - x0) if along_x else (y1 - y0)
        place = (*at((x0 + x1) / 2, (y0 + y1) / 2), long if along_x else 1.1, high, 1.1 if along_x else long)
        duel_furniture(doc, f"Hedge{i}", place, (("garden", "hedge") if high < 2 else ("duel_house", "tall_hedge"), round(long / 4), False, 0.0 if along_x else 90.0, "leaves"))
    for i, (x, y) in enumerate(HOUSE_YEWS, 1):
        duel_furniture(doc, f"Yew{i}", (*at(x, y), 2.4, 3.8, 2.4), (("duel_house", "yew"), 1, False, 90.0 * (i % 4), "leaves"))
    # The garden's wall, its gate to the south and the wicket to the east.
    (wx0, wz0), (wx1, wz1) = at(0, 0), at(*plan.SIZE)
    for name, position, size in (("North", (0, 2, wz0 - 0.3), (93.2, 4, 0.6)), ("South", (0, 2, wz1 + 0.3), (93.2, 4, 0.6)), ("West", (wx0 - 0.3, 2, 0), (0.6, 4, 65.2)),
                                 ("East", (wx1 + 0.3, 2, 0), (0.6, 4, 65.2))):
        duel_solid(doc, f"GardenWall{name}", position, size, DUEL_ALBEDO["garden_rubble"])
    for n, (axis, line, a, b) in enumerate((("z", wz0 - 0.3, wx0, wx1), ("z", wz1 + 0.3, wx0, wx1), ("x", wx0 - 0.3, wz0, wz1), ("x", wx1 + 0.3, wz0, wz1))):
        pieces = round((b - a) / 5.5)
        for k in range(pieces):
            along = a + (b - a) * (k + 0.5) / pieces
            size = ((b - a) / pieces + 0.02, 4.1, 0.6)
            duel_fitted(doc, f"GardenWallLook{n}_{k}", ("manor_grounds", "wall_a" if k % 2 else "wall_b"), (along, line) if axis == "z" else (line, along),
                        size if axis == "z" else size[::-1], 0.0 if axis == "z" else 90.0)
    # Exits: (x, y), the way in, wide. The vault is nearer to the gate, the office to the wicket, the bedroom as near to either, which a tall hedge hides from the
    # south; none has a stash within 10 s, and nobody sees both.
    for i, (x, y, inward, gate) in enumerate(((33, 64, (0, -1), True), (92, 34.5, (-1, 0), False)), 1):
        px, pz = at(x, y)
        (ix, iz), turn = inward, 0.0 if inward[0] == 0 else 90.0

        def beside(along, deep=0.05):
            return (px + ix * deep + (along if ix == 0 else 0.0), pz + iz * deep + (along if iz == 0 else 0.0))

        def wide(along, high, deep):
            return (along, high, deep) if ix == 0 else (deep, high, along)

        post, high = (1.96, 3.0) if gate else (0.77, 2.24)
        for side in (-1, 1):
            if gate:
                duel_fitted(doc, f"ExitDoor{i}", ("garden", "gate_leaf"), beside(side * 0.95), wide(1.86, 2.9, 0.1), turn)
            fx, fz = beside(side * post)
            box(doc, f"ExitFrame{i}", (fx, high / 2, fz), wide(0.18, high, 0.16), (0.06, 0.1, 0.2), collider=False)
        if not gate:
            duel_fitted(doc, f"ExitDoor{i}", ("door", "house"), beside(0.0), wide(1.4, 2.2, 0.08), turn)
        fx, fz = beside(0.0)
        box(doc, f"ExitFrame{i}", (fx, high + (0.06 if gate else 0.07), fz), wide(4.1 if gate else 1.72, 0.14, 0.16), (0.06, 0.1, 0.2), collider=False)
        doc.add(f"Exit{i}", Transform=transform((px + ix * 1.0, 0, pz + iz * 1.0)))
    for i, (x, y, yaw) in enumerate(HOUSE_STASHES, 1):
        add_prop(doc, "chest", "strongbox", (at(x, y)[0], 0, at(x, y)[1]), yaw, name=f"Stash{i}", variation=0.0)
    for i, (prop, x, y) in enumerate(HOUSE_TARGETS, 1):
        px, pz = at(x, y)
        duel_solid(doc, f"Pedestal{i}", (px, 0.45, pz), (0.6, 0.9, 0.6), MANOR_ALBEDO["ashlar"])
        mesh_only(doc, f"Pedestal{i}Look", ("duel", "pedestal"), (px, 0, pz))
        mesh_only(doc, f"Target{i}", ("loot", prop), (px, 0.9, pz))

    duel_landmarks(doc, doorways, 2.7)
    for k, (x, y, along_x) in enumerate(((12, 24, True), (16, 28, False), (76, 38, False), (81, 43, True)), len(doorways) + 1):  # the houses in the garden
        doc.add(f"Doorway{k}", Transform=transform((at(x, y)[0], 2.7, at(x, y)[1]), rotation=(0, 0 if along_x else 90, 0)))
    for i, (on, x, z) in enumerate(plan.CASEMENTS, 1):  # the windows one climbs through: the bots look for them (Bots/Keys.lua)
        doc.add(f"Casement{i}", Transform=transform((x, 0, z), rotation=(0, 90 if on == "x" else 0, 0)))
    for i, ivy in enumerate((("patch", 27, 48.22, 0.0), ("patch", 60, 48.22, 0.0), ("tall", 47, 15.78, 180.0), ("patch", 68.22, 38, 90.0), ("patch", 23.78, 28.5, -90.0), ("patch", 51.78, 36.6, 90.0), ("patch", 42.4, 27.22, 180.0)), 1):
        variant, x, y, yaw = ivy
        mesh_only(doc, f"Ivy{i}", ("ivy", variant), (at(x, y)[0], -0.95 if variant == "tall" else -0.5, at(x, y)[1]), yaw, shadows=False)
    hum = at(29.7, 33.4)
    doc.add("Hum1", Transform=transform((hum[0], 1.2, hum[1]), scale=(10, 1, 10)),
            AudioSource={"Clip": "Audio/Generated/Fire_04.wav", "Loop": True, "PlayOnStart": True, "Spatial": True, "Volume": 0.55, "MinDistance": 2.0, "MaxDistance": 11.0})  # the boiler: whoever is this near to it hears no soft steps

    # What must stay free: ways, lights, switches, windows one climbs through, what is used.
    keep = [((x, z), wide / 2 + 0.35) for x, z, _, wide in doorways] + [((x, z), 0.45) for x, z, _ in torches] + [((x, z), 0.45) for x, z, *_ in lamps]
    keep += [((a, b), 0.5) for *_, a, b, _ in lamps] + [(((c, d) if on == "x" else (c, d)), 1.15) for on, c, d in plan.CASEMENTS + plan.DUCTS]
    keep += [(at(x, y), 0.9) for _, x, y in HOUSE_TARGETS] + [(at(*HOUSE_START["guard"][:2]), 0.7)]
    blocks = [(x, z, w, d) for (x, z, w, _, d), *_ in islands]
    for i, (x, z, w, d) in enumerate(blocks):
        for (px, pz), free in keep:
            assert math.hypot(max(abs(px - x) - w / 2, 0.0), max(abs(pz - z) - d / 2, 0.0)) >= free, f"{HOUSE_ISLANDS[i]} stands by {px + 46, pz + 32}"
        for k, (bx, bz, bw, bd) in enumerate(blocks[:i]):
            gap = math.hypot(max(abs(bx - x) - (bw + w) / 2, 0.0), max(abs(bz - z) - (bd + d) / 2, 0.0))
            assert gap >= 0.95, f"only {gap:.2f} m between {HOUSE_ISLANDS[i]} and {HOUSE_ISLANDS[k]}"
        room = plan.rect(room_at(x, z))
        rim = min(x - w / 2 - room[0], room[2] - x - w / 2, z - d / 2 - room[1], room[3] - z - d / 2) - 0.2
        assert rim >= 0.9 or rim < 0.1, f"only {rim:.2f} m between {HOUSE_ISLANDS[i]} and the wall"
    for i, (model, place, yaw) in enumerate(HOUSE_CHAIRS, 1):
        x, z = at(*place)
        high = prop_provenance(*model)["bounds"]["max"][1]
        seat, wide = (0.46, 0.42) if model[0] == "chair" else (high, 0.34)
        doc.add(f"Chair{i}", Transform=transform((x, seat / 2, z), (0, yaw, 0), (wide, seat, wide)), Material=material(DUEL_ALBEDO["wood"], roughness=0.9), BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]})
        mesh_only(doc, f"Chair{i}Look", model, (x, 0, z), yaw)
    along = duel_along(doc, keep, blocks, plan, duel_house_along(keep, blocks))
    duel_oil(doc, along, [at(x, y) for _, x, y in HOUSE_TARGETS])
    duel_fires(doc, along, HOUSE_FIRES, plan.HEIGHTS)

    # Small loot may lie in twenty-four places in the western half of the house, as many in the eastern and twelve in the garden, in this
    # order (LootGroup1..): on tables, and on the floor as far from one another as they get.
    solid = blocks + [(x, z, 0.8, 0.8) for _, _, x, z, *_ in along]
    boxes = [e["Components"] for e in doc.entities if "BoxCollider" in e["Components"] and "Parent" not in e]
    rects = [(c["Transform"]["Translation"], c["Transform"]["Scale"]) for c in boxes if "Scale" in c["Transform"] and c["Transform"]["Translation"][1] > 0.05 and c["Transform"]["Translation"][1] - c["Transform"]["Scale"][1] / 2 < 1.5]

    def free(x, z, room=0.38):
        return all(math.hypot(max(abs(p[0] - x) - s[0] / 2, 0.0), max(abs(p[2] - z) - s[2] / 2, 0.0)) >= room for p, s in rects) and all(math.dist((x, z), place) >= r for place, r in keep)

    spots = []
    for west, count in ((True, 24), (False, 24)):
        found = [(x + side * (w / 2 - 0.3 if w > d else 0), h, z + side * (d / 2 - 0.3 if d >= w else 0))
                 for (x, z, w, h, d), look, _ in islands if 0.7 < h < 0.9 and (x < 0) == west for side in (-1, 1)]
        places = [(round(x0 + 0.65 + i * 0.5, 2), round(z0 + 0.65 + k * 0.5, 2)) for name in plan.NAMES for x0, z0, x1, z1 in [plan.rect(name)]
                  for i in range(int((x1 - x0 - 1.1) / 0.5) + 1) for k in range(int((z1 - z0 - 1.1) / 0.5) + 1)]
        places = [p for p in places if (p[0] < 0) == west and free(*p)]
        while len(found) < count:
            x, z = max(places, key=lambda p: min([math.dist(p, (s[0], s[2])) for s in found + spots] or [99.0]))
            found.append((x, 0.0, z))
        spots += found
    garden = ((12.0, 26.0), (14.6, 30.6), (9.0, 32.0), (80.5, 35.4), (84.2, 35.4), (77.6, 35.2), (5.0, 20.0), (40.0, 5.5), (70.0, 11.0), (20.0, 61.0), (66.0, 57.6), (86.0, 50.0))
    for x, y in garden:
        assert free(*at(x, y)), f"loot in the garden at {x}, {y} lies in something"
        spots.append((at(x, y)[0], 0.0, at(x, y)[1]))
    for i, position in enumerate(spots, 1):
        doc.add(f"LootSpot{i}", Transform=transform(tuple(round(c, 3) for c in position)))

    for i, (places, take) in enumerate(((24, 8), (24, 8), (12, 4)), 1):  # so many places, and how many of them have some in a round
        doc.add(f"LootGroup{i}", Transform=transform(scale=(places, take, 1)))

    duel_players(doc, *((*at(x, y), yaw) for x, y, yaw in HOUSE_START.values()))
    doc.save("Scenes/DuelHouse.pscene")


def build_feature_test():
    doc = Document("PenumbraScene")
    add_environment(doc, ambient=0.02, map_intensity=0.2, fog=0.0)
    doc.add("Camera", Transform=transform((6, 4, 10), (-15, 30, 0)), Camera={})
    box(doc, "Ground", (0, -0.5, 0), (40, 1, 40), (0.3, 0.3, 0.3))
    box(doc, "Doorway", (0, 3, -9), (12, 6, 0.4), (0.3, 0.3, 0.3), emissive=2.0)
    box(doc, "Curtain", (0, 2, -3), (6, 4, 0.2), (0.3, 0.3, 0.3))
    guard = doc.add("Guard", Transform=transform((0, 0.05, 0)), CharacterController={}, Perception={}, Ragdoll={})
    character_model(doc, guard, WATCHMAN)
    player = doc.add("Player", Transform=transform((0, 0.05, -6)), CharacterController={}, PerceptionTarget={})
    character_model(doc, player, THIEF)
    doc.add("Crate", Transform=transform((4, 0.5, 8)), Mesh={"Mesh": "builtin:cube"}, Material=material((0.4, 0.3, 0.2)),
            BoxCollider={}, RigidBody={"Type": "Dynamic"})
    doc.add("Bouncer", Transform=transform((-4, 3, 8), scale=(0.5, 0.5, 0.5)), Mesh={"Mesh": "builtin:sphere"},
            SphereCollider={}, RigidBody={"Type": "Dynamic", "Restitution": 0.5}, Script={"Script": "Scripts/Tests/Bouncer.lua"})
    doc.add("Speaker", Transform=transform((2, 1, 2)), AudioSource={"Clip": "Audio/Wind.wav", "Loop": True})
    noisy_object(doc, "Bucket", (-3, 0.2, 1), (0.3, 0.4, 0.3), "Metal", 9.0, "", (0.45, 0.45, 0.48))
    torch_prefab_entities(doc, (5, 0, -2))
    doc.add("PowderKeg", Transform=transform((10, 0.45, -5), scale=(0.7, 0.9, 0.7)), Mesh={"Mesh": "builtin:cylinder"},
            BoxCollider={}, StimResponse={"Rules": [{"Stim": "Fire", "Threshold": 0.5, "Once": True, "Actions": [
                {"Type": "EmitStim", "Asset": "Fire", "Value": 1.0, "Radius": 3.0},
                {"Type": "PlaySound", "Asset": "Audio/Explosion.wav", "Value": 1.0},
                {"Type": "ScriptEvent", "Asset": "boom"},
                {"Type": "Destroy"}]}]})
    doc.add("Runner", Transform=transform((20, 0, 20)),
            Script={"Script": "Scripts/Tests/FeatureTest.lua", "Properties": {"factor": 3.0}})
    doc.save("Scenes/FeatureTest.pscene")


# --------------------------------------------------------------------------------------------
# Procedural audio (22.05 kHz mono)
# --------------------------------------------------------------------------------------------

RATE = 22050


def write_wav(name, samples):
    path = ASSETS / "Audio" / name
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as file:
        file.setnchannels(1)
        file.setsampwidth(2)
        file.setframerate(RATE)
        file.writeframes(b"".join(struct.pack("<h", int(max(-1.0, min(1.0, s)) * 32000)) for s in samples))


def noise(seed):
    generator = random.Random(seed)
    return lambda: generator.uniform(-1.0, 1.0)


def build_audio():
    n = noise(1)
    write_wav("Footstep.wav", [n() * math.exp(-i / (RATE * 0.025)) * 0.8 for i in range(int(RATE * 0.15))])
    n = noise(2)
    write_wav("Bow.wav", [(n() * 0.4 + math.sin(i * 0.05 * (1 - i / (RATE * 0.3)))) * math.exp(-i / (RATE * 0.08)) * 0.6
                          for i in range(int(RATE * 0.3))])
    n = noise(3)
    write_wav("Explosion.wav", [n() * math.exp(-i / (RATE * 0.5)) * (1.0 if i > 200 else i / 200) for i in range(int(RATE * 2.0))])
    n = noise(4)
    write_wav("Hiss.wav", [n() * 0.5 * math.sin(math.pi * i / (RATE * 0.8)) for i in range(int(RATE * 0.8))])
    write_wav("Alert.wav", [0.5 * math.sin(2 * math.pi * (600 + 300 * i / (RATE * 0.25)) * i / RATE) * math.exp(-i / (RATE * 0.2))
                            for i in range(int(RATE * 0.25))])
    write_wav("Alarm.wav", [0.5 * math.sin(2 * math.pi * (500 if (i // (RATE // 8)) % 2 else 700) * i / RATE) for i in range(RATE)])
    write_wav("Win.wav", [0.4 * math.sin(2 * math.pi * f * i / RATE) * math.exp(-(i % (RATE // 4)) / (RATE * 0.15))
                          for f, i in ((392 if j < RATE // 4 else 523 if j < RATE // 2 else 659, j) for j in range(int(RATE * 0.75)))])
    # Metal: a few inharmonic partials ringing out after a noisy strike (bucket, grate).
    n = noise(6)
    write_wav("Clang.wav", [(0.35 * n() * math.exp(-i / (RATE * 0.01)) +
                             sum(a * math.sin(2 * math.pi * f * i / RATE) for f, a in ((523, 0.3), (1131, 0.22), (1873, 0.15), (2647, 0.1)))
                             * math.exp(-i / (RATE * 0.35))) * 0.8 for i in range(int(RATE * 1.2))])
    n = noise(7)
    write_wav("Footstep_Metal.wav", [(n() * math.exp(-i / (RATE * 0.012)) * 0.5 +
                                      (0.25 * math.sin(2 * math.pi * 910 * i / RATE) + 0.15 * math.sin(2 * math.pi * 1530 * i / RATE))
                                      * math.exp(-i / (RATE * 0.08))) for i in range(int(RATE * 0.3))])
    n = noise(8)
    write_wav("Footstep_Wood.wav", [(n() * 0.4 * math.exp(-i / (RATE * 0.015)) + 0.5 * math.sin(2 * math.pi * 180 * i / RATE)
                                     * math.exp(-i / (RATE * 0.04))) for i in range(int(RATE * 0.15))])
    n = noise(9)
    value, samples = 0.0, []
    for i in range(int(RATE * 0.12)):
        value += (n() - value) * 0.08  # low-passed: soft floors only thump
        samples.append(value * 2.0 * math.exp(-i / (RATE * 0.03)))
    write_wav("Footstep_Soft.wav", samples)
    n = noise(10)
    write_wav("Thud.wav", [(n() * 0.3 * math.exp(-i / (RATE * 0.02)) + 0.7 * math.sin(2 * math.pi * 95 * i / RATE)
                            * math.exp(-i / (RATE * 0.09))) for i in range(int(RATE * 0.35))])

    # A knife on stone: bright, short partials.
    n = noise(11)
    write_wav("Knife.wav", [(0.3 * n() * math.exp(-i / (RATE * 0.004)) +
                             sum(a * math.sin(2 * math.pi * f * i / RATE) for f, a in ((2310, 0.3), (3470, 0.2), (5120, 0.12)))
                             * math.exp(-i / (RATE * 0.06))) for i in range(int(RATE * 0.4))])
    # Thunder: a sharp crack, then a long low rumble that swells and fades.
    n = noise(12)
    value, samples = 0.0, []
    length = int(RATE * 4.5)
    for i in range(length):
        value += (n() - value) * 0.015
        t = i / RATE
        rumble = value * 4.0 * min(t / 0.4, 1.0) * math.exp(-t / 1.6) * (0.7 + 0.3 * math.sin(2 * math.pi * 1.3 * t))
        samples.append(rumble + n() * 0.6 * math.exp(-t / 0.05))
    write_wav("Thunder.wav", samples)
    # Rain: dense soft noise with sparse droplets; loops seamlessly.
    n = noise(13)
    drops = random.Random(14)
    value, samples = 0.0, []
    length = RATE * 4
    for i in range(length):
        value += (n() - value) * 0.25
        drop = 0.4 * n() if drops.random() < 0.002 else 0.0
        samples.append((value * 0.35 + drop) * min(1.0, i / 2000, (length - i) / 2000))
    write_wav("Rain.wav", samples)
    # A dog howling in the distance (synthetic: a gliding tone with vibrato; real recordings would be better).
    length = int(RATE * 2.4)
    phase, samples = 0.0, []
    for i in range(length):
        t = i / length
        frequency = 420 + 260 * math.sin(math.pi * min(t * 1.4, 1.0)) + 12 * math.sin(2 * math.pi * 5.5 * i / RATE)
        phase += 2 * math.pi * frequency / RATE
        samples.append(0.35 * (math.sin(phase) + 0.3 * math.sin(2 * phase)) * math.sin(math.pi * t) ** 0.6)
    write_wav("Howl.wav", samples)
    # The alarm bell: two strokes of inharmonic partials ringing out.
    length = int(RATE * 2.5)
    samples = []
    for i in range(length):
        t = i / RATE
        value = 0.0
        for start in (0.0, 0.9):
            if t >= start:
                s = t - start
                value += sum(a * math.sin(2 * math.pi * f * s) for f, a in ((440, 0.3), (1107, 0.2), (1870, 0.12), (2633, 0.08))) * math.exp(-s / 0.7)
        samples.append(value * 0.7)
    write_wav("Bell.wav", samples)
    # A small bell put on its hook or taken off it: the hook's click, then the bell held in a hand, its ring smothered.
    n = noise(31)
    samples = []
    for i in range(int(RATE * 0.45)):
        t = i / RATE
        value = 0.5 * n() * math.exp(-t / 0.003)
        for start, loud in ((0.09, 0.5), (0.21, 1.0)):
            if t >= start:
                s = t - start
                value += loud * sum(a * math.sin(2 * math.pi * f * s) for f, a in ((1320, 0.3), (3310, 0.16), (5570, 0.07))) * math.exp(-s / 0.045)
        samples.append(value * 0.8)
    write_wav("BellHook.wav", samples)
    # A bandage wound round: cloth drawn past cloth, twice; noise between a low and a high edge, rough as it goes.
    n = noise(32)
    samples, low, high = [], 0.0, 0.0
    length = int(RATE * 0.9)
    for i in range(length):
        t = i / RATE
        raw = n()
        high += (raw - high) * 0.35
        low += (high - low) * 0.06
        pull = sum(math.exp(-((t - at) / width) ** 2) * loud for at, width, loud in ((0.22, 0.11, 1.0), (0.62, 0.14, 0.75)))
        samples.append((high - low) * pull * (0.75 + 0.25 * math.sin(2 * math.pi * 37 * t)) * 0.9 * min(1.0, 20 * (1 - i / length)))
    write_wav("Cloth.wav", samples)
    # Coins and silver: a few bright clinks.
    n = noise(12)
    length = int(RATE * 0.5)
    samples = []
    for i in range(length):
        t = i / RATE
        value = 0.0
        for start, pitch in ((0.0, 1.0), (0.09, 1.19), (0.2, 0.94)):
            if t >= start:
                s = t - start
                value += sum(a * math.sin(2 * math.pi * f * pitch * s) for f, a in ((2900, 0.25), (4700, 0.15), (6100, 0.08))) * math.exp(-s / 0.06)
        samples.append(value * 0.8 + 0.05 * n() * math.exp(-t / 0.02))
    write_wav("Coins.wav", samples)
    # "Hmm, just the weather": a short low hum.
    length = int(RATE * 0.6)
    write_wav("Mumble.wav", [0.4 * (math.sin(2 * math.pi * 140 * i / RATE) + 0.4 * math.sin(2 * math.pi * 280 * i / RATE))
                             * math.sin(math.pi * i / length) * (0.8 + 0.2 * math.sin(2 * math.pi * 6 * i / RATE)) for i in range(length)])

    # Wind: low-passed noise with a slow swell; loops seamlessly (starts and ends near zero).
    n = noise(5)
    value, samples = 0.0, []
    length = RATE * 4
    for i in range(length):
        value += (n() - value) * 0.02
        samples.append(value * 1.5 * (0.6 + 0.4 * math.sin(2 * math.pi * i / length)) * math.sin(math.pi * i / length) ** 0.1)
    write_wav("Wind.wav", samples)

    n = noise(22)  # a door: hinges creaking, a slow wavering squeal
    write_wav("Door.wav", [(0.25 * math.sin(2 * math.pi * (300 + 120 * math.sin(i / RATE * 9)) * i / RATE) * (0.6 + 0.4 * n())
                            * math.sin(math.pi * i / (RATE * 0.7))) for i in range(int(RATE * 0.7))])
    n = noise(21)  # a light switch
    write_wav("Click.wav", [(0.6 * n() * math.exp(-i / (RATE * 0.002)) + 0.3 * math.sin(2 * math.pi * 2400 * i / RATE)
                            * math.exp(-i / (RATE * 0.004))) for i in range(int(RATE * 0.05))])

# The lab is lit for the night like the other levels. Its haze is thin (0.01); at the default 0.5 the haze its torches
# light gave the thief away within a second or two where the guards could not see him before the fog glow (PR #35's
# report). The owner chose a middle way: at 0.25 the glow still outlines him, after a few seconds (2.9-7.1 s;
# LevelTests.cpp checks one).
PHYSICS_LAB_FOG_SCATTERING = 0.25


def build_physics_lab():
    """Physics sandbox: a ramp up to a stone platform; on top, a table with a copper jug. Push the
    table down the ramp or shoot the jug off it with an arrow; a guard nearby hears the clatter."""
    doc = Document("PenumbraScene")
    add_environment(doc, fog_scattering=PHYSICS_LAB_FOG_SCATTERING)  # night, like the other levels
    doc.add("Camera", Transform=transform((0, 3, 12)), Camera={"VerticalFOV": 65.0, "NearClip": 0.05, "FarClip": 200.0})
    stone, wood = (0.32, 0.31, 0.3), (0.3, 0.2, 0.12)
    box(doc, "Ground", (0, -0.5, 0), (30, 1, 30), (0.22, 0.22, 0.21))
    # The platform (top at 2 m) and the ramp up to it from the south: 6 m long, about 18 degrees.
    box(doc, "Platform", (0, 1, -6), (6, 2, 4), stone)
    slope = math.degrees(math.atan2(2.0, 6.0))
    normal = (0.0, math.cos(math.radians(slope)), math.sin(math.radians(slope)))
    doc.add("Ramp", Transform=transform((0, 1 - 0.2 * normal[1], -1 - 0.2 * normal[2]), rotation=(slope, 0, 0), scale=(4, 0.4, 6.5)),
            Mesh={"Mesh": "builtin:cube"}, Material=material(stone), BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]})

    # The table at the top of the ramp: one dynamic box for physics, a top and four legs to look at.
    table = doc.add("Table", Transform=transform((0, 2.45, -5.0)), BoxCollider={"HalfExtents": [0.8, 0.45, 0.45]},
                    RigidBody={"Type": "Dynamic", "Mass": 20.0, "Friction": 0.5},
                    Surface={"Material": "Wood", "NoiseModifier": 0.5, "ImpactLoudness": 7.0, "ImpactSound": "Audio/Thud.wav"})
    doc.add("Top", table, Transform=transform((0, 0.41, 0), scale=(1.6, 0.08, 0.9)), Mesh={"Mesh": "builtin:cube"},
            Material=material(wood))
    for i, (x, z) in enumerate(((-0.72, -0.37), (0.72, -0.37), (-0.72, 0.37), (0.72, 0.37))):
        doc.add(f"Leg{i}", table, Transform=transform((x, -0.04, z), scale=(0.08, 0.82, 0.08)), Mesh={"Mesh": "builtin:cube"},
                Material=material(wood))
    # The copper jug near the table's back edge: loud when it lands (a metal impact).
    doc.add("CopperJug", Transform=transform((0.3, 3.06, -5.25), scale=(0.2, 0.32, 0.2)), Mesh={"Mesh": "builtin:cylinder"},
            Material=material((0.72, 0.42, 0.2), roughness=0.35, metallic=0.9),
            BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]}, RigidBody={"Type": "Dynamic", "Mass": 1.5, "Friction": 0.4},
            Surface={"Material": "Metal", "NoiseModifier": 2.5, "ImpactLoudness": 8.0, "ImpactSound": "Audio/Clang.wav"})

    torch_prefab_entities(doc, (3.6, 0, -3.6), shadows=True)
    torch_prefab_entities(doc, (-2.5, 2, -7.6))
    # A guard pacing east of the platform: he hears the table or the jug come down.
    for name, position in (("WP_L1", (9, 0, -8)), ("WP_L2", (9, 0, 3))):
        doc.add(name, Transform=transform(position))
    add_guard(doc, "Guard", (9, 0.05, -8), 180, ["WP_L1", "WP_L2"], catch_scene="Scenes/PhysicsLab.pscene")
    # A lookout on the west side of the ramp, gazing west (away from the table and the jug): knock
    # him out (a gas bolt, or the blackjack from behind) and he slumps on the slope, a ragdoll;
    # bolts shove his body further down. An 18 degree ramp alone is too gentle to roll a body.
    add_guard(doc, "Lookout", (-1.6, 1.73, -3.0), 90, [], catch_scene="Scenes/PhysicsLab.pscene")
    add_player(doc, (0, 0.05, 8), yaw=0)
    doc.add("Navigation", Transform=transform(), NavMesh={})
    doc.save("Scenes/PhysicsLab.pscene")


def add_double_door(doc, name, center, axis, label="garden door"):
    """Two 1.2 m leaves hinged at the jambs of a 2.4 m opening, meeting in the middle. axis "x":
    the wall runs along X (the opening spans center.x +-1.2); "z": along Z."""
    x, z = center
    if axis == "x":
        add_door(doc, name + "Left", (x - 1.2, 0, z), 0, label=label)
        add_door(doc, name + "Right", (x + 1.2, 0, z), 180, label=label, back=True)
    else:
        add_door(doc, name + "Left", (x, 0, z + 1.2), 90, label=label)
        add_door(doc, name + "Right", (x, 0, z - 1.2), -90, label=label, back=True)


# Generated stone walls (Tools/AssetGen, provenance .json beside each; docs/art/mood/README.md, v3). One tile
# holds about six courses of stone, so it covers STONE_TILE_METRES of wall. The albedos are painted dark (mean
# linear 0.10 and 0.055); STONE_TINT lifts them towards the flat greys they replace.
STONE_TEXTURES = {"light": "Textures/StoneWall/stone_wall_1000", "dark": "Textures/StoneWall/stone_wall_1002"}
STONE_TILE_METRES = 2.0
STONE_TINT = 2.0


def tiled_material(texture, tint, repeats, parallax=0.0):
    """A generated material (albedo, normal, metallic/roughness under the path stem `texture`), tinted and
    repeated `repeats` (u, v) times across a face of the built-in cube. `parallax`: the relief's depth in repeats
    (MaterialComponent::Parallax; the height is the metallic/roughness texture's red channel)."""
    mat = material((tint, tint, tint), roughness=1.0)
    mat.update({"AlbedoTexture": f"{texture}_albedo.png", "NormalTexture": f"{texture}_normal.png",
                "MetallicRoughnessTexture": f"{texture}_mr.png", "UVScale": [round(r, 3) for r in repeats]})
    if parallax > 0.0:
        mat["Parallax"] = parallax
    return mat


def stone_wall_material(kind, size):
    """A tiled stone material for a wall box of the given size: the tile keeps its size on the long faces
    (the narrow ends and the top are stretched: the built-in cube has no world-space mapping)."""
    width, height = max(size[0], size[2]), size[1]
    return tiled_material(STONE_TEXTURES[kind], STONE_TINT, (width / STONE_TILE_METRES, height / STONE_TILE_METRES))


# Generated cobblestone on the floors (the mood lab): one tile covers COBBLE_TILE_METRES of floor. The built-in
# cube's top face maps u along Z and v along X. The albedo averages 0.055 linear; COBBLE_TINT lifts it towards
# the flat 0.22 it replaces.
COBBLE_TEXTURE = "Textures/Cobblestone/cobblestone_1001"
COBBLE_TILE_METRES = 1.5
COBBLE_TINT = 3.0


def cobblestone_material(size):
    """A tiled cobblestone material for the top face of a floor box of the given size."""
    return tiled_material(COBBLE_TEXTURE, COBBLE_TINT, (size[2] / COBBLE_TILE_METRES, size[0] / COBBLE_TILE_METRES))


# The corridors' roofs (the mood lab): each slab is two layers, generated roofing on top (wooden shingles: roofs
# are roofing, never the walls' stone, docs/art/World.md) and a wooden ceiling below (what the thief sees from the
# corridor). The cube's top face maps u along Z and v along X, its bottom face u along X and v along Z.
ROOF_TEXTURE = "Textures/Roof/roof_tiles_1003"
ROOF_TILE_METRES = 2.0
ROOF_TINT = 2.0
CEILING_TEXTURE = "Textures/Roof/wood_ceiling_1002"
CEILING_TILE_METRES = 2.0
CEILING_TINT = 2.0


def roof(doc, name, position, size, colour, textured):
    """A roof slab: flat, or (textured) roof tiles over a wooden ceiling, each half the thickness."""
    if not textured:
        box(doc, name, position, size, colour)
        return
    x, y, z = position
    half = (size[0], size[1] / 2, size[2])
    box(doc, name + "Tiles", (x, y + size[1] / 4, z), half, colour,
        mat=tiled_material(ROOF_TEXTURE, ROOF_TINT, (size[2] / ROOF_TILE_METRES, size[0] / ROOF_TILE_METRES)))
    box(doc, name, (x, y - size[1] / 4, z), half, colour,
        mat=tiled_material(CEILING_TEXTURE, CEILING_TINT, (size[0] / CEILING_TILE_METRES, size[2] / CEILING_TILE_METRES)))


def cloister_architecture(doc, textured=False):
    """The cloister's stone: ground, garden, the ring of covered corridors with doors, the wings. Textured: the
    walls wear the generated stone, the ground cobblestone, the roofs tiles over wooden ceilings (the mood lab); otherwise flat greys (the playable cloister)."""
    flat_stone, flat_dark_stone, wall_height = (0.32, 0.31, 0.3), (0.18, 0.18, 0.19), 3.2

    def wall(name, position, size, kind):
        colour = flat_stone if kind == "light" else flat_dark_stone
        box(doc, name, position, size, colour, mat=stone_wall_material(kind, size) if textured else None)

    stone, dark_stone = flat_stone, flat_dark_stone
    box(doc, "Ground", (0, -0.5, 0), (60, 1, 30), (0.22, 0.22, 0.21), mat=cobblestone_material((60, 1, 30)) if textured else None)

    # The garden: grass, a fountain in the middle and hedges for cover.
    floor_patch(doc, "Garden", "Grass", (0, 0), (15.6, 15.6))
    doc.add("Fountain", Transform=transform((0, 0.4, 0), scale=(2.4, 0.8, 2.4)), Mesh={"Mesh": "builtin:cylinder"},
            Material=material(stone), BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]})
    for i, (x, z, w, d) in enumerate(((-4.5, -4.5, 3, 1), (4.5, -4.5, 1, 3), (-4.5, 4.5, 1, 3), (4.5, 4.5, 3, 1))):
        box(doc, f"Hedge{i}", (x, 0.6, z), (w, 1.2, d), (0.1, 0.22, 0.08), roughness=1.0)

    # Garden walls (the inner side of the ring), each with a 2.4 m doorway in the middle.
    for side, sign in (("North", -1), ("South", 1)):
        z = 8 * sign
        wall(f"Inner{side}A", (-4.7, wall_height / 2, z), (7.0, wall_height, 0.4), "light")
        wall(f"Inner{side}B", (4.7, wall_height / 2, z), (7.0, wall_height, 0.4), "light")
        wall(f"Inner{side}Lintel", (0, 2.7, z), (2.4, 1.0, 0.4), "light")
        add_double_door(doc, f"Door{side}", (0, z), "x")
    for side, sign in (("West", -1), ("East", 1)):
        x = 8 * sign
        wall(f"Inner{side}A", (x, wall_height / 2, -4.7), (0.4, wall_height, 7.0), "light")
        wall(f"Inner{side}B", (x, wall_height / 2, 4.7), (0.4, wall_height, 7.0), "light")
        wall(f"Inner{side}Lintel", (x, 2.7, 0), (0.4, 1.0, 2.4), "light")
        add_double_door(doc, f"Door{side}", (x, 0), "z")

    # Outer walls of the ring; the east and west ones open onto the wings.
    for side, sign in (("North", -1), ("South", 1)):
        wall(f"Outer{side}", (0, wall_height / 2, 11.2 * sign), (22.8, wall_height, 0.4), "dark")
    for side, sign in (("West", -1), ("East", 1)):
        wall(f"Outer{side}A", (11.2 * sign, wall_height / 2, -6.45), (0.4, wall_height, 9.9), "dark")
        wall(f"Outer{side}B", (11.2 * sign, wall_height / 2, 6.45), (0.4, wall_height, 9.9), "dark")
    # The ring's roof (the garden stays open to the sky).
    for name, position, size in (("RoofNorth", (0, 3.3, -9.6), (22.8, 0.2, 3.6)), ("RoofSouth", (0, 3.3, 9.6), (22.8, 0.2, 3.6)),
                                 ("RoofWest", (-9.6, 3.3, 0), (3.6, 0.2, 15.6)), ("RoofEast", (9.6, 3.3, 0), (3.6, 0.2, 15.6))):
        roof(doc, name, position, size, dark_stone, textured)

    # The wings: 3 m wide corridors, 14 m long, roofed, closed at the far end.
    for side, sign in (("West", -1), ("East", 1)):
        middle = 18.7 * sign
        wall(f"{side}WingNorth", (middle, wall_height / 2, -1.7), (14.6, wall_height, 0.4), "dark")
        wall(f"{side}WingSouth", (middle, wall_height / 2, 1.7), (14.6, wall_height, 0.4), "dark")
        wall(f"{side}WingEnd", (26.2 * sign, wall_height / 2, 0), (0.4, wall_height, 3.8), "dark")
        roof(doc, f"{side}WingRoof", (middle, 3.3, 0), (14.6, 0.2, 3.8), dark_stone, textured)


def build_cloister():
    """The cloister (an outbuilding): a square garden ringed by covered corridors, a pair of doors
    into the garden from each side, wings leading off east and west. Two guards walk the ring the
    opposite ways. The thief starts at the end of the east wing and must reach the west wing."""
    doc = Document("PenumbraScene")
    add_environment(doc)
    doc.add("Camera", Transform=transform((24, 3, 0)), Camera={"VerticalFOV": 65.0, "NearClip": 0.05, "FarClip": 300.0})
    cloister_architecture(doc)

    # Light: torches in the ring's corners and one in each wing; the doorways in between stay dark.
    for i, (x, z) in enumerate(((10.5, 10.5), (-10.5, 10.5), (10.5, -10.5), (-10.5, -10.5))):
        torch_prefab_entities(doc, (x, 0, z), shadows=i < 2)
    torch_prefab_entities(doc, (17, 0, -1.2))
    torch_prefab_entities(doc, (-17, 0, 1.2))

    # Two guards walk the ring the opposite ways, pausing at the corners.
    corners = {"NE": (9.6, 0, -9.6), "SE": (9.6, 0, 9.6), "SW": (-9.6, 0, 9.6), "NW": (-9.6, 0, -9.6)}
    for name, position in corners.items():
        doc.add(f"WP_{name}", Transform=transform(position))
    add_guard(doc, "GuardNorth", (9.6, 0.05, -9.6), 180, ["WP_NE", "WP_SE", "WP_SW", "WP_NW"], lantern=True,
              catch_scene="Scenes/Cloister.pscene")
    add_guard(doc, "GuardSouth", (-9.6, 0.05, 9.6), -90, ["WP_SW", "WP_SE", "WP_NE", "WP_NW"], character=KNIGHT,
              catch_scene="Scenes/Cloister.pscene")
    doc.add("Navigation", Transform=transform(), NavMesh={})

    # Start at the end of the east wing; the way out is the end of the west wing.
    add_player(doc, (24.5, 0.05, 0), yaw=90)
    doc.add("Goal", Transform=transform((-24.5, 1.5, 0)), BoxCollider={"HalfExtents": [1.2, 1.5, 1.4]},
            RigidBody={"Type": "Static", "IsTrigger": True}, Script={"Script": "Scripts/Goal.lua"})
    doc.add("Mission", Transform=transform(), Script={"Script": "Scripts/MissionControl.lua",
                                                      "Properties": {"mission": "Scripts/Missions/Cloister"}})
    doc.add("Ambience", Transform=transform((0, 3, 0)),
            AudioSource={"Clip": "Audio/Wind.wav", "Loop": True, "PlayOnStart": True, "Spatial": False, "Volume": 0.2})
    doc.save("Scenes/Cloister.pscene")


# The mood lab (docs/art/mood): the cloister's stone with no guards, lit three ways for choosing the
# game's lighting. Warm zone = east half, cold zone = west half. Every light source is a root named
# "<Fire|Astral>_<Warm|Cold>_<kind><n>"; Scripts/MoodLab.lua switches them and the environment per
# variant (docs/art/mood/MoodLab.jsonl renders them). Not a level: nothing here is played.
MOOD_TORCHES = (((10.5, 10.5), "Warm", True), ((10.5, -10.5), "Warm", False), ((17, -1.2), "Warm", False),
                ((-10.5, 10.5), "Cold", True), ((-10.5, -10.5), "Cold", False), ((-17, 1.2), "Cold", False))
MOOD_BRAZIERS = (((21.5, 0.9), "Warm"), ((3.0, 3.0), "Warm"), ((-21.5, -0.9), "Cold"), ((-3.0, -3.0), "Cold"))
MOOD_ASTRAL_LAMPS = (((8.8, -10.6), "Warm"), ((9.6, 5.0), "Warm"), ((14.0, 1.2), "Warm"), ((3.0, -3.0), "Warm"),
                     ((-8.8, -10.6), "Cold"), ((-9.6, 5.0), "Cold"), ((-14.0, -1.2), "Cold"), ((-3.0, 3.0), "Cold"))


def mood_brazier(doc, name, position, shadows=False):
    """A fire basket: an iron bowl on three legs, a big flame and a warm flickering light."""
    root = doc.add(name, Transform=transform((position[0], 0, position[1])))
    iron = material((0.08, 0.07, 0.07), roughness=0.6, metallic=0.7)
    for index, angle in enumerate((0, 120, 240)):
        doc.add(f"Leg{index + 1}", root, Transform=transform((0.22 * math.sin(math.radians(angle)), 0.4, 0.22 * math.cos(math.radians(angle))),
                                                             scale=(0.04, 0.8, 0.04)),
                Mesh={"Mesh": "builtin:cylinder"}, Material=iron)
    doc.add("Bowl", root, Transform=transform((0, 0.85, 0), scale=(0.6, 0.18, 0.6)), Mesh={"Mesh": "builtin:cylinder"}, Material=iron)
    doc.add("Embers", root, Transform=transform((0, 0.95, 0), scale=(0.5, 0.04, 0.5)), Mesh={"Mesh": "builtin:cylinder", "CastShadows": False},
            Material=material((0.3, 0.08, 0.02), emissive=3.0, emissive_color=(1.0, 0.35, 0.08)))
    doc.add("Flame", root, Transform=transform((0, 0.95, 0)), Flame={"Height": 0.75, "Radius": 0.22, "Intensity": 5.0},
            PointLight={"Color": [1.0, 0.5, 0.2], "Intensity": 20.0, "Range": 12.0, "Flicker": 0.2, "CastShadows": shadows})


def mood_astral_lamp(doc, name, position, shadows=False):
    """An astral lamp: a dark iron post holding a glowing crystal, a cold steady light."""
    root = doc.add(name, Transform=transform((position[0], 0, position[1])))
    doc.add("Post", root, Transform=transform((0, 0.75, 0), scale=(0.07, 1.5, 0.07)), Mesh={"Mesh": "builtin:cylinder"},
            Material=material((0.06, 0.06, 0.08), roughness=0.5, metallic=0.8))
    doc.add("Crystal", root, Transform=transform((0, 1.72, 0), scale=(0.16, 0.34, 0.16)), Mesh={"Mesh": "builtin:sphere", "CastShadows": False},
            Material=material((0.3, 0.8, 1.0), roughness=0.2, emissive=6.0, emissive_color=(0.35, 0.85, 1.0)))
    doc.add("Glow", root, Transform=transform((0, 1.72, 0)),
            PointLight={"Color": [0.35, 0.85, 1.0], "Intensity": 14.0, "Range": 10.0, "Flicker": 0.0, "CastShadows": shadows})


# The mood lab's sample wall (docs/art/mood/README.md, "Materials for the first mission"): a row of bays south of
# the cloister, one generated material each, wall materials on the bay's back panel, floor materials on its floor,
# under its own lamp (no variant switches it). Each entry: (name, texture stem, "wall" | "floor", metres per tile,
# tint, metallic). Tints lift the painted albedos (mean linear 0.05-0.12) towards 0.2-0.3; the plasters are light
# already. The cube's -Z face maps u along X and v along Y, its top face u along Z and v along X.
SAMPLE_MATERIALS = (
    ("Planks_Oak", "Textures/Planks/planks_1000", "wall", 2.0, 2.0, 0.0),
    ("Planks_Tarred", "Textures/Planks/planks_1002", "wall", 2.0, 2.0, 0.0),
    ("Plaster_Lime", "Textures/Plaster/plaster_1000", "wall", 2.0, 0.6, 0.0),
    ("Plaster_HalfTimber", "Textures/Plaster/plaster_1001", "wall", 2.4, 1.0, 0.0),
    ("Metal_Rust", "Textures/Metal/metal_1000", "wall", 1.5, 2.5, 1.0),
    ("Roof_Thatch", "Textures/Roof/roof_tiles_3001", "wall", 2.0, 2.5, 0.0),
    ("StoneFloor_Flags", "Textures/StoneFloor/stone_floor_1000", "floor", 1.5, 2.5, 0.0),
    ("StoneFloor_Wet", "Textures/StoneFloor/stone_floor_2002", "floor", 1.5, 3.5, 0.0),
    ("Ground_Earth", "Textures/Ground/ground_1000", "floor", 2.0, 2.0, 0.0),
)
# The second batch (docs/art/mood/README.md, "Sample wall, second batch"): a row behind the first, read from between
# the two rows. Tints lift the dark albedos part of the way only: black wood, a dark rug and dark grass stay dark.
SAMPLE_MATERIALS_2 = (
    ("Brick_Sooty", "Textures/Brick/brick_1001", "wall", 2.0, 3.0, 0.0),
    ("DressedStone_Sandstone", "Textures/DressedStone/dressed_stone_1000", "wall", 2.5, 0.7, 0.0),
    ("Rock_Wet", "Textures/Rock/rock_1002", "wall", 2.5, 2.5, 0.0),
    ("Ossuary_Skulls", "Textures/Ossuary/ossuary_1001", "wall", 2.0, 1.6, 0.0),
    ("WoodPanel_Oak", "Textures/WoodPanel/wood_panel_1000", "wall", 2.0, 2.5, 0.0),
    ("WoodPanel_Walnut", "Textures/WoodPanel/wood_panel_1001", "wall", 2.4, 1.8, 0.0),
    ("Wallpaper_Lilies", "Textures/Wallpaper/wallpaper_2002", "wall", 1.5, 1.5, 0.0),
    ("PolishedWood_Ebony", "Textures/PolishedWood/polished_wood_1002", "wall", 1.5, 2.0, 0.0),
    ("Grass_Grounds", "Textures/Grass/grass_1000", "floor", 2.0, 2.5, 0.0),
    ("Grass_Trodden", "Textures/Grass/grass_1001", "floor", 2.0, 1.8, 0.0),
    ("Rug_Medallion", "Textures/Rug/rug_2000", "floor", 2.0, 2.5, 0.0),
    ("Rug_Floral", "Textures/Rug/rug_1001", "floor", 2.0, 1.0, 0.0),
    ("Tiles_Terracotta", "Textures/CeramicTiles/ceramic_tiles_1000", "floor", 1.5, 1.8, 0.0),
    ("Tiles_Painted", "Textures/CeramicTiles/ceramic_tiles_1002", "floor", 1.5, 0.7, 0.0),
)
SAMPLE_BACK_Z_2 = 28.0
# The third batch (docs/art/mood/README.md, "Sample wall, third batch"): the grimier materials, walls in a row behind
# the second, floors in a row behind those. Several variants of one material stand side by side: a place can mix them
# against repetition.
SAMPLE_MATERIALS_3 = (
    ("GrimyPlaster_Mould", "Textures/GrimyPlaster/grimy_plaster_1001", "wall", 2.0, 0.9, 0.0),
    ("GrimyPlaster_Soot", "Textures/GrimyPlaster/grimy_plaster_2000", "wall", 2.0, 1.0, 0.0),
    ("GrimyPlaster_Peeling", "Textures/GrimyPlaster/grimy_plaster_2002", "wall", 2.0, 0.6, 0.0),
    ("WattleDaub_Cracked", "Textures/WattleDaub/wattle_daub_1001", "wall", 2.0, 2.2, 0.0),
    ("WattleDaub_Whitewashed", "Textures/WattleDaub/wattle_daub_1002", "wall", 2.0, 0.6, 0.0),
    ("WeatheredPlanks_Grey", "Textures/WeatheredPlanks/weathered_planks_1000", "wall", 2.0, 0.9, 0.0),
    ("WeatheredPlanks_Rotten", "Textures/WeatheredPlanks/weathered_planks_1001", "wall", 2.0, 3.0, 0.0),
    ("WeatheredPlanks_Painted", "Textures/WeatheredPlanks/weathered_planks_1002", "wall", 2.0, 1.9, 0.0),
    ("MossyStone_Joints", "Textures/MossyStone/mossy_stone_1002", "wall", 2.0, 2.4, 0.0),
    ("Straw_Thatch", "Textures/Straw/straw_1002", "wall", 2.0, 2.1, 0.0),
    ("Cloth_Sacking", "Textures/Cloth/cloth_2000", "wall", 1.0, 1.9, 0.0),
)
SAMPLE_BACK_Z_3 = 34.0
SAMPLE_FLOORS_3 = (
    ("Mud_Ruts", "Textures/Mud/mud_1000", "floor", 2.0, 3.0, 0.0),
    ("Mud_Trodden", "Textures/Mud/mud_1001", "floor", 2.0, 2.7, 0.0),
    ("Mud_Cracked", "Textures/Mud/mud_2002", "floor", 2.0, 1.6, 0.0),
    ("MuddyCobbles_Sunk", "Textures/MuddyCobbles/muddy_cobbles_1000", "floor", 1.5, 3.0, 0.0),
    ("MuddyCobbles_Puddles", "Textures/MuddyCobbles/muddy_cobbles_1002", "floor", 1.5, 2.8, 0.0),
    ("MuddyCobbles_Wet", "Textures/MuddyCobbles/muddy_cobbles_2001", "floor", 1.5, 3.0, 0.0),
    ("Straw_Strewn", "Textures/Straw/straw_1000", "floor", 2.0, 2.5, 0.0),
    ("Midden_Wet", "Textures/Midden/midden_1001", "floor", 2.0, 3.0, 0.0),
    ("Midden_Ash", "Textures/Midden/midden_1002", "floor", 2.0, 1.7, 0.0),
    ("Midden_Scraps", "Textures/Midden/midden_2000", "floor", 2.0, 3.0, 0.0),
    ("Riverbank_Pebbles", "Textures/Riverbank/riverbank_1000", "floor", 1.5, 3.0, 0.0),
    ("Riverbank_Stones", "Textures/Riverbank/riverbank_1002", "floor", 1.5, 2.4, 0.0),
    ("WornTabletop_Board", "Textures/WornTabletop/worn_tabletop_1001", "floor", 1.0, 0.6, 0.0),
    ("WornTabletop_Tavern", "Textures/WornTabletop/worn_tabletop_2000", "floor", 1.0, 2.7, 0.0),
    ("WornTabletop_Wine", "Textures/WornTabletop/worn_tabletop_2002", "floor", 1.0, 3.0, 0.0),
)
SAMPLE_BACK_Z_4 = 40.0
SAMPLE_BAY_WIDTH = 2.4
SAMPLE_BAY_DEPTH = 4.0
SAMPLE_BACK_Z = 22.0
SAMPLE_WALL_HEIGHT = 3.0


def sample_wall(doc, materials=SAMPLE_MATERIALS, back_z=SAMPLE_BACK_Z):
    """The bays of `materials` side by side along X, centred on x = 0, their back panels at back_z, read from left to
    right by a camera looking south (+Z)."""
    neutral = (0.18, 0.18, 0.18)
    front_z = back_z - SAMPLE_BAY_DEPTH
    for index, (name, texture, kind, tile, tint, metallic) in enumerate(materials):
        x = ((len(materials) - 1) / 2 - index) * SAMPLE_BAY_WIDTH  # the first on the left, seen from the north
        floor_size = (SAMPLE_BAY_WIDTH, 0.2, SAMPLE_BAY_DEPTH)
        panel_size = (SAMPLE_BAY_WIDTH, SAMPLE_WALL_HEIGHT, 0.2)
        floor_mat = panel_mat = None
        if kind == "floor":
            floor_mat = tiled_material(texture, tint, (floor_size[2] / tile, floor_size[0] / tile))
        else:
            panel_mat = tiled_material(texture, tint, (panel_size[0] / tile, panel_size[1] / tile))
            panel_mat["Metallic"] = metallic
        box(doc, f"Sample_{name}_Floor", (x, -0.1, front_z + SAMPLE_BAY_DEPTH / 2), floor_size, neutral, mat=floor_mat)
        box(doc, f"Sample_{name}", (x, SAMPLE_WALL_HEIGHT / 2, back_z + 0.1), panel_size, neutral, mat=panel_mat)
        doc.add(f"Sample_{name}_Lamp", Transform=transform((x, 2.6, front_z + 1.2)),
                PointLight={"Color": [1.0, 0.93, 0.85], "Intensity": 6.0, "Range": 5.0, "Flicker": 0.0, "CastShadows": False})


def build_mood_lab():
    doc = Document("PenumbraScene")
    add_environment(doc)
    doc.add("Camera", Transform=transform((1.5, 1.6, -9.4), (0, -90, 0)), Camera={"VerticalFOV": 65.0, "NearClip": 0.05, "FarClip": 300.0})
    cloister_architecture(doc, textured=True)
    sample_wall(doc)
    sample_wall(doc, SAMPLE_MATERIALS_2, SAMPLE_BACK_Z_2)
    sample_wall(doc, SAMPLE_MATERIALS_3, SAMPLE_BACK_Z_3)
    sample_wall(doc, SAMPLE_FLOORS_3, SAMPLE_BACK_Z_4)
    for index, ((x, z), zone, shadows) in enumerate(MOOD_TORCHES):
        torch_prefab_entities(doc, (x, 0, z), shadows=shadows, name=f"Fire_{zone}_Torch{index + 1}")
    for index, ((x, z), zone) in enumerate(MOOD_BRAZIERS):
        mood_brazier(doc, f"Fire_{zone}_Brazier{index + 1}", (x, z), shadows=index in (0, 2))
    for index, ((x, z), zone) in enumerate(MOOD_ASTRAL_LAMPS):
        mood_astral_lamp(doc, f"Astral_{zone}_Lamp{index + 1}", (x, z), shadows=index in (0, 4))
    # The thief in the north corridor, facing west: in the close shot he stands against the lights of
    # the north-east corner. No script, no controller: only the model playing its idle.
    thief = doc.add("Thief", Transform=transform((5.0, 0.05, -9.6), (0, 90, 0)), PerceptionTarget={"Reflectance": 0.25, "ReflectanceFromModel": True})
    character_model(doc, thief, THIEF)
    # Mist lying low over the garden (a FogVolume); the variants switch it on.
    doc.add("Mist_Garden", Transform=transform((0, 0.6, 0)),
            FogVolume={"HalfExtents": [7.8, 1.2, 7.8], "Density": 0.12, "EdgeFade": 0.8, "Enabled": False})
    doc.add("MoodLab", Transform=transform(), Script={"Script": "Scripts/MoodLab.lua"})
    doc.save("Scenes/MoodLab.pscene")


# --------------------------------------------------------------------------------------------
# Mission 1, the blockout (docs/research/MissionOne.md, "Blockout"): the whole route in grey boxes, playable with
# today's mechanics. West to east: the tavern and the old town's streets, the church, the catacombs under it and the
# churchyard, a collapsed tunnel beneath the city wall, the mayor's vineyard and his manor (two floors, two
# staircases). Ground level is y = 0 above a 1 m slab; the catacombs' floor is at y = -4, under the slab.
# --------------------------------------------------------------------------------------------

PLAN_GRID = 0.5      # floor plans are drawn on this grid (metres)
PLAN_WALL = 0.3      # wall thickness, centred on the plan's lines
STEP_RISE = 0.16     # every staircase: 25 steps between floors 4 m apart (0.2 m risers sit on the navmesh's climb limit)
M1_SCENE = "Scenes/Mission1.pscene"
M1_COLOURS = {"street": (0.2, 0.2, 0.19), "house": (0.3, 0.27, 0.24), "plaster": (0.36, 0.33, 0.29),
              "church": (0.38, 0.37, 0.35), "rock": (0.2, 0.19, 0.17), "wood": (0.3, 0.2, 0.12),
              "vine": (0.13, 0.17, 0.08), "iron": (0.1, 0.1, 0.11), "bone": (0.55, 0.52, 0.45), "cloth": (0.35, 0.09, 0.08)}


def plan_cells(rects):
    """The grid cells covered by rectangles (x0, z0, x1, z1)."""
    cells = set()
    for x0, z0, x1, z1 in rects:
        for i in range(round(x0 / PLAN_GRID), round(x1 / PLAN_GRID)):
            for k in range(round(z0 / PLAN_GRID), round(z1 / PLAN_GRID)):
                cells.add((i, k))
    return cells


def merge_runs(indices):
    """Consecutive integers merged into half-open runs (start, end)."""
    runs = []
    for i in sorted(indices):
        if runs and runs[-1][1] == i:
            runs[-1][1] = i + 1
        else:
            runs.append([i, i + 1])
    return [tuple(run) for run in runs]


def subtract(interval, cuts):
    """An interval minus the cut intervals: the pieces left, each (start, end, start is original, end is original)."""
    pieces = [(interval[0], interval[1], True, True)]
    for c0, c1 in cuts:
        kept = []
        for a, b, keep_a, keep_b in pieces:
            if c1 <= a or c0 >= b:
                kept.append((a, b, keep_a, keep_b))
                continue
            if c0 > a:
                kept.append((a, c0, keep_a, False))
            if c1 < b:
                kept.append((c1, b, False, keep_b))
        pieces = kept
    return pieces


def floor_plan(doc, prefix, rooms, y, height, colour, openings=(), bound_lamps=True):
    """The walls of one storey from its plan. `rooms` maps a name to rectangles on the PLAN_GRID: a wall stands on every
    grid line between two different rooms and between a room and the outside. `openings` are (x, z, width, top): a gap
    centred at (x, z) on a wall line, `top` metres high, with a lintel above it up to the wall's height. With
    `bound_lamps` every rectangle is a Room from floor to ceiling, to the middle of its walls: a lamp standing in it
    lights only inside it, for the picture and the guards alike (docs/Components.md, Room)."""
    if bound_lamps:
        for name, rects in rooms.items():
            for index, (x0, z0, x1, z1) in enumerate(rects):
                doc.add(f"{prefix}{name}Room{index}", Transform=transform(((x0 + x1) / 2, y + height / 2, (z0 + z1) / 2)),
                        Room={"HalfExtents": [(x1 - x0) / 2, height / 2, (z1 - z0) / 2]})
    owner = {}
    for name, rects in rooms.items():
        for cell in plan_cells(rects):
            owner[cell] = name
    lines = {"x": {}, "z": {}}  # walls along Z stand on lines of constant x, and the other way round
    for (i, k), name in owner.items():
        if owner.get((i + 1, k)) != name:
            lines["x"].setdefault(i + 1, set()).add(k)
        if (i - 1, k) not in owner:
            lines["x"].setdefault(i, set()).add(k)
        if owner.get((i, k + 1)) != name:
            lines["z"].setdefault(k + 1, set()).add(i)
        if (i, k - 1) not in owner:
            lines["z"].setdefault(k, set()).add(i)
    count = 0
    for axis in ("x", "z"):
        for line, segments in sorted(lines[axis].items()):
            at = line * PLAN_GRID
            for a, b in merge_runs(segments):
                start, end = a * PLAN_GRID, b * PLAN_GRID
                cuts = []
                for ox, oz, width, top in openings:
                    across, along = (ox, oz) if axis == "x" else (oz, ox)
                    if abs(across - at) < 1e-6 and start < along < end:
                        cuts.append((along - width / 2, along + width / 2, top))
                for lo, hi, keep_lo, keep_hi in subtract((start, end), [(c0, c1) for c0, c1, _ in sorted(cuts)]):
                    lo -= PLAN_WALL / 2 if keep_lo else 0.0  # original ends reach into the crossing wall: no gaps at corners
                    hi += PLAN_WALL / 2 if keep_hi else 0.0
                    middle, length = (lo + hi) / 2, hi - lo
                    position = (at, y + height / 2, middle) if axis == "x" else (middle, y + height / 2, at)
                    size = (PLAN_WALL, height, length) if axis == "x" else (length, height, PLAN_WALL)
                    box(doc, f"{prefix}Wall{count}", position, size, colour)
                    count += 1
                for c0, c1, top in cuts:
                    if top < height:
                        middle, length = (c0 + c1) / 2, c1 - c0
                        position = (at, y + (top + height) / 2, middle) if axis == "x" else (middle, y + (top + height) / 2, at)
                        size = (PLAN_WALL, height - top, length) if axis == "x" else (length, height - top, PLAN_WALL)
                        box(doc, f"{prefix}Lintel{count}", position, size, colour)
                        count += 1


def slab(doc, name, rect, top, thickness, colour, holes=(), surface=None):
    """A horizontal slab over a rectangle with rectangular holes (stairwells), as boxes around them."""
    x0, z0, x1, z1 = rect
    xs = sorted({x0, x1} | {h[0] for h in holes if x0 < h[0] < x1} | {h[2] for h in holes if x0 < h[2] < x1})
    count = 0
    for a, b in zip(xs, xs[1:]):
        cuts = sorted((max(h[1], z0), min(h[3], z1)) for h in holes if h[0] < b and h[2] > a and h[1] < z1 and h[3] > z0)
        for lo, hi, _, _ in subtract((z0, z1), cuts):
            box(doc, f"{name}{count}", ((a + b) / 2, top - thickness / 2, (lo + hi) / 2), (b - a, thickness, hi - lo), colour,
                surface=surface)
            count += 1


def stairs(doc, name, rect, bottom, top, towards, colour):
    """A straight flight of solid steps over rect (x0, z0, x1, z1), rising from `bottom` to `top` towards "+x", "-x",
    "+z" or "-z". Each step is a block from `bottom` up to its tread."""
    x0, z0, x1, z1 = rect
    count = max(1, round((top - bottom) / STEP_RISE))
    along_x = towards in ("+x", "-x")
    length = (x1 - x0) if along_x else (z1 - z0)
    tread = length / count
    for s in range(count):
        height = (top - bottom) * (s + 1) / count
        # Slice s counts from the low end.
        if towards in ("+x", "+z"):
            a = (x0 if along_x else z0) + s * tread
        else:
            a = (x1 if along_x else z1) - (s + 1) * tread
        if along_x:
            position, size = (a + tread / 2, bottom + height / 2, (z0 + z1) / 2), (tread, height, z1 - z0)
        else:
            position, size = ((x0 + x1) / 2, bottom + height / 2, a + tread / 2), (x1 - x0, height, tread)
        box(doc, f"{name}Step{s + 1}", position, size, colour, surface="Stone" if colour != M1_COLOURS["wood"] else "Wood")


def door_in_plan(doc, name, x, z, axis, y=0.0, width=1.4, **door):
    """A door leaf filling a `width` gap centred at (x, z) of a wall along X (axis "x") or along Z (axis "z")."""
    if axis == "x":
        add_door(doc, name, (x - width / 2, y, z), 0, width=width, **door)
    else:
        add_door(doc, name, (x, y, z + width / 2), 90, width=width, **door)


def double_door_in_plan(doc, name, x, z, axis, label, y=0.0):
    """Two 1.2 m leaves in a 2.4 m gap centred at (x, z), as add_double_door, at height y."""
    if axis == "x":
        add_door(doc, name + "Left", (x - 1.2, y, z), 0, label=label)
        add_door(doc, name + "Right", (x + 1.2, y, z), 180, label=label, back=True)
    else:
        add_door(doc, name + "Left", (x, y, z + 1.2), 90, label=label)
        add_door(doc, name + "Right", (x, y, z - 1.2), -90, label=label, back=True)


def lamp(doc, name, position, intensity=10.0, light_range=8.0, colour=(1.0, 0.8, 0.55), glow=True, shadows=True):
    """A hanging lamp or a candle: a point light, with a small glowing body. Every lamp casts shadows, so none lights
    the room behind a wall (the renderer gives its shadow maps to the lamps reaching the view)."""
    light = doc.add(name, Transform=transform(position),
                    PointLight={"Color": list(colour), "Intensity": intensity, "Range": light_range, "Flicker": 0.05,
                                "CastShadows": shadows})
    if glow:
        doc.add("Glow", light, Transform=transform((0, 0.1, 0), scale=(0.18, 0.24, 0.18)), Mesh={"Mesh": "builtin:cube", "CastShadows": False},
                Material=material((1.0, 0.85, 0.6), emissive=5.0, emissive_color=colour))
    return light


def street_lantern(doc, name, x, z, arm=(0.0, 1.0)):
    """A street lantern on an iron post (the city lights its streets with lanterns, not torches): the lantern hangs
    from an arm 0.6 m out from the post, towards `arm`, so neither post nor arm stands between the light and the
    ground below it (a light on the post's top would light nothing beneath, for the eye and the guards alike)."""
    post = doc.add(name, Transform=transform((x, 0, z)))
    doc.add("Post", post, Transform=transform((0, 1.65, 0), scale=(0.12, 3.3, 0.12)), Mesh={"Mesh": "builtin:cylinder"},
            Material=material(M1_COLOURS["iron"], roughness=0.5, metallic=0.8), BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]})
    dx, dz = arm
    doc.add("Arm", post, Transform=transform((0.35 * dx, 3.25, 0.35 * dz), scale=(0.05 + 0.65 * abs(dx), 0.05, 0.05 + 0.65 * abs(dz))),
            Mesh={"Mesh": "builtin:cube"}, Material=material(M1_COLOURS["iron"], roughness=0.5, metallic=0.8))
    lamp(doc, f"{name}Light", (x + 0.6 * dx, 2.95, z + 0.6 * dz), intensity=14.0, light_range=11.0)
    return post


def lit_window(doc, name, position, size):
    """A lit window pane on an outer wall: light behind the glass, a silhouette trap at night."""
    box(doc, name, position, size, (0.9, 0.75, 0.5), emissive=2.5, emissive_color=(1.0, 0.75, 0.45), collider=False)


def npc_figure(doc, name, position, yaw, character=COOK):
    """Someone who only stands there in the blockout (tavern folk wait for the townsfolk package)."""
    figure = doc.add(name, Transform=transform(position, (0, yaw, 0)),
                     CapsuleCollider={"Radius": 0.3, "HalfHeight": 0.6, "Offset": [0, 0.9, 0]})
    character_model(doc, figure, character)
    return figure


def waypoints(doc, prefix, points):
    """Named waypoints <prefix>1..n at the given points; returns their names."""
    names = []
    for index, point in enumerate(points):
        names.append(f"{prefix}{index + 1}")
        doc.add(names[-1], Transform=transform(point))
    return names


def m1_city(doc):
    """The old town west of the city wall: the tavern (the start), the main street, lanes and alleys, the square, the
    churchyard, and the houses as solid blocks."""
    c = M1_COLOURS
    # The tavern: one room, its door on the main street.
    floor_plan(doc, "Tavern", {"Tavern": [(-108, -20, -94, -8)]}, 0.0, 4.0, c["plaster"], openings=[(-101, -8, 1.4, 2.4)])
    door_in_plan(doc, "TavernDoor", -101, -8, "x", label="tavern door")
    slab(doc, "TavernRoof", (-108.15, -20.15, -93.85, -7.85), 4.3, 0.3, c["wood"])
    floor_patch(doc, "TavernFloor", "Wood", (-101, -14), (13.7, 11.7))
    box(doc, "TavernBar", (-105.5, 0.55, -14), (1.0, 1.1, 6.0), c["wood"], surface="Wood")
    box(doc, "TavernHearth", (-101, 0.6, -19.4), (2.4, 1.2, 0.8), c["rock"], emissive=1.2, emissive_color=(1.0, 0.35, 0.1))
    for index, (x, z) in enumerate(((-99, -12), (-97, -16), (-101, -16), (-96.5, -11))):
        box(doc, f"TavernTable{index + 1}", (x, 0.4, z), (1.4, 0.8, 0.9), c["wood"], surface="Wood")
    lamp(doc, "TavernHearthLight", (-101, 1.2, -18.6), intensity=10.0, light_range=9.0, colour=(1.0, 0.5, 0.2), glow=False)
    lamp(doc, "TavernLamp1", (-104, 3.4, -12), intensity=5.0, light_range=7.0)
    lamp(doc, "TavernLamp2", (-97, 3.4, -14), intensity=5.0, light_range=7.0)
    npc_figure(doc, "Innkeeper", (-106.3, 0.05, -13), 90)
    npc_figure(doc, "Patron1", (-98.2, 0.05, -12.8), -60, HOODED_TOWNSMAN)  # just in from the night
    npc_figure(doc, "Patron2", (-97.5, 0.05, -16.9), 150, TOWNSWOMAN)

    # Houses: solid blocks between the streets, lanes and alleys (x0, z0, x1, z1, height).
    blocks = ((-92, -26, -72, -8, 8.0), (-68, -26, -48, -8, 9.0), (-112, 2, -90, 20, 7.0), (-86, 2, -66, 20, 8.5),
              (-62, 2, -44, 20, 7.5), (-48, -26, -44, -8, 9.0), (-108, -26, -94, -20, 7.0), (-112, -33, -28, -32, 9.0),
              (-112, 26, -2, 27, 8.0), (-40, -32, -28, -16, 8.0), (-40, 20, -28, 26, 8.0), (-26, 10, -6, 24, 9.0),
              (-28, 24, -2, 26, 7.0), (-112, -26, -108, 2, 7.0))
    for index, (x0, z0, x1, z1, height) in enumerate(blocks):
        box(doc, f"House{index + 1}", ((x0 + x1) / 2, height / 2, (z0 + z1) / 2), (x1 - x0, height, z1 - z0), c["house"])
    for index, (x, z) in enumerate(((-88, -8), (-80, -8), (-60, -8), (-54, -8))):
        lit_window(doc, f"HouseWindow{index + 1}", (x, 3.2, -7.97), (1.0, 1.3, 0.05))
    for index, x in enumerate((-100, -76, -52)):
        lit_window(doc, f"HouseWindowSouth{index + 1}", (x, 3.4, 1.97), (1.0, 1.3, 0.05))
    # The west end of the main street and the lanes' far ends.
    box(doc, "CityWallWest", (-112.5, 5, -3), (1, 10, 60), c["rock"])
    box(doc, "LaneWestEnd", (-93, 4, 23), (1, 8, 6), c["house"])

    # The churchyard north of the church: a low wall, graves and tombs; its gate opens from the square.
    box(doc, "ChurchyardWallWest", (-28, 0.75, -23), (0.4, 1.5, 14), c["church"])
    box(doc, "ChurchyardWallWestB", (-28, 0.75, -9.5), (0.4, 1.5, 7), c["church"])
    box(doc, "ChurchyardWallNorth", (-15, 0.75, -30), (26, 1.5, 0.4), c["church"])
    random.seed(11)
    for index in range(18):
        x, z = -25 + (index % 6) * 3.6 + random.uniform(-0.4, 0.4), -27 + (index // 6) * 5.5 + random.uniform(-0.5, 0.5)
        box(doc, f"Grave{index + 1}", (x, 0.45, z), (0.7, 0.9, 0.2), c["church"])
    for index, (x, z) in enumerate(((-20, -14), (-11, -21), (-6, -12))):
        box(doc, f"Tomb{index + 1}", (x, 0.6, z), (1.2, 1.4, 2.4), c["church"])

    # Cover along the streets: crates, barrels and a cart against the house fronts.
    for index, (x, z, w, d, h) in enumerate(((-89, -7.0, 1.2, 1.0, 1.1), (-77, 1.0, 1.0, 1.0, 1.0), (-64, -7.0, 2.6, 1.4, 1.2),
                                              (-52, 1.0, 1.0, 1.0, 1.1), (-85, -26.8, 1.2, 1.0, 1.1), (-74, -31.2, 1.0, 1.0, 1.0),
                                              (-56, -26.8, 1.0, 1.0, 1.1), (-50, -31.2, 1.6, 1.0, 1.2), (-81, 20.8, 1.0, 1.0, 1.0),
                                              (-60, 25.2, 1.2, 1.0, 1.1), (-38, -11, 1.0, 1.0, 1.0), (-34, 12, 2.6, 1.4, 1.2))):
        box(doc, f"Crate{index + 1}", (x, h / 2, z), (w, h, d), c["wood"], surface="Wood")

    # Street lanterns: the main street, the lanes, the square and the church door.
    # Each lantern's arm reaches out over the street, away from the wall it stands by.
    for index, (x, z, arm) in enumerate(((-90.5, -7.2, (0, 1)), (-86, 1.2, (0, -1)), (-72, -7.2, (0, 1)), (-58, 1.2, (0, -1)),
                                          (-46, -7.2, (0, 1)), (-80, -31.2, (0, 1)), (-60, -31.2, (0, 1)), (-78, 25.2, (0, -1)),
                                          (-56, 25.2, (0, -1)), (-42, -6, (1, 0)), (-42, 14, (1, 0)), (-30.5, -14, (-1, 0)),
                                          (-30.5, 14, (-1, 0)), (-29.5, 2.8, (-1, 0)), (-29.5, -2.8, (-1, 0)))):
        street_lantern(doc, f"StreetLantern{index + 1}", x, z, arm)


def m1_church(doc):
    """The church: a nave with a door from the square and a side door to the churchyard; the crypt stairs along its
    north wall lead down to the catacombs."""
    c = M1_COLOURS
    floor_plan(doc, "Church", {"Nave": [(-28, -6, -4, 6)]}, 0.0, 11.0, c["church"],
               openings=[(-28, 0, 2.4, 4.0), (-8, -6, 1.4, 2.6)])
    double_door_in_plan(doc, "ChurchDoor", -28, 0, "z", "church door")
    door_in_plan(doc, "ChurchSideDoor", -8, -6, "x", label="side door")
    slab(doc, "ChurchRoof", (-28.15, -6.15, -3.85, 6.15), 11.4, 0.4, c["rock"])
    # The crypt stairs: down eastwards from x = -18 to the crypt at x = -12, behind a railing.
    stairs(doc, "CryptStairs", (-18, -5.85, -12, -3.65), -4.0, 0.0, "-x", c["rock"])
    box(doc, "CryptRailing", (-15, 0.5, -3.55), (6.0, 1.0, 0.2), c["church"])
    box(doc, "CryptRailingEnd", (-12.1, 0.5, -4.7), (0.2, 1.0, 2.1), c["church"])
    # Pews, the altar and candles.
    for row in range(6):
        for side in (-1, 1):
            if side < 0 and row > 2:
                continue  # the crypt stairs
            box(doc, f"Pew{row + 1}{'N' if side < 0 else 'S'}", (-24 + row * 2.2, 0.45, side * 3.0), (0.6, 0.9, 3.6), c["wood"],
                surface="Wood")
    box(doc, "Altar", (-6.0, 0.55, 0), (1.2, 1.1, 3.0), c["church"])
    lamp(doc, "AltarCandle1", (-6.0, 1.4, -1.2), intensity=3.0, light_range=7.0)
    lamp(doc, "AltarCandle2", (-6.0, 1.4, 1.2), intensity=3.0, light_range=7.0)
    for index, (x, z) in enumerate(((-24, -5.3), (-24, 5.3), (-14, 5.3), (-10, -5.3))):
        lamp(doc, f"ChurchCandle{index + 1}", (x, 2.2, z), intensity=3.5, light_range=7.0)
    for index, x in enumerate((-22, -16, -10)):
        lit_window(doc, f"ChurchWindow{index + 1}", (x, 6.5, 6.2), (1.2, 3.0, 0.05))


# The catacombs' plan (x0, z0, x1, z1), the blockout's and the slice's; Tools/PropGen/families/catacomb.py builds the
# slice's masonry on the same lines.
CATACOMB_PASSAGES = [(-18, -6, -12, -3.5),                      # the stairs' shaft
                     (-12, -8, -4, 0),                          # the crypt under the church's east end
                     (-4, -5, 10, -3),                          # east, towards the wall
                     (-9, -24, -7, -8),                         # north under the churchyard
                     (-12, -32, -2, -24),                       # the ossuary
                     (-2, -29, 8, -27), (6, -27, 8, -5)]        # round to the east passage
CATACOMB_NICHES = [(-10, z, -9, z + 1) for z in (-21, -17, -13)] + [(8, z, 9, z + 1) for z in (-24, -18, -12)]
CATACOMB_TUNNEL = (10, -5, 22, -3)


def m1_catacombs(doc):
    """Under the church and the churchyard: the crypt, a loop of passages with niches past the ossuary, and the
    collapsed tunnel that runs on under the city wall and climbs into the vineyard."""
    c = M1_COLOURS
    passages, niches = CATACOMB_PASSAGES, CATACOMB_NICHES
    # No rooms down here: a lamp in a passage lights the niches beside it (they are rectangles of their own).
    floor_plan(doc, "Catacombs", {"Catacombs": passages + niches + [(10, -5, 22, -3)]}, -4.0, 3.0, c["rock"], bound_lamps=False)
    for index, (x0, z0, x1, z1) in enumerate(passages + niches + [(10, -5, 22, -3)]):
        box(doc, f"CatacombFloor{index + 1}", ((x0 + x1) / 2, -4.1, (z0 + z1) / 2), (x1 - x0, 0.2, z1 - z0), c["rock"], surface="Stone")
    # Bones in the niches and the ossuary.
    for index, (x0, z0, x1, z1) in enumerate(niches):
        box(doc, f"Bones{index + 1}", ((x0 + x1) / 2, -3.7, (z0 + z1) / 2), (0.6, 0.4, 0.8), c["bone"], collider=False)
    for index, x in enumerate((-11, -9, -5, -3)):
        box(doc, f"OssuaryShelf{index + 1}", (x, -3.0, -31.4), (1.6, 2.0, 0.6), c["bone"])
    box(doc, "Sarcophagus", (-8, -3.5, -2), (1.2, 1.0, 2.4), c["church"])
    lamp(doc, "CryptCandle", (-5, -2.4, -7.5), intensity=3.0, light_range=7.0)
    lamp(doc, "OssuaryCandle", (-7, -2.4, -24.5), intensity=3.0, light_range=7.0)
    lamp(doc, "JunctionCandle", (7.5, -2.4, -5.6), intensity=2.5, light_range=6.0)
    # The collapsed tunnel: rubble narrows it, a fallen beam; then steps up through the vineyard's soil.
    for index, (x, z, w, d) in enumerate(((11.8, -4.75, 1.4, 0.2), (13.8, -3.25, 1.0, 0.2), (15.2, -4.75, 0.8, 0.2))):
        box(doc, f"Rubble{index + 1}", (x, -3.6, z), (w, 0.8, d), c["rock"])
    box(doc, "FallenBeam", (14.4, -1.6, -4.0), (0.25, 0.25, 1.8), c["wood"], collider=False)
    stairs(doc, "TunnelStairs", (16, -4.85, 22, -3.15), -4.0, 0.0, "+x", c["rock"])


def m1_well_house(doc, textured=False):
    """The tunnel's mouth: low broken walls around the stairwell, open to the east (`textured`: the slice's old stone)."""
    for name, position, size in (("North", (19, 0.6, -5.15), (6.4, 1.2, 0.3)), ("South", (19, 0.6, -2.85), (6.4, 1.2, 0.3)),
                                 ("West", (15.85, 0.6, -4.0), (0.3, 1.4, 2.6))):
        mat = tiled_material("Textures/MossyStone/mossy_stone_1002", 0.9, (max(size[0], size[2]) / 1.4, size[1] / 1.4)) if textured else None
        box(doc, f"WellHouse{name}", position, size, M1_COLOURS["rock"], mat=mat)


def m1_vineyard(doc):
    """The mayor's vineyard east of the city wall: rows of vines (cover for a crouching thief), a press house, the
    tunnel's mouth in a ruined well house, and the grounds' walls."""
    c = M1_COLOURS
    slab(doc, "VineyardSoil", (3, -21, 45, 21), 0.02, 0.02, SURFACE_COLORS["Grass"], holes=((15.7, -5.3, 22, -2.7),),
         surface="Grass")  # open over the tunnel's stairs
    m1_well_house(doc)
    # Rows of vines along X, 2 m apart, broken by crossing paths; the middle path (z = 0) leads to the manor.
    for row in range(19):
        z = -18 + row * 2
        if abs(z) < 1.5:
            continue
        for segment, (x0, x1) in enumerate(((6, 17), (20, 31), (34, 42))):
            if x0 < 23 and x1 > 15 and -6 < z < -2:
                continue  # the well house stands here
            box(doc, f"Vines{row + 1}_{segment + 1}", ((x0 + x1) / 2, 0.7, z), (x1 - x0, 1.4, 0.35), c["vine"], roughness=1.0)
    # The press house in the north-east corner of the vineyard.
    box(doc, "PressHouse", (44, 2.0, -24), (5, 4.0, 5), c["wood"])
    lamp(doc, "PressHouseLantern", (41.3, 2.6, -22.5), intensity=8.0, light_range=9.0)
    # The grounds: the city wall on the west, low walls round the rest, the gate on the south.
    box(doc, "CityWall", (0, 5, -1.5), (2, 10, 66), c["rock"])
    box(doc, "GroundsWallNorth", (45.5, 2, -30.2), (89, 4, 0.4), c["rock"])
    box(doc, "GroundsWallEast", (90.2, 2, 0), (0.4, 4, 60.8), c["rock"])
    box(doc, "GroundsWallSouthA", (37.5, 2, 30.2), (73, 4, 0.4), c["rock"])
    box(doc, "GroundsWallSouthB", (84, 2, 30.2), (12, 4, 0.4), c["rock"])
    box(doc, "Gate", (76, 1.75, 30.2), (4, 3.5, 0.3), c["iron"])  # closed: the cart's way out comes later
    lamp(doc, "GateLamp1", (73.4, 3.0, 29.6), intensity=9.0, light_range=10.0)
    lamp(doc, "GateLamp2", (78.6, 3.0, 29.6), intensity=9.0, light_range=10.0)


# Manuel's note on the kitchen wall by the back door (docs/research/MissionOne.md, "The way out"): how the player learns
# of the leftovers cart. "|" starts a paragraph (Scripts/World/Paper.lua).
MANUELS_NOTE = ("To whoever leaves the kitchen last: the cart with the feast's leftovers already stinks up the whole "
                "house. Ring the bell by the back door and the guards will take it out past the gate.")


# The mayor's ledger (Scripts/World/Readable.lua: "||" turns the page, "|" starts a paragraph), two pages to an opening: what
# he is paid to keep quiet about. The last entry is the thief's own client (docs/research/VerticalSlice.md, "The story").
MAYORS_LEDGER = (
    "What I am paid to forget, and by whom. | Kept in my own hand. No clerk has seen this book."
    "|| The miller Odo, 12 crowns a year. His scales are light. I have not noticed. | The sexton, 3 crowns a month. I do not ask "
    "who goes down to his crypt at night, nor how far the old tunnel runs."
    "|| The captain of the watch, 20 crowns. His brother came home from the gallows, and nobody counted. | Widow Tamsin, 8 crowns, "
    "for a garden wall that moved a yard in the dark."
    "|| The dyers' guild, 40 crowns. The river was always that colour. | The bishop's clerk, a cask of the good red each autumn. "
    "We understand each other."
    "|| Councillor Hern, 600 crowns. There is sand in the new bridge where the stone should be. He signs with his bird, so I have "
    "kept the wax."
    "|| He has paid twice now, and asks for this page back. He shall not have it while I live. | If this book is ever stolen, look "
    "for the man who seals his letters with a heron.")
# On the desk beside it: the client's own words, under the seal the thief knows from his own letter (the briefing).
CLIENTS_LETTER = ("Master Mayor, | The bridge stands, and what it cost the town is between you, me and one page of your book. I have "
                  "paid for that page twice. Tear it out and burn it. | If I must send a man to fetch it, he will not stop to look "
                  "for one page. He will bring me the whole book.")


def slice_story(doc):
    """The story's end on the library's desk (package 6a): the ledger lies open at its last entry, to be read and taken, the
    client's letter beside it."""
    ledger = tagged(doc, "Ledger")
    components = ledger["Components"]
    components["Transform"] = transform((58.3, 4.8, -4.52))
    components["Mesh"] = {"Mesh": f"{PROPS}/loot/loot_ledger_open.glb", "CastShadows": False}
    components["BoxCollider"] = {"HalfExtents": [0.285, 0.04, 0.21], "Offset": [0, 0.04, 0]}
    components["Script"] = {"Script": "Scripts/World/Readable.lua", "Properties": {
        "title": "the mayor's ledger", "text": MAYORS_LEDGER, "paper": "Textures/Pictures/ledger_spread.png", "spread": True, "scale": 2.5,
        "item": "Ledger", "known": "LedgerRead"}}
    add_readable(doc, "ClientsLetter", (57.78, 4.806, -4.24), 168, "letter", CLIENTS_LETTER, paper="Textures/Pictures/client_letter.png",
                 size=(0.21, 0.275), flat=True)
    # A hand's height to aim at, not the paper's.
    tagged(doc, "ClientsLetter")["Components"]["BoxCollider"] = {"HalfExtents": [0.5, 0.5, 5.0]}


def add_readable(doc, name, position, yaw, title, text, signature="", paper="Textures/Pictures/note_paper.png",
                 size=(0.25, 0.33), flat=False):
    """A sheet of paper on a wall (`position` its middle, `yaw` turns its face, -Z, to the room) that the thief reads
    with F (Scripts/World/Readable.lua): the paper picture on a thin card, a collider for the use ray. `flat`: lying on
    a top instead, face up."""
    mat = material((1, 1, 1), roughness=0.95)
    mat["AlbedoTexture"] = paper
    return doc.add(name, Transform=transform(position, (90 if flat else 0, yaw, 0), (size[0], size[1], 0.004)),
                   Mesh={"Mesh": "builtin:cube", "CastShadows": False}, Material=mat,
                   BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]},
                   Script={"Script": "Scripts/World/Readable.lua",
                           "Properties": {"title": f"the {title}", "text": text, "signature": signature, "paper": paper}})


def m1_manor(doc, cart=True):
    """The mayor's manor: two floors of 4 m with the rooms the owner asked for, two staircases (the grand one in the
    hall, the servants' one from the kitchen), the kitchen yard with Manuel's note and, unless `cart` is False (the slice
    has the working one: slice_cart), the leftovers cart and its bell in grey boxes."""
    c = M1_COLOURS
    floor_plan(doc, "ManorGround", manor.GROUND, 0.0, 4.0, c["plaster"], openings=manor.GROUND_OPENINGS)
    door_in_plan(doc, "GardenDoor", 50, -5, "z", label="garden door", locked=True, pins=6)
    door_in_plan(doc, "KitchenDoor", 54, 10, "x", label="kitchen door")
    double_door_in_plan(doc, "MainDoor", 66, 10, "x", "front door")
    door_in_plan(doc, "PantryDoor", 54, 0, "x", label="dining room door")
    door_in_plan(doc, "BackStairsDoor", 58, 9.1, "z", label="back stairs door")
    double_door_in_plan(doc, "DrawingDoor", 62, -5, "z", "drawing room door")
    double_door_in_plan(doc, "HallDrawingDoor", 66, 0, "x", "drawing room door")
    door_in_plan(doc, "BathDoor", 74, 2.5, "z", label="bathroom door")
    door_in_plan(doc, "CloakDoor", 74, 9.2, "z", label="cloakroom door")

    floor_plan(doc, "ManorUpper", manor.UPPER, 4.0, 4.0, c["plaster"], openings=manor.UPPER_OPENINGS)
    door_in_plan(doc, "LibraryDoor", 57, 0, "x", y=4.0, label="library door")
    door_in_plan(doc, "BedroomDoor", 72, 0, "x", y=4.0, label="bedroom door", locked=True, pins=7)
    door_in_plan(doc, "StudyDoor", 64, -2, "z", y=4.0, label="door to the bedroom")
    door_in_plan(doc, "MaidDoor", 54, 3, "x", y=4.0, label="maid's room door")
    door_in_plan(doc, "GuestDoor", 66, 3, "x", y=4.0, label="guest room door")
    door_in_plan(doc, "UpperBathDoor", 77, 3, "x", y=4.0, label="bathroom door")

    # Floors: the ground floor over the soil, the first floor (the ground floor's ceiling) with the stairwells, the roof.
    back, grand = manor.BACK_STAIRS, manor.GRAND_STAIRS
    slab(doc, "ManorFirstFloor", (49.85, -10.15, 80.15, 10.15), 4.0, 0.3, c["wood"], holes=(back, grand), surface="Wood")
    slab(doc, "ManorRoof", (49.85, -10.15, 80.15, 10.15), 8.4, 0.4, c["rock"])
    for name, (x0, z0, x1, z1), surface in (("Dining", (50, -10, 62, 0), "Wood"), ("Drawing", (62, -10, 80, 0), "Carpet")):
        floor_patch(doc, f"{name}Floor", surface, ((x0 + x1) / 2, (z0 + z1) / 2), (x1 - x0 - 0.3, z1 - z0 - 0.3))
    # The staircases: both rise north to the first-floor corridor; railings close the stairwells' far ends.
    stairs(doc, "BackStairs", back, 0.0, 4.0, "-z", c["wood"])
    stairs(doc, "GrandStairs", grand, 0.0, 4.0, "-z", c["wood"])
    box(doc, "BackStairsRailing", (60, 4.5, 8.5), (3.7, 1.0, 0.2), c["wood"])
    box(doc, "GrandStairsRailing", (72, 4.5, 8.5), (3.7, 1.0, 0.2), c["wood"])

    # Furniture (cover) and the rooms' lights.
    box(doc, "FeastTable", (56, 0.4, -5), (7.0, 0.8, 1.2), c["wood"], surface="Wood")
    box(doc, "Sideboard", (56, 0.5, -9.4), (4.0, 1.0, 0.6), c["wood"], surface="Wood")
    box(doc, "Fireplace", (71, 0.9, -9.55), (2.6, 1.8, 0.6), c["rock"], emissive=1.5, emissive_color=(1.0, 0.35, 0.1))
    box(doc, "Settee", (71, 0.4, -6.5), (3.0, 0.8, 0.9), c["cloth"], surface="Carpet")
    box(doc, "DrawingCabinet", (78.9, 0.9, -4), (0.6, 1.8, 2.0), c["wood"], surface="Wood")
    box(doc, "KitchenHearth", (50.6, 0.8, 5), (0.9, 1.6, 2.6), c["rock"], emissive=1.0, emissive_color=(1.0, 0.3, 0.08))
    box(doc, "KitchenTable", (54.5, 0.45, 4.5), (3.0, 0.9, 1.2), c["wood"], surface="Wood")
    box(doc, "Bathtub", (77, 0.35, 2.4), (1.8, 0.7, 0.9), c["church"])
    box(doc, "HallChest", (64, 0.4, 7), (1.2, 0.8, 0.6), c["wood"], surface="Wood")
    for index, x in enumerate((51.5, 54, 56.5, 59, 61.5)):
        box(doc, f"Bookcase{index + 1}", (x, 5.3, -9.5), (2.0, 2.6, 0.5), c["wood"])
    for index, z in enumerate((-7, -4)):
        box(doc, f"BookcaseWest{index + 1}", (50.5, 5.3, z), (0.5, 2.6, 2.0), c["wood"])
    box(doc, "LibraryDesk", (58, 4.4, -4.5), (2.0, 0.8, 1.0), c["wood"], surface="Wood")
    box(doc, "Bed", (75, 4.35, -7.5), (2.2, 0.7, 2.8), c["cloth"], surface="Carpet")
    box(doc, "Nightstand", (73.4, 4.3, -8.6), (0.6, 0.6, 0.6), c["wood"])
    box(doc, "Wardrobe", (79.4, 5.1, -3.5), (0.8, 2.2, 2.0), c["wood"])
    box(doc, "MaidBed", (51.2, 4.3, 8.5), (1.0, 0.6, 2.0), c["wood"])
    box(doc, "GuestBed", (66, 4.3, 8.6), (2.0, 0.6, 2.0), c["cloth"])
    box(doc, "UpperBathtub", (78.6, 4.35, 8.5), (0.9, 0.7, 1.8), c["church"])
    lamp(doc, "FireplaceLight", (71, 1.0, -8.8), intensity=10.0, light_range=9.0, colour=(1.0, 0.5, 0.2), glow=False)
    lamp(doc, "KitchenHearthLight", (51.4, 1.0, 5), intensity=6.0, light_range=7.0, colour=(1.0, 0.45, 0.18), glow=False)
    lamp(doc, "DiningCandles", (56, 1.4, -5), intensity=4.0, light_range=7.0)
    lamp(doc, "HallLamp", (67, 3.3, 5), intensity=8.0, light_range=9.0)
    lamp(doc, "BackStairsLamp", (60, 3.3, 1.5), intensity=4.0, light_range=6.0)
    lamp(doc, "BathLamp", (77, 3.3, 2.5), intensity=3.0, light_range=5.0)
    lamp(doc, "CorridorLamp1", (55, 7.3, 1.5), intensity=5.0, light_range=8.0)
    lamp(doc, "CorridorLamp2", (76, 7.3, 1.5), intensity=5.0, light_range=8.0)
    lamp(doc, "LibraryLamp", (58, 5.6, -4.0), intensity=5.0, light_range=8.0)
    lamp(doc, "BedsideCandle", (73.4, 4.9, -8.6), intensity=2.5, light_range=6.0)
    lamp(doc, "MaidCandle", (52.5, 5.2, 9.3), intensity=2.5, light_range=6.0)
    for index, (x, z) in enumerate(((53, -10.2), (59, -10.2), (68, -10.2), (75, -10.2))):
        lit_window(doc, f"ManorWindowNorth{index + 1}", (x, 2.2 if index % 2 else 6.2, z), (1.2, 1.6, 0.05))
    for index, z in enumerate((-7.5, -2.5)):
        lit_window(doc, f"ManorWindowWest{index + 1}", (49.8, 6.2, z), (0.05, 1.6, 1.2))

    # The kitchen yard: the leftovers cart, the bell to call the guards for it and Manuel's note (inert here).
    if cart:
        box(doc, "LeftoversCart", (58, 0.7, 16), (1.4, 1.0, 2.6), c["wood"])
        box(doc, "CartScraps", (58, 1.3, 16), (1.2, 0.3, 2.2), (0.35, 0.12, 0.1), collider=False)
        add_cart_bell(doc, (52.4, 0, 10.8))
    add_readable(doc, "ManuelsNote", (55.2, 1.6, 9.83), 0, "note", MANUELS_NOTE, "Manuel")
    lamp(doc, "KitchenDoorLamp", (55.6, 2.6, 10.4), intensity=6.0, light_range=8.0)
    lamp(doc, "FrontDoorLamp1", (64.3, 2.8, 10.4), intensity=7.0, light_range=8.0)
    lamp(doc, "FrontDoorLamp2", (67.7, 2.8, 10.4), intensity=7.0, light_range=8.0)
    doc.add("Fountain", Transform=transform((78, 0.4, 20), scale=(3.0, 0.8, 3.0)), Mesh={"Mesh": "builtin:cylinder"},
            Material=material(c["church"]), BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]})
    for index, (x, z, w, d) in enumerate(((70, 14, 4, 1), (86, 14, 4, 1), (70, 26, 4, 1), (86, 26, 4, 1))):
        box(doc, f"Hedge{index + 1}", (x, 0.6, z), (w, 1.2, d), (0.1, 0.22, 0.08), roughness=1.0)


def add_cart_bell(doc, position):
    """The small bell on a post by the kitchen's back door that calls a guard for the leftovers cart."""
    bell = doc.add("CartBell", Transform=transform(position), BoxCollider={"HalfExtents": [0.1, 1.0, 0.1], "Offset": [0, 1.0, 0]})
    doc.add("Post", bell, Transform=transform((0, 1.0, 0), scale=(0.1, 2.0, 0.1)), Mesh={"Mesh": "builtin:cube"},
            Material=material(M1_COLOURS["wood"]))
    doc.add("BellBody", bell, Transform=transform((0, 2.0, 0.15), scale=(0.22, 0.25, 0.22)), Mesh={"Mesh": "builtin:cylinder"},
            Material=material((0.6, 0.45, 0.15), roughness=0.3, metallic=0.9))
    return bell


def m1_crypt_watch(doc, start, beat, scene):
    """The catacombs' watchman, with a lantern, on his loop."""
    return add_guard(doc, "CryptWatch", start, 90, waypoints(doc, "WP_Crypt", beat), lantern=True, **scene)


def m1_manor_people(doc, scene):
    """The manor's guards by name, its two servants and their alarm bell in the hall."""
    guards = {}
    guards["TerraceWatch"] = add_guard(doc, "TerraceWatch", (47.5, 0.05, -14), 180,
                                       waypoints(doc, "WP_Terrace", ((47.5, 0, -14), (47.5, 0, 14))), character=KNIGHT, **scene)
    guards["HallGuard"] = add_guard(doc, "HallGuard", (66, 0.05, 6), 0,
                                    waypoints(doc, "WP_Hall", ((66, 0, 6), (71, 0, -5), (66, 0, 6), (68, 4, 1.5))), **scene)
    guards["UpperGuard"] = add_guard(doc, "UpperGuard", (60, 4.05, 1.5), 90,
                                     waypoints(doc, "WP_Upper", ((52, 4, 1.5), (78, 4, 1.5))), **scene)
    guards["YardGuard"] = add_guard(doc, "YardGuard", (56, 0.05, 14), 90,
                                    waypoints(doc, "WP_Yard", ((56, 0, 13.5), (70, 0, 24), (86, 0, 12), (70, 0, 24))), **scene)
    add_bell(doc, (63, 0, 9.3))
    # The scullion carries the feast's scraps out to the cart and comes back for more.
    # The manor's bell calls the manor's guards (within 60 m: the grounds), not the city watch beyond the wall.
    add_servant(doc, "Scullion", (55, 0.05, 2), 90, waypoints(doc, "WP_Scullion", ((55, 0, 2), (57.5, 0, 14.6))), bell_reach=60.0)
    add_servant(doc, "Maid", (52, 4.05, 6), 90, waypoints(doc, "WP_Maid", ((52, 4, 6), (77, 4, 6), (66, 4, 1.5))), bell_reach=60.0,
                character=MAID)
    return guards


def m1_crypt_loot(doc, ring=(-9.5, -3.48, -16.5)):
    add_loot(doc, "GraveRing", ring, (0.08, 0.03, 0.08), "gold ring", 125)
    add_loot(doc, "Reliquary", (-9, -1.85, -31.4), (0.35, 0.3, 0.25), "silver reliquary", 150, mesh="builtin:cube", color=SILVER)


def m1_manor_loot(doc):
    """The manor's silver and the two items the objectives name."""
    for index, x in enumerate((54.0, 56.0, 58.0)):
        add_loot(doc, f"SilverPlate{index + 1}", (x, 0.815, -5.15), (0.4, 0.03, 0.4), "silver plate", 75, color=SILVER)
    add_loot(doc, "FeastGoblet", (55.0, 0.92, -4.8), (0.12, 0.24, 0.12), "gold goblet", 150)
    add_loot(doc, "Snuffbox", (70.0, 1.86, -9.55), (0.15, 0.06, 0.1), "gold snuffbox", 125, mesh="builtin:cube")
    add_loot(doc, "Candelabrum", (78.9, 2.0, -4.0), (0.1, 0.4, 0.1), "silver candelabrum", 100, color=SILVER)
    add_loot(doc, "JewelBox", (79.4, 6.3, -3.5), (0.4, 0.2, 0.3), "jewel box", 250, mesh="builtin:cube")
    add_loot(doc, "SignetRing", (73.4, 4.63, -8.5), (0.06, 0.03, 0.06), "the mayor's signet ring", 100, item="SignetRing")
    add_loot(doc, "Ledger", (58.3, 4.84, -4.6), (0.3, 0.08, 0.4), "the mayor's ledger", 0, mesh="builtin:cube", color=LEATHER,
             item="Ledger")
    add_loot(doc, "Inkwell", (57.4, 4.86, -4.3), (0.08, 0.1, 0.08), "gold inkwell", 75)


def m1_people(doc):
    """Eleven guards, two servants (their alarm bell in the hall) and the loot (about 1,800 in all)."""
    scene = {"catch_scene": M1_SCENE}
    guards = {}
    # The city's watch walks loops round the blocks (a dead-end beat leaves no way past a watchman but to follow him
    # until he turns back into you): one round the block west of the alley, the other, with a lantern, round the
    # block east of it, out to the square.
    guards["LaneWatch"] = add_guard(doc, "LaneWatch", (-93, 0.05, -20), 180,
                                    waypoints(doc, "WP_Lane", ((-93, 0, -29), (-70, 0, -29), (-70, 0, -3), (-93, 0, -3))), **scene)
    guards["StreetWatch"] = add_guard(doc, "StreetWatch", (-60, 0.05, -3), 90,
                                      waypoints(doc, "WP_Street", ((-66, 0, -3), (-42, 0, -3), (-42, 0, -21), (-46, 0, -29),
                                                                   (-66, 0, -29), (-70, 0, -12))), lantern=True, **scene)
    guards["SouthWatch"] = add_guard(doc, "SouthWatch", (-86, 0.05, 23), 90,
                                     waypoints(doc, "WP_South", ((-86, 0, 23), (-48, 0, 23), (-42, 0, 18))), character=KNIGHT, **scene)
    # The square's watchman keeps to the church's main door and the square's south half; the churchyard's gate in
    # the north corner is the quieter way in.
    guards["SquareWatch"] = add_guard(doc, "SquareWatch", (-38, 0.05, 10), 0,
                                      waypoints(doc, "WP_Square", ((-38, 0, 10), (-31, 0, 2.5), (-31, 0, -2.5), (-36, 0, 4))), **scene)
    guards["Sexton"] = add_guard(doc, "Sexton", (-24, 0.05, 3.5), 90,
                                 waypoints(doc, "WP_Church", ((-25, 0, 3.6), (-8.5, 0, 3.6), (-7.5, 0, 1.8))), **scene)
    guards["CryptWatch"] = m1_crypt_watch(doc, (-8, -3.95, -4), ((-8, -4, -4), (7, -4, -4), (7, -4, -28), (-7, -4, -28), (-8, -4, -10)), scene)
    guards["VineWatch"] = add_guard(doc, "VineWatch", (8, 0.05, -19), 90,
                                    waypoints(doc, "WP_Vine", ((8, 0, -19.5), (43, 0, -19.5), (45, 0, 19.5), (8, 0, 19.5))),
                                    lantern=True, **scene)
    guards.update(m1_manor_people(doc, scene))
    add_loot(doc, "AltarCandlestick1", (-6.0, 1.3, -0.6), (0.08, 0.4, 0.08), "altar candlestick", 100, color=SILVER)
    add_loot(doc, "AltarCandlestick2", (-6.0, 1.3, 0.6), (0.08, 0.4, 0.08), "altar candlestick", 100, color=SILVER)
    box(doc, "OfferingStand", (-26.5, 0.325, 5.0), (0.5, 0.65, 0.4), M1_COLOURS["wood"])
    add_loot(doc, "OfferingBox", (-26.5, 0.8, 5.0), (0.4, 0.3, 0.3), "offering box", 75, mesh="builtin:cube", color=LEATHER)
    m1_crypt_loot(doc)
    m1_manor_loot(doc)
    add_purse(doc, guards["StreetWatch"], 50)
    add_purse(doc, guards["HallGuard"], 75)
    add_purse(doc, guards["UpperGuard"], 75)


def mission1_document():
    """The first mission's blockout as a document (Scripts/Missions/Mission1.lua, playtester routes in
    Playtest/Mission1); the stress test adds to it."""
    doc = Document("PenumbraScene")
    add_environment(doc)
    doc.add("Camera", Transform=transform((-101, 3, -10)), Camera={"VerticalFOV": 65.0, "NearClip": 0.05, "FarClip": 300.0})
    # The ground: one slab over the whole map, open over the crypt stairs and the tunnel's mouth; the catacombs lie
    # under it (their ceiling is its underside).
    slab(doc, "Ground", (-113, -34, 91, 31), 0.0, 1.0, M1_COLOURS["street"],
         holes=((-18, -5.85, -12, -3.65), (16, -4.85, 22, -3.15)))
    m1_city(doc)
    m1_church(doc)
    m1_catacombs(doc)
    m1_vineyard(doc)
    m1_manor(doc)
    m1_people(doc)
    # The level's fog stays out of the buildings and the catacombs (Clear fog volumes, docs/Fog.md).
    for name, center, half in (("TavernFogClear", (-101, 2, -14), (7.5, 3, 6.5)), ("ChurchFogClear", (-16, 5.5, 0), (12.5, 6.5, 6.5)),
                               ("CatacombsFogClear", (2, -2.5, -17), (21, 2.5, 16)), ("ManorFogClear", (65, 4, 0), (15.5, 5, 10.5))):
        doc.add(name, Transform=transform(center), FogVolume={"Mode": "Clear", "HalfExtents": list(half), "EdgeFade": 1.0})
    doc.add("Navigation", Transform=transform(), NavMesh={})

    # The thief starts in the tavern; the way out is back the way he came, into the tunnel (Goal.lua; it says nothing
    # when he first comes through, before the objectives are done).
    add_player(doc, (-104, 0.05, -11), yaw=180)
    doc.add("Goal", Transform=transform((12, -2.5, -4.0)), BoxCollider={"HalfExtents": [1.0, 1.5, 1.0]},
            RigidBody={"Type": "Static", "IsTrigger": True}, Script={"Script": "Scripts/Goal.lua", "Properties": {"remind": False}})
    doc.add("Mission", Transform=transform(), Script={"Script": "Scripts/MissionControl.lua",
                                                      "Properties": {"mission": "Scripts/Missions/Mission1"}})
    doc.add("Ambience", Transform=transform((0, 3, 0)),
            AudioSource={"Clip": "Audio/Wind.wav", "Loop": True, "PlayOnStart": True, "Spatial": False, "Volume": 0.2})
    return doc


def build_mission1():
    mission1_document().save(M1_SCENE)


# --------------------------------------------------------------------------------------------
# The vertical slice (docs/research/VerticalSlice.md): the first mission, shorter, its places finished one by one. Three
# scenes joined by doors (Scripts/World/Passage.lua), the mission going with the thief: the tavern, the street, and the
# mayor's manor with the catacombs that lead to it. The manor is the blockout's until its own packages; the city, the
# church and the vineyard are left out: the tunnel comes up in the manor's garden.
# --------------------------------------------------------------------------------------------

SLICE_MISSION = "Scripts/Missions/Leftovers"
SLICE_MANOR = "Scenes/MayorsManor.pscene"
SLICE_CATACOMBS_X = 16.0  # how far east of the blockout's the catacombs lie, so the tunnel ends 12 m from the manor


def add_slice_mission(doc):
    """The slice's mission in a place it shares with free play: it runs only when it is the one chosen in the menu."""
    doc.add("Mission", Transform=transform(), Script={"Script": "Scripts/MissionControl.lua",
                                                      "Properties": {"mission": SLICE_MISSION, "when_chosen": True}})


def shifted_east(doc, distance, build):
    """Runs `build` and moves what it added to the document `distance` metres east."""
    first = len(doc.entities)
    result = build()
    for entity in doc.entities[first:]:
        if "Parent" not in entity and "Transform" in entity["Components"]:
            entity["Components"]["Transform"]["Translation"][0] += distance
    return result


# The mean linear albedo of the catacombs' masonry (config.json's sheets as they are drawn): what the guards see behind
# the thief, on the plain boxes that carry the collision.
CATACOMB_ALBEDO = {"stone": (0.105, 0.104, 0.083), "dark": (0.048, 0.058, 0.057), "mossy": (0.078, 0.082, 0.061),
                   "ossuary": (0.119, 0.09, 0.051), "rock": (0.061, 0.062, 0.048), "flags": (0.099, 0.101, 0.088)}
CATACOMB_Y = -4.0
DENSE_MASONRY = ("crypt", "north")  # places drawn by PropGen's masonry family


def catacomb_stone(x, z):
    """Which masonry stands at a point of the plan."""
    if x > 10.2:
        return "rock"
    if z < -23.9 and x < -1.9:
        return "ossuary"
    if (z < -26 and x > -2.1) or x > 5.9:
        return "mossy"
    return "stone" if x < -3.9 and z > -8.1 else "dark"


def drawn_elsewhere(entity, albedo):
    """A box that only collides: a model draws it. Its colour stays for the guards' eyes and the bounced light."""
    del entity["Components"]["Mesh"]
    entity["Components"]["Material"] = material(albedo, roughness=0.9)


def stone_prop(doc, family, variant, position, yaw=0.0, name=None, **options):
    """add_prop for what is stone or bone: it sounds like it."""
    prop = add_prop(doc, family, variant, position, yaw=yaw, name=name, **options)
    doc.set_component(prop, "Surface", dict(SURFACES["Stone"]))
    return prop


def catacomb_flame(doc, name, holder, height, intensity, light_range, size=0.08, shadows=True, color=(1.0, 0.7, 0.4),
                   at=(0.0, 0.0), source=None):
    """A lit candle's flame and light, `height` over the pivot of what holds it (`at` metres off it, x and z). `shadows`:
    True, False or "high" (a shadow map from the High quality up); `source`: PointLight's SourceRadius."""
    flame = doc.add(f"{name}Flame", holder, Transform=transform((at[0], height + 0.005, at[1])),
                    Flame={"Height": size, "Radius": size * 0.3, "Intensity": 4.0})
    doc.add(name, flame, Transform=transform((0, 0.075, 0)),
            PointLight={"Color": list(color), "Intensity": intensity, "Range": light_range, "Flicker": 0.12, "CastShadows": shadows is True,
                        **({"HighShadows": True} if shadows == "high" else {}), **({"SourceRadius": source} if source else {})})


def slice_catacombs(doc):
    """The catacombs with their final look (package 4): the blockout's plan, collision and lamps, drawn by PropGen's
    masonry (families catacomb, bones, tomb, tunnel). In the plan's coordinates, as m1_catacombs."""
    y = CATACOMB_Y
    first = len(doc.entities)
    floor_plan(doc, "Catacombs", {"Catacombs": CATACOMB_PASSAGES + CATACOMB_NICHES + [CATACOMB_TUNNEL]}, y, 3.0,
               M1_COLOURS["rock"], bound_lamps=False)
    for index, (x0, z0, x1, z1) in enumerate(CATACOMB_PASSAGES + CATACOMB_NICHES + [CATACOMB_TUNNEL]):
        box(doc, f"CatacombFloor{index + 1}", ((x0 + x1) / 2, y - 0.1, (z0 + z1) / 2), (x1 - x0, 0.2, z1 - z0),
            M1_COLOURS["rock"], surface="Stone")
    stairs(doc, "TunnelStairs", (16, -4.85, 22, -3.15), y, 0.0, "+x", M1_COLOURS["rock"])
    for entity in doc.entities[first:]:
        name, (x, _, z) = entity["Components"]["Tag"]["Tag"], entity["Components"]["Transform"]["Translation"]
        drawn_elsewhere(entity, CATACOMB_ALBEDO[catacomb_stone(x, z) if "Wall" in name else "flags"])
    for place in catacomb.VARIANTS:
        x, z = catacomb.origin(place)
        # The crypt and the passage seen from it are drawn from the dense masonry; what is solid is the same.
        shell = stone_prop(doc, "masonry" if place in DENSE_MASONRY else "catacomb", place, (x, y, z), name=f"Catacomb_{place}")
        doc.entities[:] = [e for e in doc.entities if e.get("Parent") != shell]  # its floor and walls are the boxes above
        # The vaults, arches and niches hang inside those boxes: their middle level of detail, not drawn, stops the camera,
        # bolts and eyes. A centimetre low, so feet and the light's rays meet the boxes' floor and never two at once.
        rect = catacomb.PLAN[place]["rect"]
        doc.add(f"CatacombVault_{place}", Transform=transform((x, y - 0.01, z)),
                Mesh={"Mesh": f"Models/Props/catacomb/catacomb_{place}_lod1.glb", "Visible": False, "CastShadows": False},
                Material=material(CATACOMB_ALBEDO[catacomb_stone((rect[0] + rect[2]) / 2, (rect[1] + rect[3]) / 2)], roughness=0.9),
                MeshCollider={"UseMeshComponent": True}, Surface=SURFACES["Stone"])

    # The crypt: four columns under the vaults, the sarcophagus, a candle on a tall iron stand in the corner.
    for index, (x, z) in enumerate(catacomb.columns()):
        stone_prop(doc, "masonry", "column", (round(x, 3), y, round(z, 3)), yaw=90 * index, name=f"CryptColumn{index + 1}")
    stone_prop(doc, "masonry", "sarcophagus", (-8, y, -2), name="Sarcophagus")
    stand = prop_provenance("candlestick", "pricket")["bounds"]["max"][1]
    crypt = add_prop(doc, "candlestick", "pricket", (-4.6, y, -7.4), name="CryptStand", shadows=False)
    catacomb_flame(doc, "CryptCandle", crypt, stand, 6.5, 9.0, color=CRYPT_FLAME, source=CRYPT_SOURCE)
    crypt_light(doc)

    # The niches: two ledges of skulls over stacked bones, against their backs; room for a thief before them.
    for index, (x0, z0, x1, z1) in enumerate(CATACOMB_NICHES):
        west = x0 < 0
        x = x0 + catacomb.INNER + 0.165 if west else x1 - catacomb.INNER - 0.165
        stone_prop(doc, "bones", "niche", (round(x, 3), y, (z0 + z1) / 2), yaw=-90 if west else 90, name=f"Bones{index + 1}",
                   shadows=False)

    # The ossuary: walls of bones, shelves of skulls, the reliquary on one of them between two votive lights.
    for index, x in enumerate((-11, -9, -5, -3)):
        stone_prop(doc, "bones", "shelf", (x, y, -31.54), yaw=180, name=f"OssuaryShelf{index + 1}", variation=0.5)
    ossuary = add_prop(doc, "candlestick", "pricket", (-6.2, y, -24.55), name="OssuaryStand", shadows=False)
    catacomb_flame(doc, "OssuaryCandle", ossuary, stand, 6.5, 9.0)
    stub = prop_provenance("candle", "stub")["bounds"]["max"][1]
    for index, x in enumerate((-9.42, -8.58)):
        votive = add_prop(doc, "candle", "stub", (x, y + 2.0, -31.42), name=f"Votive{index + 1}", shadows=False)
        catacomb_flame(doc, f"VotiveLight{index + 1}", votive, stub, 1.1, 3.0, size=0.06, shadows=False)
    for index, (kind, x, z, yaw) in enumerate((("heap", -11.35, -24.7, 30), ("heap", -2.75, -30.9, -70), ("skull", -7.05, -31.55, 160),
                                               ("skull_side", -6.75, -31.4, 200), ("long", -7.2, -31.2, 25),
                                               ("skull", 7.62, -28.6, 60), ("long", 6.4, -19.6, 80), ("skull_side", -7.35, -10.2, 100))):
        bone = stone_prop(doc, "bones", kind, (x, y, z), yaw=yaw, name=f"LooseBones{index + 1}", variation=0.6)
        if kind != "heap":  # too small to stop a boot
            doc.entities[:] = [e for e in doc.entities if e.get("Parent") != bone]

    # Candles on stone corbels: where the passages meet, across from the ring's niche, half way round the loop. Between
    # them the passages stay dark.
    top = prop_provenance("candle", "cluster")["bounds"]["max"][1]
    for name, x, z, yaw, intensity, light_range in (("Junction", 7.72, -5.6, 90, 5.0, 7.5), ("North", -7.28, -16.5, 90, 3.0, 5.5),
                                                    ("Link", 2.0, -27.28, 0, 3.0, 5.5)):
        stone_prop(doc, "tomb", "corbel", (x, y + 1.1, z), yaw=yaw, name=f"{name}Corbel", shadows=False)
        cluster = add_prop(doc, "candle", "cluster", (x, y + 1.4, z), name=f"{name}Candles", shadows=False)
        catacomb_flame(doc, f"{name}Candle", cluster, top, intensity, light_range)

    # The collapsed tunnel: pit props, one of them broken, fallen rock along its sides, roots through its roof.
    for index, (kind, x) in enumerate((("frame", 10.75), ("frame_broken", 13.0), ("frame", 15.75))):
        add_prop(doc, "tunnel", kind, (x, y, -4.0), yaw=90, name=f"PitProp{index + 1}")
    for index, (kind, x, z, yaw) in enumerate((("rubble_long", 11.85, -4.64, 0), ("rubble_short", 13.85, -3.34, 180),
                                               ("rubble_short", 14.9, -4.66, 0))):
        stone_prop(doc, "tunnel", kind, (x, y, z), yaw=yaw, name=f"Rubble{index + 1}")
    for index, (x, z, yaw) in enumerate(((12.6, -3.5, 40), (15.1, -3.4, 200))):
        scatter = stone_prop(doc, "tunnel", "rubble_scatter", (x, y, z), yaw=yaw, name=f"RubbleScatter{index + 1}", shadows=False)
        doc.entities[:] = [e for e in doc.entities if e.get("Parent") != scatter]
    for index, (x, z, yaw) in enumerate(((14.3, -3.9, 15), (15.35, -4.1, 95))):
        roots = add_prop(doc, "tunnel", "roots", (x, y + 1.95, z), yaw=yaw, name=f"Roots{index + 1}", shadows=False)
        doc.entities[:] = [e for e in doc.entities if e.get("Parent") != roots]

    # Somebody still comes this way: a lantern hung from the broken prop.
    lantern = add_prop(doc, "lantern", "hand", (12.86, y + 2.1, -4.3), yaw=20, name="TunnelLantern", shadows=False)
    doc.entities[:] = [e for e in doc.entities if e.get("Parent") != lantern]
    doc.add("TunnelLanternLight", lantern, Transform=transform((0, -0.16, 0)),
            PointLight={"Color": [1.0, 0.7, 0.4], "Intensity": 3.5, "Range": 6.5, "Flicker": 0.05, "CastShadows": True})

    # The air and the light: no sky down here up to the tunnel's steps, a thin damp haze, light off the stone.
    doc.add("CatacombsRoom", Transform=transform((2.0, y + 1.5, -16.0)),
            Room={"HalfExtents": [20.2, 1.52, 16.2], "SkyLight": CATACOMB_SKY, "Bounce": CATACOMB_BOUNCE})
    # The moon on the steps out: what falls through the well house's open top, seen from down the tunnel.
    doc.add("MoonOnSteps", Transform=transform((17.0, 0.5, -4.0)),
            PointLight={"Color": [0.55, 0.66, 1.0], "Intensity": 6.0, "Range": 10.0, "Flicker": 0.0, "CastShadows": True})
    catacomb_decals(doc)


# The crypt's light (docs/Grafika-krypta.md, stage 1): candles warmer than the passages', against the moon. The watchman's
# lantern there is warmer than the watch's (LANTERN_LIGHT) and a little brighter.
CRYPT_FLAME, CRYPT_MOON = (1.0, 0.5, 0.17), (0.39, 0.54, 1.0)
CRYPT_LANTERN = {"Color": [1.0, 0.61, 0.27], "Intensity": 44.0}
CRYPT_SOURCE = 0.35  # metres: these flames' light climbs right up to them (PointLight SourceRadius)


def crypt_light(doc):
    """The crypt's second warm place, candles by a skull on the sarcophagus; its cold one, moonlight through a grating in
    the north passage's vault; and the mist that carries both, lying low in the crypt and standing in the passage."""
    y = CATACOMB_Y
    lid = y + 0.99
    cluster = add_prop(doc, "burning", "cluster", (-8.43, lid, -2.72), name="TombCandles", shadows=False)
    # The cluster's tallest candle carries the light, the other two (Tools/PropGen/families/candle.py) a flame of their own.
    catacomb_flame(doc, "TombCandle", cluster, 0.206, 1.2, 3.0, size=0.06, color=CRYPT_FLAME, at=(-0.035, 0.02), source=CRYPT_SOURCE)
    for index, (x, z, height) in enumerate(((0.04, 0.025, 0.136), (0.0, -0.04, 0.086))):
        doc.add(f"TombFlame{index + 1}", cluster, Transform=transform((x, height + 0.005, z)),
                Flame={"Height": 0.05, "Radius": 0.015, "Intensity": 4.0})
    for name, kind, x, z, yaw in (("TombSkull", "skull_old", -8.12, -2.8, 165), ("TombBone", "long_old", -7.75, -2.35, 70)):
        relic = stone_prop(doc, "bones", kind, (x, lid, z), yaw=yaw, name=name)
        doc.entities[:] = [e for e in doc.entities if e.get("Parent") != relic]
    # Burnt low on the floor by a column, in the lit corner's half: light from below and from the side, over its stones.
    foot = add_prop(doc, "burning", "cluster", (-6.17, y, -5.6), yaw=40, name="FloorCandles", shadows=False)
    catacomb_flame(doc, "FloorCandle", foot, 0.206, 0.9, 2.4, size=0.06, shadows="high", color=CRYPT_FLAME, at=(-0.035, 0.02), source=CRYPT_SOURCE)
    for index, (x, z, height) in enumerate(((0.04, 0.025, 0.136), (0.0, -0.04, 0.086))):
        doc.add(f"FloorFlame{index + 1}", foot, Transform=transform((x, height + 0.005, z)),
                Flame={"Height": 0.05, "Radius": 0.015, "Intensity": 4.0})
    # What has come down over the years, along the walls and out of the way: nothing here stops a boot.
    for index, (family, kind, x, z, yaw) in enumerate((("tunnel", "rubble_scatter", -4.55, -6.4, 80), ("tunnel", "rubble_scatter", -6.0, -0.55, 170),
                                                       ("tunnel", "rubble_scatter", -11.4, -1.0, 40), ("bones", "skull_old", -4.5, -5.75, 60),
                                                       ("bones", "long_old", -4.95, -6.75, 35), ("bones", "long_old", -5.25, -7.55, 100),
                                                       ("bones", "skull_side", -9.35, -0.6, 200))):
        fallen = stone_prop(doc, family, kind, (x, y, z), yaw=yaw, name=f"CryptFallen{index + 1}", shadows=family == "bones")
        doc.entities[:] = [e for e in doc.entities if e.get("Parent") != fallen]
    # Deep in the passage, by its candle: the first metres from the crypt stay dark, a thief's way past the watchman.
    grating = stone_prop(doc, "grating", "vault", (-8, y + 2.7, -16.5), name="CryptGrating", shadows=False)
    doc.add("CryptMoon", grating, Transform=transform((0, -0.12, 0)),
            PointLight={"Color": list(CRYPT_MOON), "Intensity": 7.0, "Range": 6.5, "Flicker": 0.0, "CastShadows": True})
    # A second, small one over the crypt's eastern way in, lit by its candles anyway: a cold edge on the columns there.
    east = stone_prop(doc, "grating", "vault", (-5.35, y + catacomb.CRYPT[0] + catacomb.CRYPT[1] - 0.15, -4.0), name="CryptEastGrating", shadows=False)
    doc.add("CryptEastMoon", east, Transform=transform((0, -0.12, 0)),
            PointLight={"Color": list(CRYPT_MOON), "Intensity": 3.8, "Range": 3.3, "Flicker": 0.0, "CastShadows": False, "HighShadows": True})
    for name, center, half, density, fade in (("CryptMist", (-8, y + 0.35, -4), (4.0, 0.55, 4.0), 0.013, 0.5),
                                              ("PassageMist", (-8, y + 1.2, -13.5), (1.0, 1.6, 6.5), 0.009, 0.8)):
        doc.add(name, Transform=transform(center), FogVolume={"HalfExtents": list(half), "Density": density, "EdgeFade": fade})
    # Water in the joints between the flags, more here and less there: it is what gives the candles back.
    joints = {"Color": [0.03, 0.03, 0.028], "Strength": 0.25, "Softness": 0.12, "Breakup": 0.25, "NoiseScale": 0.9, "Wetness": 0.6,
              "Puddles": 0.82}
    for name, z, hx, hz in (("CryptJoints", -4.0, 4.0, 4.0), ("PassageJoints", -12.5, 1.0, 4.5)):
        doc.add(name, Transform=transform((-8, y, z)), Decal={**joints, "HalfExtents": [hx, 0.15, hz]})
    # The picture's look down here, not the garden's: deeper creases, more contrast, a glow round the flames. Whole inside
    # the crypt and the passage, coming in over the three metres before them (over 0.8 m the owner saw it switch on).
    doc.add("CryptLook", Transform=transform((-8, y - 0.4, -12.0)),
            LookVolume={"HalfExtents": [7.0, 5.0, 15.0], "EdgeFade": 3.0, "Contrast": 1.14, "Vignette": 0.2, "BloomIntensity": 0.08,
                        "SSAOIntensity": 1.5, "SSAODirect": 0.85})


# No sky reaches down there, but a passage in full black cannot be played: a share of the night's faint light stands for
# eyes used to the dark. Halved (1.0 before) so that the crypt's dark is not grey; the catacombs are one Room, so it holds
# for all of them.
CATACOMB_SKY, CATACOMB_BOUNCE = 0.5, 0.3


def catacomb_decals(doc):
    """Soot over the candles; damp and moss at the walls' feet, more of it towards the tunnel; the way worn by feet."""
    y = CATACOMB_Y
    for name, x, z, half in (("CryptSoot", -4.6, -7.4, (0.5, 0.35, 0.5)), ("OssuarySoot", -6.2, -24.55, (0.5, 0.35, 0.5)),
                             ("JunctionSoot", 7.72, -5.6, (0.5, 0.45, 0.6)),
                             ("NorthSoot", -7.28, -16.5, (0.5, 0.45, 0.6)), ("LinkSoot", 2.0, -27.28, (0.6, 0.45, 0.5))):
        doc.add(name, Transform=transform((x, y + 2.3, z)), Decal={**TAVERN_SOOT, "HalfExtents": list(half), "Strength": 0.7})
    damp = {"Color": [0.02, 0.03, 0.016], "Strength": 0.75, "Softness": 0.6, "Breakup": 0.75, "NoiseScale": 0.3, "Wetness": 0.6}
    for index, (x, z, hx, hy, hz) in enumerate((
            (-11.8, -2.2, 0.35, 0.8, 1.6), (-4.2, -1.2, 0.35, 0.9, 1.0), (-8.9, -18.6, 0.3, 0.7, 1.0), (-7.1, -13.0, 0.3, 0.9, 1.8),
            (1.4, -3.1, 1.6, 0.7, 0.3), (6.1, -22.5, 0.3, 1.0, 2.2), (7.9, -14.8, 0.3, 0.8, 2.0), (6.1, -10.5, 0.3, 0.7, 1.8),
            (2.5, -28.9, 2.0, 0.8, 0.3), (-2.1, -25.4, 0.35, 0.8, 1.1), (11.2, -4.0, 1.0, 0.5, 0.95))):
        doc.add(f"CatacombDamp{index + 1}", Transform=transform((x, y + hy * 0.7, z)), Decal={**damp, "HalfExtents": [hx, hy, hz]})


# --------------------------------------------------------------------------------------------
# The manor's final look on the ground floor and in the yard (package 5). As in the catacombs the blockout's boxes stay
# as the collision and as what the guards' eyes meet; PropGen's `manor` shells draw the house over them, `furnishing`,
# `garden`, `library` and `food` what stands in it. The first floor's library and corridor are finished (package 6a), its
# other rooms have plain walls until package 6b.
# --------------------------------------------------------------------------------------------

# The mean linear albedo of the manor's surfaces as they are drawn (config.json's sheets by their tint).
MANOR_ALBEDO = {"render": (0.336, 0.31, 0.242), "whitewash": (0.281, 0.259, 0.196), "panel_oak": (0.08, 0.053, 0.033),
                "ashlar": (0.349, 0.297, 0.23), "wallpaper": (0.085, 0.105, 0.102), "wood_dark": (0.098, 0.096, 0.084),
                "wood_ebony": (0.016, 0.015, 0.013), "tiles": (0.172, 0.086, 0.047), "flags_hall": (0.096, 0.095, 0.076),
                "tiles_blue": (0.181, 0.179, 0.149), "carpet_red": (0.037, 0.014, 0.02), "linen": (0.4, 0.35, 0.27),
                "leaves": (0.055, 0.095, 0.037), "wood": (0.174, 0.11, 0.061), "copper": (0.45, 0.24, 0.14),
                "panel_library": (0.155, 0.094, 0.059), "wallpaper_ochre": (0.103, 0.095, 0.054), "wallpaper_green": (0.053, 0.089, 0.054),
                "books": (0.11, 0.055, 0.03), "hall_stone": (0.224, 0.191, 0.136), "kitchen_stone": (0.105, 0.096, 0.065),
                "panel_ground": (0.128, 0.07, 0.032), "floor_manor": (0.139, 0.079, 0.038),
                "plaster_manor": (0.274, 0.243, 0.178), "front_rubble": (0.084, 0.082, 0.065), "garden_rubble": (0.069, 0.073, 0.053),
                "grounds_dressed": (0.249, 0.212, 0.147)}
# Per room: the share of the sky's light, the bounce off its walls (docs/art/SceneStandards.md) and the dirt in its creases.
# The duel's lights: x, z and how far each reaches; a lamp also has its switch: x, z and which way it faces.
DUEL_TORCHES = ((3.6, -15.2, 7.0), (-19.0, -4.9, 6.0), (-6.6, 0.3, 6.0), (6.9, -2.6, 5.0), (-14.0, 6.4, 5.5), (-10.9, 15.2, 5.0), (13.0, 6.4, 7.5))
DUEL_LAMPS = ((-9.3, -9.9, 6.5, -7.72, -11.3, 90), (14.0, -6.4, 6.5, 7.72, -10.3, -90), (12.5, 4.6, 6.5, 7.72, 3.8, -90),
              (-2.5, 6.4, 6.2, 1.3, 5.72, 180), (-9.4, 2.9, 5.5, -7.72, 0.2, 90))
# The fires in the hearths, by the room whose fireplace burns: how strong, how far. And the candles: where the holder stands, the top it
# stands on, how strong, how far, and where the floor beside it is free. Scripts/Pvp/Rules.lua `fires` turns them all off.
DUEL_FIRES = {"Hall": (13.0, 5.6), "Kitchen": (15.0, 6.5), "Entry": (9.0, 4.6)}
DUEL_CANDLES = ((-15.4, 0.8, -7.85, 3.0, 3.2, "cluster"), (12.7, 0.8, -11.6, 3.0, 3.2, "cluster"), (17.0, 0.8, 0.5, 3.0, 3.2, "cluster"), (13.5, 0.8, 11.0, 3.0, 3.2, "cluster"),
                (0.2, 0.8, -8.2, 2.6, 3.2, "table"), (-3.25, 0.8, 10.1, 2.2, 2.8, "chamberstick"),
                (0.2, 2.75, -8.2, 5.0, 4.6, "chandelier"))  # the last hangs too high to reach: nobody puts it out
# The haze in the duel's rooms, thin everywhere (per metre), thicker where the hearths smoke and the moon comes in; it lights nothing by itself.
DUEL_HAZE, DUEL_SMOKE, DUEL_SHAFTS = 0.002, 0.01, 0.01
DUEL_BOUNCE = 0.6  # the share of light the walls and floors give back
DUEL_REACH, DUEL_TORCH, DUEL_LAMP, DUEL_SOURCE = 1.1, 45.0, 38.0, 0.7  # the ranges above times this; how strong they burn; how wide a flame counts: no glare beside it
DUEL_BLACK = 0.004  # the picture's black (Environment.BlackFloor): what a screen hardly shows anyway
# The mean colours of what is drawn, for the light the boxes give back (MANOR_ALBEDO has the others).
DUEL_ALBEDO = {**MANOR_ALBEDO, "boards_waxed": (0.104, 0.063, 0.033), "boards": (0.057, 0.032, 0.015)}
# The floors that sound different: the sheet, its tint, metres a repeat.
DUEL_FLOORS = {"Carpet": ("Textures/Rug/rug_2000", 1.0, None), "Wood": ("Textures/Planks/planks_1000", 0.75, 1.9),
               "Gravel": ("Textures/Riverbank/riverbank_1000", 1.6, 1.5), "Grass": ("Textures/Grass/grass_1000", 1.6, 2.0),
               "Metal": ("Textures/Metal/metal_1000", 1.6, 1.5), "Moss": ("Textures/MossyStone/mossy_stone_1002", 1.4, 2.0)}
MANOR_ROOMS = {"Dining": (0.15, 0.35, 0.5), "Drawing": (0.15, 0.35, 0.5), "Kitchen": (0.12, 0.33, 0.6), "BackStairs": (0.12, 0.25, 0.6),
               "Hall": (0.15, 0.4, 0.45), "Bath": (0.12, 0.3, 0.5), "Cloak": (0.12, 0.3, 0.5), "Library": (0.12, 0.14, 0.45), "Corridor": (0.12, 0.2, 0.5),
               "Bedroom": (0.12, 0.2, 0.45), "MaidRoom": (0.12, 0.33, 0.55), "Guest": (0.15, 0.3, 0.5), "UpperBath": (0.12, 0.33, 0.5)}
# The lamps under their real sources: candles and lanterns burn warmer than the blockout's cubes, and over dark oak and
# red wool they need more light to show the rooms; no more than the thief can live with. (intensity, range)
MANOR_CANDLELIGHT = (1.0, 0.62, 0.32)
MANOR_LAMPS = {"DiningCandles": (8.5, 7.0), "HallLamp": (11.0, 9.0), "FireplaceLight": (16.0, 9.5), "KitchenHearthLight": (10.0, 8.0),
               "BackStairsLamp": (4.5, 6.0), "BathLamp": (3.5, 5.0)}
MANOR_YAW = {"south": 180.0, "north": 0.0, "west": 90.0, "east": -90.0}  # a front's pieces, their -Z away from the house
MANOR_FACE = 0.15  # a wall's face off the plan's line


def tagged(doc, name):
    return next(e for e in doc.entities if e["Components"]["Tag"]["Tag"] == name)


def mesh_only(doc, name, model, position, yaw=0.0, parent=None, shadows=True, variation=0.0, stretch=1):
    """A generated model without its collision boxes: something else stops bodies and eyes there. `stretch`: along its X."""
    family, variant = model
    mesh = {"Mesh": f"{PROPS}/{family}/{prop_provenance(family, variant)['files']['lod0']}", "CastShadows": shadows}
    if variation:
        mesh["Variation"] = variation
    return doc.add(name, parent, Transform=transform(position, (0, yaw, 0), scale=(stretch, 1, 1)), Mesh=mesh)


def dressed_box(doc, name, model, albedo, yaw=0.0, at=None, shadows=True, variation=0.0, stretch=1):
    """One of the blockout's boxes drawn by a model of its size: the box stays as the collision. `at`: moves both."""
    entity = tagged(doc, name)
    place = entity["Components"]["Transform"]
    if at:
        place["Translation"][0], place["Translation"][2] = at
    x, y, z = place["Translation"]
    drawn_elsewhere(entity, MANOR_ALBEDO[albedo])
    return mesh_only(doc, f"{name}Look", model, (x, round(y - place["Scale"][1] / 2, 4), z), yaw, shadows=shadows, variation=variation, stretch=stretch)


def manor_wall_halves(entity, storey):
    """A wall box as two leaves, one for the room on each side, cut where the rooms change: each with the colour of what
    is drawn on it. [(position, size, albedo)]"""
    rooms = manor.UPPER if storey else manor.GROUND
    (x, y, z), (sx, sy, sz) = entity["Components"]["Transform"]["Translation"], entity["Components"]["Transform"]["Scale"]
    along_x = sx > sz if abs(sx - sz) > 1e-6 else abs(z / PLAN_GRID - round(z / PLAN_GRID)) < 1e-6
    line, middle, length = (z, x, sx) if along_x else (x, z, sz)
    low, high = middle - length / 2, middle + length / 2
    out = []
    for side in (-1, 1):
        def material_at(s):
            px, pz = (s, line + side * 0.5) if along_x else (line + side * 0.5, s)
            for name, rects in rooms.items():
                if any(x0 < px < x1 and z0 < pz < z1 for x0, z0, x1, z1 in rects):
                    return manor.STYLES.get(name, manor.PLAIN)["wall"]
            return "render" if storey else "front_rubble"

        cuts = [low] + [float(s) for s in range(math.floor(low) + 1, math.ceil(high)) if low < s < high] + [high]
        pieces = []
        for a, b in zip(cuts, cuts[1:]):
            kind = material_at((a + b) / 2)
            if b - a < 0.2 and pieces:  # an end reaching into the crossing wall
                kind = pieces[-1][2]
            if pieces and pieces[-1][2] == kind:
                pieces[-1][1] = b
            else:
                pieces.append([a, b, kind])
        for a, b, kind in pieces:
            across, centre = line + side * PLAN_WALL / 4, (a + b) / 2
            position = (centre, y, across) if along_x else (across, y, centre)
            size = (b - a, sy, PLAN_WALL / 2) if along_x else (PLAN_WALL / 2, sy, b - a)
            out.append((position, size, MANOR_ALBEDO[kind]))
    return out


def slice_manor(doc):
    first = len(doc.entities)
    m1_manor(doc, cart=False)
    new = doc.entities[first:]
    names = {e["ID"]: e["Components"]["Tag"]["Tag"] for e in new}
    # The blockout's glowing cubes and panes, and what whole models with their own collision replace.
    gone = {e["ID"] for e in new if names[e["ID"]] == "Glow" or names[e["ID"]].startswith("ManorWindow")
            or names[e["ID"]] in ("Fountain", "HallChest", "Bed", "MaidBed", "GuestBed")}
    walls = [e for e in new if re.match(r"Manor(Ground|Upper)(Wall|Lintel)\d+$", names[e["ID"]])]
    doc.entities[:] = [e for e in doc.entities if e["ID"] not in gone and e not in walls]
    for wall in walls:
        name, place = names[wall["ID"]], wall["Components"]["Transform"]
        if "Lintel" in name:  # down to the door's leaf: no light, no eye over a shut door
            base = 4.0 if "Upper" in name else 0.0
            top = place["Translation"][1] + place["Scale"][1] / 2
            place["Translation"][1], place["Scale"][1] = round((top + base + manor.LEAF) / 2, 4), round(top - base - manor.LEAF, 4)
        for index, (position, size, albedo) in enumerate(manor_wall_halves(wall, "Upper" in name)):
            doc.add(f"{name}_{index}", Transform=transform(tuple(round(c, 4) for c in position), scale=tuple(round(c, 4) for c in size)),
                    Material=material(albedo, roughness=0.9), BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]})
    for entity in doc.entities[first:]:
        name = entity["Components"]["Tag"]["Tag"]
        for pattern, albedo in ((r"ManorFirstFloor", "wood_dark"), (r"ManorRoof", "wood_dark"), (r"DiningFloor$", "floor_manor"),
                                (r"DrawingFloor$", "carpet_red"), (r"BackStairsStep", "wood_dark"), (r"GrandStairsStep", "wood"),
                                (r"BackStairsRailing", "wood_dark"), (r"GrandStairsRailing", "panel_oak")):
            if re.match(pattern, name):
                drawn_elsewhere(entity, MANOR_ALBEDO[albedo])
        found = re.match(r"Manor(?:Ground|Upper)([A-Za-z]+)Room\d+$", name)
        if found and found.group(1) in MANOR_ROOMS:
            sky, bounce, grime = MANOR_ROOMS[found.group(1)]
            entity["Components"]["Room"].update({"SkyLight": sky, "Bounce": bounce, "Grime": grime, "GrimeReach": 0.7})
    for variant, spec in manor.VARIANTS.items():
        x, z = manor.origin(variant)
        y = 8.0 if variant == "roof" else 4.0 * spec.get("storey", 0)
        # The floors with their own surface lie 2 cm up (floor_patch).
        y += 0.016 if spec["name"] in ("Dining", "Drawing") else 0.0
        mesh_only(doc, f"Manor_{variant}", ("manor", variant), (x, y, z))
    for variant, spec in manor_stone.VARIANTS.items():
        x, z = manor_stone.origin(manor, **spec)
        mesh_only(doc, f"ManorStone_{variant}", ("manor_stone", variant), (round(x, 4), 0, round(z, 4)), shadows=False)
    for side in manor.SIDES:
        x, z = manor_grounds.origin(manor, side)
        mesh_only(doc, f"ManorFrontStone_{side}", ("manor_grounds", f"front_{side}"), (round(x, 4), 0, round(z, 4)), shadows=False)
    for variant, spec in manor_oak.VARIANTS.items():
        x, z = manor.origin(f"room_{spec['name'].lower()}")
        # The dining hall's boards lie 2 cm up, on its floor's own box (floor_patch).
        mesh_only(doc, f"ManorOak_{variant}", ("manor_oak", variant), (x, 0.022 if spec["kind"] == "floor" else round(manor_oak.height(variant), 3), z), shadows=False)
    for name, (intensity, light_range) in MANOR_LAMPS.items():
        light = tagged(doc, name)["Components"]["PointLight"]
        light.update({"Intensity": intensity, "Range": light_range})
        if "Fire" not in name and "Hearth" not in name:
            light["Color"] = list(MANOR_CANDLELIGHT)
    # The grand stairs' open side has a rail now: it holds the thief as it looks.
    x0, z0, _, z1 = manor.GRAND_STAIRS
    slope = math.degrees(math.atan2(4.0, z1 - z0))
    doc.add("GrandStairsRail", Transform=transform((x0 + 0.05, 2.0 + 0.55, (z0 + z1) / 2), (slope, 0, 0), scale=(0.06, 0.62, math.hypot(4.0, z1 - z0))),
            Material=material(MANOR_ALBEDO["wood_ebony"]), BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]})
    manor_dining(doc)
    manor_kitchen(doc)
    manor_hall(doc)
    manor_other_rooms(doc)
    manor_ground_night(doc)
    manor_library(doc)
    manor_corridor(doc)
    manor_bedroom(doc)
    manor_upper_rooms(doc)
    unseen_from_below(doc, doc.entities[first:])
    manor_fronts(doc)


def unseen_from_below(doc, entities):
    """Each floor's furniture under one entity that hides it while the thief is in the catacombs (UnseenBelow.lua):
    the tunnel looks towards the manor, and what stands behind ground and walls is drawn too. The rooms themselves, the
    curtains in the windows, the lamps and what has a script of its own stay out of it."""
    storeys = [doc.add(name, Transform=transform((0, 0, 0)), Script={"Script": "Scripts/UnseenBelow.lua", "Properties": {"depth": -3.5}})
               for name in ("GroundFurniture", "UpperFurniture")]
    for entity in entities:
        components = entity["Components"]
        mesh = components.get("Mesh", {}).get("Mesh", "")
        if "Parent" in entity or "Script" in components or "/Props/" not in mesh or re.search(r"/(manor|curtain|shutter|door)_", mesh):
            continue
        entity["Parent"] = storeys[components["Transform"]["Translation"][1] >= 3.95]


def lit_candle(doc, name, family, variant, position, intensity=1.5, light_range=3.2, size=0.07):
    """A candle set down somewhere: its flame and a small light of its own without a shadow map."""
    holder = mesh_only(doc, name, (family, variant), position, shadows=False)  # no collision: nothing in the hand's way
    height = prop_provenance(family, variant)["bounds"]["max"][1]
    flame = doc.add("Flame", holder, Transform=transform((0, height + 0.005, 0)), Flame={"Height": size, "Radius": size * 0.2, "Intensity": 4.0})
    if intensity:
        doc.add("Light", flame, Transform=transform((0, 0.075, 0)),
                PointLight={"Color": [1.0, 0.68, 0.36], "Intensity": intensity, "Range": light_range, "Flicker": 0.12, "CastShadows": False})
    return holder


def hanging_lantern(doc, light, ceiling):
    """A horn lantern on a chain round one of the blockout's lamps, whose light stays where it was."""
    x, y, z = tagged(doc, light)["Components"]["Transform"]["Translation"]
    grip = y + 0.16
    mesh_only(doc, f"{light}Lantern", ("lantern", "hand"), (x, grip, z), 20.0, shadows=False)
    doc.add(f"{light}Chain", Transform=transform((x, (grip + ceiling) / 2, z), scale=(0.014, ceiling - grip, 0.014)),
            Mesh={"Mesh": "builtin:cylinder", "CastShadows": False}, Material=material((0.05, 0.05, 0.055), roughness=0.6, metallic=0.7))


def set_out(doc, prefix, top, things):
    """Things set down on a top `top` metres high: (family, variant, x, z, yaw). Without collision: a jug in front of the
    silver must not take the thief's hand."""
    for index, (family, variant, x, z, yaw) in enumerate(things):
        mesh_only(doc, f"{prefix}{index + 1}_{variant}", (family, variant), (x, top, z), yaw, shadows=False)


def manor_dining(doc):
    """The dining hall after the feast: the long table under its cloth with what was left on it, chairs pushed back,
    the sideboard, two paintings, velvet at the windows."""
    dressed_box(doc, "FeastTable", ("furnishing", "feast_table"), "linen")
    dressed_box(doc, "Sideboard", ("furnishing", "sideboard"), "wood_ebony", yaw=180.0, at=(56, -9.55))
    top = 0.803
    for index, x in enumerate((53.35, 56.0, 58.75)):
        lit_candle(doc, f"FeastCandle{index + 1}", "candlestick", "table", (x, top, -4.98 if index != 1 else -4.7),
                   intensity=0.0 if index == 1 else 1.5, light_range=2.4, size=0.075)  # the middle one's light is DiningCandles
    platter = top + prop_provenance("tableware", "platter")["bounds"]["max"][1] - 0.012
    set_out(doc, "Feast", top, (
        ("tableware", "platter", 57.0, -5.0, 0), ("tableware", "platter", 53.35, -5.2, 0), ("tableware", "trencher", 58.35, -4.72, 12),
        ("food", "loaf", 53.75, -4.75, 25), ("food", "apples", 57.5, -5.3, 0), ("bottle", "wine", 55.45, -5.05, 0), ("bottle", "wine", 57.42, -4.74, 0),
        ("bottle", "tall", 52.95, -5.25, 0), ("bottle", "squat", 58.95, -5.32, 0), ("tableware", "goblet", 53.62, -5.42, 0),
        ("tableware", "goblet", 54.45, -4.6, 0), ("tableware", "goblet", 56.65, -4.62, 0), ("tableware", "goblet", 58.0, -4.58, 0),
        ("tankard", "pewter", 57.25, -5.42, 200), ("tankard", "pewter", 59.2, -4.62, 40), ("tableware", "plate", 53.15, -4.56, 0),
        ("tableware", "plate", 54.72, -5.42, 0), ("tableware", "plate", 57.0, -4.56, 0),
        ("tableware", "plate", 58.62, -5.44, 0), ("pottery", "jug", 56.55, -5.08, 130), ("cutlery", "knife", 53.36, -4.56, 80),
        ("cutlery", "knife", 57.2, -4.54, 100), ("cutlery", "spoon", 54.93, -5.42, 95), ("tableware", "plate", 55.6, -4.55, 0)))
    set_out(doc, "FeastDish", platter, (("food", "roast", 57.0, -5.0, 35), ("food", "cheese", 53.35, -5.2, 160)))
    # Chairs as their guests left them; the way along the silver is free, as it was in the blockout.
    for index, (x, z, yaw) in enumerate(((53.15, -3.98, 8), (57.1, -3.9, -14), (58.7, -4.02, 5), (53.6, -7.4, 172), (55.0, -7.9, 188),
                                         (57.2, -7.7, 196), (59.0, -7.2, 160), (60.0, -5.05, 96))):
        add_prop(doc, "chair", "slatted", (x, 0.02, z), yaw=yaw, name=f"FeastChair{index + 1}")
    # On the sideboard: the second course that never came, between two candlesticks.
    for index, x in enumerate((54.35, 57.65)):
        lit_candle(doc, f"SideboardCandle{index + 1}", "candlestick", "table", (x, 1.0, -9.58), intensity=2.4, light_range=2.2)
    set_out(doc, "Sideboard", 1.0, (
        ("tableware", "platter", 56.0, -9.5, 0), ("pottery", "jug", 55.1, -9.6, 200), ("bottle", "wine", 56.75, -9.7, 0), ("bottle", "wine", 56.9, -9.62, 0),
        ("bottle", "squat", 57.08, -9.7, 0), ("tableware", "goblet", 55.42, -9.5, 0), ("tableware", "goblet", 55.55, -9.62, 0), ("tableware", "goblet", 54.85, -9.45, 0),
        ("tableware", "plate", 57.35, -9.45, 0)))
    set_out(doc, "SideboardDish", 1.0 + platter - top, (("food", "ham", 56.0, -9.5, 165),))
    face = MANOR_FACE + manor_oak.PROUD  # the pictures hang on the raised panels
    add_picture(doc, "feast_still_life", (56.0, 1.55, -10 + face), yaw=180.0, name="FeastPainting")
    add_picture(doc, "manor_vineyard", (62 - face, 1.55, -8.2), yaw=90.0, name="VineyardPainting")
    for index, x in enumerate((53.0, 59.0)):
        mesh_only(doc, f"DiningCurtainNorth{index + 1}", ("curtain", "tied"), (x, 0.42, -9.71), 180.0, shadows=False)
    for index, z in enumerate((-7.6, -2.4)):
        mesh_only(doc, f"DiningCurtainWest{index + 1}", ("curtain", "tied"), (50.29, 0.42, z), -90.0, shadows=False)
    doc.add("FeastSpill1", Transform=transform((57.6, 0.8, -4.95)), Decal={"HalfExtents": [0.22, 0.03, 0.16], "Color": [0.09, 0.008, 0.014],
            "Strength": 0.85, "Softness": 0.4, "Breakup": 0.6, "NoiseScale": 0.06})
    doc.add("FeastSpill2", Transform=transform((54.2, 0.8, -4.62)), Decal={"HalfExtents": [0.14, 0.03, 0.12], "Color": [0.09, 0.008, 0.014],
            "Strength": 0.8, "Softness": 0.4, "Breakup": 0.6, "NoiseScale": 0.05})


def manor_kitchen(doc):
    """The kitchen: the great hearth and its fire, the work table with tomorrow's bread, shelves of crockery, casks,
    sacks and baskets along the walls."""
    dressed_box(doc, "KitchenHearth", ("furnishing", "hearth"), "wood_dark", yaw=-90.0)
    dressed_box(doc, "KitchenTable", ("furnishing", "work_table"), "wood")
    fire = doc.add("KitchenFire", Transform=transform((50.68, 0.3, 5.0)), Flame={"Height": 0.55, "Radius": 0.3, "Intensity": 6.0})
    doc.add("Glow", fire, Transform=transform((0.52, 0.3, 0)),
            PointLight={"Color": [1.0, 0.42, 0.14], "Intensity": 1.6, "Range": 1.6, "Flicker": 0.3, "CastShadows": False})
    tagged(doc, "KitchenHearthLight")["Components"]["PointLight"]["Flicker"] = 0.18
    lit_candle(doc, "KitchenCandle", "candle", "cluster", (53.9, 0.9, 4.5), intensity=0.9, light_range=1.2, size=0.08)
    set_out(doc, "KitchenTable", 0.9, (
        ("food", "loaf", 53.6, 4.3, 20), ("food", "loaf", 53.72, 4.62, 70), ("food", "ham", 54.55, 4.4, 150), ("cutlery", "knife", 54.9, 4.25, 60),
        ("pottery", "bowl", 55.1, 4.75, 0), ("pottery", "jug", 55.75, 4.35, 120), ("food", "apples", 54.2, 4.9, 40), ("food", "cheese", 53.35, 4.95, 200),
        ("tableware", "trencher", 55.2, 4.2, 10), ("cutlery", "ladle", 54.75, 4.95, 15)))
    shelf = prop_provenance("shelf", "kitchen")["bounds"]["max"][2]
    crockery = (("pottery", "jug", 0.5, -0.32), ("pottery", "bowl", 0.5, 0.0), ("pottery", "jug", 0.5, 0.32), ("pottery", "bowl", 0.92, -0.3),
                ("pottery", "mug", 0.92, 0.02), ("pottery", "mug", 0.92, 0.17), ("tankard", "pewter", 0.92, 0.36), ("bottle", "wine", 1.34, -0.35),
                ("bottle", "squat", 1.34, -0.18), ("pottery", "bowl", 1.34, 0.08), ("pottery", "jug", 1.34, 0.36))
    for unit, (x, z, yaw) in enumerate(((50 + MANOR_FACE + shelf, 1.15, -90.0), (50 + MANOR_FACE + shelf, 2.45, -90.0),
                                         (58 - MANOR_FACE - shelf, 3.6, 90.0), (58 - MANOR_FACE - shelf, 4.9, 90.0))):
        x = round(x, 3)
        add_prop(doc, "shelf", "kitchen", (x, 0, z), yaw=yaw, name=f"KitchenShelf{unit + 1}")
        for index, (family, variant, level, along) in enumerate(crockery):
            if (index * 5 + unit * 3) % 7 == 0:
                continue  # no two shelves hold the same
            add_prop(doc, family, variant, (x, level + 0.0125, round(z + along * (1 if unit % 2 else -1), 3)), yaw=yaw + 25 * (index % 3),
                     name=f"KitchenShelf{unit + 1}_{index}", shadows=False)
    for index, (family, variant, x, z, yaw) in enumerate((
            ("barrel", "wine", 57.42, 0.56, 0), ("barrel", "wine", 56.62, 0.56, 50), ("barrel", "keg", 56.0, 0.42, 20),
            ("basket", "round", 57.55, 1.35, 0), ("sack", "flour", 52.75, 0.42, 5), ("sack", "grain", 52.25, 0.44, -12), ("sack", "open", 51.7, 0.48, 8),
            ("crate", "small", 53.0, 9.5, 6), ("barrel", "water", 50.52, 9.42, 0), ("basket", "laundry", 51.3, 9.5, 20),
            ("bucket", "well", 50.4, 7.9, 0), ("sack", "grain", 50.4, 7.35, 80), ("bucket", "washtub", 57.42, 6.4, 0), ("tool", "broom", 57.65, 7.15, 0),
            ("stool", "milking", 50.75, 6.75, 30))):
        add_prop(doc, family, variant, (x, 0, z), yaw=yaw, name=f"Kitchen{index + 1}_{variant}")
    doc.add("KitchenSoot", Transform=transform((50.35, 2.6, 5.0)), Decal={**TAVERN_SOOT, "HalfExtents": [0.75, 1.0, 1.5], "Strength": 0.75})
    doc.add("KitchenAsh", Transform=transform((51.4, 0, 5.0)), Decal={"HalfExtents": [0.5, 0.05, 1.1], "Color": [0.03, 0.028, 0.026],
            "Strength": 0.7, "Softness": 0.7, "Breakup": 0.6, "NoiseScale": 0.12})
    doc.add("KitchenWear", Transform=transform((55.2, 0, 7.4), (0, -10, 0)), Decal={"HalfExtents": [0.6, 0.05, 2.2], "Color": [0.04, 0.032, 0.025],
            "Strength": 0.4, "Softness": 0.8, "Breakup": 0.6, "NoiseScale": 0.25})
    doc.add("KitchenHaze", Transform=transform((54, 2.9, 5)), FogVolume={"HalfExtents": [3.8, 0.8, 4.8], "Density": 0.012, "EdgeFade": 0.4,
            "Color": [1.0, 0.9, 0.8]})
    hanging_lantern(doc, "BackStairsLamp", 3.7)
    for index, (family, variant, x, z, yaw) in enumerate((("crate", "banded", 61.42, 0.6, 5), ("crate", "small", 61.55, 1.3, -10), ("bucket", "well", 58.4, 0.4, 0))):
        add_prop(doc, family, variant, (x, 0, z), yaw=yaw, name=f"BackStairs{index + 1}_{variant}")


def manor_hall(doc):
    """The hall: a carpet from the front door to the drawing room's, a ring of candles over it, the mayor on the wall, a
    chest under him, the coats by the door. The carpet is one to the feet too: steps on it are quieter."""
    floor_patch(doc, "HallCarpet", "Carpet", (66, 5.0), (2.2, 8.6))
    tagged(doc, "HallCarpet")["Components"]["Material"] = tiled_material("Textures/Rug/rug_2000", 1.0, (8.6 / 2.2, 1.0))
    light = tagged(doc, "HallLamp")["Components"]["Transform"]["Translation"]
    top = prop_provenance("furnishing", "chandelier")["bounds"]["max"][1]
    parameters = prop_provenance("furnishing", "chandelier")["parameters"]
    ring = mesh_only(doc, "HallChandelier", ("furnishing", "chandelier"), (light[0], round(3.7 - 0.24 - top, 3), light[2]), shadows=False)
    for index in range(parameters["candles"]):
        a = 2 * math.pi * (index + 0.5) / parameters["candles"]
        doc.add(f"ChandelierFlame{index + 1}", ring, Transform=transform((round(parameters["radius"] * math.cos(a), 3), 0.195, round(parameters["radius"] * math.sin(a), 3))),
                Flame={"Height": 0.075, "Radius": 0.015, "Intensity": 4.0})
    chest = prop_provenance("chest", "dowry")["bounds"]["max"][2]
    x = round(62 + MANOR_FACE + 0.026 + chest, 3)
    add_prop(doc, "chest", "dowry", (x, 0, 3.4), yaw=-90.0, name="HallChest")
    lit_candle(doc, "HallChestCandle", "candle", "chamberstick", (x, prop_provenance("chest", "dowry")["collision"][0]["center"][1]
                                                                 + prop_provenance("chest", "dowry")["collision"][0]["half_extents"][1], 3.75), intensity=1.3)
    add_picture(doc, "mayor_portrait", (62 + MANOR_FACE, 1.6, 3.4), yaw=-90.0, name="MayorPortrait")
    add_prop(doc, "furnishing", "coat_stand", (62.6, 0, 8.05), name="HallCoatStand")  # clear of the stairs' foot
    for index, x in enumerate((64.1, 67.9)):
        add_prop(doc, "planter", "tub", (x, 0, 0.62), yaw=40.0 * index, name=f"HallPlant{index + 1}")
    add_prop(doc, "bench", "long", (62 + MANOR_FACE + 0.22, 0, 6.4), yaw=90.0, name="HallBench")
    doc.add("HallMud", Transform=transform((66, 0.02, 8.9)), Decal={"HalfExtents": [1.3, 0.05, 1.0], "Color": [0.045, 0.032, 0.02], "Strength": 0.55,
            "Softness": 0.75, "Breakup": 0.65, "NoiseScale": 0.2})


def manor_other_rooms(doc):
    """The ground floor's rooms beyond open doors: the drawing room, the bathroom, the cloakroom."""
    dressed_box(doc, "Fireplace", ("furnishing", "fireplace"), "ashlar", yaw=180.0)
    dressed_box(doc, "Settee", ("furnishing", "settee"), "carpet_red")
    dressed_box(doc, "DrawingCabinet", ("furnishing", "cabinet"), "wood_ebony", yaw=90.0, at=(79.55, -4))
    fire = doc.add("DrawingFire", Transform=transform((71.0, 0.24, -9.52)), Flame={"Height": 0.5, "Radius": 0.26, "Intensity": 6.0})
    doc.add("Glow", fire, Transform=transform((0, 0.3, 0.45)),
            PointLight={"Color": [1.0, 0.42, 0.14], "Intensity": 1.6, "Range": 1.6, "Flicker": 0.3, "CastShadows": False})
    tagged(doc, "FireplaceLight")["Components"]["PointLight"]["Flicker"] = 0.18
    for index, x in enumerate((65.0, 68.0, 75.0, 78.0)):
        mesh_only(doc, f"DrawingCurtain{index + 1}", ("curtain", "tied"), (x, 0.42, -9.71), 180.0, shadows=False)
    for index, (x, z, yaw) in enumerate(((68.7, -7.6, -60), (73.4, -7.6, 60))):
        add_prop(doc, "chair", "slatted", (x, 0.02, z), yaw=yaw, name=f"DrawingChair{index + 1}")
    add_prop(doc, "table", "small", (64.0, 0.02, -8.6), name="DrawingTable")
    lit_candle(doc, "DrawingCandles", "candle", "cluster", (64.0, 0.02 + prop_provenance("table", "small")["bounds"]["max"][1], -8.6), intensity=3.0, light_range=5.5)
    add_prop(doc, "bookcase", "tall", (79.85 - 0.17, 0.02, -8.8), yaw=90.0, name="DrawingBookcase")

    dressed_box(doc, "Bathtub", ("furnishing", "bath"), "copper")
    hanging_lantern(doc, "BathLamp", 3.7)
    add_prop(doc, "stool", "milking", (75.6, 0, 1.3), name="BathStool")
    add_prop(doc, "bucket", "well", (79.4, 0, 3.4), name="BathBucket")
    add_prop(doc, "chest", "travel", (79.5, 0, 6.4), yaw=90.0, name="CloakChest")
    add_prop(doc, "furnishing", "coat_stand", (75.0, 0, 5.75), yaw=30.0, name="CloakStand")
    add_prop(doc, "bench", "long", (77.0, 0, 5.4), name="CloakBench")


# The moon on the ground floor's floors: (name, window: side and place, intensity). A pool of cold light under one window a
# room, against the candles. The dining hall's stays off the west wall: a lit floor behind the garden door would show the
# thief's outline to the watch outside.
GROUND_MOON = (("Hall", "south", 69, 40.0), ("Dining", "north", 59, 36.0), ("Drawing", "north", 78, 34.0),
               ("Kitchen", "west", 8.4, 30.0), ("Cloak", "south", 78, 34.0), ("Bath", "east", 2.5, 26.0), ("BackStairs", "south", 60, 24.0))


def manor_ground_night(doc):
    """The ground floor's cold light, its look and the wet and the dirt of a house after a feast."""
    top = manor.WINDOW[2] + manor.WINDOW[1]
    for name, side, along, intensity in GROUND_MOON:
        axis, line, out = manor.SIDES[side]
        across = round(line - out * (MANOR_FACE + 0.06), 3)
        x, z = (across, along) if axis == "x" else (along, across)
        yaw = {"south": 0, "north": 180, "west": -90, "east": 90}[side]
        doc.add(f"Moon{name}", Transform=transform((x, round(top - 0.1, 3), z), (-52, yaw, 0)),
                SpotLight={"Color": UPPER_MOON["Color"], "Intensity": intensity, "Range": 6.0, "InnerAngle": 12.0, "OuterAngle": 34.0, "CastShadows": False})
    # Candles on the cabinet, above the thief's head: they show the drawing room's far end and leave its floor dark.
    height = prop_provenance("furnishing", "cabinet")["bounds"]["max"][1]
    for index, z in enumerate((-4.55, -3.45)):
        lit_candle(doc, f"CabinetCandle{index + 1}", "candlestick", "table", (79.5, height, z), intensity=0.0 if index else 1.8, light_range=2.8)
    doc.add("GroundFloorLook", Transform=transform((65, 1.9, 0)),
            LookVolume={"HalfExtents": [14.8, 1.9, 9.8], "EdgeFade": 1.2, "Contrast": 1.0, "Vignette": 0.2, "BloomIntensity": 0.07,
                        "SSAOIntensity": 1.6, "SSAODirect": 0.85})
    wet = {"Color": [0.03, 0.028, 0.025], "Strength": 0.3, "Softness": 0.5, "Breakup": 0.5, "NoiseScale": 0.6, "Wetness": 0.6, "Puddles": 0.75}
    for name, x, z, hx, hz in (("KitchenWet", 52.6, 5.6, 1.4, 2.4), ("KitchenSlops", 56.3, 7.6, 1.3, 1.6), ("HallWet", 66, 8.4, 2.2, 1.4),
                               ("BathWet", 76.9, 2.6, 1.6, 1.3)):
        doc.add(name, Transform=transform((x, 0.0, z)), Decal={**wet, "HalfExtents": [hx, 0.06, hz]})


# The library's cases of books: (box of the blockout, model, (x, z), yaw). Four along the north wall, one between the west
# windows, two by the door; each against the wall's skirting.
LIBRARY_CASES = (("Bookcase1", "case_a", (55.25, -9.615), 180.0), ("Bookcase2", "case_b", (57.25, -9.615), 180.0),
                 ("Bookcase3", "case_c", (59.25, -9.615), 180.0), ("Bookcase4", "case_a", (61.25, -9.615), 180.0),
                 ("BookcaseWest1", "case_b", (50.385, -5.0), -90.0),
                 ("Bookcase5", "case_c", (52.1, -0.385), 0.0), ("BookcaseWest2", "case_a", (54.1, -0.385), 0.0))
# The moon by the first floor's windows, the cold side of its light.
UPPER_MOON = {"Color": [0.39, 0.54, 1.0], "Flicker": 0.0, "SourceRadius": 0.5}


def candle_sconce(doc, name, position, yaw, intensity=0.9, light_range=2.4):
    """Two candles on brass arms on a wall (`position`: on the wall's face, the plate's foot), a flame on each and one small
    light between them without a shadow map."""
    x, y, z = position
    turn = math.radians(yaw)
    x, z = round(x - math.sin(turn) * 0.1, 3), round(z - math.cos(turn) * 0.1, 3)
    holder = mesh_only(doc, name, ("sconce", "candles"), (x, y, z), yaw, shadows=False)
    for index, along in enumerate(prop_provenance("sconce", "candles")["parameters"]["arms"]):
        doc.add(f"Flame{index + 1}", holder, Transform=transform((along, sconce.CANDLE_TOP + 0.005, sconce.CANDLE_Z)),
                Flame={"Height": 0.07, "Radius": 0.014, "Intensity": 4.0})
    doc.add("Light", holder, Transform=transform((0, sconce.CANDLE_TOP + 0.08, sconce.CANDLE_Z - 0.08)),
            PointLight={"Color": [1.0, 0.64, 0.32], "Intensity": intensity, "Range": light_range, "Flicker": 0.12, "CastShadows": False,
                        "SourceRadius": 0.35})
    return holder


def carpet(doc, name, centre, size, texture, repeats, y=4.0):
    """A carpet on the first floor: quieter to the feet too."""
    box(doc, name, (centre[0], y + 0.01, centre[1]), (size[0], 0.02, size[1]), SURFACE_COLORS["Carpet"], surface="Carpet",
        mat=tiled_material(texture, 1.0, repeats))
    tagged(doc, name)["Components"]["Mesh"]["CastShadows"] = False


def manor_library(doc):
    """The mayor's library (package 6a): books from wall to wall, his desk and its lamp on a blue carpet, a draught screen
    inside the door that also hides the desk from the corridor, a chair to read in by the window, the town on the wall."""
    y = 4.0
    for name, model, (x, z), yaw in LIBRARY_CASES:
        entity = tagged(doc, name)
        w, h, d = prop_provenance("library", model)["parameters"]["size"]
        entity["Components"]["Transform"] = transform((x, y + h / 2, z), scale=(d, h, w) if abs(yaw) == 90.0 else (w, h, d))
        drawn_elsewhere(entity, MANOR_ALBEDO["books"])
        mesh_only(doc, f"{name}Look", ("library", model), (x, y, z), yaw, shadows=False, variation=0.3)  # flat on the wall
    carpet(doc, "LibraryCarpet", (57.9, -4.9), (4.6, 3.4), "Textures/Rug/rug_1001", (3.4 / 1.7, 4.6 / 1.7))
    dressed_box(doc, "LibraryDesk", ("furnishing", "desk"), "wood_ebony", yaw=180.0)
    add_prop(doc, "chair", "library", (58.1, y + 0.02, -5.62), yaw=172.0, name="LibraryChair")
    # The lamp under its shade: the light hangs just below it, over the desk.
    top = y + 0.8
    lamp_at = (57.3, -4.72)
    holder = mesh_only(doc, "LibraryDeskLamp", ("library", "desk_lamp"), (lamp_at[0], top, lamp_at[1]), 160.0, shadows=False)
    doc.add("Flame", holder, Transform=transform((0, 0.205, 0)), Flame={"Height": 0.07, "Radius": 0.014, "Intensity": 4.0})
    light = tagged(doc, "LibraryLamp")["Components"]
    light["Transform"]["Translation"] = [lamp_at[0], round(top + 0.5, 3), lamp_at[1]]
    light["PointLight"].update({"Color": list(MANOR_CANDLELIGHT), "Intensity": 3.0, "Range": 5.7, "Flicker": 0.08, "SourceRadius": 0.35})
    set_out(doc, "LibraryDeskTop", top, (("book", "stack", 58.78, -4.82, 20), ("book", "lying", 57.05, -4.2, 35), ("candle", "stub", 58.86, -4.3, 0)))
    add_prop(doc, "library", "screen", (57.35, y, -2.3), name="LibraryScreen", variation=0.0)
    # The ladder leans on the cases; the globe in the corner; the reading desk by the east wall, under the town.
    add_prop(doc, "library", "ladder", (61.4, y, -9.04), yaw=180.0, name="LibraryLadder", variation=0.0)
    add_prop(doc, "library", "globe", (63.05, y, -9.0), yaw=25.0, name="LibraryGlobe", variation=0.0)
    add_prop(doc, "library", "reading_desk", (63.3, y, -5.9), yaw=90.0, name="LibraryReadingDesk", variation=0.0)
    # The chair by the window, a small table with candles beside it.
    add_prop(doc, "library", "wing_chair", (51.5, y, -8.45), yaw=-140.0, name="LibraryWingChair", variation=0.0)
    add_prop(doc, "table", "small", (52.95, y, -9.0), yaw=0.0, name="LibraryTable")
    table = y + prop_provenance("table", "small")["bounds"]["max"][1]
    cluster = mesh_only(doc, "LibraryCandles", ("burning", "cluster"), (53.15, table, -9.02), 30.0, shadows=False)
    catacomb_flame(doc, "LibraryCandle", cluster, 0.206, 0.8, 2.6, size=0.06, shadows="high", color=(1.0, 0.62, 0.3), at=(-0.035, 0.02), source=0.35)
    for index, (x, z, height) in enumerate(((0.04, 0.025, 0.136), (0.0, -0.04, 0.086))):
        doc.add(f"LibraryCandleFlame{index + 1}", cluster, Transform=transform((x, height + 0.005, z)),
                Flame={"Height": 0.05, "Radius": 0.015, "Intensity": 4.0})
    set_out(doc, "LibraryTableTop", table, (("book", "open", 52.75, -8.95, 15),))
    # Velvet at the windows; moonlight through the ones to the west.
    for index, z in enumerate((-7.5, -2.5)):
        mesh_only(doc, f"LibraryCurtainWest{index + 1}", ("curtain", "tied"), (50.29, y + 0.42, z), -90.0, shadows=False)
        doc.add(f"LibraryMoon{index + 1}", Transform=transform((50.55, y + 1.85, z)),
                PointLight={**UPPER_MOON, "Intensity": 0.45, "Range": 2.6, "CastShadows": False})
    mesh_only(doc, "LibraryCurtainNorth", ("curtain", "tied"), (53.0, y + 0.42, -9.71), 180.0, shadows=False)
    for name, z in (("LibrarySconce1", -4.85), ("LibrarySconce2", -6.95)):
        candle_sconce(doc, name, (64 - MANOR_FACE, y + 1.5, z), 90.0, intensity=0.6, light_range=2.4)
    # On the bookcases' uprights, above the thief's head: they show the books and leave the floor its shadows.
    for index, x in enumerate((56.25, 60.25)):
        candle_sconce(doc, f"BookcaseSconce{index + 1}", (x, y + 1.95, -9.47), 180.0, intensity=0.8, light_range=2.1)
    candle_sconce(doc, "BookcaseSconce3", (53.1, y + 1.95, -0.53), 0.0, intensity=0.7, light_range=2.2)
    add_picture(doc, "town_map", (64 - MANOR_FACE, y + 1.45, -5.9), yaw=90.0, name="TownMap")
    add_picture(doc, "ancestor_founder", (64 - MANOR_FACE, y + 1.4, -4.15), yaw=90.0, name="FounderPortrait")
    doc.add("LibraryLook", Transform=transform((57.0, y + 2.0, -5.0)),
            LookVolume={"HalfExtents": [6.8, 2.0, 4.8], "EdgeFade": 1.2, "Contrast": 1.0, "BloomIntensity": 0.07, "SSAOIntensity": 1.6, "SSAODirect": 0.85})


def manor_corridor(doc):
    """The first floor's corridor: a red runner from end to end, the lanterns by the library and the bedroom, candles by the
    bedroom's door, the family on the walls. Between the lanterns it stays dark: a thief's way past the guard."""
    y = 4.0
    for lamp_name in ("CorridorLamp1", "CorridorLamp2"):
        hanging_lantern(doc, lamp_name, 8.0)
        tagged(doc, lamp_name)["Components"]["PointLight"].update({"Color": list(MANOR_CANDLELIGHT), "Intensity": 4.2})
    carpet(doc, "CorridorRunner", (65.0, 1.5), (28.4, 1.3), "Textures/Rug/rug_2000", (1.0, 28.4 / 1.3))
    # None by the library's door: whoever looks along from the east would see the thief there against a lit wall.
    for name, x in (("CorridorSconce1", 73.4), ("CorridorSconce2", 78.2)):
        candle_sconce(doc, name, (x, y + 1.5, MANOR_FACE), 180.0, intensity=0.45, light_range=1.9)
    add_picture(doc, "heron_river", (54.4, y + 1.4, MANOR_FACE), yaw=180.0, name="HeronPainting")
    add_picture(doc, "ancestor_lady", (74.45, y + 1.4, MANOR_FACE), yaw=180.0, name="LadyPortrait")
    chest = prop_provenance("chest", "dowry")["bounds"]["max"][2]
    add_prop(doc, "chest", "dowry", (68.6, y, round(MANOR_FACE + 0.026 + chest, 3)), yaw=180.0, name="CorridorChest")
    add_prop(doc, "bench", "long", (64.0, y, 3 - MANOR_FACE - 0.026 - 0.18), name="CorridorBench")
    for index, x in enumerate((50.62, 79.38)):
        add_prop(doc, "planter", "tub", (x, y, 0.62), yaw=70.0 * index, name=f"CorridorPlant{index + 1}")
    doc.add("CorridorWear", Transform=transform((60, y, 3.4)), Decal={"HalfExtents": [1.6, 0.05, 0.7], "Color": [0.04, 0.032, 0.025],
            "Strength": 0.4, "Softness": 0.8, "Breakup": 0.6, "NoiseScale": 0.25})


def by_wall(family, variant, wall, along, gap=0.03):
    """Where a piece stands with its back (+Z) to a wall of the first floor, clear of the skirting: ((x, z), yaw). `wall`:
    (which way the wall lies, the plan's line)."""
    way, line = wall
    depth = prop_provenance(family, variant)["bounds"]["max"][2] + gap + MANOR_FACE
    return {"north": ((along, round(line + depth, 3)), 180.0), "south": ((along, round(line - depth, 3)), 0.0),
            "west": ((round(line + depth, 3), along), -90.0), "east": ((round(line - depth, 3), along), 90.0)}[way]


def stand_by(doc, name, family, variant, wall, along, **options):
    """A prop against a wall (`by_wall`)."""
    (x, z), yaw = by_wall(family, variant, wall, along)
    return add_prop(doc, family, variant, (x, 4.0, z), yaw=yaw, name=name, **options)


def moonlit(doc, name, position, intensity, light_range):
    doc.add(name, Transform=transform(position), PointLight={**UPPER_MOON, "Intensity": intensity, "Range": light_range, "CastShadows": False})


def manor_bedroom(doc):
    """The mayor's bedroom (package 6b): sage paper over panelling, his four-poster with the quilt thrown back, a fire burnt
    down to embers, a table by the window where he sat up late. Light by the bed, by the fire and at the table; the door
    from the corridor and the middle of the room stay dark."""
    y = 4.0
    north, south, west, east = ("north", -10), ("south", 0), ("west", 64), ("east", 80)
    dressed_box(doc, "Nightstand", ("furnishing", "nightstand"), "wood_ebony", yaw=180.0)
    dressed_box(doc, "Wardrobe", ("furnishing", "wardrobe"), "wood_ebony", yaw=90.0)
    carpet(doc, "BedroomCarpet", (75.0, -7.3), (4.4, 3.3), "Textures/Rug/rug_2000", (3.3 / 2.2, 4.4 / 2.2))
    stand_by(doc, "Bed", "chamber", "four_poster", north, 75.0)
    lit_candle(doc, "BedsideStick", "candle", "chamberstick", (73.4, y + 0.6, -8.72), intensity=0.0)
    tagged(doc, "BedsideCandle")["Components"]["PointLight"].update({"Color": list(MANOR_CANDLELIGHT), "Intensity": 3.6, "Range": 5.0, "Flicker": 0.1, "SourceRadius": 0.3})
    foot = prop_provenance("chest", "dowry")["bounds"]["max"][1]
    add_prop(doc, "chest", "dowry", (75.0, y + 0.02, -7.12), yaw=180.0, name="BedroomChest")
    set_out(doc, "BedroomChestTop", y + 0.02 + foot, (("cloth", "blanket_folded", 74.7, -7.12, 8), ("book", "lying", 75.35, -7.1, 40)))
    # The fire has burnt down: a red glow over the hearth and the wardrobe's side.
    stand_by(doc, "BedroomFireplace", "furnishing", "chamber_fireplace", east, -5.7)
    doc.add("BedroomEmbers", Transform=transform((78.95, y + 0.5, -5.7)),
            PointLight={"Color": [1.0, 0.36, 0.12], "Intensity": 4.2, "Range": 5.0, "Flicker": 0.16, "CastShadows": False, "HighShadows": True, "SourceRadius": 0.3})
    mantel = y + 1.35
    set_out(doc, "BedroomMantel", mantel, (("candlestick", "table", 79.66, -6.4, 0), ("tableware", "goblet", 79.62, -5.35, 0)))
    lit_candle(doc, "BedroomMantelCandle", "candlestick", "table", (79.66, mantel, -5.0), intensity=0.9, light_range=2.8)
    stand_by(doc, "BedroomDressingTable", "chamber", "dressing_table", north, 77.95)
    add_prop(doc, "chair", "library", (77.8, y, -8.85), yaw=12.0, name="BedroomDressingChair")
    # By the window the lamp still burns: a bottle, two chairs, the lit window seen from the garden.
    carpet(doc, "BedroomRug", (67.9, -8.0), (3.2, 2.3), "Textures/Rug/rug_1001", (2.3 / 1.7, 3.2 / 1.7))
    add_prop(doc, "table", "small", (67.95, y + 0.02, -8.55), name="BedroomTable")
    table = y + 0.02 + prop_provenance("table", "small")["bounds"]["max"][1]
    lit_candle(doc, "BedroomCandles", "candle", "cluster", (67.75, table, -8.62), intensity=2.8, light_range=4.4)
    set_out(doc, "BedroomTableTop", table, (("bottle", "wine", 68.2, -8.7, 0), ("tableware", "goblet", 68.05, -8.36, 0), ("tableware", "goblet", 67.62, -8.36, 0), ("book", "open", 68.25, -8.42, 200)))
    add_prop(doc, "library", "wing_chair", (66.75, y + 0.02, -8.1), yaw=-120.0, name="BedroomWingChair", variation=0.0)
    add_prop(doc, "chair", "library", (69.0, y + 0.02, -8.2), yaw=70.0, name="BedroomChair")
    stand_by(doc, "BedroomBookcase", "bookcase", "tall", west, -6.1)
    for index, z in enumerate((-4.9, -7.3)):
        candle_sconce(doc, f"BedroomSconce{index + 1}", (64 + MANOR_FACE, y + 1.5, z), -90.0, intensity=0.55, light_range=2.3)
    # Between the table and the bed a draught screen: cover on the way across.
    add_prop(doc, "library", "screen", (71.2, y, -5.6), yaw=78.0, name="BedroomScreen", variation=0.0)
    stand_by(doc, "BedroomCabinet", "furnishing", "cabinet", south, 67.4)
    add_prop(doc, "furnishing", "coat_stand", (64.75, y, -3.5), yaw=30.0, name="BedroomCoatStand")
    for index, x in enumerate((65.0, 68.0, 71.5, 78.0)):
        mesh_only(doc, f"BedroomCurtain{index + 1}", ("curtain", "tied"), (x, y + 0.42, -9.71), 180.0, shadows=False)
    mesh_only(doc, "BedroomCurtainEast", ("curtain", "tied"), (79.71, y + 0.42, -7.5), 90.0, shadows=False)
    moonlit(doc, "BedroomMoon1", (71.5, y + 1.9, -9.2), 0.8, 3.6)
    moonlit(doc, "BedroomMoon2", (79.2, y + 1.9, -7.5), 0.6, 3.0)
    doc.add("BedroomLook", Transform=transform((72.0, y + 2.0, -5.0)),
            LookVolume={"HalfExtents": [7.8, 2.0, 4.8], "EdgeFade": 1.2, "Contrast": 1.0, "BloomIntensity": 0.07, "SSAOIntensity": 1.6, "SSAODirect": 0.85})


def manor_upper_rooms(doc):
    """The first floor's other rooms (package 6b): the maids', with the washing hung to dry; the guest's, where a councillor
    slept off the feast and left in the dark; the bathroom, its tub filled. The maid's way in and out of hers and of the
    bathroom stays clear."""
    y = 4.0
    # The maids' room: two beds under the window, a candle between them.
    south, west, east = ("south", 10), ("west", 50), ("east", 58)
    for name, x in (("MaidBed", 50.72), ("MaidBed2", 53.55)):
        depth = -prop_provenance("bed", "plain")["bounds"]["min"][2]  # a bed's head is at -Z
        add_prop(doc, "bed", "plain", (x, y, round(10 - MANOR_FACE - 0.03 - depth, 3)), yaw=180.0, name=name)
    stand_by(doc, "MaidTable", "table", "small", south, 52.15)
    top = y + prop_provenance("table", "small")["bounds"]["max"][1]
    lit_candle(doc, "MaidStick", "candlestick", "table", (52.5, top, 9.4), intensity=0.0)
    tagged(doc, "MaidCandle")["Components"]["PointLight"].update({"Color": list(MANOR_CANDLELIGHT), "Intensity": 3.0, "Range": 6.5, "Flicker": 0.1, "SourceRadius": 0.3})
    set_out(doc, "MaidTableTop", top, (("pottery", "jug", 52.0, 9.55, 20), ("pottery", "mug", 52.2, 9.3, 60), ("basket", "bread", 51.95, 9.32, 0)))
    stand_by(doc, "MaidChest", "chest", "travel", west, 4.7)
    stand_by(doc, "MaidShelf", "shelf", "low", ("north", 3), 56.5)
    shelf = y + prop_provenance("shelf", "low")["bounds"]["max"][1]
    set_out(doc, "MaidLinen", shelf, (("cloth", "blanket_folded", 56.25, 3.36, 184), ("cloth", "pillow", 56.78, 3.36, 175)))
    add_prop(doc, "chamber", "clothes_horse", (55.9, y, 6.5), yaw=28.0, name="MaidClothesHorse")
    add_prop(doc, "basket", "laundry", (54.9, y, 7.3), yaw=15.0, name="MaidBasket")
    stand_by(doc, "MaidWorkTable", "table", "kitchen", east, 8.2)
    top = y + prop_provenance("table", "kitchen")["bounds"]["max"][1]
    set_out(doc, "MaidIroning", top, (("cloth", "blanket_folded", 57.4, 7.85, 90), ("cloth", "blanket_folded", 57.42, 8.6, 96), ("candle", "stub", 57.2, 8.25, 0)))
    add_prop(doc, "bucket", "washtub", (56.6, y, 9.3), name="MaidWashtub")
    add_prop(doc, "stool", "milking", (52.3, y, 8.4), yaw=20.0, name="MaidStool")

    # The guest's room: moonlight only.
    west, east = ("west", 62), ("east", 70)
    carpet(doc, "GuestCarpet", (66.0, 6.7), (3.0, 2.2), "Textures/Rug/rug_1001", (2.2 / 1.7, 3.0 / 1.7))
    depth = -prop_provenance("bed", "grand")["bounds"]["min"][2]
    add_prop(doc, "bed", "grand", (66.0, y, round(10 - MANOR_FACE - 0.03 - depth, 3)), yaw=180.0, name="GuestBed")
    stand_by(doc, "GuestNightstand", "furnishing", "nightstand", south, 64.75)
    set_out(doc, "GuestNightstandTop", y + 0.6, (("candle", "stub", 64.65, 9.6, 0), ("bottle", "wine", 64.9, 9.5, 0), ("tableware", "goblet", 64.7, 9.4, 0)))
    add_prop(doc, "chest", "travel", (66.35, y + 0.02, 7.3), yaw=170.0, name="GuestChest")
    set_out(doc, "GuestChestTop", y + 0.02 + prop_provenance("chest", "travel")["bounds"]["max"][1], (("book", "lying", 66.5, 7.3, 30),))
    stand_by(doc, "GuestWashstand", "chamber", "washstand", east, 6.3)
    stand_by(doc, "GuestCabinet", "furnishing", "cabinet", west, 6.2)
    add_prop(doc, "library", "wing_chair", (68.75, y, 8.75), yaw=40.0, name="GuestWingChair", variation=0.0)
    add_prop(doc, "furnishing", "coat_stand", (69.2, y, 3.9), yaw=60.0, name="GuestCoatStand")
    for index, x in enumerate((63.0, 69.0)):
        mesh_only(doc, f"GuestCurtain{index + 1}", ("curtain", "tied"), (x, y + 0.42, 9.71), 0.0, shadows=False)
        moonlit(doc, f"GuestMoon{index + 1}", (x, y + 1.9, 9.0), 2.0, 5.5)

    # The bathroom: a candle by the tub, its light in the window.
    west, east = ("west", 74), ("east", 80)
    dressed_box(doc, "UpperBathtub", ("furnishing", "bath"), "copper", yaw=90.0)
    add_prop(doc, "stool", "tavern", (77.65, y, 9.4), name="UpperBathStool")
    lit_candle(doc, "UpperBathCandle", "candle", "chamberstick", (77.65, y + prop_provenance("stool", "tavern")["bounds"]["max"][1], 9.4), intensity=2.6, light_range=5.0)
    stand_by(doc, "UpperBathWashstand", "chamber", "washstand", east, 5.3)
    stand_by(doc, "UpperBathBench", "bench", "short", west, 6.6)
    set_out(doc, "UpperBathTowels", y + prop_provenance("bench", "short")["bounds"]["max"][1], (("cloth", "blanket_folded", by_wall("bench", "short", west, 6.6)[0][0], 6.45, 90),))
    add_prop(doc, "chamber", "clothes_horse", (75.55, y, 8.6), yaw=62.0, name="UpperBathTowelHorse")
    for index, (x, z) in enumerate(((77.75, 8.0), (77.5, 8.45))):
        add_prop(doc, "bucket", "well", (x, y, z), yaw=50.0 * index, name=f"UpperBathBucket{index + 1}")
    moonlit(doc, "UpperBathMoon", (79.2, y + 1.9, 7.5), 0.8, 3.6)


# How the kit dresses the manor's fronts: shutters at most windows, few closed; ivy where the wall is bare.
MANOR_DRESSING_RULES = facade_kit.Rules(seed=21, shutters=0.75, closed=0.3, hanging=0, window_boxes=0.35, door_plants=1.0, ivy=0.75, pipes=1.0, weeds=0.35)
MANOR_PIPES = {"south": (61.5, 73.5), "north": (56.0, 71.5), "west": (5.0,), "east": (-4.5, 5.0)}
MANOR_KEEP_CLEAR = {"south": (("ground", 55.6, 0.3), ("ground", 64.3, 0.3), ("ground", 67.7, 0.3), ("foot", 52.4, 0.5), ("foot", 51.1, 0.9), ("foot", 58.6, 1.1),
                              ("ground", 52.4, 0.4))}


def manor_facades():
    """The manor's four fronts for the facade kit: along x (south, north) or z, its corners at the house's."""
    sizes = {}
    for family, variants in (("ivy", ("patch", "tall", "corner")), ("planter", ("pot", "tub", "window_box")), ("weeds", ("tuft", "tuft_dry"))):
        for variant in variants:
            bounds = prop_provenance(family, variant)["bounds"]
            sizes[(family, variant)] = max(-bounds["min"][0], bounds["max"][0])
    for state in ("open", "closed"):  # one pair of leaves for both storeys: their windows are one size
        bounds = prop_provenance("shutter", f"manor_{state}")["bounds"]
        sizes[("shutter", f"ground_{state}")] = sizes[("shutter", f"upper_{state}")] = max(-bounds["min"][0], bounds["max"][0])
    facades = []
    for side, (axis, line, _) in manor.SIDES.items():
        start, end = (manor.HOUSE[0], manor.HOUSE[2]) if axis == "z" else (manor.HOUSE[1], manor.HOUSE[3])
        openings = [facade_kit.Opening("door", facade_kit.GROUND, s, width) for s, width, _ in manor.holes_on(axis, line, manor.GROUND_OPENINGS)]
        for storey, name in enumerate((facade_kit.GROUND, facade_kit.UPPER)):
            openings += [facade_kit.Opening("window", name, s, manor.WINDOW[0], lit=(side, storey, s) in manor.LIT) for s in manor.WINDOWS[side][storey]]
        fixtures = [facade_kit.Fixture(storey, centre, half) for storey, centre, half in MANOR_KEEP_CLEAR.get(side, ())]
        facades.append(facade_kit.Facade(side, start - MANOR_FACE, end + MANOR_FACE, openings, fixtures, list(MANOR_PIPES[side])))
    return facades, sizes


def manor_fronts(doc):
    """The lamps by the doors and what the facade kit hangs on the fronts and stands at their feet."""
    iron = material((0.05, 0.05, 0.055), roughness=0.5, metallic=0.7)
    p = prop_provenance("bracket", "lantern")["parameters"]
    for name in ("KitchenDoorLamp", "FrontDoorLamp1", "FrontDoorLamp2"):
        place = tagged(doc, name)["Components"]["Transform"]["Translation"]
        z = 10 + MANOR_FACE + (0.08 if name.startswith("Front") else 0.0) + p["wall"]
        add_prop(doc, "bracket", "lantern", (place[0], round(place[1] - p["light"][1], 3), round(z, 3)), yaw=180.0, name=f"{name}Bracket", shadows=False)
        place[2] = round(z - p["light"][2], 3)
        doc.add(f"{name}Soot", Transform=transform((place[0], place[1] + 0.7, 10 + MANOR_FACE)), Decal={**TAVERN_SOOT, "HalfExtents": [0.35, 0.6, 0.15], "Strength": 0.7})
    facades, sizes = manor_facades()
    counts = {}
    for piece in facade_kit.dress(facades, MANOR_DRESSING_RULES, sizes):
        axis, line, out = manor.SIDES[piece.facade]
        yaw = MANOR_YAW[piece.facade]
        index = counts[piece.kind] = counts.get(piece.kind, 0) + 1

        def at(off, y):
            across = round(line + out * (MANOR_FACE + off), 3)
            return (piece.along, y, across) if axis == "z" else (across, y, piece.along)

        name = f"Manor{piece.kind.title().replace('_', '')}{index}"
        if piece.kind == "shutter":
            sill = manor.WINDOW[2] + (4.0 if piece.storey == facade_kit.UPPER else 0.0)
            mesh_only(doc, name, ("shutter", f"manor_{piece.variant.split('_')[1]}"), at(0.085, sill), yaw, shadows=False, variation=0.7)
        elif piece.kind == "window_box":
            mesh_only(doc, name, ("planter", "window_box"), at(0.2, 0.62), yaw, shadows=False)
        elif piece.kind == "planter":
            add_prop(doc, "planter", piece.variant, at(piece.offset + 0.08, 0.0), yaw=31.0 * index, name=name, shadows=False)
        elif piece.kind == "ivy":
            mesh_only(doc, name, ("ivy", piece.variant), at(0.09, 0.0), yaw, shadows=False, variation=1.0)
        elif piece.kind == "pipe":
            doc.add(name, Transform=transform(at(0.13, 3.9), scale=(0.09, 7.6, 0.09)), Mesh={"Mesh": "builtin:cylinder", "CastShadows": False}, Material=iron)
        elif piece.kind == "weeds":
            mesh_only(doc, name, ("weeds", piece.variant), at(piece.offset + 0.05, 0.0), (97.0 * index) % 360, shadows=False)


def grounds_wall(doc, name, centre, size):
    """A garden wall in modules of mossy rubble (manor_grounds), a pier at each joint, a coping of single stones; the box
    stays as what stops bodies and eyes."""
    along_x = size[0] > size[2]
    length = max(size[0], size[2])
    drawn_elsewhere(tagged(doc, name), MANOR_ALBEDO["garden_rubble"])
    count = max(1, round(length / manor_grounds.MODULE))
    step = length / count
    # Its face towards the house.
    yaw = (0.0 if centre[2] > 0 else 180.0) if along_x else (90.0 if centre[0] > 65 else -90.0)
    for n in range(count):
        along = (centre[0] if along_x else centre[2]) - length / 2 + step * (n + 0.5)
        at = (along, 0, centre[2]) if along_x else (centre[0], 0, along)
        mesh_only(doc, f"{name}_{n + 1}", ("manor_grounds", f"wall_{'abc'[(n + len(name)) % 3]}"), tuple(round(c, 4) for c in at), yaw, variation=0.5,
                  shadows=name in ("GroundsWallWest", "GroundsWallNorth"),  # the others' moon shadows fall outside the grounds
                  stretch=round(step / manor_grounds.MODULE, 4))


MANOR_LOOT = {"SilverPlate": ("plate", 0), "FeastGoblet": ("goblet", 0), "Snuffbox": ("snuffbox", 180), "Candelabrum": ("candelabrum", 90),
              "JewelBox": ("jewel_box", 180), "SignetRing": ("ring", 30), "GraveRing": ("ring", 0), "Ledger": ("ledger", 200), "Inkwell": ("inkwell", 0),
              "Purse": ("purse", 0), "BedroomKey": ("key", 0), "GardenKey": ("key", 0)}


def dress_loot(doc):
    """The blockout's loot and bells as PropGen's models (family `loot`), each where its shape was and as big: the hands
    find the same thing in the same place."""
    for entity in list(doc.entities):
        components = entity["Components"]
        found = MANOR_LOOT.get(re.sub(r"\d+$", "", components["Tag"]["Tag"]))
        if found and components.get("Script", {}).get("Script") == "Scripts/Loot.lua":
            variant, yaw = found
            place = components["Transform"]
            size, place["Scale"] = place["Scale"], [1, 1, 1]
            shape = components.get("BoxCollider", {"HalfExtents": [0.5] * 3})
            half = [h * c for h, c in zip(shape["HalfExtents"], size)]
            centre = [o * c for o, c in zip(shape.get("Offset", [0, 0, 0]), size)]
            if variant == "key" and size[1] < size[2]:  # lying down: its shank along Z
                place["Translation"][2] = round(place["Translation"][2] - size[2] / 2, 4)
                place["Rotation"] = [90, 0, 0]
                half, centre = [half[0], half[2], half[1]], [centre[0], centre[2] + size[2] / 2, -centre[1]]
            else:
                place["Translation"][1] = round(place["Translation"][1] - size[1] / 2, 4)
                place["Rotation"] = [0, yaw, 0]
                half = half[::-1] if yaw == 90 else half
                centre[1] += size[1] / 2
            components["Mesh"] = {"Mesh": f"{PROPS}/loot/loot_{variant}.glb", "CastShadows": False}
            del components["Material"]
            if "BoxCollider" in components:
                components["BoxCollider"] = {"HalfExtents": [round(h, 4) for h in half], "Offset": [round(c, 4) for c in centre]}
    for name, variant in (("Bell", "bell"), ("CartBell", "hand_bell")):
        bell = tagged(doc, name)
        doc.entities[:] = [e for e in doc.entities if not (e.get("Parent") == bell["ID"] and "Mesh" in e["Components"])]
        bell["Components"]["Mesh"] = {"Mesh": f"{PROPS}/loot/loot_{variant}.glb"}


def slice_grounds(doc):
    """The garden and the yard with their final look: cobbles gone muddy, a paved way to the front door, the vines on their
    wires, clipped hedges round the fountain, stone walls and an oak gate."""
    for entity in doc.entities:
        name = entity["Components"]["Tag"]["Tag"]
        size = entity["Components"].get("Transform", {}).get("Scale")
        if re.match(r"Ground\d+$", name):
            entity["Components"]["Material"] = tiled_material("Textures/MuddyCobbles/muddy_cobbles_1002", 1.6, (size[2] / 2.4, size[0] / 2.4), 0.02)
        elif re.match(r"GardenSoil\d+$", name):
            entity["Components"]["Material"] = tiled_material("Textures/Grass/grass_1001", 0.9, (size[2] / 2.5, size[0] / 2.5))
        elif name == "LaneOutside":
            entity["Components"]["Material"] = tiled_material("Textures/MuddyCobbles/muddy_cobbles_1002", 1.1, (size[2] / 2.4, size[0] / 2.4))
    # The ruined well house over the tunnel's mouth.
    for name, variant, yaw in (("WellHouseNorth", "well_side", 0.0), ("WellHouseSouth", "well_side", 180.0), ("WellHouseWest", "well_end", 90.0)):
        wall = tagged(doc, name)
        x, _, z = wall["Components"]["Transform"]["Translation"]
        drawn_elsewhere(wall, MANOR_ALBEDO["garden_rubble"])
        mesh_only(doc, f"{name}Look", ("manor_grounds", variant), (x, 0, z), yaw)
    for wall in ("GroundsWallWest", "GroundsWallNorth", "GroundsWallEast", "GroundsWallSouthA", "GroundsWallSouthB"):
        place = tagged(doc, wall)["Components"]["Transform"]
        grounds_wall(doc, wall, place["Translation"], place["Scale"])
    vines = [e["Components"]["Tag"]["Tag"] for e in doc.entities if re.match(r"Vines\d+_\d$", e["Components"]["Tag"]["Tag"])]
    for index, name in enumerate(vines):
        dressed_box(doc, name, ("garden", "vines"), "leaves", yaw=180.0 * (index % 2), variation=0.6)
    for index in range(4):
        dressed_box(doc, f"Hedge{index + 1}", ("garden", "hedge"), "leaves", yaw=180.0 * (index % 2), variation=0.4)
    fountain = add_prop(doc, "garden", "fountain", (78, 0, 20), name="Fountain")
    doc.set_component(fountain, "Surface", dict(SURFACES["Stone"]))
    # The way from the front door to the gate, flags laid in the cobbles; the kitchen door's step.
    for name, (x, z), (sx, sz) in (("FrontPath", (66, 12.6), (4.4, 4.7)), ("KitchenStep", (54, 10.75), (2.0, 1.1)), ("GardenStep", (49.3, -5), (1.1, 2.0))):
        doc.add(name, Transform=transform((x, 0.006, z), scale=(sx, 0.012, sz)), Mesh={"Mesh": "builtin:cube", "CastShadows": False},
                Material=tiled_material("Textures/StoneFloor/stone_floor_1000", 1.4, (sz / 2.0, sx / 2.0), 0.015))
    # The gate: oak leaves between stone piers, a lantern on each.
    for name, side in (("GateLeft", 1), ("GateRight", -1)):
        hinge = tagged(doc, name)["ID"]
        leaf = next(e for e in doc.entities if e.get("Parent") == hinge)["Components"]
        leaf["Transform"] = transform((side * 0.99, 0, 0))
        leaf["Mesh"] = {"Mesh": f"{PROPS}/garden/garden_gate_leaf.glb"}
        leaf["BoxCollider"] = {"HalfExtents": [0.99, 1.75, 0.06], "Offset": [0, 1.75, 0]}
        del leaf["Material"]
    p = prop_provenance("bracket", "lantern")["parameters"]
    for index, x in enumerate((73.6, 78.4)):
        box(doc, f"GatePier{index + 1}", (x, 2.25, 30.2), (0.7, 4.5, 0.7), (0.3, 0.3, 0.3), surface="Stone")
        dressed_box(doc, f"GatePier{index + 1}", ("manor_grounds", "gate_pier"), "grounds_dressed")
        light = f"GateLamp{index + 1}"
        doc.entities[:] = [e for e in doc.entities if not (e.get("Parent") == tagged(doc, light)["ID"] and e["Components"]["Tag"]["Tag"] == "Glow")]
        place = tagged(doc, light)["Components"]["Transform"]["Translation"]
        pivot = 30.2 - 0.35 - p["wall"]
        add_prop(doc, "bracket", "lantern", (x, round(place[1] - p["light"][1], 3), round(pivot, 3)), name=f"{light}Bracket", shadows=False)
        place[0], place[2] = x, round(pivot + p["light"][2], 3)
    garden_cover(doc)
    # By the kitchen door: what the cellar sent up and the cart has not taken.
    for index, (family, variant, x, y, z, yaw) in enumerate((
            ("barrel", "wine", 50.75, 0, 10.62, 0), ("barrel", "wine", 51.5, 0, 10.6, 70), ("crate", "large", 58.3, 0, 10.62, 4), ("crate", "small", 59.05, 0, 10.5, -8),
            ("crate", "small", 58.2, 0.722, 10.6, 14), ("barrel", "water", 48.9, 0, 9.6, 0))):
        add_prop(doc, family, variant, (x, y, z), yaw=yaw, name=f"Yard{index + 1}_{variant}")
    # Ivy over the garden's walls.
    for index, (x, z, yaw, variant) in enumerate(((22.23, -14, -90, "patch"), (22.23, 9, -90, "tall"), (22.23, 13.5, -90, "patch"), (62, 29.97, 0, "patch"),
                                                   (66.5, 29.97, 0, "tall"), (86.5, 29.97, 0, "patch"), (89.97, 17, 90, "patch"), (89.97, 23, 90, "tall"), (89.97, 4, 90, "patch"))):
        mesh_only(doc, f"WallIvy{index + 1}", ("ivy", variant), (x, 0, z), yaw, shadows=False, variation=1.0)
    mud = {"Color": [0.05, 0.036, 0.022], "Strength": 0.75, "Softness": 0.7, "Breakup": 0.6, "NoiseScale": 0.5, "Wetness": 0.75}
    for index, (x, z, hx, hz, yaw) in enumerate(((58.2, 13.2, 3.4, 1.5, 0), (66.5, 17.5, 4.0, 1.1, -32), (73.0, 22.5, 3.2, 1.1, -52), (76.0, 27.5, 1.3, 2.4, 0),
                                                 (54, 12.4, 1.2, 1.2, 0), (48.0, -5, 1.0, 2.6, 0), (47.5, 6, 0.9, 4.0, 0), (47.5, -11.5, 0.9, 3.0, 0))):
        doc.add(f"YardMud{index + 1}", Transform=transform((x, 0, z), (0, yaw, 0)), Decal={**mud, "HalfExtents": [hx, 0.08, hz]})
    # Rain standing in the hollows: round the fountain, under the rain pipes, on the way to the gate and before the garden door.
    wet = {"Color": [0.03, 0.03, 0.032], "Strength": 0.35, "Softness": 0.5, "Breakup": 0.5, "NoiseScale": 0.7, "Wetness": 0.7, "Puddles": 0.8}
    for index, (x, z, hx, hz) in enumerate(((78.0, 20.0, 3.4, 3.4), (61.8, 12.2, 1.8, 1.6), (73.2, 13.4, 2.4, 2.6), (70.0, 24.5, 3.4, 2.2), (52.5, 17.5, 2.6, 3.0),
                                            (47.6, 1.5, 1.3, 2.6), (47.4, -8.2, 1.3, 2.0))):
        doc.add(f"YardWet{index + 1}", Transform=transform((x, 0, z)), Decal={**wet, "HalfExtents": [hx, 0.07, hz]})


# What a crouching thief hides behind on the way from the tunnel to the garden door while the garden's guard comes up his
# beat from the south (x = 47.5): low walls, (name, (x, z), length along X). The beat itself stays open, 1.8 m wide.
GARDEN_WALLS = (("GardenWallVines", (45.75, -2.0), 1.5), ("GardenWallDoor", (49.05, -3.2), 1.4))
GARDEN_WALL_HEIGHT = 1.25


def garden_cover(doc):
    """Low garden walls on both sides of the guard's beat by the garden door, a rain barrel at the vines' end."""
    for name, (x, z), length in GARDEN_WALLS:
        box(doc, name, (x, GARDEN_WALL_HEIGHT / 2, z), (length, GARDEN_WALL_HEIGHT, 0.3), (0.3, 0.3, 0.3), surface="Stone")
        dressed_box(doc, name, ("manor_grounds", "low_wall"), "garden_rubble", stretch=round(length / 1.45, 4))
        # The coping, 10 cm more to hide behind.
        box(doc, f"{name}Coping", (x, GARDEN_WALL_HEIGHT + 0.05, z), (length + 0.08, 0.1, 0.42), (0.3, 0.3, 0.3), surface="Stone")
        drawn_elsewhere(tagged(doc, f"{name}Coping"), MANOR_ALBEDO["grounds_dressed"])
    add_prop(doc, "barrel", "water", (45.5, 0, -1.5), yaw=40, name="GardenRainBarrel")


def slice_garden(doc):
    """Between the tunnel's mouth and the manor: a strip of the vineyard (cover for a crouching thief) and the grounds'
    walls with the gate."""
    c = M1_COLOURS
    slab(doc, "GardenSoil", (22.2, -21, 45, 21), 0.02, 0.02, SURFACE_COLORS["Grass"], holes=((31.7, -5.3, 38, -2.7),),
         surface="Grass")
    for row in range(19):
        z = -18 + row * 2
        if abs(z) < 1.5:
            continue
        for segment, (x0, x1) in enumerate(((25, 30), (40, 45))):
            if segment == 1 and -6 < z < -2:
                continue  # the way from the well house to the garden door
            box(doc, f"Vines{row + 1}_{segment + 1}", ((x0 + x1) / 2, 0.7, z), (x1 - x0, 1.4, 0.35), c["vine"], roughness=1.0)
    box(doc, "GroundsWallWest", (22, 2, 0), (0.4, 4, 60.8), c["rock"])
    box(doc, "GroundsWallNorth", (56, 2, -30.2), (68.4, 4, 0.4), c["rock"])
    box(doc, "GroundsWallEast", (90.2, 2, 0), (0.4, 4, 60.8), c["rock"])
    box(doc, "GroundsWallSouthA", (48, 2, 30.2), (52, 4, 0.4), c["rock"])
    box(doc, "GroundsWallSouthB", (84, 2, 30.2), (12, 4, 0.4), c["rock"])
    # The gate's two leaves, opened for the cart; the lane outside is only there to be seen.
    for name, hinge, side in (("GateLeft", 74, 1), ("GateRight", 78, -1)):
        leaf = doc.add(name, Transform=transform((hinge, 0, 30.2)), Script={"Script": "Scripts/World/Gate.lua",
                                                                         "Properties": {"open_angle": -100.0 * side}})
        doc.add("Leaf", leaf, Transform=transform((side * 0.99, 1.75, 0), scale=(1.98, 3.5, 0.12)), Mesh={"Mesh": "builtin:cube"},
                Material=material(c["iron"], roughness=0.6, metallic=0.6), BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]},
                RigidBody={"Type": "Kinematic"})
    box(doc, "LaneOutside", (75.5, -0.02, 45.5), (31, 0.02, 29), c["street"], collider=False)
    lamp(doc, "GateLamp1", (73.4, 3.0, 29.6), intensity=9.0, light_range=10.0)
    lamp(doc, "GateLamp2", (78.6, 3.0, 29.6), intensity=9.0, light_range=10.0)


# The way the cart is pushed: along the house front, past the fountain, to the gate's threshold.
CART_START, CART_ROUTE = (60.0, 0.0, 12.9), ((66.0, 0, 17.0), (72.6, 0, 21.0), (75.6, 0, 25.0), (76.0, 0, 29.4))


def slice_cart(doc):
    """The leftovers cart by the kitchen's back door, its bell, and the way it is pushed out (Scripts/World/Cart.lua)."""
    provenance = prop_provenance("cart", "leftovers")
    tray = provenance["collision"][0]
    names = []
    for index, point in enumerate(CART_ROUTE):
        names.append(f"CartRoute{index + 1}")
        doc.add(names[-1], Transform=transform(point))
    doc.add("LeftoversCart", Transform=transform(CART_START, (0, -90, 0)),
            Mesh={"Mesh": f"{PROPS}/cart/{provenance['files']['lod0']}", "CastShadows": True},
            Surface={"Material": "Wood", "NoiseModifier": SURFACES["Wood"]["NoiseModifier"]},
            BoxCollider={"HalfExtents": tray["half_extents"], "Offset": tray["center"]}, RigidBody={"Type": "Kinematic"},
            Script={"Script": "Scripts/World/Cart.lua", "Properties": {"route": ",".join(names), "gate": "GateLeft,GateRight"}})
    bell = add_cart_bell(doc, (52.4, 0, 10.8))
    doc.set_component(bell, "Script", {"Script": "Scripts/World/CartBell.lua"})
    # Wider than the post, so the thief's crosshair finds it easily.
    doc.set_component(bell, "BoxCollider", {"HalfExtents": [0.22, 1.1, 0.22], "Offset": [0, 1.1, 0]})


def slice_keys(doc, guards):
    """Keys to the manor's two locked doors; without them the thief picks the locks. The garden door's hung in the crypt,
    on the sarcophagus by the loop's start; the bedroom's on the upstairs guard's belt."""
    for door, key, label in (("GardenDoor", "GardenKey", "gardener's key"), ("BedroomDoor", "BedroomKey", "bedroom key")):
        entity = next(e for e in doc.entities if e["Components"]["Tag"]["Tag"] == door)
        entity["Components"]["Script"]["Properties"].update({"key": key, "key_label": label})
    iron = (0.4, 0.36, 0.28)
    add_loot(doc, "GardenKey", (-8.0 + SLICE_CATACOMBS_X, -2.985, -1.3), (0.05, 0.02, 0.16), "gardener's key", 0, color=iron,
             mesh="builtin:cube", item="GardenKey")
    add_loot(doc, "BedroomKey", (-0.22, 0.95, 0.12), (0.04, 0.14, 0.02), "bedroom key", 0, color=iron, mesh="builtin:cube",
             parent=guards["UpperGuard"], item="BedroomKey", pickpocket=True)


def slice_checkpoints(doc):
    """Where a caught thief starts again (Scripts/Mission/Checkpoint.lua): the garden, once inside the house by whichever
    door, and with the ledger in his hands. Before them it is the scene's start, the crypt."""
    for name, label, center, size in (("CheckpointGarden", "the garden", (31, 0, 0), (17.6, 3.5, 60)),
                                      ("CheckpointHouse", "inside the manor", (65, 0, 0), (28.4, 8, 18.4))):
        doc.add(name, Transform=transform(center, scale=size),
                Script={"Script": "Scripts/World/Checkpoint.lua", "Properties": {"label": label}})
    doc.add("CheckpointLedger", Transform=transform(),
            Script={"Script": "Scripts/World/Checkpoint.lua", "Properties": {"label": "the ledger", "item": "Ledger"}})


GROUNDS_MOON = 0.2


def build_mayors_manor():
    doc = Document("PenumbraScene")
    # The moon stands over the vineyard: it rakes the garden front and the north one, and lays a shadow behind every row of vines.
    add_environment(doc, moon=GROUNDS_MOON, moon_rotation=(-34, -128, 0))
    start = (-16.8 + SLICE_CATACOMBS_X, -3.95, -4.75)  # at the foot of the way down from the street
    doc.add("Camera", Transform=transform((start[0], -2.4, start[2])), Camera={"VerticalFOV": 65.0, "NearClip": 0.05, "FarClip": 300.0})
    slab(doc, "Ground", (-6, -34, 91, 31), 0.0, 1.0, M1_COLOURS["street"], holes=((32, -4.85, 38, -3.15),))
    shifted_east(doc, SLICE_CATACOMBS_X, lambda: (slice_catacombs(doc), m1_well_house(doc, textured=True)))
    # The sexton's door he came in by: shut behind him.
    add_prop(doc, "door", "house", (-17.8 + SLICE_CATACOMBS_X, -4.0, -4.75), yaw=-90.0, name="CryptDoor")
    slice_garden(doc)
    slice_manor(doc)
    slice_cart(doc)
    slice_grounds(doc)
    scene = {"catch_scene": SLICE_MANOR}
    # He starts at the loop's far side: the thief has time to look about him.
    beat = ((7, -4, -28), (-7, -4, -28), (-8, -4, -10), (-8, -4, -4), (7, -4, -4))
    shifted_east(doc, SLICE_CATACOMBS_X, lambda: (m1_crypt_watch(doc, (7, -3.95, -12), beat, scene),
                                                    m1_crypt_loot(doc, ring=(-9.565, -3.484, -16.5))))  # on the niche's ledge
    watchman = next(e for e in doc.entities if e["Components"]["Tag"]["Tag"] == "CryptWatch")
    descendants = {watchman["ID"]}
    for entity in doc.entities:  # a child always follows its parent
        if entity.get("Parent") in descendants:
            descendants.add(entity["ID"])
            if "SpotLight" in entity["Components"]:
                entity["Components"]["SpotLight"].update(CRYPT_LANTERN)
    # The reliquary as it looks (tomb_reliquary, its pivot at its base); its collision stays the blockout's box.
    reliquary = next(e for e in doc.entities if e["Components"]["Tag"]["Tag"] == "Reliquary")["Components"]
    reliquary["Transform"] = transform((-9 + SLICE_CATACOMBS_X, -2.0, -31.42), (0, 180, 0))
    reliquary["Mesh"]["Mesh"] = f"{PROPS}/tomb/tomb_reliquary.glb"
    reliquary["BoxCollider"] = {"HalfExtents": [0.175, 0.15, 0.125], "Offset": [0, 0.15, 0]}
    del reliquary["Material"]
    guards = m1_manor_people(doc, scene)
    # The scullion's place is a step nearer the hearth: round the table by the fire is the shorter way, out and back,
    # and its dark side is left to the thief (in the blockout that was the navigation mesh's luck).
    tagged(doc, "WP_Scullion1")["Components"]["Transform"]["Translation"] = [54.3, 0, 2]
    m1_manor_loot(doc)
    # Under the dressing table's mirror: on the wardrobe, over its edge, no hand reached it from the floor.
    tagged(doc, "JewelBox")["Components"]["Transform"]["Translation"] = [77.95, 4.0 + 0.76 + 0.1, -9.46]
    add_purse(doc, guards["HallGuard"], 75)
    add_purse(doc, guards["UpperGuard"], 75)
    slice_keys(doc, guards)
    # Small things in the dark: a hand's width to aim at, not the two centimetres they are thick.
    for name, reach in (("GardenKey", (0.2, 0.08, 0.28)), ("GraveRing", (0.2, 0.1, 0.2))):
        small = next(e for e in doc.entities if e["Components"]["Tag"]["Tag"] == name)["Components"]
        size = small["Transform"]["Scale"]
        small["BoxCollider"] = {"HalfExtents": [round(r / 2 / s, 3) for r, s in zip(reach, size)],
                                "Offset": [0, round((reach[1] - size[1]) / 2 / size[1], 3), 0]}  # it still lies on what it lies on
    for name, center, half in (("CatacombsFogClear", (18, -2.5, -17), (21, 2.5, 16)), ("ManorFogClear", (65, 4, 0), (15.5, 5, 10.5))):
        doc.add(name, Transform=transform(center), FogVolume={"Mode": "Clear", "HalfExtents": list(half), "EdgeFade": 1.0})
    doc.add("Navigation", Transform=transform(), NavMesh={})
    add_player(doc, start, yaw=-90)
    doc.add("Goal", Transform=transform((12 + SLICE_CATACOMBS_X, -2.5, -4.0)), BoxCollider={"HalfExtents": [1.0, 1.5, 1.0]},
            RigidBody={"Type": "Static", "IsTrigger": True}, Script={"Script": "Scripts/Goal.lua", "Properties": {"remind": False}})
    doc.add("Mission", Transform=transform(), Script={"Script": "Scripts/MissionControl.lua",
                                                       "Properties": {"mission": SLICE_MISSION, "scene": SLICE_MANOR}})
    slice_checkpoints(doc)
    dress_loot(doc)
    slice_story(doc)
    doc.add("Ambience", Transform=transform((40, 3, 0)),
            AudioSource={"Clip": "Audio/Wind.wav", "Loop": True, "PlayOnStart": True, "Spatial": False, "Volume": 0.2})
    doc.save(SLICE_MANOR)


# --------------------------------------------------------------------------------------------
# The stress test (A8, docs/research/StressTest.md): the first mission's blockout filled to the density the finished
# map is expected to have (MissionOne.md: 1,500-2,500 pieces of architecture, 1,500-3,000 props, 150-250 lights): the
# architecture's detail as plain boxes, the props PropGen's models (LOD0, as the engine draws them today), each its own
# entity. Every engine package for the big map (instancing, light
# culling, LOD, room-bounded lights) is measured on it before and after, along the same playtester route. The added
# pieces have no colliders, so the navmesh, the patrols and the route stay those of the blockout.
# --------------------------------------------------------------------------------------------

STRESS_SCENE = "Scenes/Stress.pscene"
# Where props and candles go: (x0, z0, x1, z1), floor height, props, candles. Rooms, the streets' edges, the vineyard.
STRESS_AREAS = (
    ((-107.5, -19.5, -94.5, -8.5), 0.0, 160, 10),   # the tavern
    ((-27.5, -5.5, -4.5, 5.5), 0.0, 150, 24),       # the church
    ((-11.6, -7.6, -4.4, -0.4), -4.0, 60, 4),       # the crypt
    ((-11.6, -31.6, -2.4, -24.4), -4.0, 80, 6),     # the ossuary
    ((50.3, -9.7, 61.7, -0.3), 0.0, 110, 8),        # dining hall
    ((62.3, -9.7, 79.7, -0.3), 0.0, 130, 8),        # drawing room
    ((50.3, 0.3, 57.7, 9.7), 0.0, 120, 5),          # kitchen
    ((62.3, 0.3, 69.7, 9.7), 0.0, 50, 4),           # hall (beside the stairs)
    ((74.3, 0.3, 79.7, 9.7), 0.0, 50, 3),           # bathroom and cloakroom
    ((50.3, -9.7, 63.7, -0.3), 4.0, 160, 6),        # library
    ((64.3, -9.7, 79.7, -0.3), 4.0, 110, 6),        # bedroom
    ((50.3, 3.3, 57.7, 9.7), 4.0, 50, 3),           # maid's room
    ((62.3, 3.3, 69.7, 9.7), 4.0, 50, 3),           # guest room
    ((74.3, 3.3, 79.7, 9.7), 4.0, 40, 2),           # upstairs bathroom
    ((-92, -7.9, -40, -7.0), 0.0, 180, 8),          # the main street's north edge
    ((-108, 1.0, -44, 1.9), 0.0, 180, 8),           # its south edge
    ((-94, -31.9, -44, -31.0), 0.0, 120, 5),        # the back lane
    ((-90, 25.0, -44, 25.9), 0.0, 100, 4),          # the south lane
    ((-44, -16, -28, 16), 0.0, 120, 8),             # the square
    ((-27.5, -29.5, -1.5, -6.5), 0.0, 120, 6),      # the churchyard
    ((5, -19, 43, 19), 0.0, 260, 0),                # the vineyard
    ((50, 10.5, 66, 22), 0.0, 100, 4),              # the kitchen yard
)
STRESS_COLOURS = ((0.32, 0.22, 0.13), (0.45, 0.42, 0.38), (0.2, 0.25, 0.3), (0.5, 0.45, 0.3), (0.3, 0.1, 0.08), (0.6, 0.6, 0.58),
                  (0.15, 0.2, 0.1))


def stress_architecture(doc, rng):
    """Detail on the blockout's walls and houses, as the modular kit will have it: a skirting and a cornice on both
    faces of every wall, pilasters, window frames on two storeys and a cornice on the houses, posts along the vines."""
    count = 0
    for entity in list(doc.entities):
        name = entity["Components"]["Tag"]["Tag"]
        if "Parent" in entity or "Transform" not in entity["Components"]:
            continue
        t = entity["Components"]["Transform"]
        (x, y, z), (sx, sy, sz) = t["Translation"], t["Scale"]
        if "Wall" in name and sy >= 2.5 and min(sx, sz) <= 0.5:
            along_x = sx >= sz
            length = sx if along_x else sz
            if length < 0.5:
                continue
            for side in (-1, 1):
                offset = (sz if along_x else sx) / 2 + 0.04
                for height, thickness in ((y - sy / 2 + 0.1, 0.2), (y + sy / 2 - 0.15, 0.3)):
                    position = (x, height, z + side * offset) if along_x else (x + side * offset, height, z)
                    size = (length, thickness, 0.08) if along_x else (0.08, thickness, length)
                    doc.add(f"Trim{count}", Transform=transform(position, scale=size), Mesh={"Mesh": "builtin:cube", "CastShadows": False},
                            Material=material(STRESS_COLOURS[count % 3], roughness=0.8))
                    count += 1
        elif name.startswith("House") and name[5:].isdigit():
            for side in (-1, 1):
                for along_x in (True, False):
                    length = sx if along_x else sz
                    face = (z + side * (sz / 2 + 0.08)) if along_x else (x + side * (sx / 2 + 0.08))
                    steps = int(length // 2.5)
                    for i in range(steps + 1):
                        u = (x - sx / 2 if along_x else z - sz / 2) + i * length / max(steps, 1)
                        position = (u, sy / 2, face) if along_x else (face, sy / 2, u)
                        size = (0.3, sy, 0.16) if along_x else (0.16, sy, 0.3)
                        doc.add(f"Pilaster{count}", Transform=transform(position, scale=size), Mesh={"Mesh": "builtin:cube"},
                                Material=material(STRESS_COLOURS[1], roughness=0.9))
                        count += 1
                        if i == steps:
                            continue
                        for storey in (2.0, 5.0):  # a window frame in the bay, on each storey
                            middle = u + length / max(steps, 1) / 2
                            position = (middle, storey, face) if along_x else (face, storey, middle)
                            size = (0.9, 1.3, 0.1) if along_x else (0.1, 1.3, 0.9)
                            doc.add(f"WindowFrame{count}", Transform=transform(position, scale=size),
                                    Mesh={"Mesh": "builtin:cube", "CastShadows": False}, Material=material(STRESS_COLOURS[0]))
                            count += 1
                    position = (x, sy - 0.2, face) if along_x else (face, sy - 0.2, z)
                    size = (length, 0.4, 0.3) if along_x else (0.3, 0.4, length)
                    doc.add(f"Cornice{count}", Transform=transform(position, scale=size), Mesh={"Mesh": "builtin:cube"},
                            Material=material(STRESS_COLOURS[1], roughness=0.9))
                    count += 1
        elif name.startswith("Vines"):
            for i in range(int(sx // 2.5) + 1):
                doc.add(f"VinePost{count}", Transform=transform((x - sx / 2 + i * 2.5, 0.9, z), scale=(0.08, 1.8, 0.08)),
                        Mesh={"Mesh": "builtin:cylinder", "CastShadows": False}, Material=material(STRESS_COLOURS[0]))
                count += 1
    return count


STRESS_FAMILIES = ("barrel", "basket", "bed", "bench", "book", "bookcase", "bottle", "bucket", "candle", "candlestick",
                   "chair", "chest", "cloth", "crate", "cutlery", "pottery", "sack", "shelf", "stool", "table", "tableware",
                   "tool", "weapon", "wine_rack")


def stress_models():
    """Every PropGen variant of the clutter families, with its footprint: (family, variant, size)."""
    models = []
    for family in STRESS_FAMILIES:
        for path in sorted((ASSETS / PROPS / family).glob(f"{family}_*.json")):
            provenance = json.loads(path.read_text(encoding="utf-8"))
            low, high = provenance["bounds"]["min"], provenance["bounds"]["max"]
            models.append((family, provenance["variant"], max(high[i] - low[i] for i in range(3))))
    return models


# Furniture the small props and candles stand on: (family, variant), its top's height and half size from the provenance.
STRESS_SURFACES = (("table", "kitchen"), ("table", "small"), ("table", "feast"), ("chest", "travel"), ("chest", "dowry"),
                   ("shelf", "low"), ("bookcase", "low"), ("bench", "long"), ("wine_rack", "barrel"))
STRESS_ON_SURFACE = 4  # small props on each piece of furniture


def stress_prop(doc, name, family, variant, position, yaw, shadows):
    provenance = prop_provenance(family, variant)
    doc.add(name, Transform=transform(position, (0, yaw, 0)),
            Mesh={"Mesh": f"{PROPS}/{family}/{provenance['files']['lod0']}", "CastShadows": shadows})


def on_surface(centre, yaw, local):
    """A point on a piece of furniture turned by `yaw` degrees: `local` is (x, z) in its own frame."""
    angle = math.radians(yaw)
    x, z = local
    return centre[0] + x * math.cos(angle) + z * math.sin(angle), centre[1] - x * math.sin(angle) + z * math.cos(angle)


def solid_boxes(doc):
    """World-space boxes (low, high) of the scene's box colliders, on the scene's own entities or one level under a prop
    turned about Y: where no candle flame may sit (LevelTests: no lamp in or on a solid body)."""
    by_id = {entity["ID"]: entity for entity in doc.entities}
    boxes = []
    for entity in doc.entities:
        collider = entity["Components"].get("BoxCollider")
        if not collider or "Transform" not in entity["Components"]:
            continue
        t = entity["Components"]["Transform"]
        centre, scale = list(t["Translation"]), t["Scale"]
        half = [collider["HalfExtents"][i] * abs(scale[i]) for i in range(3)]
        parent = by_id.get(entity.get("Parent"))
        if parent:
            pt = parent["Components"]["Transform"]
            yaw = math.radians(pt["Rotation"][1])
            x, z = centre[0], centre[2]
            centre = [pt["Translation"][0] + x * math.cos(yaw) + z * math.sin(yaw), pt["Translation"][1] + centre[1],
                      pt["Translation"][2] - x * math.sin(yaw) + z * math.cos(yaw)]
            reach = math.hypot(half[0], half[2])  # turned: the box's footprint at any angle
            half = [reach, half[1], reach]
        boxes.append(([centre[i] - half[i] for i in range(3)], [centre[i] + half[i] for i in range(3)]))
    return boxes


def in_solid(boxes, point, clearance=0.08):
    return any(all(low[i] - clearance <= point[i] <= high[i] + clearance for i in range(3)) for low, high in boxes)


def stress_props(doc, rng):
    """PropGen's props and candles over STRESS_AREAS, everything standing on something: about two thirds on the floor,
    the rest (the small ones) on tables, chests, low shelves and benches placed among them, and every candle on a piece
    of furniture or on a pricket candlestick. They have no colliders (as the finished map's clutter), so the navmesh
    stays the blockout's."""
    models = stress_models()
    small = [model for model in models if model[2] < 0.45 and model[0] not in ("candle", "candlestick")]
    surfaces = []
    for family, variant in STRESS_SURFACES:
        bounds = prop_provenance(family, variant)["bounds"]
        surfaces.append((family, variant, bounds["max"][1], (bounds["max"][0] - 0.06, bounds["max"][2] - 0.06)))
    solids = solid_boxes(doc)
    props = lamps = 0
    for (x0, z0, x1, z1), floor, count, candles in STRESS_AREAS:
        placed = []  # this area's furniture: (top's world height, centre, yaw, half size)
        target = count
        while target > 0:
            x, z = rng.uniform(x0, x1), rng.uniform(z0, z1)
            yaw = rng.choice((0.0, 90.0, 180.0, 270.0)) + rng.uniform(-8, 8)
            if rng.random() < 0.35 / STRESS_ON_SURFACE * 1.6 and x1 - x0 > 2 and z1 - z0 > 2:
                family, variant, top, half = rng.choice(surfaces)
                stress_prop(doc, f"Prop{props}", family, variant, (x, floor, z), yaw, True)
                props += 1
                target -= 1
                placed.append((floor + top, (x, z), yaw, half))
                for _ in range(min(STRESS_ON_SURFACE, target)):
                    family, variant, _size = rng.choice(small)
                    px, pz = on_surface((x, z), yaw, (rng.uniform(-half[0], half[0]), rng.uniform(-half[1], half[1])))
                    stress_prop(doc, f"Prop{props}", family, variant, (px, floor + top, pz), rng.uniform(0, 360), False)
                    props += 1
                    target -= 1
            else:
                family, variant, size = rng.choice([model for model in models if model[0] not in ("candle", "candlestick")])
                stress_prop(doc, f"Prop{props}", family, variant, (x, floor, z), rng.uniform(0, 360), size > 0.3)
                props += 1
                target -= 1
        for _ in range(candles):
            while True:  # a flame clear of the level's solid bodies (a mission table, a wall)
                if placed and rng.random() < 0.7:  # a candle on a piece of furniture, its flame just above the wick
                    top, centre, yaw, half = rng.choice(placed)
                    x, z = on_surface(centre, yaw, (rng.uniform(-half[0], half[0]), rng.uniform(-half[1], half[1])))
                    holder = rng.choice(("chamberstick", "cluster", "stub"))
                    flame = top + prop_provenance("candle", holder)["bounds"]["max"][1] + 0.03
                    base, family = top, "candle"
                else:  # a pricket candlestick standing on the floor
                    x, z = rng.uniform(x0, x1), rng.uniform(z0, z1)
                    holder, flame, base, family = "pricket", floor + 1.52, floor, "candlestick"
                if not in_solid(solids, (x, flame, z)):
                    break
            stress_prop(doc, f"CandleHolder{lamps}", family, holder, (x, base, z), rng.uniform(0, 360), family == "candlestick")
            light = lamp(doc, f"Candle{lamps}", (x, flame, z), intensity=rng.uniform(2.0, 4.0), light_range=rng.uniform(4.0, 6.0),
                         glow=False)
            doc.add("Flame", light, Transform=transform((0, 0, 0), scale=(0.02, 0.045, 0.02)), Mesh={"Mesh": "builtin:sphere", "CastShadows": False},
                    Material=material((1.0, 0.85, 0.6), emissive=8.0, emissive_color=(1.0, 0.8, 0.55)))
            lamps += 1
    return props, lamps


def build_stress():
    doc = mission1_document()
    rng = random.Random(2026)
    pieces = stress_architecture(doc, rng)
    props, lamps = stress_props(doc, rng)
    doc.save(STRESS_SCENE)
    return pieces, props, lamps


# --------------------------------------------------------------------------------------------
# Props (Tools/PropGen): generated models with their provenance beside them. add_prop places one with its collision
# boxes (children with BoxColliders, from the provenance); the prop lab shows every family under the game's light.
# --------------------------------------------------------------------------------------------

PROPS = "Models/Props"


def prop_provenance(family, variant):
    with open(ASSETS / PROPS / family / f"{family}_{variant}.json", encoding="utf-8") as f:
        return json.load(f)


# How much each copy of a family differs from the others in shade and warmth by where it stands (MeshComponent::Variation):
# movables and growing things most, furniture less, the building's own pieces (walls, doors, stairs) and what glows or
# is iron not at all, since a seam between two wall pieces of different shades would show.
PROP_VARIATION = {"crate": 1.0, "basket": 1.0, "sack": 1.0, "pottery": 1.0, "book": 1.0, "ivy": 1.0, "weeds": 1.0,
                  "barrel": 0.8, "cask": 0.8, "bucket": 0.8, "chair": 0.8, "stool": 0.8, "planter": 0.8,
                  "bench": 0.7, "shutter": 0.7, "chest": 0.6, "table": 0.6, "tankard": 0.6, "bottle": 0.6,
                  "tableware": 0.6, "cloth": 0.6, "bed": 0.6, "shelf": 0.5, "bookcase": 0.5, "wine_rack": 0.5,
                  "timber": 0.5, "beam": 0.4}


# Props lower than this cast no shadow map shadow by default: a mug, a plate or a book lying down is grounded by its
# contact shadow (EnvironmentComponent::ContactShadowLength) and ambient occlusion, and drawing it into every lamp's
# shadow map costs more than it shows.
SMALL_PROP_HEIGHT = 0.15


def add_prop(doc, family, variant, position, yaw=0.0, name=None, parent=None, shadows=None, variation=None):
    """A generated prop standing at `position` (its pivot is the middle of its base), turned by `yaw` degrees; its copies
    vary by `variation` (default: its family's in PROP_VARIATION). It casts shadows unless `shadows` is False or, by
    default, it is lower than SMALL_PROP_HEIGHT."""
    provenance = prop_provenance(family, variant)
    if shadows is None:
        bounds = provenance["bounds"]
        shadows = bounds["max"][1] - bounds["min"][1] >= SMALL_PROP_HEIGHT
    mesh = {"Mesh": f"{PROPS}/{family}/{provenance['files']['lod0']}", "CastShadows": shadows}
    variation = PROP_VARIATION.get(family, 0.0) if variation is None else variation
    if variation:
        mesh["Variation"] = variation
    prop = doc.add(name or f"{family}_{variant}", parent, Transform=transform(position, (0, yaw, 0)),
                   Mesh=mesh,
                   Surface={"Material": "Wood", "NoiseModifier": SURFACES["Wood"]["NoiseModifier"]})
    for index, box_ in enumerate(provenance["collision"]):
        doc.add(f"Collider{index}", prop, Transform=transform(box_["center"]), BoxCollider={"HalfExtents": box_["half_extents"]})
    return prop


# The game's final pictures (ArtStudio, Textures/Pictures) and the frame each hangs in (Tools/PropGen frame).
PICTURE_FRAMES = {"mayor_portrait": "portrait_gilt", "manor_vineyard": "landscape_dark", "feast_still_life": "painting_oak",
                  "town_map": "landscape_dark", "ancestor_founder": "portrait_gilt", "ancestor_lady": "portrait_gilt", "heron_river": "painting_oak"}


def add_picture(doc, picture, position, yaw=0.0, name=None, parent=None):
    """A framed picture on a wall: `position` is the middle of the frame's bottom edge on the wall's face, `yaw` turns
    the frame's front (-Z) towards the room. The frame is a PropGen prop; the picture is a thin canvas in its opening,
    the opening's size (the frame's `canvas`) and the picture's shape the same."""
    variant = PICTURE_FRAMES[picture]
    provenance = prop_provenance("frame", variant)
    width, height = provenance["parameters"]["canvas"]
    rail = provenance["parameters"]["rail"]
    back = provenance["bounds"]["max"][2]  # the back board's face, against the wall
    # The frame's pivot sits half its depth off the wall (2 mm more, so the back does not flicker in the wall).
    yaw_rad = math.radians(yaw)
    off = back + 0.002
    x, y, z = position
    frame = add_prop(doc, "frame", variant, (round(x - math.sin(yaw_rad) * off, 4), y, round(z - math.cos(yaw_rad) * off, 4)),
                     yaw=yaw, name=name or f"Picture_{picture}", parent=parent, shadows=False)
    canvas = material((1, 1, 1), roughness=0.9)
    canvas["AlbedoTexture"] = f"Textures/Pictures/{picture}.png"
    doc.add("Canvas", frame, Transform=transform((0, round(rail + height / 2, 4), round(back - 0.0095, 4)), scale=(width, height, 0.002)),
            Mesh={"Mesh": "builtin:cube", "CastShadows": False}, Material=canvas)
    return frame


PROP_LAB_ROWS = [("door", ["house", "cellar", "leaf", "inner", "inner_back", "inner_dark"]), ("shelf", ["kitchen", "cellar", "low"]),
                 ("wine_rack", ["wall", "barrel"]), ("crate", ["small", "large", "long", "banded"]),
                 ("barrel", ["wine", "water", "keg"]), ("chest", ["travel", "strongbox", "dowry"]),
                 ("table", ["kitchen", "small", "feast"]), ("chair", ["plain", "slatted", "library"]),
                 ("stool", ["milking", "tavern"]), ("bench", ["short", "long"]),
                 ("pottery", ["jug", "mug", "bowl", "storage_jar"]), ("bucket", ["well", "washtub"]),
                 ("candlestick", ["table", "pricket"]),
                 ("library", ["case_a", "case_b", "case_c", "ladder"]),
                 ("library", ["wing_chair", "globe", "reading_desk", "screen", "desk_lamp"]),
                 ("chamber", ["four_poster", "dressing_table", "washstand", "clothes_horse"]),
                 ("taproom", ["dresser", "larder", "herbs", "pot"]),
                 ("furnishing", ["chamber_fireplace"])]
PROP_LAB_ROW = 2.2  # metres between rows, back (-Z) to front


def build_prop_lab():
    doc = Document("PenumbraScene")
    add_environment(doc, ambient=0.05, map_intensity=0.35, fog=0.004, moon=0.25)
    depth = PROP_LAB_ROW * (len(PROP_LAB_ROWS) - 1)
    doc.add("Camera", Transform=transform((0, 4.0, depth / 2 + 5), (-22, 0, 0)), Camera={"VerticalFOV": 60.0, "NearClip": 0.05, "FarClip": 200.0})
    kit = -depth / 2 - 6  # the architecture kit's corner, behind the rows
    floor_size = (24, 1, depth + 22)
    box(doc, "Floor", (0, -0.5, -7.5), floor_size, (0.3, 0.3, 0.3), surface="Stone",
        mat=tiled_material("Textures/StoneFloor/stone_floor_1000", 1.0, (floor_size[2] / 2, floor_size[0] / 2)))
    for row, (family, variants) in enumerate(PROP_LAB_ROWS):
        z = round(-depth / 2 + row * PROP_LAB_ROW, 3)
        widths = [prop_provenance(family, v)["bounds"]["max"][0] - prop_provenance(family, v)["bounds"]["min"][0] for v in variants]
        total = sum(widths) + 0.8 * (len(variants) - 1)
        x = -total / 2
        for variant, width in zip(variants, widths):
            add_prop(doc, family, variant, (round(x + width / 2, 3), 0, z), variation=0.0)  # as made, for the verdicts
            x += width + 0.8
    # The kit: a stone street front (a wall, a doorway, a window, a short wall), a plaster house end turned towards
    # it, timber in front, a storey flight and a cellar flight.
    back = round(kit - 4, 3)
    for name, x in (("stone_4m", -5.0), ("stone_door", -1.0), ("stone_window", 2.0), ("stone_2m", 4.0)):
        add_prop(doc, "wall", name, (x, 0, back), name=f"Kit_{name}")
    add_prop(doc, "wall", "plaster_4m", (-7.15, 0, back + 2.15), yaw=90, name="Kit_plaster_4m")
    add_prop(doc, "wall", "plaster_window", (-7.15, 0, back + 5.15), yaw=90, name="Kit_plaster_window")
    add_prop(doc, "beam", "post_braced", (2.0, 0, back + 2.5), name="Kit_post_braced", variation=0.0)
    add_prop(doc, "beam", "post", (-3.0, 0, back + 2.5), name="Kit_post", variation=0.0)
    add_prop(doc, "beam", "ceiling_4m", (-0.5, 3.6, back + 2.5), name="Kit_beam", variation=0.0)
    add_prop(doc, "beam", "ceiling_6m", (-4.0, 0, back + 4.5), name="Kit_beam_long", variation=0.0)
    add_prop(doc, "stairs", "storey", (8.5, 0, round(kit + 0.5, 3)), yaw=180, name="Kit_stairs_storey")
    add_prop(doc, "stairs", "cellar", (6.2, 0, round(kit + 1.5, 3)), yaw=180, name="Kit_stairs_cellar")
    add_prop(doc, "stairs", "short", (-1.0, 0, back + 0.95), yaw=180, name="Kit_stairs_short")
    lamp(doc, "KitLamp1", (-3.0, 3.0, back + 1.2), intensity=14.0, light_range=9.0)
    lamp(doc, "KitLamp2", (4.0, 3.0, back + 1.2), intensity=14.0, light_range=9.0)
    lamps = [(x, round(z, 3)) for z in (-depth / 3, 0, depth / 3) for x in (-4.5, 4.5)]
    for index, (x, z) in enumerate(lamps):
        lamp(doc, f"Lamp{index + 1}", (x, 3.2, z), intensity=14.0, light_range=9.0)
    add_architecture_court(doc)
    add_clutter_corner(doc)
    add_bedchamber(doc)
    add_tavern_corner(doc)
    doc.save("Scenes/PropLab.pscene")


# The prop lab's clutter corner (props part 2, R3), west of the rows: a feast table laid with pewter, bottles, cutlery
# and candles, a small table with books, bookcases along the back, baskets and tools at the front.
CLUTTER_X = -22.0


def add_clutter_corner(doc):
    x0 = CLUTTER_X
    box(doc, "ClutterFloor", (x0, -0.5, -2.0), (12, 1, 14), (0.3, 0.3, 0.3), surface="Stone",
        mat=tiled_material("Textures/StoneFloor/stone_floor_1000", 1.0, (7, 6)))
    for name, x in (("tall", -2.2), ("tall_empty", -1.1), ("low", 0.1)):
        add_prop(doc, "bookcase", name, (x0 + x, 0, -6.0), yaw=180, name=f"Clutter_bookcase_{name}")
    top = prop_provenance("bookcase", "low")["bounds"]["max"][1]
    add_prop(doc, "book", "standing", (x0 + 0.3, top, -6.0), yaw=180, name="Clutter_book_standing")
    table = prop_provenance("table", "feast")["bounds"]["max"][1]
    tx, tz = x0, -3.0
    add_prop(doc, "table", "feast", (tx, 0, tz), name="Clutter_table")
    laid = [("tableware", "plate", -0.9, 0.22, 0), ("tableware", "plate", -0.3, 0.22, 0), ("tableware", "plate", 0.3, 0.22, 0),
            ("tableware", "trencher", 0.9, 0.22, 0), ("tableware", "goblet", -0.9, -0.05, 0), ("tableware", "goblet", 0.3, -0.05, 0),
            ("cutlery", "knife", -0.6, 0.25, 90), ("cutlery", "spoon", 0.0, 0.25, 90), ("tableware", "platter", -0.1, -0.2, 0),
            ("bottle", "wine", 0.6, -0.15, 0), ("bottle", "squat", 0.75, -0.25, 0), ("bottle", "tall", 0.5, -0.3, 0),
            ("candle", "cluster", -0.55, -0.25, 0), ("cutlery", "ladle", 1.05, -0.2, 30)]
    for family, variant, x, z, yaw in laid:
        add_prop(doc, family, variant, (round(tx + x, 3), table, round(tz + z, 3)), yaw=yaw,
                 name=f"Clutter_{family}_{variant}_{round(x * 10)}")
    small = prop_provenance("table", "small")["bounds"]["max"][1]
    sx, sz = x0 + 3.2, -3.0
    add_prop(doc, "table", "small", (sx, 0, sz), name="Clutter_table_small")
    for variant, x, z, yaw in (("open", -0.15, 0.05, 0), ("stack", 0.28, -0.1, 0), ("lying", 0.25, 0.15, 20)):
        add_prop(doc, "book", variant, (round(sx + x, 3), small, round(sz + z, 3)), yaw=yaw, name=f"Clutter_book_{variant}")
    for variant, x in (("chamberstick", -0.35), ("stub", 0.0)):
        add_prop(doc, "candle", variant, (round(sx + x, 3), small, round(sz - 0.2, 3)), name=f"Clutter_candle_{variant}")
    for variant, x in (("round", -3.5), ("laundry", -2.6), ("bread", -1.6)):
        add_prop(doc, "basket", variant, (x0 + x, 0, 0.5), name=f"Clutter_basket_{variant}")
    for variant, x in (("broom", 0.5), ("spade", 1.1), ("pitchfork", 1.7), ("hoe", 2.3)):
        add_prop(doc, "tool", variant, (x0 + x, 0, 0.5), name=f"Clutter_tool_{variant}")
    for index, (x, z) in enumerate(((-1.5, -4.5), (2.0, -2.0), (-1.0, 1.0))):
        lamp(doc, f"ClutterLamp{index + 1}", (x0 + x, 2.6, z), intensity=10.0, light_range=8.0)


# The prop lab's bedchamber (props part 2, R4), south of the clutter corner: beds against a plaster wall with
# curtains at its window, a dowry chest with a folded blanket, a rug, tables under their cloths, and sacks.
BEDCHAMBER_Z = 5.4  # the back wall's middle


def add_bedchamber(doc):
    x0, wall = CLUTTER_X, BEDCHAMBER_Z
    box(doc, "BedchamberFloor", (x0, -0.5, 10.0), (12, 1, 10), (0.3, 0.3, 0.3), surface="Wood",
        mat=tiled_material("Textures/Planks/planks_1000", 1.0, (5, 6)))
    for name, x in (("plaster_4m", -4.0), ("plaster_window", -1.0), ("plaster_4m", 2.0), ("plaster_window", 5.0)):
        add_prop(doc, "wall", name, (x0 + x, 0, wall), name=f"Bedchamber_{name}_{round(x)}")
    front = wall + 0.15  # the wall's room side; the beds' heads and the curtains' rods against it

    def at_wall(family, variant, x, gap=0.01, yaw=0.0):
        depth = prop_provenance(family, variant)["bounds"]["max"][2]
        add_prop(doc, family, variant, (x0 + x, 0, round(front + gap + depth, 3)), yaw=yaw, name=f"Bedchamber_{family}_{variant}")

    at_wall("bed", "grand", -4.0)
    at_wall("bed", "plain", 0.7)
    at_wall("bed", "pallet", 5.0)
    # The window's curtains (their fronts face -Z, so turned to face the room): one hanging, one tied back.
    at_wall("curtain", "window", -1.75, gap=0.06, yaw=180)
    at_wall("curtain", "tied", -0.25, gap=0.06, yaw=180)
    at_wall("curtain", "doorway", 2.6, gap=0.06, yaw=180)
    foot = front + prop_provenance("bed", "grand")["bounds"]["max"][2] * 2
    chest = prop_provenance("chest", "dowry")["bounds"]["max"]
    add_prop(doc, "chest", "dowry", (x0 - 4.0, 0, round(foot + 0.1 + chest[2], 3)), name="Bedchamber_chest")
    add_prop(doc, "cloth", "blanket_folded", (x0 - 4.25, chest[1], round(foot + 0.1 + chest[2], 3)), yaw=8,
             name="Bedchamber_blanket_folded")
    add_prop(doc, "cloth", "pillow", (x0 - 3.7, chest[1], round(foot + 0.1 + chest[2], 3)), yaw=-6, name="Bedchamber_pillow")
    add_prop(doc, "cloth", "rug", (x0 - 4.0, 0, round(foot + 1.6, 3)), name="Bedchamber_rug")
    for table, x in (("feast", -2.0), ("kitchen", 2.5)):
        add_prop(doc, "table", table, (x0 + x, 0, 12.5), name=f"Bedchamber_table_{table}")
        add_prop(doc, "cloth", f"tablecloth_{table}", (x0 + x, 0, 12.5), name=f"Bedchamber_tablecloth_{table}")
    top = prop_provenance("cloth", "tablecloth_kitchen")["bounds"]["max"][1]
    add_prop(doc, "pottery", "jug", (x0 + 2.2, top, 12.4), name="Bedchamber_jug")
    add_prop(doc, "tableware", "plate", (x0 + 2.8, top, 12.6), name="Bedchamber_plate")
    for variant, x, z, yaw in (("grain", 4.6, 9.0, 0), ("flour", 5.2, 9.3, 30), ("open", 4.9, 9.9, -20)):
        add_prop(doc, "sack", variant, (x0 + x, 0, z), yaw=yaw, name=f"Bedchamber_sack_{variant}")
    # The pictures on the wall, their fronts turned to the room: above the grand bed and the plain one.
    for picture, x, y in (("mayor_portrait", -4.55, 1.4), ("feast_still_life", -3.45, 1.45), ("manor_vineyard", 1.0, 1.35)):
        add_picture(doc, picture, (x0 + x, y, front), yaw=180, name=f"Bedchamber_picture_{picture}")
    for index, (x, z) in enumerate(((-3.5, 8.0), (1.5, 8.0), (0.0, 12.0))):
        lamp(doc, f"BedchamberLamp{index + 1}", (x0 + x, 2.6, z), intensity=10.0, light_range=8.0)


# The prop lab's architecture court (props part 2, R2), east of the rows: the arches in a row at the back, a ribbed
# vault on two walls and the other vaults, columns, a gabled roof put together from its pieces (two gables, two
# slopes, the ridge), the fences, and the floors laid flat at the front.
COURT_X = 22.0
ROOF_PITCH = math.radians(40.0)  # Tools/PropGen/families/roof.py


TAVERN_CORNER = (22.0, 20.0)  # the tavern's props (south of the court): the back wall's middle is 3 m behind this


def add_tavern_corner(doc):
    """The tavern's props as they will stand (the tavern brief, docs/research/TavernBrief.md): a plaster wall with
    torches in their sconces, the great cask against it behind the bar, the bar with the small cask and tankards on
    it, the still in the corner and the stove, on boards."""
    x0, z0 = TAVERN_CORNER
    wall = z0 - 3.0
    box(doc, "TavernFloor", (x0, -0.5, z0), (12, 1, 9), (0.3, 0.3, 0.3), surface="Wood",
        mat=tiled_material("Textures/Planks/planks_1002", 1.0, (4.5, 6)))
    for name, x in (("plaster_4m", -4.0), ("plaster_4m", 0.0), ("plaster_4m", 4.0)):
        add_prop(doc, "wall", name, (x0 + x, 0, wall), name=f"Tavern_wall_{round(x)}")
    face = wall + 0.15
    # The great cask against the wall, the bar in front of it (customers on +Z: the bar turned round).
    cask = prop_provenance("cask", "great")["bounds"]
    add_prop(doc, "cask", "great", (x0 - 1.0, 0, round(face + cask["max"][2] + 0.05, 3)), yaw=180, name="Tavern_cask_great")
    bar_z = round(face + 2.4, 3)
    add_prop(doc, "bar", "counter", (x0 - 0.8, 0, bar_z), yaw=180, name="Tavern_bar")
    top = prop_provenance("bar", "counter")["bounds"]["max"][1]
    add_prop(doc, "cask", "bar", (x0 - 1.9, top, bar_z), yaw=180, name="Tavern_cask_bar")
    for variant, x, z, yaw in (("wood", -0.6, 0.15, 30), ("pewter", -0.2, 0.05, 160), ("wood", 0.4, 0.2, -50)):
        add_prop(doc, "tankard", variant, (round(x0 - 0.8 + x, 3), top, round(bar_z + z, 3)), yaw=yaw,
                 name=f"Tavern_tankard_{variant}_{round(x * 10)}")
    # The still in the corner, the stove beside it, both facing the room.
    add_prop(doc, "still", "copper", (x0 + 3.6, 0, round(face + 0.7, 3)), yaw=180, name="Tavern_still")
    add_prop(doc, "stove", "box", (x0 + 1.6, 0, round(face + 0.45, 3)), yaw=180, name="Tavern_stove")
    # Torches in their sconces on the wall, lit; an empty sconce between them.
    for k, x in enumerate((-4.6, 2.6)):
        # The torch's own light would throw its head's shadow down the wall: the sconce casts none.
        sconce = add_prop(doc, "sconce", "torch", (x0 + x, 1.5, round(face + 0.13, 3)), name=f"Tavern_sconce_{k}", shadows=False)
        doc.add("Flame", sconce, Transform=transform((0, 0.84, 0.2)), Flame={"Height": 0.38, "Radius": 0.08, "Intensity": 4.0},
                PointLight={"Color": [1.0, 0.55, 0.25], "Intensity": 7.0, "Range": 7.0, "Flicker": 0.18, "CastShadows": True})
    add_prop(doc, "sconce", "empty", (x0 - 2.4, 1.5, round(face + 0.13, 3)), name="Tavern_sconce_empty")
    lamp(doc, "Tavern_stove_glow", (x0 + 1.6, 0.45, round(face + 0.95, 3)), intensity=1.5, light_range=3.0,
         colour=(1.0, 0.45, 0.15), glow=False, shadows=False)


def add_architecture_court(doc):
    x0 = COURT_X
    box(doc, "CourtFloor", (x0, -0.5, -3.0), (22, 1, 32), (0.3, 0.3, 0.3), surface="Stone",
        mat=tiled_material("Textures/StoneFloor/stone_floor_1000", 1.0, (16, 11)))
    for name, x in (("round", -5.0), ("pointed", 0.0), ("passage", 5.0)):
        add_prop(doc, "arch", name, (x0 + x, 0, -15.0), name=f"Court_arch_{name}")
    # A ribbed vault on two stone walls 3 m apart (the vault's bed on the walls' tops), and the others on the floor.
    for side in (-1, 1):
        add_prop(doc, "wall", "stone_4m", (x0 - 5.0 + side * 1.65, 0, -7.0), yaw=90, name=f"Court_vault_wall{side + 1}")
    add_prop(doc, "vault", "barrel_ribbed", (x0 - 5.0, 4.0, -7.0), name="Court_vault_ribbed")
    add_prop(doc, "vault", "barrel", (x0 + 1.0, 0, -7.0), name="Court_vault_barrel")
    add_prop(doc, "vault", "crypt", (x0 + 6.0, 0, -7.0), name="Court_vault_crypt")
    for name, x in (("round", -8.0), ("crypt", -6.5), ("pier", -5.0)):
        add_prop(doc, "column", name, (x0 + x, 0, 0.0), name=f"Court_column_{name}")
    # The roof: gables 4 m apart (a slope's width), the slopes on their bargeboards, the ridge's cap over the slopes'
    # top edges. Numbers from roof.py: rafters 0.14 and shingles 0.05 deep, bargeboards 0.16, slopes 4 m long.
    roof_x, roof_z = x0 + 3.0, 0.0
    depth, run = 0.19, 4.0
    eave = -(run * math.cos(ROOF_PITCH) - depth * math.sin(ROOF_PITCH)) / 2   # the slope's eave, in its own Z
    reach = -eave - run * math.cos(ROOF_PITCH)                                   # its pivot from the ridge, across
    lift = (3.0 - run * math.cos(ROOF_PITCH)) * math.tan(ROOF_PITCH) + 0.16 / math.cos(ROOF_PITCH)
    for side in (-1, 1):
        add_prop(doc, "roof", "gable", (roof_x, 0, roof_z + side * 2.0), name=f"Court_gable{side + 1}")
        add_prop(doc, "roof", "slope", (round(roof_x - side * reach, 4), round(lift, 4), roof_z), yaw=-90 * side,
                 name=f"Court_slope{side + 1}")
    top = lift + run * math.sin(ROOF_PITCH) + depth * math.cos(ROOF_PITCH)       # the slopes' top edge
    cap = 0.25 + 0.05 / 2 + math.sin(ROOF_PITCH) * 0.2 - 0.02                    # the ridge cap's middle, in its piece
    add_prop(doc, "roof", "ridge", (roof_x, round(top + 0.05 / 2 / math.cos(ROOF_PITCH) - cap - 0.03, 4), roof_z), yaw=90,
             name="Court_ridge")
    for name, x in (("picket", -8.5), ("rail", -6.2), ("railing", -3.9), ("trellis", -0.8)):
        add_prop(doc, "fence", name, (x0 + x, 0, 6.0), name=f"Court_fence_{name}")
    for name, x, z in (("boards", -8.0, 10.0), ("boards_dark", -3.5, 10.0), ("tiles", 0.5, 10.0), ("flags", 4.5, 9.0),
                       ("cobble", 8.5, 9.0)):
        add_prop(doc, "floor", name, (x0 + x, 0, z), name=f"Court_floor_{name}")
    for index, (x, z) in enumerate(((-5.0, -12.0), (3.0, -12.0), (-5.0, -4.0), (4.0, -4.0), (-5.0, 4.0), (4.0, 4.0),
                                    (0.0, 10.0))):
        lamp(doc, f"CourtLamp{index + 1}", (x0 + x, 3.4, z), intensity=16.0, light_range=10.0)


# --------------------------------------------------------------------------------------------
# The listening scene (Tools/AudioGen/README.md): the game's sounds where the game plays them. A strip of floors to
# walk (footsteps by Scripts/AI/Noises.lua), three doors to the east at 3, 10 and 25 m from the strip's end that
# Scripts/Listening.lua works in turn, the night's wind (R switches to the rain), a hearth's fire, and fog. Generated
# sounds the owner accepted are in Assets/Audio/Generated; the loops here are accepted ones where there are any.
# --------------------------------------------------------------------------------------------

AUDIO_LAB_FLOORS = ["Stone", "Wood", "Metal", "Gravel", "Carpet", "Grass", "Moss"]  # along +Z, 4 m each
AUDIO_LAB_DOORS = [3, 10, 25]  # the far doors, metres east of the strip's end
AUDIO_LAB_TILE = 4.0
AUDIO_LAB_LEDGE = 1.4  # the ledge along the strip to drop from (a 1.4 m drop lands at about 5 m/s)
AUDIO_LAB_WALL_X = -6.0  # the wall of doors west of the strip


def entity_record(doc, entity_id):
    return next(record for record in doc.entities if record["ID"] == entity_id)


def generated_clips(game_name):
    """Accepted generated clips of one sound (Tools/AudioGen/promote.py), oldest first, as asset paths."""
    folder = ASSETS / "Audio" / "Generated"
    return [f"Audio/Generated/{path.name}" for path in sorted(folder.glob(f"{game_name}_[0-9][0-9].wav"))]


def audio_catalog():
    """Every accepted generated sound by its game name, effects and loops apart, and the procedural placeholders."""
    folder = ASSETS / "Audio" / "Generated"
    effects, loops = {}, {}
    for meta in sorted(folder.glob("*.json")):
        data = json.loads(meta.read_text(encoding="utf-8"))
        name = data.get("game_name") or meta.stem.rsplit("_", 1)[0]
        (loops if data.get("loop") else effects).setdefault(name, []).append(f"Audio/Generated/{meta.stem}.wav")
    procedural = [f"Audio/{wav.name}" for wav in sorted((ASSETS / "Audio").glob("*.wav"))]
    return effects, loops, procedural


def write_audio_catalog(effects, loops, procedural):
    """Scripts/Lab/AudioCatalog.lua: what the audio lab's panel lists (Lua cannot list a folder)."""
    def group_list(groups):
        return "".join(f'        {{ name = "{name}", clips = {{ {", ".join(chr(34) + c + chr(34) for c in clips)} }} }},\n'
                       for name, clips in groups.items())
    text = ("-- Generated by Tools/BuildDemoProject.py from Assets/Audio (do not edit): every accepted generated sound by its\n"
            "-- game name, effects and loops apart, and the procedural placeholders. The audio lab lists them.\n"
            "return {\n"
            f"    effects = {{\n{group_list(effects)}    }},\n"
            f"    loops = {{\n{group_list(loops)}    }},\n"
            f"    procedural = {{ {', '.join(chr(34) + c + chr(34) for c in procedural)} }},\n"
            "}\n")
    path = ASSETS / "Scripts" / "Lab" / "AudioCatalog.lua"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8")


def audio_lab_doors(effects):
    """The wall of doors: one per accepted variant (its creak and its thud), one as the game picks them, the old
    procedural sounds, and a locked one to pick. (name, label, open clip, shut clip, locked)"""
    opens, shuts = effects.get("Door", []), effects.get("Door_Shut", [])
    doors = []
    for n in range(max(len(opens), len(shuts))):
        open_clip = opens[n] if n < len(opens) else ""
        shut_clip = shuts[n] if n < len(shuts) else ""
        names = [Path(c).stem for c in (open_clip, shut_clip) if c]
        doors.append((f"LabDoor_{n + 1:02d}", " + ".join(names), open_clip, shut_clip, False))
    doors.append(("LabDoor_Game", "random, as in the game", "", "", False))
    doors.append(("LabDoor_Old", "old: Door + Thud", "Audio/Door.wav", "Audio/Thud.wav", False))
    doors.append(("LabDoor_Locked", "locked: pick it, hear the bolt", "", "", True))
    return doors


def build_audio_lab():
    """The audio lab (docs/AudioLab.md): every sound the game has, where the game plays it, for the owner to judge in
    play and in sync with the picture. A strip of floors to walk, run and jump on (and a ledge to drop from), a wall of
    doors each playing its own variant, the far doors at 3, 10 and 25 m, a hearth, and the lab's panel (Tab):
    ambience, a sound board playing any clip at a chosen distance and side, and AudioGen's candidates."""
    doc = Document("PenumbraScene")
    add_environment(doc, ambient=0.03, map_intensity=0.2, fog=0.02, moon=0.12)
    effects, loops, procedural = audio_catalog()
    write_audio_catalog(effects, loops, procedural)
    length = AUDIO_LAB_TILE * len(AUDIO_LAB_FLOORS)
    end_z = length + 3.0
    box(doc, "Ground", (10, -0.5, length / 2), (48, 1, length + 30), (0.3, 0.3, 0.32), surface="Stone")
    for index, surface in enumerate(AUDIO_LAB_FLOORS):
        z = AUDIO_LAB_TILE * index + AUDIO_LAB_TILE / 2
        if surface != "Stone":
            floor_patch(doc, f"Floor_{surface}", surface, (0, z), (4, AUDIO_LAB_TILE))
        lamp(doc, f"Lamp_{surface}", (-1.6, 2.8, z), intensity=6.0, light_range=6.0, shadows=False)
    # The ledge east of the strip, up a ramp from the south: walk along it, drop onto any floor.
    ledge = AUDIO_LAB_LEDGE
    box(doc, "Ledge", (3.0, ledge / 2, length / 2), (2.0, ledge, length), (0.34, 0.33, 0.31), surface="Stone")
    ramp_run = 6.0
    slope = math.degrees(math.atan2(ledge, ramp_run))
    ramp = box(doc, "Ramp", (3.0, ledge / 2 - 0.05, -ramp_run / 2), (2.0, 0.1, math.hypot(ramp_run, ledge)),
               (0.34, 0.33, 0.31), surface="Stone")
    entity_record(doc, ramp)["Components"]["Transform"]["Rotation"] = [-slope, 0, 0]
    # The thief's camera (Player.lua moves it behind him; a scene without one keeps the default view in place).
    doc.add("Camera", Transform=transform((0, 2.5, -6.0)), Camera={"VerticalFOV": 65.0, "NearClip": 0.05, "FarClip": 300.0})
    add_player(doc, (0, 0.05, -2.0))
    # The wall of doors west of the strip: each door its own sound, the doorways 3.5 m apart.
    wall_x, door_width = AUDIO_LAB_WALL_X, 1.2
    doors = audio_lab_doors(effects)
    edges = []
    for index, (name, label, open_clip, shut_clip, locked) in enumerate(doors):
        hinge_z = 1.0 + 3.5 * index
        door = add_door(doc, name, (wall_x, 0, hinge_z), -90, width=door_width, label=label, locked=locked, pins=4)
        entity_record(doc, door)["Components"]["Script"]["Properties"].update({"open_clip": open_clip, "shut_clip": shut_clip})
        box(doc, f"{name}_Lintel", (wall_x, 2.45, hinge_z + door_width / 2), (0.3, 0.5, door_width), (0.36, 0.34, 0.31))
        lamp(doc, f"{name}_Lamp", (wall_x + 1.2, 2.6, hinge_z + door_width / 2), intensity=3.0, light_range=4.0,
             shadows=False, glow=False)
        edges.append((hinge_z, hinge_z + door_width))
    south, north = -4.0, edges[-1][1] + 3.0
    cursor = south
    for n, (low, high) in enumerate(edges + [(north, north)]):
        if low - cursor > 0.01:
            box(doc, f"DoorWall_{n:02d}", (wall_x, 1.35, (cursor + low) / 2), (0.3, 2.7, low - cursor), (0.36, 0.34, 0.31))
        cursor = high
    # The far doors east of the strip's end, cycled by the panel (or 1, 2, 3).
    for distance in AUDIO_LAB_DOORS:
        name = f"Door_{distance}m"
        add_door(doc, name, (distance, 0, end_z + 0.7), 90, width=1.4, label=f"door {distance} m")
        for side in (-1, 1):
            box(doc, f"{name}_Jamb{'N' if side < 0 else 'S'}", (distance, 1.3, end_z + side * 1.3), (0.4, 2.6, 1.0),
                (0.35, 0.33, 0.3))
        box(doc, f"{name}_Lintel", (distance, 2.45, end_z), (0.4, 0.3, 1.6), (0.35, 0.33, 0.3))
        lamp(doc, f"{name}_Lamp", (distance - 1.0, 2.8, end_z - 1.4), intensity=5.0, light_range=5.0, shadows=False)
    # Ambience: one 2D loop the panel switches (the first wind to begin with), and a hearth south-west of the strip.
    first_loop = next(iter(loops.get("Wind", []) or ["Audio/Wind.wav"]))
    doc.add("Ambience", Transform=transform(), AudioSource={"Clip": first_loop, "Loop": True, "PlayOnStart": True,
                                                             "Spatial": False, "Volume": 0.5})
    fire = (loops.get("Fire") or [None])[0]
    if fire:
        hearth = doc.add("Hearth", Transform=transform((-3.0, 0, -4.0)),
                         AudioSource={"Clip": fire, "Loop": True, "PlayOnStart": True, "Spatial": True, "Volume": 0.8,
                                      "MinDistance": 1.0, "MaxDistance": 20.0})
        box(doc, "HearthStones", (0, 0.25, 0), (1.2, 0.5, 0.8), (0.25, 0.24, 0.23), parent=hearth)
        doc.add("HearthFlame", hearth, Transform=transform((0, 0.8, 0)),
                Flame={"Height": 0.5, "Radius": 0.25, "Intensity": 6.0, "Speed": 0.9},
                PointLight={"Color": [1.0, 0.55, 0.25], "Intensity": 12.0, "Range": 7.0, "Flicker": 0.2, "CastShadows": False})
    doc.add("Mist", Transform=transform((10, 0.6, length / 2)),
            FogVolume={"HalfExtents": [24, 1.2, length / 2 + 8], "Density": 0.015, "EdgeFade": 0.8})
    doc.add("AudioLab", Transform=transform(), Script={"Script": "Scripts/Lab/AudioLab.lua",
                                                        "Properties": {"floors": ",".join(AUDIO_LAB_FLOORS)}})
    doc.save("Scenes/AudioLab.pscene")


# The character lab's figures: name, label, character.
CHARACTER_LAB_FIGURES = (("Fig_Thief", "thief", THIEF), ("Fig_Watchman", "watchman", WATCHMAN),
                         ("Fig_Sergeant", "sergeant", KNIGHT), ("Fig_Cook", "cook, servant", COOK),
                         ("Fig_Maid", "maid, townswoman", MAID), ("Fig_Woman", "woman in white", WOMAN_IN_WHITE))


# Their faces: three different ones, the thief his own.
CHARACTER_LAB_FACES = {"Fig_Watchman": "broad", "Fig_Sergeant": "stern", "Fig_Cook": "heavy", "Fig_Maid": "round"}


def build_character_lab():
    """The character lab (docs/CharacterLab.md): every character side by side, 2.5 m apart, under a lamp each, facing
    the thief, who walks among them. The lab's panel (Tab) plays any clip on all of them, at any speed, turns them, and
    switches the light: the lamps, the moon only (how a guard sees them at night), or bright."""
    doc = Document("PenumbraScene")
    add_environment(doc, ambient=0.03, map_intensity=0.2, fog=0.004, moon=0.12)
    box(doc, "Ground", (0, -0.5, -4), (34, 1, 38), (0.3, 0.3, 0.32), surface="Stone")
    spacing = 2.5
    for index, (name, _, character) in enumerate(CHARACTER_LAB_FIGURES):
        x = (index - (len(CHARACTER_LAB_FIGURES) - 1) / 2) * spacing
        figure = doc.add(name, Transform=transform((x, 0, -3.0), (0, 180, 0)),
                         CapsuleCollider={"Radius": 0.3, "HalfHeight": 0.6, "Offset": [0, 0.9, 0]})
        # Each carries what he carries in the game (kit_of); the watchman his lantern up as well.
        character_model(doc, figure, character, lantern=name == "Fig_Watchman", face=CHARACTER_LAB_FACES.get(name))
        lamp(doc, f"{name}_Lamp", (x, 3.2, -1.8), intensity=7.0, light_range=7.0, shadows=False)
    # The second row: the cast (CAST), each as it is dressed in the game, with its gallery face and its kit.
    for index, member in enumerate(CAST):
        x = cast_x(index)
        figure = doc.add(f"Cast_{member['id']}", Transform=transform((x, 0, CAST_ROW_Z), (0, 180, 0)),
                         CapsuleCollider={"Radius": 0.3, "HalfHeight": 0.6, "Offset": [0, 0.9, 0]})
        character_model(doc, figure, member["look"], lantern=member.get("lantern", False), face=member["face"])
        lamp(doc, f"Cast_{member['id']}_Lamp", (x, 3.2, CAST_ROW_Z + 1.2), intensity=7.0, light_range=7.0, shadows=False)
    doc.add("Camera", Transform=transform((0, 2.5, 6.0)), Camera={"VerticalFOV": 65.0, "NearClip": 0.05, "FarClip": 200.0})
    add_player(doc, (0, 0.05, 2.5))
    doc.add("CharacterLab", Transform=transform(), Script={"Script": "Scripts/Lab/CharacterLab.lua", "Properties": {
        "figure_names": ",".join(f"{name}:{label}" for name, label, _ in CHARACTER_LAB_FIGURES)}})
    doc.save("Scenes/CharacterLab.pscene")


# The sight lab (docs/SightLab.md): one corridor per scenario, side by side, each with one guard at its open end facing
# in, a mark 9 m in front of him where the thief stands, and 2 m behind the mark the wall the guard sees him against.
# (name, label, wall, lamps): wall is an AssetGen texture stem (Textures/...); lamps: "wall" washes the end wall only,
# "thief" lights the mark only, "both" the two. Bay_Doorway adds a lit opening behind the mark, Bay_Mist a bank of mist
# with a lamp in it. Mean albedos (as guards weigh them): plaster 0.67, stone 0.10, dark wood 0.06; the thief 0.03.
SIGHT_PLASTER = "Textures/Plaster/plaster_1000"
SIGHT_STONE = "Textures/StoneWall/stone_wall_1000"
SIGHT_WOOD = "Textures/WoodPanel/wood_panel_1000"
SIGHT_BAYS = (
    ("Bay_PlasterDark", "plaster, no light", SIGHT_PLASTER, ""),
    ("Bay_PlasterWallLit", "plaster, wall lit", SIGHT_PLASTER, "wall"),
    ("Bay_PlasterThiefLit", "plaster, thief lit", SIGHT_PLASTER, "thief"),
    ("Bay_PlasterBothLit", "plaster, both lit", SIGHT_PLASTER, "both"),
    ("Bay_WoodDark", "dark wood, no light", SIGHT_WOOD, ""),
    ("Bay_WoodWallLit", "dark wood, wall lit", SIGHT_WOOD, "wall"),
    ("Bay_WoodThiefLit", "dark wood, thief lit", SIGHT_WOOD, "thief"),
    ("Bay_WoodBothLit", "dark wood, both lit", SIGHT_WOOD, "both"),
    ("Bay_StoneWallLit", "stone, wall lit", SIGHT_STONE, "wall"),
    ("Bay_StoneBothLit", "stone, both lit", SIGHT_STONE, "both"),
    ("Bay_Doorway", "a lit doorway", SIGHT_WOOD, ""),
    ("Bay_Mist", "lit mist, dark wood", SIGHT_WOOD, ""),
)
SIGHT_BAY_WIDTH = 4.0      # between the dividing walls' centres
SIGHT_GUARD_Z = 0.0        # the guard, facing -Z down his corridor
SIGHT_MARK_Z = -9.0        # the thief's mark, 9 m in front of him
SIGHT_WALL_Z = -11.0       # the end wall's face, 2 m behind the mark
SIGHT_HEIGHT = 4.0


def sight_bay_x(index):
    return (index - (len(SIGHT_BAYS) - 1) / 2) * SIGHT_BAY_WIDTH


def build_sight_lab():
    """The sight lab: which wall hides the thief and which gives him away, one scenario per corridor (SIGHT_BAYS).
    The corridors are roofed and dark but for their own lamps; each guard (Sentry.lua, a narrow scan) sees only his
    own. The lab's panel (Tab) puts the thief on any corridor's mark facing its guard; F1 shows that guard's numbers."""
    doc = Document("PenumbraScene")
    add_environment(doc, ambient=0.003, map_intensity=0.05, fog=0.0, moon=0.0)
    width = SIGHT_BAY_WIDTH * len(SIGHT_BAYS)
    floor_mat = tiled_material("Textures/StoneFloor/stone_floor_1000", 1.0, (width / 2.0, 18 / 2.0))
    box(doc, "Ground", (0, -0.5, -4.0), (width + 2, 1, 22), (0.2, 0.2, 0.2), mat=floor_mat, surface="Stone")
    box(doc, "Roof", (0, SIGHT_HEIGHT + 0.25, -4.0), (width + 2, 0.5, 22), (0.1, 0.1, 0.1))
    box(doc, "WallBack", (0, SIGHT_HEIGHT / 2, 6.8), (width + 2, SIGHT_HEIGHT, 0.4), (0.12, 0.12, 0.12))
    for side in (-1, 1):
        box(doc, f"WallSide{side + 1}", (side * (width / 2 + 0.8), SIGHT_HEIGHT / 2, -4.0), (0.4, SIGHT_HEIGHT, 22), (0.12, 0.12, 0.12))
    corridor = SIGHT_GUARD_Z + 1.0 - SIGHT_WALL_Z  # from the hall to the end wall
    centre_z = (SIGHT_GUARD_Z + 1.0 + SIGHT_WALL_Z) / 2
    for index in range(len(SIGHT_BAYS) + 1):  # the dividers, light- and sight-tight
        x = (index - len(SIGHT_BAYS) / 2) * SIGHT_BAY_WIDTH
        box(doc, f"Divider{index}", (x, SIGHT_HEIGHT / 2, centre_z), (0.4, SIGHT_HEIGHT, corridor), (0.12, 0.12, 0.12))
    # A dim hall behind the guards (they face away from it): where the thief starts and walks between corridors.
    lamp(doc, "HallLamp", (0, 3.2, 4.0), intensity=3.0, light_range=9.0, shadows=False)
    labels = []
    for index, (name, label, wall, lamps) in enumerate(SIGHT_BAYS):
        x = sight_bay_x(index)
        bay = doc.add(name, Transform=transform((x, 0, 0)))
        inner = SIGHT_BAY_WIDTH - 0.4
        doc.add("EndWall", bay, Transform=transform((0, SIGHT_HEIGHT / 2, SIGHT_WALL_Z - 0.2), scale=(inner, SIGHT_HEIGHT, 0.4)),
                Mesh={"Mesh": "builtin:cube"}, Material=tiled_material(wall, 1.0, (inner / 2.0, SIGHT_HEIGHT / 2.0)),
                BoxCollider={}, RigidBody={"Type": "Static"}, Surface={"Material": "Stone"})
        if name == "Bay_Doorway":  # a lit opening in the end wall, right behind the mark
            doc.add("Doorway", bay, Transform=transform((0, 1.3, SIGHT_WALL_Z + 0.02), scale=(1.4, 2.6, 0.04)),
                    Mesh={"Mesh": "builtin:cube"}, Material=material((0.9, 0.75, 0.5), emissive=2.5, emissive_color=(1.0, 0.75, 0.45)),
                    BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]})  # what a guard's ray meets behind the thief
        if name == "Bay_Mist":  # a bank of mist between the mark and the wall, a lamp in it
            doc.add("Mist", bay, Transform=transform((0, 1.3, SIGHT_WALL_Z + 0.9)),
                    FogVolume={"HalfExtents": [1.6, 1.3, 0.8], "Density": 0.3, "EdgeFade": 0.4})
            doc.add("MistLamp", bay, Transform=transform((0, 1.5, SIGHT_WALL_Z + 0.9)),
                    PointLight={"Color": [0.6, 0.8, 1.0], "Intensity": 10.0, "Range": 1.6, "Flicker": 0.0, "CastShadows": True})
        if lamps == "wall":  # a spot under the roof washing the end wall top to bottom; its cone misses the mark
            light = doc.add(f"{name}_WallLamp", Transform=transform((x, 3.7, SIGHT_WALL_Z + 0.7), (-65, 0, 0)),
                            SpotLight={"Color": [1.0, 0.8, 0.55], "Intensity": 12.0, "Range": 5.0, "InnerAngle": 25.0,
                                       "OuterAngle": 35.0, "CastShadows": True})
            doc.add("Glow", light, Transform=transform(scale=(0.3, 0.12, 0.2)), Mesh={"Mesh": "builtin:cube", "CastShadows": False},
                    Material=material((1.0, 0.85, 0.6), emissive=5.0, emissive_color=(1.0, 0.8, 0.55)))
        if lamps == "both":  # a lamp between the mark and the wall: lights the two
            lamp(doc, f"{name}_Lamp", (x, 2.8, SIGHT_WALL_Z + 1.0), intensity=8.0, light_range=4.0)
        if lamps == "thief":  # a lamp over the mark: lights the thief and the floor, not the wall 2.6 m from it
            lamp(doc, f"{name}_MarkLamp", (x, 2.5, SIGHT_MARK_Z + 0.6), intensity=8.0, light_range=2.6)
        doc.add("Mark", bay, Transform=transform((0, 0.01, SIGHT_MARK_Z), scale=(0.6, 0.02, 0.6)),
                Mesh={"Mesh": "builtin:cylinder", "CastShadows": False}, Material=material((0.25, 0.2, 0.1)))
        guard = doc.add(f"{name}_Guard", Transform=transform((x, 0.05, SIGHT_GUARD_Z)),
                        CharacterController={"Radius": 0.3, "Height": 1.8}, Perception={},
                        Script={"Script": "Scripts/Sentry.lua", "Properties": {"scan_angle": 6.0}})
        character_model(doc, guard, WATCHMAN)
        labels.append(f"{name}:{label}")
    doc.add("Camera", Transform=transform((0, 2.5, 6.0)), Camera={"VerticalFOV": 65.0, "NearClip": 0.05, "FarClip": 200.0})
    add_player(doc, (0, 0.05, 4.0))
    doc.add("SightLab", Transform=transform(), Script={"Script": "Scripts/Lab/SightLab.lua", "Properties": {
        "bays": ";".join(labels), "mark_z": SIGHT_MARK_Z, "guard_z": SIGHT_GUARD_Z}})
    doc.save("Scenes/SightLab.pscene")


# The picture lab's stand-ins until ArtStudio's final pictures exist (Textures/Pictures): material previews.
PICTURE_LAB_STAND_INS = ["Wallpaper", "Rug", "StoneWall", "PolishedWood", "Brick", "WoodPanel", "Metal", "Roof"]


def build_picture_lab():
    """The picture lab: what ui.image does with the game's pictures, for the owner to look at. Four views switched by
    the panel (or 1-4): every picture in a grid, a menu over a full-screen picture, an inventory row of icons and a
    sheet of paper with writing over it. It shows ArtStudio's final pictures (Textures/Pictures) once there are any,
    material previews until then."""
    doc = Document("PenumbraScene")
    finals = sorted(f"Textures/Pictures/{path.name}" for path in (ASSETS / "Textures" / "Pictures").glob("*.png"))
    stand_ins = []
    for folder in PICTURE_LAB_STAND_INS:
        previews = sorted((ASSETS / "Textures" / folder).glob("*_preview.png"))
        if previews:
            stand_ins.append(f"Textures/{folder}/{previews[0].name}")
    pictures = finals or stand_ins
    # The note's sheet: Manuel's paper once it is final, a plaster preview until then.
    paper = sorted((ASSETS / "Textures" / "Pictures").glob("note_paper.png")) or \
        sorted((ASSETS / "Textures" / "Plaster").glob("*_preview.png"))
    doc.add("Camera", Transform=transform((0, 1.6, 4.0)), Camera={"VerticalFOV": 60.0})
    doc.add("PictureLab", Transform=transform(), Script={"Script": "Scripts/Lab/PictureLab.lua", "Properties": {
        "pictures": ",".join(pictures),
        "stand_ins": not finals,
        "paper": paper[0].relative_to(ASSETS).as_posix() if paper else pictures[0],
    }})
    doc.save("Scenes/PictureLab.pscene")


# --------------------------------------------------------------------------------------------
# The tavern (docs/research/TavernBrief.md, PR 3 of 3): one hall at night, 12 x 9 m under oak beams, the target its
# concept art (Textures/Pictures/concept_tavern.png). The door in the south wall, the player just inside it; the bar
# along the east wall with the stout barmaid behind it and the great cask at her back; the hearth in the north wall,
# the still and the stove in the north-west corner; tables with candles and the customers seated at them; torches in
# iron sconces on the walls. The player keeps to the hall: an invisible wall runs along the bar.
# --------------------------------------------------------------------------------------------

TAVERN_HALF = taproom_stone.HALF   # the hall's inner half sizes (x, z): its walls' room faces
TAVERN_CEILING = taproom_stone.CEILING  # the boards' underside; the beams hang 0.25 m below
TAVERN_WALL = 0.3
TAVERN_DOOR = taproom_stone.DOOR  # the south door's middle (x), width and height
# Soot and dirt in the hall's creases (RoomComponent::Grime, GrimeReach): the foot of the walls, the corners, under
# the ceiling (the owner, 2026-12-17: dust where no broom reaches).
TAVERN_GRIME = (0.7, 1.0)
# The hall's bounce light (RoomComponent::Bounce). Traced light keeps the corners dark, so it can lift the people, the
# bar and the shelves out of black (the owner, 2026-12-22; spread evenly, 0.3 flattened the room and 0.15 was the most).
TAVERN_BOUNCE = 0.22
# Soot over a torch (DecalComponent): a patchy dark smudge on the wall, from the flame to the beams.
TAVERN_SOOT = {"HalfExtents": [0.4, 0.7, 0.15], "Color": [0.012, 0.011, 0.01], "Strength": 0.9, "Softness": 0.45,
               "Breakup": 0.45, "NoiseScale": 0.1}
# Parallax occlusion (MaterialComponent::Parallax, in texture repeats) for the street's stone boxes: the stones stand
# about 5 cm out of their mortar (a 1.6 m tile).
TAVERN_PARALLAX_STONE = 0.03
TAVERN_BAR_X = 3.6         # the bar's middle line (it runs along Z)
TAVERN_TORCHES = [  # (wall, along, casts shadows): the sconces' places on the walls, 1.55 m up. Few, between the beams'
    # corbels, so that darkness lies between the pools of light (seven, till package 4, lit the whole hall alike).
    ("west", 2.0, True), ("east", -2.0, True), ("east", 2.2, False)]
TAVERN_CANDLELIGHT = [1.0, 0.62, 0.3]
TAVERN_CANDLE = {"Color": TAVERN_CANDLELIGHT, "Range": 3.8, "SourceRadius": 0.4}  # a candle on a table
# A cloak hangs from the shoulders to the knees and follows the legs (it is skinned to the thighs): seated, it falls
# through the seat. Seated customers wear their hoods without one.
HOODED_NO_CLOAK = male("Peasant", "Ranger_Head_Hood")
# The model's hood cuts through a woman's cheek and the cap's buzzed hair ends in a hard line at the nape (the owner,
# 2026-12-17): the tavern's woman by the fire wears a felt hat over long hair, the man at the bar a cap over parted hair.
HATTED_TOWNSWOMAN = female("Peasant", "Hat_Felt", "Hair_Under_Long", "Cloak")
CAPPED_DRINKER = male("Peasant", "Hat_Cap", "Hair_Under_SimpleParted", "Hair_Beard")
TAVERN_SEATED = [  # (name, look, x, z, yaw, seat height, clip speed): the customers; yaw turns them to their table
    ("Customer_Hat", TOWNSMAN_HAT, -2.15, -2.22, 180, 0.46, 1.0), ("Customer_Woman", TOWNSWOMAN, -1.0, -0.98, 0, 0.46, 0.93),
    ("Customer_Brother", LAY_BROTHER, -1.15, 1.08, 180, 0.46, 1.06), ("Customer_Braid", BRAIDED_TOWNSWOMAN, -2.05, 2.32, 0, 0.46, 0.97),
    ("Customer_Hooded", HOODED_NO_CLOAK, 1.08, -2.7, -90, 0.45, 1.03), ("Customer_AtBar", CAPPED_DRINKER, 2.75, -0.2, -90, 0.62, 0.9)]
SIT_BACK = 0.3             # how far behind its feet a seated character's seat is (Sitting_Idle)
SIT_HEIGHT = 0.5           # the seat's height in Sitting_Idle, its feet on the floor


def tavern_shell(doc):
    """Floor, walls (the south one round the door) and ceiling: plain boxes that stop bodies and eyes, drawn by PropGen's
    taproom (timber) and taproom_stone (rubble stone from the floor to the beams: the owner, 2026-12-17, wants stone all
    the way, no panelling against plaster)."""
    hx, hz = TAVERN_HALF
    t, h = TAVERN_WALL, TAVERN_CEILING
    door_x, door_width, door_height = TAVERN_DOOR
    left, right = door_x - door_width / 2, door_x + door_width / 2
    for name, centre, size, surface in (
            ("Floor", (0, -0.5, 0), (2 * hx + 2 * t, 1, 2 * hz + 2 * t), "Wood"),
            ("Ceiling", (0, h + 0.1, 0), (2 * hx + 2 * t, 0.2, 2 * hz + 2 * t), "Wood"),
            ("WallNorth", (0, h / 2, -hz - t / 2), (2 * hx + 2 * t, h, t), "Stone"),
            ("WallWest", (-hx - t / 2, h / 2, 0), (t, h, 2 * hz), "Stone"),
            ("WallEast", (hx + t / 2, h / 2, 0), (t, h, 2 * hz), "Stone"),
            ("WallSouthWest", ((-hx - t + left) / 2, h / 2, hz + t / 2), (left + hx + t, h, t), "Stone"),
            ("WallSouthEast", ((right + hx + t) / 2, h / 2, hz + t / 2), (hx + t - right, h, t), "Stone"),
            ("Lintel", (door_x, (door_height + h) / 2, hz + t / 2), (door_width, h - door_height, t), "Stone")):
        albedo = (0.16, 0.11, 0.07) if surface == "Wood" else (0.2, 0.2, 0.18)
        box(doc, f"Tavern_{name}", centre, size, albedo, surface=surface)
        drawn_elsewhere(tagged(doc, f"Tavern_{name}"), albedo)
    mesh_only(doc, "Tavern_FloorBoards", ("taproom", "floor"), (0, 0, 0), shadows=False)
    mesh_only(doc, "Tavern_CeilingBoards", ("taproom", "ceiling"), (0, h, 0), shadows=False)
    mesh_only(doc, "Tavern_Beams", ("taproom", "beams"), (0, round(taproom.BASE, 3), 0))
    for piece in ("north", "south", "west", "east"):
        x, z = taproom_stone.origin(piece)
        mesh_only(doc, f"Tavern_Stones_{piece}", ("taproom_stone", piece), (x, 0, z), shadows=False)
    # The door: closed (the night outside is not part of the place), in a dark oak frame.
    door = add_prop(doc, "door", "house", (door_x, 0, hz + t / 2), name="Tavern_Door")
    # F at the door takes the thief out into the street (Scripts/World/Passage.lua; Scenes/Street.pscene).
    doc.set_component(door, "Script", {"Script": "Scripts/World/Passage.lua", "Properties": {
        "scene": "Scenes/Street.pscene", "arrival": "FromTavern", "prompt": "go out into the street"}})
    # The frame is as deep as the wall and the night stands behind it: the stones' model is a face without a thickness.
    oak = tiled_material("Textures/Planks/planks_1002", 0.6, (0.12, 1.0))
    for side in (-1, 1):
        box(doc, f"Tavern_DoorJamb{side + 1}", (door_x + side * (door_width / 2 + 0.05), door_height / 2, hz + t / 2 - 0.02),
            (0.14, door_height, t + 0.06), (0.12, 0.08, 0.05), collider=False, mat=oak)
    box(doc, "Tavern_DoorHead", (door_x, door_height + 0.07, hz + t / 2 - 0.02), (door_width + 0.4, 0.2, t + 0.08), (0.12, 0.08, 0.05), collider=False,
        mat=tiled_material("Textures/Planks/planks_1002", 0.6, (1.0, 0.12)))
    box(doc, "Tavern_DoorNight", (door_x, door_height / 2, hz + t + 0.06), (door_width + 0.4, door_height + 0.3, 0.02), (0.01, 0.01, 0.012), collider=False)
    # Straw tramped in by the door.
    for index, (x, z, yaw, size) in enumerate(((-4.1, 3.7, 12, (1.5, 1.0)), (-3.4, 2.9, -20, (0.9, 0.7)))):
        doc.add(f"Tavern_Straw{index}", Transform=transform((x, 0.004, z), (0, yaw, 0), scale=(size[0], 0.008, size[1])),
                Mesh={"Mesh": "builtin:cube", "CastShadows": False},
                Material=tiled_material("Textures/Straw/straw_1002", 0.9, (size[0] / 1.2, size[1] / 1.2)))


def tavern_hearth(doc):
    """The hearth in the north wall (PropGen taproom_stone): dressed jambs under an oak mantel, a tapering breast, a pot over
    the fire; its light and its sound. The boxes only stop bodies and eyes."""
    hz, h = TAVERN_HALF[1], TAVERN_CEILING
    grey, oak = (0.2, 0.2, 0.18), (0.12, 0.08, 0.05)
    for name, centre, size, surface, albedo in (
            ("Jamb0", (-0.85, 0.65, -hz + 0.34), (0.4, 1.3, 0.68), "Stone", grey),
            ("Jamb2", (0.85, 0.65, -hz + 0.34), (0.4, 1.3, 0.68), "Stone", grey),
            ("Mantel", (0, 1.42, -hz + 0.38), (2.24, 0.24, 0.76), "Wood", oak),
            ("Breast", (0, (1.54 + h) / 2, -hz + 0.13), (1.6, h - 1.54, 0.26), "Stone", grey),
            ("Stone", (0, 0.06, -hz + 0.55), (2.4, 0.12, 1.1), "Stone", grey)):
        box(doc, f"Tavern_Hearth{name}", centre, size, albedo, surface=surface)
        drawn_elsewhere(tagged(doc, f"Tavern_Hearth{name}"), albedo)
    x, z = taproom_stone.origin("hearth")
    mesh_only(doc, "Tavern_Hearth", ("taproom_stone", "hearth"), (x, 0, z))
    mesh_only(doc, "Tavern_HearthPot", ("taproom", "pot"), (0, 0.72, -hz + 0.36), shadows=False)
    for index, (x, y, yaw, thick) in enumerate(((-0.12, 0.19, 80, 0.13), (0.14, 0.19, 100, 0.12), (0.02, 0.28, 62, 0.1))):
        doc.add(f"Tavern_Log{index}", Transform=transform((x, y, -hz + 0.38), (90, yaw, 0), scale=(thick, 0.7, thick)),
                Mesh={"Mesh": "builtin:cylinder", "CastShadows": False},
                Material=material((0.025, 0.015, 0.01), roughness=1.0, emissive=0.12, emissive_color=(1.0, 0.35, 0.08)))
    # On the mantel: two candlesticks, a jug and a tankard between them.
    shelf_top, shelf_z = taproom_stone.MANTEL, round(-hz + 0.62, 3)
    stick = prop_provenance("candlestick", "table")["bounds"]["max"][1]
    for index, x in enumerate((-0.86, 0.78)):
        candle = add_prop(doc, "candlestick", "table", (x, shelf_top, shelf_z), name=f"Tavern_MantelCandle{index}", shadows=False)
        flame = doc.add("Flame", candle, Transform=transform((0, stick + 0.005, 0)),
                        Flame={"Height": 0.07, "Radius": 0.014, "Intensity": 4.0})
        doc.add("Light", flame, Transform=transform((0, 0.075, 0.06)),
                PointLight={"Color": TAVERN_CANDLELIGHT, "Intensity": 1.5, "Range": 2.8, "Flicker": 0.12, "CastShadows": False, "SourceRadius": 0.4})
    set_out(doc, "Tavern_Mantel", shelf_top, (("pottery", "jug", -0.42, shelf_z, 200), ("tankard", "pewter", 0.3, shelf_z, 150)))
    fire = doc.add("Tavern_HearthFire", Transform=transform((0, 0.22, -hz + 0.38)),
            Flame={"Height": 0.58, "Radius": 0.3, "Intensity": 6.0},
            StimSource={"Stim": "Fire", "Delivery": "Continuous", "Radius": 0.5, "Intensity": 1.0},
            AudioSource={"Clip": "Audio/Generated/Fire_02.wav", "Loop": True, "PlayOnStart": True, "Spatial": True,
                         "Volume": 0.8, "MinDistance": 1.5, "MaxDistance": 14.0})
    # The fire's light stands at the firebox's mouth: from inside it would only burn the firebox's walls white.
    doc.add("Light", fire, Transform=transform((0, 0.3, 0.95)),
            PointLight={"Color": [1.0, 0.46, 0.17], "Intensity": 13.0, "Range": 9.0, "Flicker": 0.22, "CastShadows": True})
    # The glow inside the firebox: weak and short, so the sooted stones show without burning white.
    doc.add("Glow", fire, Transform=transform((0, 0.38, -0.05)),
            PointLight={"Color": [1.0, 0.42, 0.14], "Intensity": 1.8, "Range": 1.3, "Flicker": 0.3, "CastShadows": False})


def tavern_night(doc):
    """The hall's cold light (the concept art's, against all the fire's): the moon through the south window onto the boards
    under it, a thin edge of it at the north window. Inside the room: a Room keeps the lamps outside it out."""
    hz = TAVERN_HALF[1]
    top = taproom_stone.WINDOW[2] + taproom_stone.WINDOW[1]
    south, north = taproom_stone.WINDOWS["south"][0], taproom_stone.WINDOWS["north"][0]
    doc.add("Tavern_MoonSouth", Transform=transform((south, top - 0.1, hz - 0.06), (-52, 0, 0)),
            SpotLight={"Color": list(CRYPT_MOON), "Intensity": 45.0, "Range": 6.0, "InnerAngle": 12.0, "OuterAngle": 34.0, "CastShadows": False})
    doc.add("Tavern_MoonNorth", Transform=transform((north, 1.75, -hz + 0.3)),
            PointLight={"Color": list(CRYPT_MOON), "Intensity": 1.1, "Range": 2.2, "CastShadows": False, "SourceRadius": 0.4})


def tavern_bar(doc):
    """The bar along the east wall, its customers on the west: the counter and the short length, stools before it, the
    barmaid behind it, the great cask, a shelf and a keg on the counter; the invisible wall the player cannot pass."""
    hx, hz = TAVERN_HALF
    bx = TAVERN_BAR_X
    top = prop_provenance("bar", "counter")["bounds"]["max"][1]
    add_prop(doc, "bar", "counter", (bx, 0, -0.6), yaw=90, name="Tavern_Bar")
    add_prop(doc, "bar", "short", (bx, 0, 1.6), yaw=90, name="Tavern_BarShort")
    # On the counter: the small cask, tankards, bottles, a candle.
    # The small cask lies across the counter, its tap towards the barmaid (it is longer than the counter is deep
    # less its rail: centred on the top's boards).
    add_prop(doc, "cask", "bar", (bx - 0.08, top, -1.75), yaw=-90, name="Tavern_CaskBar")
    for index, (variant, z, yaw) in enumerate((("wood", -1.1, 40), ("pewter", -0.35, 200), ("wood", 0.4, -30),
                                               ("wood", 1.5, 120))):
        add_prop(doc, "tankard", variant, (bx - 0.1, top, z), yaw=yaw, name=f"Tavern_BarTankard{index}")
    for index, (variant, z) in enumerate((("wine", 1.9), ("squat", 2.05), ("tall", 1.15))):
        add_prop(doc, "bottle", variant, (bx + 0.12, top, z), name=f"Tavern_BarBottle{index}")
    tavern_candle(doc, "Tavern_BarCandle", (bx + 0.05, top, 0.9), cluster=True, high=True)
    for index, z in enumerate((-1.3, -0.2, 0.9)):
        add_prop(doc, "stool", "tavern", (bx - 0.85, 0, z), yaw=15 * index, name=f"Tavern_BarStool{index}")
    # Behind the bar: the great cask against the wall at the north end, a shelf of crockery, the barmaid.
    cask = prop_provenance("cask", "great")["bounds"]
    add_prop(doc, "cask", "great", (round(hx - 0.04 - cask["max"][2], 3), 0, -3.3), yaw=90, name="Tavern_CaskGreat")
    dresser = prop_provenance("taproom", "dresser")["bounds"]
    add_prop(doc, "taproom", "dresser", (round(hx - 0.01 - dresser["max"][2], 3), 0, 0.2), yaw=90, name="Tavern_Dresser")
    add_prop(doc, "pottery", "storage_jar", (5.7, 0, 1.55), name="Tavern_StorageJar")
    # Hams, sausages, onions and herbs on a pole under the joists over the counter, herbs drying near the fire.
    for name, variant, x, z in (("Tavern_Larder", "larder", 3.5625, 0.0), ("Tavern_Herbs", "herbs", -1.425, -2.0)):
        hung = prop_provenance("taproom", variant)["bounds"]["max"][1]
        mesh_only(doc, name, ("taproom", variant), (x, round(TAVERN_CEILING - 0.13 - hung, 3), z), yaw=90)
    barmaid = doc.add("Barmaid", Transform=transform((bx + 0.95, 0, -0.35), (0, 90, 0)),
                      CapsuleCollider={"Radius": 0.35, "HalfHeight": 0.6, "Offset": [0, 0.9, 0]})
    character_model(doc, barmaid, BARMAID, face="barmaid", clip="Idle_Talking", speed=0.85)
    # Barrels and crates close the ends behind the bar; the invisible wall keeps the player out all along it.
    add_prop(doc, "barrel", "keg", (bx + 0.2, 0, -2.6), name="Tavern_EndKeg")
    add_prop(doc, "crate", "small", (bx + 0.1, 0, 2.75), yaw=8, name="Tavern_EndCrate")
    add_prop(doc, "barrel", "water", (bx + 0.6, 0, 3.8), name="Tavern_EndBarrel")
    # It stands along the counter's back edge, clear of what is on the counter (and of the candle's light).
    doc.add("Tavern_BarBlocker", Transform=transform((bx + 0.36, 1.25, 0), scale=(0.1, 2.5, 2 * hz)),
            BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]})


def tavern_candle(doc, name, position, cluster=False, shadows=False, high=False, light=None):
    """A candle (or a cluster of three) on a table: its flame, a small warm light (`light`: another than the hall's); high:
    its shadow on High only."""
    variant = "cluster" if cluster else "stub"
    candle = add_prop(doc, "candle", variant, position, name=name, shadows=False)
    height = prop_provenance("candle", variant)["bounds"]["max"][1]
    flame = doc.add("Flame", candle, Transform=transform((0, height + 0.005, 0)),
                    Flame={"Height": 0.07 if not cluster else 0.08, "Radius": 0.014 if not cluster else 0.03, "Intensity": 4.0})
    # The light at the flame's tip, clear of the candle's own collision.
    light = light or TAVERN_CANDLE
    doc.add("Light", flame, Transform=transform((0, 0.075, 0)),
            PointLight={"Color": light["Color"], "Intensity": 2.4 if not cluster else 3.2, **light, "Flicker": 0.12,
                        **(flame_shadows(shadows) if high or shadows else {"CastShadows": False})})
    return candle


def tavern_tables(doc):
    """Two long tables with benches and two small ones with stools, each with a candle, tankards and crockery."""
    for name, x, z in (("Tavern_TableNorth", -1.6, -1.6), ("Tavern_TableSouth", -1.6, 1.7)):
        add_prop(doc, "table", "kitchen", (x, 0, z), name=name)
        for side in (-1, 1):
            add_prop(doc, "bench", "long", (x, 0, round(z + side * 0.62, 3)), name=f"{name}_Bench{side + 1}")
    for name, x, z in (("Tavern_TableNE", 1.7, -2.7), ("Tavern_TableSE", 1.7, 2.6)):
        add_prop(doc, "table", "small", (x, 0, z), name=name)
        # Chairs, not the bar's tall stools: seated on a stool a customer's thighs would meet the small table's top.
        for side in (-1, 1):
            add_prop(doc, "chair", "plain", (round(x + side * 0.62, 3), 0, z), yaw=90 * side + 6 * side,
                     name=f"{name}_Chair{side + 1}")
    kitchen = prop_provenance("table", "kitchen")["bounds"]["max"][1]
    small = prop_provenance("table", "small")["bounds"]["max"][1]
    laid = [  # (table top, x, z, family, variant, yaw)
        (kitchen, -1.6, -1.6, None, None, 0), (kitchen, -2.15, -1.78, "tankard", "wood", 160),
        (kitchen, -1.12, -1.42, "tankard", "pewter", 20), (kitchen, -1.36, -1.78, "food", "roast", 25), (kitchen, -1.92, -1.4, "food", "loaf", -30),
        (kitchen, -0.98, -1.75, "pottery", "jug", 0),
        (kitchen, -1.6, 1.7, None, None, 0), (kitchen, -1.15, 1.52, "tankard", "wood", 200),
        (kitchen, -2.05, 1.9, "tankard", "wood", -10), (kitchen, -2.2, 1.55, "food", "cheese", 70), (kitchen, -1.42, 1.95, "food", "loaf", 15),
        (kitchen, -0.95, 1.85, "bottle", "squat", 0),
        (small, 1.7, -2.7, None, None, 0), (small, 1.45, -2.72, "tankard", "pewter", 260),
        (small, 1.7, 2.6, None, None, 0), (small, 1.9, 2.5, "tankard", "wood", 80), (small, 1.55, 2.75, "pottery", "mug", 0)]
    for index, (top, x, z, family, variant, yaw) in enumerate(laid):
        if family is None:
            # Without a shadow the small tables' stubs shine through their boards onto the counter's foot (on Medium they
            # still do: 2 ms of GPU). The other stub's and the mantel candles' shadows would hardly be seen.
            tavern_candle(doc, f"Tavern_Candle{index}", (x, top, z), shadows=index == 0, high=top == small)
        else:
            add_prop(doc, family, variant, (x, top, z), yaw=yaw, name=f"Tavern_{family}_{index}")


def tavern_stores(doc):
    """Along the west wall, by the torch: what did not fit behind the bar, and a river in an oak frame over it."""
    hx = TAVERN_HALF[0]
    for index, (family, variant, x, z, yaw) in enumerate((("barrel", "water", 0.36, 0.35, 0), ("barrel", "keg", 0.3, -0.25, 30), ("sack", "grain", 0.42, 1.05, 80),
                                                          ("crate", "small", 0.4, -0.95, 8), ("basket", "round", 0.4, -1.6, 0))):
        add_prop(doc, family, variant, (round(-hx + x, 3), 0, z), yaw=yaw, name=f"Tavern_Store{index}")
    add_picture(doc, "heron_river", (-hx + 0.004, 1.45, -0.05), yaw=-90.0, name="Tavern_Picture")


def tavern_customers(doc):
    """The customers, seated: each at its table, its seat SIT_BACK behind its feet, playing Sitting_Idle at its own
    pace so no two sway together."""
    for name, look, x, z, yaw, seat, speed in TAVERN_SEATED:
        yaw_rad = math.radians(yaw)
        # The entity faces its -Z: the feet go SIT_BACK forward of the seat.
        fx, fz = -math.sin(yaw_rad) * SIT_BACK, -math.cos(yaw_rad) * SIT_BACK
        customer = doc.add(name, Transform=transform((round(x + fx, 3), round(seat - SIT_HEIGHT, 3), round(z + fz, 3)), (0, yaw, 0)),
                           CapsuleCollider={"Radius": 0.3, "HalfHeight": 0.4, "Offset": [0, 0.7, 0]})
        character_model(doc, customer, look, clip="Sitting_Idle", speed=speed)
    # One stands by the fire with his arms folded.
    warming = doc.add("Customer_ByFire", Transform=transform((1.55, 0, -3.35), (0, 125, 0)),
                      CapsuleCollider={"Radius": 0.3, "HalfHeight": 0.6, "Offset": [0, 0.9, 0]})
    character_model(doc, warming, HATTED_TOWNSWOMAN, clip="Idle_FoldArms", speed=0.9)


def tavern_machinery(doc):
    """The north-west corner: the copper still on its firebox, the iron stove beside it; steam over the still's vent."""
    hx, hz = TAVERN_HALF
    still = prop_provenance("still", "copper")["bounds"]
    add_prop(doc, "still", "copper", (-hx + 0.05 + still["max"][0], 0, round(-hz + 0.05 + still["max"][2], 3)), yaw=180,
             name="Tavern_Still")
    stove = prop_provenance("stove", "box")["bounds"]
    add_prop(doc, "stove", "box", (-2.95, 0, round(-hz + 0.08 + stove["max"][2], 3)), yaw=180, name="Tavern_Stove")
    # The embers' glow on the floor before the firebox and the stove.
    lamp(doc, "Tavern_StillGlow", (-4.65, 0.35, -3.3), intensity=1.6, light_range=2.8, colour=(1.0, 0.42, 0.12), glow=False,
         shadows=False)
    lamp(doc, "Tavern_StoveGlow", (-2.95, 0.35, -3.6), intensity=1.4, light_range=2.6, colour=(1.0, 0.42, 0.12), glow=False,
         shadows=False)
    # Candles beside it: the copper shines by what it mirrors.
    candle_sconce(doc, "Tavern_StillCandles", (-hx, 1.45, -2.35), -90, intensity=2.0, light_range=3.4)
    doc.add("Tavern_Steam", Transform=transform((-4.6, 2.35, -3.95)),
            FogVolume={"Shape": "Sphere", "HalfExtents": [0.55, 0.7, 0.45], "Density": 0.9, "EdgeFade": 0.5,
                       "Color": [0.9, 0.9, 0.95]})


def tavern_torches(doc):
    """Torches in iron sconces round the walls, 1.55 m up; the sconces cast no shadow of their own torch."""
    hx, hz = TAVERN_HALF
    faces = {"north": ((0, -hz), 0), "south": ((0, hz), 180), "west": ((-hx, 0), 90), "east": ((hx, 0), -90)}
    for index, (wall, along, shadows) in enumerate(TAVERN_TORCHES):
        (wx, wz), yaw = faces[wall]
        out = 0.13  # the back plate's back from the pivot
        if wall in ("north", "south"):
            x, z = along, wz + (out if wall == "north" else -out)
        else:
            x, z = wx + (out if wall == "west" else -out), along
        sconce = add_prop(doc, "sconce", "torch", (x, 1.55, z), yaw=yaw, name=f"Tavern_Torch{index}", shadows=False)
        doc.add("Flame", sconce, Transform=transform((0, 0.84, 0.2)), Flame={"Height": 0.38, "Radius": 0.08, "Intensity": 4.0},
                PointLight={"Color": [1.0, 0.52, 0.22], "Intensity": 5.0, "Range": 6.5, "Flicker": 0.18, "SourceRadius": 0.5, **flame_shadows(shadows)})
        # The torch's soot on the wall above it, widening as it rises (DecalComponent).
        doc.add(f"Tavern_TorchSoot{index}", Transform=transform((x if wall in ("north", "south") else wx, 2.95,
                                                                   z if wall in ("west", "east") else wz), (0, yaw, 0)),
                Decal=TAVERN_SOOT)


def tavern_decals(doc):
    """The hall's marks (DecalComponent): soot on the chimney breast, ale spilt before the bar and under the tables,
    and the path worn dark from the door to the bar."""
    doc.add("Tavern_HearthSoot", Transform=transform((0, 1.95, -4.38)),
            Decal={**TAVERN_SOOT, "HalfExtents": [0.75, 0.45, 0.15], "Strength": 0.8})
    spill = {"Color": [0.045, 0.03, 0.018], "Strength": 0.55, "Softness": 0.7, "Breakup": 0.55, "NoiseScale": 0.12,
             "Wetness": 0.5}
    for index, (x, z, hx, hz) in enumerate([(TAVERN_BAR_X - 0.75, -0.4, 0.45, 1.1), (-1.6, -1.7, 0.5, 0.4),
                                            (-1.4, 1.8, 0.45, 0.35)]):
        doc.add(f"Tavern_Spill{index}", Transform=transform((x, 0, z)), Decal={**spill, "HalfExtents": [hx, 0.06, hz]})
    doc.add("Tavern_WornPath", Transform=transform((-3.0, 0, 2.4), (0, -50, 0)),
            Decal={"HalfExtents": [0.6, 0.06, 2.4], "Color": [0.05, 0.04, 0.03], "Strength": 0.35, "Softness": 0.8,
                   "Breakup": 0.6, "NoiseScale": 0.25})


def build_tavern():
    doc = Document("PenumbraScene")
    # The engine's candle-lit interior (it was made from this hall, 2026-12-17: ambient occlusion over the lamps' light,
    # cool shadows under warm light; stronger grading lost the dark detail the thief hides in).
    add_environment(doc, moon=0.0, preset="CandleLitInterior")
    hx, hz = TAVERN_HALF
    doc.add("Tavern_Room", Transform=transform((0, TAVERN_CEILING / 2, 0)),
            Room={"HalfExtents": [hx, TAVERN_CEILING / 2, hz], "SkyLight": 0.05, "Grime": TAVERN_GRIME[0],
                  "GrimeReach": TAVERN_GRIME[1], "Bounce": TAVERN_BOUNCE})
    # The hall's air: a thin haze of smoke the lights shine through, thicker under the beams.
    doc.add("Tavern_Haze", Transform=transform((0, TAVERN_CEILING / 2, 0)),
            FogVolume={"HalfExtents": [hx, TAVERN_CEILING / 2, hz], "Density": 0.006, "EdgeFade": 0.3, "Color": [1.0, 0.9, 0.8]})
    doc.add("Tavern_SmokeUnderBeams", Transform=transform((0, TAVERN_CEILING - 0.4, -1.0)),
            FogVolume={"HalfExtents": [hx, 0.45, hz - 1.0], "Density": 0.025, "EdgeFade": 0.4, "Color": [0.9, 0.85, 0.8]})
    # The picture's look (as in the crypt): deeper creases, more contrast, a glow round the flames.
    doc.add("Tavern_Look", Transform=transform((0, TAVERN_CEILING / 2, 0)),
            LookVolume={"HalfExtents": [hx + 1, TAVERN_CEILING, hz + 1], "EdgeFade": 0.5, "Contrast": 1.08, "Vignette": 0.2, "BloomIntensity": 0.07,
                        "SSAOIntensity": 1.4, "SSAODirect": 0.7})
    tavern_shell(doc)
    tavern_hearth(doc)
    tavern_night(doc)
    tavern_bar(doc)
    tavern_tables(doc)
    tavern_stores(doc)
    tavern_customers(doc)
    tavern_machinery(doc)
    tavern_torches(doc)
    tavern_decals(doc)
    # Music and the guests' murmur through the whole room. The music: every track the owner accepted, as a shuffled
    # playlist (none yet: no music, SceneStandards.md: no broken sound paths).
    music = sorted(f"Audio/Generated/{path.name}" for path in (ASSETS / "Audio/Generated").glob("TavernMusic_*.wav"))
    if music:
        doc.add("Tavern_Music", Transform=transform((-1.0, 2.0, 0.0)),
                AudioSource={"Clip": music[0], "Loop": False, "PlayOnStart": False, "Spatial": False, "Volume": 0.45},
                Script={"Script": "Scripts/World/Playlist.lua", "Properties": {"clips": ",".join(music)}})
    doc.add("Tavern_Murmur", Transform=transform((-1.0, 1.4, 0.0)),
            AudioSource={"Clip": "Audio/Generated/TavernMurmur_01.wav", "Loop": True, "PlayOnStart": True, "Spatial": False,
                         "Volume": 0.5})
    door_x = TAVERN_DOOR[0]
    # Coming in from the street (Scripts/World/Arrival.lua): just inside the door, facing the hall.
    doc.add("FromStreet", Transform=transform((door_x, 0.05, hz - 1.0)), Script={"Script": "Scripts/World/Arrival.lua"})
    add_player(doc, (door_x, 0.05, hz - 1.0), yaw=0)
    doc.add("Camera", Transform=transform((door_x, 1.6, hz - 1.0)), Camera={"VerticalFOV": 65.0, "NearClip": 0.05, "FarClip": 100.0})
    add_slice_mission(doc)
    doc.save("Scenes/Tavern.pscene")


# --------------------------------------------------------------------------------------------
# The street outside the tavern (docs/research/StreetBrief.md): a cobbled lane at night after rain, its concept art
# Textures/Pictures/concept_street.png. The lane runs north-south, 6 m between the upper storeys' faces; the houses'
# stone ground floors stand back under jettied half-timbered upper storeys (PropGen timber), roofs of shingles over
# them. The tavern's front is on the west side, its door, its sign and two lit windows; the door takes the thief in
# (Scripts/World/Passage.lua) and he comes out at FromTavern. North it ends at the churchyard's wall under the
# church's tower in the fog; south at an archway.
# --------------------------------------------------------------------------------------------

STREET_HALF = 3.0          # the upper storeys' faces from the lane's middle
STREET_SETBACK = 0.4       # the ground floors stand back under the jetty
STREET_BAYS = range(-4, 4) # 4 m bays along z: bay b spans z = 4b .. 4b + 4
STREET_GROUND, STREET_JETTY, STREET_UPPER = 4.0, 0.3, 3.0
# (side, bay): what the ground floor and the upper storey show in each bay; side -1 west, +1 east. Unlisted: plain.
STREET_TAVERN_BAYS = (0, 1)
STREET_PLAN = {
    (-1, -4): ("stone_window", "upper_window"), (-1, -3): ("stone_door", "upper_4m"), (-1, -2): ("stone_4m", "upper_window"),
    (-1, -1): ("stone_window", "upper_4m"), (-1, 0): ("stone_door", "upper_window"), (-1, 1): ("stone_window", "upper_window"),
    (-1, 2): ("stone_4m", "upper_4m"), (-1, 3): ("stone_door", "upper_window"),
    (1, -4): ("stone_door", "upper_window"), (1, -3): ("stone_window", "upper_4m"), (1, -2): ("stone_4m", "upper_window"),
    (1, -1): ("stone_door", "upper_window"), (1, 0): ("stone_window", "upper_4m"), (1, 1): ("stone_4m", "upper_window"),
    (1, 2): ("stone_door", "upper_4m"), (1, 3): ("stone_window", "upper_window"),
}
STREET_TAVERN_DOOR_BAY = 0
STREET_CRYPT_DOOR = (1, -4)  # the sexton's door at the lane's north end: down into the catacombs, on the mission only
SEXTONS_NOTICE = ("The old crypt is shut to all after dark. The far passage has fallen in under the mayor's garden and is "
                  "not safe. Whoever has my spare key, bring it back.")
# The concept's houses are not one row: some are boarded between their timbers instead of plastered, and some turn a
# steep gable to the lane (roof gable_steep, slope_steep, ridge_steep) instead of the row's long slope.
STREET_BOARDED = {(-1, -3), (-1, -2), (-1, 2), (-1, 3), (1, -4), (1, -1), (1, 2), (1, 3)}
STREET_GABLES = {(-1, -3), (-1, 2), (1, -4), (1, -1), (1, 2)}
STREET_TOP = STREET_GROUND + STREET_JETTY + STREET_UPPER  # the upper storeys' heads, where the roofs start
STREET_LANTERNS = [  # (side, z, casts shadows): wall lanterns, 2.9 m up on the ground floors
    (-1, -1.0, True), (1, -9.0, True), (-1, 9.5, False), (1, 6.0, False)]
STREET_WINDOW_LIGHT = {"Color": [1.0, 0.5, 0.2], "Intensity": 9.0, "Range": 7.0, "InnerAngle": 35.0, "OuterAngle": 68.0}
STREET_LANTERN = {"Color": [1.0, 0.58, 0.27], "Intensity": 20.0, "Range": 9.0, "Flicker": 0.04, "SourceRadius": 0.7}


def street_face_x(side, setback=0.0):
    """The x of a storey's centre line on one side of the lane (setback: how far behind the upper storeys' faces)."""
    return side * (STREET_HALF + 0.15 + setback)


def street_wall(doc, variant, position, yaw, name):
    """The kit's plain wall as what bodies and eyes meet; its relief stones are street_stone's (street_house_stone)."""
    wall = doc.add(name, Transform=transform(position, (0, yaw, 0)), Surface=dict(SURFACES["Stone"]))
    for index, box_ in enumerate(prop_provenance("wall", variant)["collision"]):
        doc.add(f"Collider{index}", wall, Transform=transform(box_["center"]), BoxCollider={"HalfExtents": box_["half_extents"]})


def street_house_stone(doc, side, house):
    """The ground floor of one house, two bays wide: its stones, its corners, its windows and the frame of its door
    (PropGen street_stone). Its openings must be the plan's."""
    bays = [2 * house - 4, 2 * house - 3]
    variant = "tavern" if side < 0 and bays[0] == STREET_TAVERN_BAYS[0] else f"{'west' if side < 0 else 'east'}_{house}"
    plan = tuple({"stone_window": "window", "stone_door": "door", "stone_4m": "plain"}[STREET_PLAN[(side, bay)][0]] for bay in bays[::-side])
    assert plan == tuple(prop_provenance("street_stone", variant)["parameters"]["bays"]), (variant, plan)
    mesh_only(doc, f"Street_Ground{'W' if side < 0 else 'E'}{house}", ("street_stone", variant), (side * (STREET_HALF + STREET_SETBACK), 0, bays[1] * 4.0),
              yaw=90.0 if side > 0 else -90.0)


def street_house_bay(doc, side, bay):
    """One 4 m bay of a house front: its ground floor's wall and door, the jetty, the half-timbered upper storey, the roof's slope."""
    z = bay * 4.0 + 2.0
    yaw = 90.0 if side > 0 else -90.0  # the pieces' fronts (-Z) towards the lane
    ground, upper = STREET_PLAN.get((side, bay), ("stone_4m", "upper_4m"))
    tag = f"{'W' if side < 0 else 'E'}{bay + 4}"
    if side < 0 and bay == STREET_TAVERN_DOOR_BAY:
        ground = "stone_door"
    if (side, bay) in STREET_BOARDED:
        upper = upper.replace("upper_", "upper_boards_")
    street_wall(doc, ground.replace("stone_", "rubble_"), (street_face_x(side, STREET_SETBACK), 0, z), yaw, f"Street_Wall{tag}")
    if ground == "stone_door":
        # A closed plank door in the doorway (the tavern's opens the way in, Passage.lua).
        door = add_prop(doc, "door", "house", (street_face_x(side, STREET_SETBACK) - side * 0.05, 0, z), yaw=yaw,
                        name=f"Street_Door{tag}")
        if side < 0 and bay == STREET_TAVERN_DOOR_BAY:
            doc.set_component(door, "Script", {"Script": "Scripts/World/Passage.lua", "Properties": {
                "scene": "Scenes/Tavern.pscene", "arrival": "FromStreet", "prompt": "go into the tavern"}})
        if (side, bay) == STREET_CRYPT_DOOR:
            doc.set_component(door, "Script", {"Script": "Scripts/World/Passage.lua", "Properties": {
                "scene": SLICE_MANOR, "prompt": "go down into the old crypt", "mission_only": True}})
    if ground == "stone_window" and side < 0 and bay in STREET_TAVERN_BAYS:
        # The room's light through the tavern's glass, out onto the cobbles (a spot just outside the pane).
        doc.add(f"Street_WindowLight{tag}", Transform=transform((side * (STREET_HALF + STREET_SETBACK - 0.07), 1.8, z), (-35, yaw, 0)),
                SpotLight=dict(STREET_WINDOW_LIGHT, CastShadows=False))
    add_prop(doc, "timber", "jetty_4m", (street_face_x(side), STREET_GROUND, z), yaw=yaw, name=f"Street_Jetty{tag}")
    add_prop(doc, "timber", upper, (street_face_x(side), STREET_GROUND + STREET_JETTY, z), yaw=yaw, name=f"Street_Upper{tag}")
    if (side, bay) in STREET_GABLES:
        street_gable(doc, side, z, yaw, tag)
        return
    # The roof's slope: its eave 0.3 m out over the upper storey, rising away from the lane.
    run = prop_provenance("roof", "slope")["bounds"]["max"][2]  # the eave is `run` in front of the slope's pivot
    roof_x = side * (STREET_HALF - 0.3) + side * run
    add_prop(doc, "roof", "slope", (roof_x, STREET_GROUND + STREET_JETTY + STREET_UPPER - 0.1, z), yaw=yaw,
             name=f"Street_Roof{tag}")


def street_gable(doc, side, z, yaw, tag):
    """A steep gable over a bay's upper storey, turned to the lane, and its roof running back into the block: two
    slopes meeting under a ridge across the lane's direction (roof.py, 55 degrees). Numbers from the pieces' bounds:
    the slope's underside lies on the gable's bargeboards, its eave 0.35 m out over the gable's face."""
    add_prop(doc, "roof", "gable_steep", (street_face_x(side), STREET_TOP, z), yaw=yaw, name=f"Street_Gable{tag}")
    half_run = prop_provenance("roof", "slope_steep")["bounds"]["max"][2]
    x = street_face_x(side) + side * (3.0 - 0.35)
    base = STREET_TOP - 0.3
    for index, (offset, turn) in enumerate(((-half_run, 0.0), (half_run, 180.0))):
        add_prop(doc, "roof", "slope_steep", (x, base, z + offset), yaw=turn, name=f"Street_GableSlope{tag}_{index}")
    peak = prop_provenance("roof", "gable_steep")["bounds"]["max"][1]
    add_prop(doc, "roof", "ridge_steep", (x, STREET_TOP + peak - 0.35, z), name=f"Street_GableRidge{tag}")


def street_tavern_front(doc):
    """The tavern's sign over its door, on an iron bracket: the boar (Textures/Pictures/tavern_sign_boar.png) on both
    faces of the board."""
    z = STREET_TAVERN_DOOR_BAY * 4.0 + 2.0 + 1.3
    provenance = prop_provenance("bracket", "sign")
    p = provenance["parameters"]
    face_x = -(STREET_HALF + STREET_SETBACK)      # the ground floor's street face on the west side
    sign = add_prop(doc, "bracket", "sign", (face_x + p["wall"], 3.1 - p["drop"], z), yaw=-90.0, name="Street_TavernSign")
    width, height = p["board"]
    picture = material((1, 1, 1), roughness=0.9)
    picture["AlbedoTexture"] = "Textures/Pictures/tavern_sign_boar.png"
    board_y = p["drop"] + 0.45 - 0.015 - 0.12 - height / 2
    board_z = -(p["reach"] + 0.15) / 2 - 0.05 + p["wall"]
    for index, offset in enumerate((-0.0215, 0.0215)):
        doc.add(f"Picture{index}", sign, Transform=transform((offset, board_y, board_z), (0, 90.0 if offset > 0 else -90.0, 0),
                                                              scale=(width - 0.06, height - 0.06, 0.002)),
                Mesh={"Mesh": "builtin:cube", "CastShadows": False}, Material=picture)


def street_lanterns(doc):
    provenance = prop_provenance("bracket", "lantern_amber")
    p = provenance["parameters"]
    for index, (side, z, shadows) in enumerate(STREET_LANTERNS):
        face = side * (STREET_HALF + STREET_SETBACK)
        yaw = 90.0 if side > 0 else -90.0
        x = face - side * p["wall"]
        y = 2.9 - p["drop"]
        add_prop(doc, "bracket", "lantern_amber", (x, y, z), yaw=yaw, name=f"Street_Lantern{index}", shadows=False)
        # The light in the lantern's panes: `light` from the pivot, its -Z towards the lane.
        doc.add(f"Street_LanternLight{index}", Transform=transform((x - side * -p["light"][2], y + p["light"][1], z)),
                PointLight=dict(STREET_LANTERN, **flame_shadows(shadows)))


def street_crypt_door(doc):
    """What marks the sexton's door among the houses': an iron cross over it, his notice beside it and, so the eye finds
    both from down the lane, a votive lamp under the cross and candles somebody lit on the pavement."""
    side, bay = STREET_CRYPT_DOOR
    z = bay * 4.0 + 2.0
    face = side * (STREET_HALF + STREET_SETBACK)
    iron = material((0.05, 0.05, 0.055), roughness=0.5, metallic=0.7)
    for name, offset, size in (("Upright", 0.0, (0.04, 0.7, 0.07)), ("Arm", 0.12, (0.04, 0.07, 0.42))):
        doc.add(f"Street_CryptCross{name}", Transform=transform((face - side * 0.03, 2.95 + offset, z), scale=size),
                Mesh={"Mesh": "builtin:cube", "CastShadows": False}, Material=iron)
    add_readable(doc, "SextonsNotice", (face - side * 0.012, 1.55, z + 1.1), 90.0 if side > 0 else -90.0, "notice",
                 SEXTONS_NOTICE, "The sexton")
    # On the door's other side: a planter stands under the notice.
    tavern_candle(doc, "Street_CryptCandles", (face - side * 0.3, 0.01, z - 1.0), cluster=True, light={"Color": [1.0, 0.68, 0.36], "Range": 3.6})
    # The votive lamp: red glass on a short bracket over the door, just under the cross; no shadow map.
    doc.add("Street_CryptLamp", Transform=transform((face - side * 0.3, 2.5, z), scale=(0.09, 0.14, 0.09)),
            Mesh={"Mesh": "builtin:cylinder", "CastShadows": False},
            Material=material((0.25, 0.03, 0.02), roughness=0.3, emissive=2.5, emissive_color=(1.0, 0.22, 0.08)))
    doc.add("Street_CryptLampArm", Transform=transform((face - side * 0.15, 2.59, z), scale=(0.3, 0.025, 0.025)),
            Mesh={"Mesh": "builtin:cube", "CastShadows": False}, Material=iron)
    doc.add("Street_CryptLampLight", Transform=transform((face - side * 0.4, 2.45, z)),
            PointLight={"Color": [1.0, 0.36, 0.16], "Intensity": 3.0, "Range": 4.5, "Flicker": 0.1, "CastShadows": False})


def street_ends(doc):
    """North: a house and the churchyard's wall across the lane's end, the church's tower beyond them. South:
    an archway. Invisible walls keep the thief in the lane."""
    grey = (0.2, 0.2, 0.18)
    # North: across the lane from the west houses to a gap on the east.
    north = -16.0
    # A house front across the lane (stone below, timber above), facing south; the lane turns east past its corner. The
    # window's bay runs on behind the west row's corner.
    front_z = north - 0.15
    street_wall(doc, "rubble_window", (-2.4, 0, front_z - STREET_SETBACK), 180.0, "Street_NorthWall0")
    street_wall(doc, "rubble_2m", (0.6, 0, front_z - STREET_SETBACK), 180.0, "Street_NorthWall1")
    mesh_only(doc, "Street_NorthGround", ("street_stone", "north_house"), (-1.4, 0, north - STREET_SETBACK), yaw=180.0)
    add_prop(doc, "timber", "jetty_4m", (-1.4, STREET_GROUND, front_z), yaw=180.0, name="Street_NorthJetty")
    add_prop(doc, "timber", "upper_window", (-1.4, STREET_GROUND + STREET_JETTY, front_z), yaw=180.0, name="Street_NorthUpper")
    box(doc, "Street_NorthHouse", (-1.4, 3.6, front_z - 3.6), (4.0, 7.2, 6.0), (0.02, 0.018, 0.016), collider=False, roughness=1.0)
    # The churchyard's wall closes the gap beside it: the mission brings the thief to the sexton's door right here.
    box(doc, "Street_ChurchyardWall", (2.6, 1.6, north - 0.35), (2.8, 3.2, 0.5), grey, surface="Stone")
    drawn_elsewhere(tagged(doc, "Street_ChurchyardWall"), grey)
    mesh_only(doc, "Street_ChurchyardStones", ("street_stone", "churchyard"), (2.6, 0, north - 0.1), yaw=180.0)
    doc.add("Street_NorthInvisible", Transform=transform((2.2, 2.0, north - 1.0), scale=(2.4, 4.0, 0.3)),
            BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]})
    # The church's tower, far in the fog, on the lane's axis as the concept has it: it closes the view up the
    # lane over the house at its end.
    mesh_only(doc, "Street_ChurchTower", ("street_stone", "tower"), (0.5, 0.0, -44.0), shadows=False)
    # South: a wall across the lane with an archway, the way out barred for now.
    south = 16.0
    add_prop(doc, "arch", "passage", (0.0, 0.0, south + 0.2), name="Street_Arch")
    for side in (-1, 1):
        box(doc, f"Street_ArchWall{side + 1}", (side * 3.2, 3.5, south + 0.35), (2.4, 7.0, 0.6), grey, surface="Stone")
        drawn_elsewhere(tagged(doc, f"Street_ArchWall{side + 1}"), grey)
    mesh_only(doc, "Street_Gate", ("street_stone", "gate"), (0.0, 0.0, south + 0.05))
    doc.add("Street_SouthInvisible", Transform=transform((0.0, 2.0, south - 0.3), scale=(4.0, 4.0, 0.3)),
            BoxCollider={"HalfExtents": [0.5, 0.5, 0.5]})


# Lit upper windows: somebody still awake behind the glass, a dim warm glow (no light of their own: it would cost a
# light for little). (side, bay), each an upper_window bay of STREET_PLAN.
STREET_LIT_WINDOWS = [(1, -2), (-1, -4), (1, 3)]
STREET_LIT_PANE = (1.0, 0.55, 0.22)
# The fronts' dressing (shutters, window boxes, plants by the doors, ivy, rain pipes, weeds) comes from the facade kit
# (Tools/PropGen/propgen/facade.py): its rules on this plan, this seed.
# Livelier than the kit's defaults (pipes, plants and weeds as in the concept); seed 48 hangs one shutter from its last
# hinge and puts four pipes down the fronts. Ivy finds room in one bay a side: the rest of the stone is windows, doors
# and lanterns (the hand-placed ivy before the kit had grown over a lantern).
STREET_DRESSING_RULES = facade_kit.Rules(seed=48, pipes=0.25, weeds=0.7, ivy=0.8, door_plants=0.8, window_boxes=0.5)
# What already stands at the houses' feet or hangs on their walls (the kit keeps clear): (side, storey, z, half).
STREET_KEEP_CLEAR = [
    (-1, "foot", 4.8, 0.65), (-1, "foot", 7.4, 0.45), (-1, "foot", -7.15, 1.1), (-1, "foot", 0.35, 0.75),  # casks, stock, bench
    (1, "foot", -9.2, 0.4), (1, "foot", -2.3, 0.7), (1, "foot", 9.0, 0.4), (1, "foot", 6.9, 0.75),
    (-1, "ground", 3.3, 0.6), (-1, "ground", 3.05, 0.25),                                            # the sign, the slate
    (-1, "upper", -4.6, 0.15), (1, "upper", -4.6, 0.15),                                             # the washing line
    (-1, "upper", -9.0, 0.15), (1, "upper", -12.0, 0.15), (-1, "upper", 11.0, 0.15), (1, "upper", 9.5, 0.15),  # bunting
]


def street_facades():
    """The lane's two fronts for the facade kit: their openings, lanterns and kept-clear spots, the houses' joints."""
    sizes = {}
    for family, variants in (("shutter", ("ground_open", "ground_closed", "ground_hanging", "upper_open", "upper_closed",
                                          "upper_hanging")),
                             ("ivy", ("patch", "tall", "corner")), ("planter", ("pot", "tub", "window_box")),
                             ("weeds", ("tuft", "tuft_dry"))):
        for variant in variants:
            try:
                bounds = prop_provenance(family, variant)["bounds"]
            except FileNotFoundError:
                continue  # no such prop (a ground floor's shutter never hangs)
            sizes[(family, variant)] = max(-bounds["min"][0], bounds["max"][0])
    facades = []
    for side in (-1, 1):
        openings, fixtures = [], []
        for bay in STREET_BAYS:
            ground, upper = STREET_PLAN.get((side, bay), ("stone_4m", "upper_4m"))
            if side < 0 and bay == STREET_TAVERN_DOOR_BAY:
                ground = "stone_door"
            z = bay * 4.0 + 2.0
            if ground == "stone_window":  # the tavern's windows are lit
                openings.append(facade_kit.Opening("window", facade_kit.GROUND, z, 0.8, lit=side < 0 and bay in STREET_TAVERN_BAYS))
            elif ground == "stone_door":
                openings.append(facade_kit.Opening("door", facade_kit.GROUND, z, 1.4))
            if upper == "upper_window":
                openings.append(facade_kit.Opening("window", facade_kit.UPPER, z, 0.9, lit=(side, bay) in STREET_LIT_WINDOWS))
        fixtures += [facade_kit.Fixture(facade_kit.GROUND, z, 0.35, "lantern") for s, z, _ in STREET_LANTERNS if s == side]
        fixtures += [facade_kit.Fixture(storey, z, half) for s, storey, z, half in STREET_KEEP_CLEAR if s == side]
        joints = [bay * 4.0 for bay in STREET_BAYS if bay > STREET_BAYS[0]]
        facades.append(facade_kit.Facade("W" if side < 0 else "E", STREET_BAYS[0] * 4.0, (STREET_BAYS[-1] + 1) * 4.0,
                                         openings, fixtures, joints, kerb=1.07))
    return facades, sizes


def street_facade_dressing():
    """The kit's pieces for the lane, each with its side (-1 west, +1 east)."""
    facades, sizes = street_facades()
    return [(-1 if piece.facade == "W" else 1, piece)
            for piece in facade_kit.dress(facades, STREET_DRESSING_RULES, sizes)]


def street_cloth(doc, name, variant, ends, heading=0.0):
    """Bunting or washing hung across the lane: `ends` the middle of the line between the cord's two ends."""
    height = prop_provenance("street_cloth", variant)["parameters"]["height"]
    mesh_only(doc, name, ("street_cloth", variant), (ends[0], round(ends[1] - height, 3), ends[2]), yaw=heading)


def street_dressing(doc):
    """What lives in the lane: casks and crates by the tavern, a cooper's yard of stock under a jetty, a washtub and a
    rain barrel, washing hung across the lane between the upper storeys, a few windows still lit. Nothing stands in
    the thief's way up the lane's middle: the props keep to the houses' feet, under the jetties."""
    west, east = -(STREET_HALF + STREET_SETBACK), STREET_HALF + STREET_SETBACK
    # (family, variant, x, y, z, yaw): x from the ground floors' faces, props at their foot.
    props = [
        # By the tavern's front, between its door and its second window: the cellar's empties waiting for the cart.
        ("barrel", "keg", west + 0.32, 0.0, 4.5, 10.0), ("barrel", "keg", west + 0.32, 0.0, 5.15, -25.0),
        ("barrel", "keg", west + 0.32, 0.5, 4.5, 70.0), ("crate", "banded", west + 0.4, 0.0, 7.4, 4.0),
        # A neighbour's stock under the jetty, west, north of the tavern.
        ("crate", "large", west + 0.42, 0.0, -7.1, 2.0), ("crate", "small", west + 0.42, 0.722, -7.15, -12.0),
        ("sack", "grain", west + 0.3, 0.0, -7.95, 80.0), ("sack", "flour", west + 0.3, 0.0, -6.35, 100.0),
        # Across the lane: the rain barrel by a door, the washtub turned to drain against the wall, a pail.
        ("barrel", "water", east - 0.34, 0.0, -9.2, 0.0), ("bucket", "washtub", east - 0.38, 0.0, -2.6, 0.0),
        ("bucket", "well", east - 0.25, 0.0, -1.95, 30.0),
        # South, east: the washing's basket and a crate by the door it came out of.
        ("basket", "laundry", east - 0.3, 0.0, 9.0, 15.0), ("crate", "long", east - 0.32, 0.0, 6.9, 90.0),
    ]
    for index, (family, variant, x, y, z, yaw) in enumerate(props):
        add_prop(doc, family, variant, (x, y, z), yaw=yaw, name=f"Street_Dressing{index}_{family}")
    # Washing on a line across the lane between two upper windows' sills, out of reach, swaying nowhere (no wind).
    line_z, line_y = -4.6, 6.55
    street_cloth(doc, "Street_WashingLine", "washing", (0.0, line_y, line_z))
    # By the tavern's door: a bench against the wall, the landlord's slate of the day's fare beside the door.
    add_prop(doc, "bench", "short", (west + 0.2, 0.0, 0.35), yaw=-90.0, name="Street_TavernBench")
    box(doc, "Street_TavernSlate", (west + 0.012, 1.6, 3.05), (0.02, 0.42, 0.34), (0.04, 0.035, 0.03), collider=False,
        roughness=0.7)
    # The fronts' dressing from the facade kit (street_facade_dressing): shutters, window boxes, plants by the doors,
    # ivy, rain pipes and weeds. No shadows: flat on walls or low, they cost the lanterns' shadow maps hundreds of draws
    # for shadows nobody sees.
    counts = {}
    pipe = material((0.04, 0.04, 0.045), roughness=0.5, metallic=0.6)
    for side, piece in street_facade_dressing():
        index = counts[piece.kind] = counts.get(piece.kind, -1) + 1
        yaw = 90.0 if side > 0 else -90.0
        face = side * (STREET_HALF + STREET_SETBACK)  # the ground floor's street face
        z = piece.along
        if piece.kind == "shutter":
            # The pivot is the sill line on the wall's face; the leaves stand just proud of the stone or of the timbers
            # (wall.py, timber.py: 0.15 m from the centre line, the timbers 0.03 m more).
            closed = piece.variant.endswith("_closed")
            if piece.storey == facade_kit.GROUND:
                surface, sill, out = street_face_x(side, STREET_SETBACK) - side * 0.15, 1.0, 0.04 if closed else 0.03
            else:
                surface, sill, out = street_face_x(side) - side * 0.18, STREET_GROUND + STREET_JETTY + 0.85, 0.03
            # A hanging leaf hangs below the sill: the prop's base is its foot, the sill line 1 m under the prop's top.
            drop = prop_provenance("shutter", piece.variant)["bounds"]["max"][1] - 1.0
            add_prop(doc, "shutter", piece.variant, (surface - side * out, sill - drop, z), yaw=yaw,
                     name=f"Street_Shutter{index}", shadows=False)
        elif piece.kind == "window_box":
            add_prop(doc, "planter", "window_box", (face - side * 0.12, 0.84, z), yaw=yaw, name=f"Street_WindowBox{index}",
                     shadows=False)
        elif piece.kind == "planter":
            add_prop(doc, "planter", piece.variant, (face - side * piece.offset, 0.0, z), yaw=31.0 * index,
                     name=f"Street_Planter{index}", shadows=False)
        elif piece.kind == "ivy":  # PropGen ivy: the pivot 3 cm in front of the wall
            add_prop(doc, "ivy", piece.variant, (face - side * 0.03, 0.0, z), yaw=yaw, name=f"Street_Ivy{index}", shadows=False)
        elif piece.kind == "pipe":  # down the fronts from the eaves, iron gone black: the upper storey's face, then the ground's
            for part, (wall_face, y0, y1) in enumerate(((STREET_HALF, STREET_GROUND + STREET_JETTY, STREET_TOP),
                                                        (STREET_HALF + STREET_SETBACK, 0.1, STREET_GROUND))):
                doc.add(f"Street_Pipe{index}_{part}", Transform=transform((side * (wall_face - 0.07), (y0 + y1) / 2, z),
                                                                          scale=(0.08, y1 - y0, 0.08)),
                        Mesh={"Mesh": "builtin:cylinder", "CastShadows": False}, Material=pipe)
        elif piece.kind == "weeds":
            add_prop(doc, "weeds", piece.variant, (round(face - side * piece.offset, 3), 0.0, z), yaw=(97.0 * index) % 360,
                     name=f"Street_Weeds{index}", shadows=False)
    for index, (x, z) in enumerate(((west + 0.7, 5.9), (west + 0.6, -7.5), (east - 0.6, 8.4))):
        add_prop(doc, "weeds", "straw", (x, 0.0, z), yaw=37.0 * index, name=f"Street_Straw{index}", shadows=False)
    # Bunting across the lane, sagging between the upper storeys (the concept's flags): faded reds, ochres, blues.
    for name, variant, z0, z1, y in (("Street_Bunting0", "bunting_north", -9.0, -12.0, 5.6), ("Street_Bunting1", "bunting_south", 11.0, 9.5, 5.3)):
        street_cloth(doc, name, variant, (0.0, y, (z0 + z1) / 2), heading=math.degrees(math.atan2(z0 - z1, 2 * STREET_HALF)))
    # Chimneys of rubble stone through the roofs.
    for index, (side, z) in enumerate(((-1, -5.2), (-1, 6.8), (1, 1.2), (1, 13.0), (-1, -13.5), (1, -10.5))):
        mesh_only(doc, f"Street_Chimney{index}", ("street_stone", "chimney"), (side * (STREET_HALF + 2.6), 7.2, z), shadows=False)
    # Lit upper windows: a warm pane just in front of the prop's dark glass (timber.py: the glass 0.09 m in from the
    # street face, WINDOW = 0.9 x 1.0 on a 0.85 m sill), behind its mullion and transom.
    for side, bay in STREET_LIT_WINDOWS:
        assert STREET_PLAN[(side, bay)][1] == "upper_window", (side, bay)
        z = bay * 4.0 + 2.0
        box(doc, f"Street_LitPane{'W' if side < 0 else 'E'}{bay + 4}",
            (street_face_x(side) - side * 0.105, STREET_GROUND + STREET_JETTY + 0.85 + 0.5, z), (0.008, 1.0, 0.9),
            (0.1, 0.06, 0.03), emissive=0.35, emissive_color=STREET_LIT_PANE, collider=False)


def street_decals(doc):
    """The lane's marks (DecalComponent, as in the tavern): soot over the wall lanterns, damp running down under the
    ground floors' windows (and their boxes' watering), mud trodden out of the doors and splashes under the rain
    pipes. No rising damp along the walls' feet: at night under the fog it did not read, and it cost the most (each
    long box meets many draws). Each box lies across the ground floor's face (x = +-3.4 m) or on the ground."""
    face = STREET_HALF + STREET_SETBACK

    def wall(name, side, y, z, half, decal):
        doc.add(name, Transform=transform((side * face, y, z), (0, 90.0 if side > 0 else -90.0, 0)),
                Decal={**decal, "HalfExtents": [half[0], half[1], 0.15]})

    def ground(name, x, z, half, decal):
        doc.add(name, Transform=transform((x, 0.0, z)), Decal={**decal, "HalfExtents": [half[0], 0.08, half[1]]})

    for index, (side, z, _) in enumerate(STREET_LANTERNS):
        # From the lamp's cage up to the jetty's beam.
        wall(f"Street_LanternSoot{index}", side, 3.35, z, (0.4, 0.65), TAVERN_SOOT)
    damp = {"Color": [0.012, 0.015, 0.008], "Strength": 0.8, "Softness": 0.6, "Breakup": 0.6, "NoiseScale": 0.08,
            "Wetness": 0.5}
    windows = sorted(key for key, (ground_floor, _) in STREET_PLAN.items() if ground_floor == "stone_window")
    for index, (side, bay) in enumerate(windows):
        wall(f"Street_SillDamp{index}", side, 0.55, bay * 4.0 + 2.0, (0.32, 0.42), damp)
    mud = {"Color": [0.05, 0.035, 0.02], "Strength": 0.5, "Softness": 0.75, "Breakup": 0.55, "NoiseScale": 0.2,
           "Wetness": 0.8}
    doors = sorted(key for key, (ground_floor, _) in STREET_PLAN.items() if ground_floor == "stone_door")
    for index, (side, bay) in enumerate(doors):
        tavern = side < 0 and bay == STREET_TAVERN_DOOR_BAY
        ground(f"Street_DoorMud{index}", side * (face - 0.7), bay * 4.0 + 2.0, (0.75 if tavern else 0.55, 1.0 if tavern else 0.7),
               {**mud, "Strength": 0.6 if tavern else 0.45})
    pipes = [(side, piece.along) for side, piece in street_facade_dressing() if piece.kind == "pipe"]
    for index, (side, z) in enumerate(pipes):
        ground(f"Street_PipeSplash{index}", side * (face - 0.3), z, (0.35, 0.4), {**mud, "Color": [0.02, 0.02, 0.018]})


def build_street():
    doc = Document("PenumbraScene")
    # The engine's night street after rain (made from this lane: thin cold fog, wet stones, water in the hollows).
    # The moon stands high behind the church: it reaches the cobbles and the west fronts, and glitters on the wet lane
    # towards whoever looks up it.
    add_environment(doc, moon=0.6, preset="NightStreetAfterRain", moon_rotation=(-52, 160, 0))
    # The lane: cobbles between the ground floors, mud and muddy cobbles along their foot.
    width = 2 * (STREET_HALF + STREET_SETBACK)
    length = 34.0
    box(doc, "Street_Cobbles", (0, -0.5, 0), (width, 1.0, length), (0.3, 0.3, 0.3), surface="Stone",
        mat=tiled_material("Textures/Cobblestone/cobblestone_1001", 0.95, (length / 1.4, width / 1.4), 0.03))
    for side in (-1, 1):
        # Flagstones along the houses' feet, a kerb of dressed stone between them and the cobbles (the concept's
        # pavement); low enough to walk over without a step.
        box(doc, f"Street_Pavement{side + 1}", (side * (STREET_HALF + STREET_SETBACK - 0.45), 0.004, 0), (0.9, 0.01, length),
            (0.3, 0.3, 0.3), collider=False,
            mat=tiled_material("Textures/StoneFloor/stone_floor_1000", 0.5, (length / 1.2, 0.75), 0.02))
        mesh_only(doc, f"Street_Kerb{side + 1}", ("street_stone", "kerb"), (side * (STREET_HALF + STREET_SETBACK - 0.975), 0.0, 0), yaw=90.0 * side, shadows=False)
    for side in (-1, 1):
        for bay in STREET_BAYS:
            street_house_bay(doc, side, bay)
        for house in range(len(STREET_BAYS) // 2):
            street_house_stone(doc, side, house)
        # The houses' bodies behind their fronts: dark rooms behind every doorway and window, and the mass the roofs
        # stand on (nobody goes in; the thief's way in is the tavern's door).
        depth = 6.0
        body_x = side * (STREET_HALF + STREET_SETBACK + 0.3 + depth / 2)
        # The floor under the ground floors' walls and in their doorways, flush with the cobbles: through the gap
        # under a door the eye met nothing (the fog's colour, a pale strip at every threshold).
        box(doc, f"Street_Thresholds{side + 1}", (side * (STREET_HALF + STREET_SETBACK + 0.35), -0.051, 0), (0.7, 0.1, 32.0),
            (0.02, 0.018, 0.016), collider=False, roughness=1.0)
        box(doc, f"Street_Houses{side + 1}", (body_x, 3.6, 0), (depth, 7.2, 32.0), (0.02, 0.018, 0.016), collider=False,
            roughness=1.0)
    street_tavern_front(doc)
    street_lanterns(doc)
    street_crypt_door(doc)
    street_ends(doc)
    street_dressing(doc)
    street_decals(doc)
    # The watch walks the lane (Scripts/World/Watchman.lua): neutral ground, no Perception, he only says good evening.
    doc.add("Navigation", Transform=transform(), NavMesh={})
    route = waypoints(doc, "Street_Watch", [(1.4, 0.05, -13.0), (1.4, 0.05, 13.0)])
    watchman = doc.add("Street_Watchman", Transform=transform((1.4, 0.05, -6.0), (0, 180, 0)),
                       CharacterController={"Radius": 0.3, "Height": 1.8},
                       Script={"Script": "Scripts/World/Watchman.lua", "Properties": {"waypoints": ",".join(route)}})
    character_model(doc, watchman, WATCHMAN, lantern=True)
    # His lantern is one of the lane's: as warm, and weaker than a guard's beam (the fog went white in front of him).
    beam = next(e for e in reversed(doc.entities) if "SpotLight" in e["Components"])
    beam["Components"]["SpotLight"].update(Color=STREET_LANTERN["Color"], Intensity=16.0, Range=11.0)
    door_z = STREET_TAVERN_DOOR_BAY * 4.0 + 2.0
    arrival = (-(STREET_HALF + STREET_SETBACK) + 1.2, 0.05, door_z)
    doc.add("FromTavern", Transform=transform(arrival), Script={"Script": "Scripts/World/Arrival.lua"})
    add_player(doc, arrival, yaw=0)  # up the lane, north, as the concept looks
    doc.add("Camera", Transform=transform((arrival[0], 1.6, arrival[2])), Camera={"VerticalFOV": 65.0, "NearClip": 0.05,
                                                                                 "FarClip": 150.0})
    add_slice_mission(doc)
    doc.save("Scenes/Street.pscene")


def build_project_file():
    project = {"Name": "Penumbra Demo", "StartScene": "Scenes/Menu.pscene", "AssetDirectory": "Assets",
               "WindowWidth": 1600, "WindowHeight": 900}
    (ROOT / "project.json").write_text(json.dumps(project, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    build_project_file()
    write_sockets_lua()
    write_faces_lua()
    write_wardrobe_lua()
    build_prefabs()
    build_stealth_level()
    build_menu()
    build_feature_test()
    build_duel_lab()
    build_duel_house()
    build_perception_lab()
    build_ai_lab()
    build_physics_lab()
    build_cloister()
    build_mood_lab()
    build_mission1()
    build_mayors_manor()
    build_stress()
    build_audio()
    build_audio_lab()
    build_character_lab()
    build_sight_lab()
    build_picture_lab()
    build_tavern()
    build_street()
    build_prop_lab()
    build_character_studio()
    write_cast()
    print(f"Demo project written to {ROOT}")
