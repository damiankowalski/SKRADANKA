-- Written by Tools/BuildDemoProject.py (WARDROBE): do not edit. Per character file: its parts (mesh nodes a
-- character shows or hides, Mesh.HiddenNodes) and the looks it can wear, each the parts it shows.
return {
    ["Female.glb"] = {
        parts = { "Ranger_Acc_Pauldrons", "Ranger_Arms", "Ranger_Arms_Bracer", "Ranger_Body", "Ranger_Body_Belt_1", "Ranger_Body_Belt_2", "Ranger_Feet", "Ranger_Head_Hood", "Ranger_Legs", "Peasant_Arms", "Peasant_Gloves", "Peasant_Body", "Peasant_Feet", "Peasant_Shafts", "Peasant_Legs", "Hands", "Dress_Bodice", "Dress_Sleeves", "Dress_Skin", "Dress_Overskirt", "Dress_Underskirt", "Dress_Belt", "Blouse_Body", "Blouse_Sleeves", "Blouse_Skirt", "Blouse_Sash", "Hair_Long", "Hair_Braid", "Hair_Loose", "Hair_Loose_Back", "Hair_Buns", "Hair_BuzzedFemale", "Hat_Felt", "Hat_Cap", "Hair_Under_Long", "Hair_Under_BuzzedFemale", "Cloak", "Hair_Ponytail", "Hair_Braid_Back" },
        looks = {
            ["barmaid"] = { "Peasant_Arms", "Peasant_Body", "Peasant_Feet", "Peasant_Shafts", "Peasant_Legs", "Hands", "Hair_Buns" },
            ["huntress"] = { "Ranger_Arms", "Ranger_Arms_Bracer", "Ranger_Body", "Ranger_Body_Belt_1", "Ranger_Body_Belt_2", "Ranger_Feet", "Ranger_Legs", "Hair_Buns" },
            ["huntress, hooded"] = { "Ranger_Acc_Pauldrons", "Ranger_Arms", "Ranger_Arms_Bracer", "Ranger_Body", "Ranger_Body_Belt_1", "Ranger_Body_Belt_2", "Ranger_Feet", "Ranger_Head_Hood", "Ranger_Legs", "Hair_BuzzedFemale" },
            ["maid"] = { "Peasant_Feet", "Peasant_Legs", "Hands", "Dress_Bodice", "Dress_Sleeves", "Dress_Skin", "Dress_Overskirt", "Dress_Underskirt", "Dress_Belt", "Hair_Long", "Hair_Braid", "Hair_Braid_Back" },
            ["townswoman"] = { "Peasant_Arms", "Peasant_Gloves", "Peasant_Body", "Peasant_Feet", "Peasant_Shafts", "Peasant_Legs", "Hair_Long" },
            ["townswoman, braid down the back"] = { "Peasant_Arms", "Peasant_Gloves", "Peasant_Body", "Peasant_Feet", "Peasant_Shafts", "Peasant_Legs", "Hair_BuzzedFemale", "Hair_Braid_Back" },
            ["townswoman, cap"] = { "Peasant_Arms", "Peasant_Gloves", "Peasant_Body", "Peasant_Feet", "Peasant_Shafts", "Peasant_Legs", "Hat_Cap", "Hair_Under_Long" },
            ["townswoman, felt hat"] = { "Peasant_Arms", "Peasant_Gloves", "Peasant_Body", "Peasant_Feet", "Peasant_Shafts", "Peasant_Legs", "Hat_Felt", "Hair_Under_Long" },
            ["townswoman, hooded"] = { "Ranger_Head_Hood", "Peasant_Arms", "Peasant_Gloves", "Peasant_Body", "Peasant_Feet", "Peasant_Shafts", "Peasant_Legs", "Cloak" },
            ["townswoman, hooded, no cloak"] = { "Ranger_Head_Hood", "Peasant_Arms", "Peasant_Gloves", "Peasant_Body", "Peasant_Feet", "Peasant_Shafts", "Peasant_Legs" },
            ["townswoman, ponytail"] = { "Peasant_Arms", "Peasant_Gloves", "Peasant_Body", "Peasant_Feet", "Peasant_Shafts", "Peasant_Legs", "Hair_BuzzedFemale", "Hair_Ponytail" },
            ["woman in white"] = { "Peasant_Feet", "Peasant_Legs", "Hands", "Dress_Skin", "Blouse_Body", "Blouse_Sleeves", "Blouse_Skirt", "Blouse_Sash", "Hair_Loose", "Hair_Loose_Back" },
        },
    },
    ["Male.glb"] = {
        parts = { "Ranger_Acc_Pauldron", "Ranger_Arms", "Ranger_Arms_Bracer", "Ranger_Body", "Ranger_Body_Belt_1", "Ranger_Body_Belt_2", "Ranger_Feet_Boots", "Ranger_Head_Hood", "Ranger_Legs", "Peasant_Arms", "Peasant_Body", "Peasant_Feet", "Peasant_Legs", "Hair_SimpleParted", "Hair_Buzzed", "Hair_Beard", "Hat_Felt", "Hat_Cap", "Helmet_Kettle", "Hair_Under_SimpleParted", "Hair_Under_Buzzed", "Armour_Gambeson", "Armour_Breastplate", "Cloak", "Hair_Tonsure", "Hair_Ponytail" },
        looks = {
            ["cook"] = { "Peasant_Arms", "Peasant_Body", "Peasant_Feet", "Peasant_Legs", "Hat_Cap", "Hair_Under_Buzzed" },
            ["lay brother"] = { "Peasant_Arms", "Peasant_Body", "Peasant_Feet", "Peasant_Legs", "Hair_Tonsure" },
            ["ranger"] = { "Ranger_Arms", "Ranger_Arms_Bracer", "Ranger_Body", "Ranger_Body_Belt_1", "Ranger_Body_Belt_2", "Ranger_Feet_Boots", "Ranger_Legs", "Hair_SimpleParted" },
            ["sergeant"] = { "Ranger_Acc_Pauldron", "Ranger_Arms", "Ranger_Arms_Bracer", "Ranger_Body", "Ranger_Body_Belt_1", "Ranger_Body_Belt_2", "Ranger_Feet_Boots", "Ranger_Head_Hood", "Ranger_Legs", "Armour_Breastplate" },
            ["townsman, felt hat"] = { "Peasant_Arms", "Peasant_Body", "Peasant_Feet", "Peasant_Legs", "Hat_Felt", "Hair_Under_SimpleParted" },
            ["townsman, hooded"] = { "Ranger_Head_Hood", "Peasant_Arms", "Peasant_Body", "Peasant_Feet", "Peasant_Legs", "Cloak" },
            ["townsman, hooded, no cloak"] = { "Ranger_Head_Hood", "Peasant_Arms", "Peasant_Body", "Peasant_Feet", "Peasant_Legs" },
            ["townsman, ponytail"] = { "Peasant_Arms", "Peasant_Body", "Peasant_Feet", "Peasant_Legs", "Hair_Buzzed", "Hair_Ponytail" },
            ["watchman"] = { "Ranger_Arms", "Ranger_Arms_Bracer", "Ranger_Feet_Boots", "Ranger_Legs", "Hair_Beard", "Helmet_Kettle", "Hair_Under_SimpleParted", "Armour_Gambeson" },
            ["watchman, bare-headed"] = { "Ranger_Arms", "Ranger_Arms_Bracer", "Ranger_Body", "Ranger_Body_Belt_1", "Ranger_Body_Belt_2", "Ranger_Feet_Boots", "Ranger_Legs", "Hair_SimpleParted", "Hair_Beard" },
            ["watchman, no gambeson"] = { "Ranger_Arms", "Ranger_Arms_Bracer", "Ranger_Body", "Ranger_Body_Belt_1", "Ranger_Body_Belt_2", "Ranger_Feet_Boots", "Ranger_Legs", "Hair_Beard", "Helmet_Kettle", "Hair_Under_SimpleParted" },
        },
    },
    ["Thief.glb"] = {
        parts = { "Cloak", "Ranger_Arms", "Ranger_Arms_Bracer", "Ranger_Body", "Ranger_Body_Belt_1", "Ranger_Body_Belt_2", "Ranger_Feet_Boots", "Ranger_Head_Hood", "Ranger_Legs" },
        looks = {
            ["thief"] = { "Cloak", "Ranger_Arms", "Ranger_Arms_Bracer", "Ranger_Body", "Ranger_Body_Belt_1", "Ranger_Body_Belt_2", "Ranger_Feet_Boots", "Ranger_Head_Hood", "Ranger_Legs" },
            ["thief, cloak off"] = { "Ranger_Arms", "Ranger_Arms_Bracer", "Ranger_Body", "Ranger_Body_Belt_1", "Ranger_Body_Belt_2", "Ranger_Feet_Boots", "Ranger_Head_Hood", "Ranger_Legs" },
        },
    },
    ["Witch.glb"] = {
        parts = { "Peasant_Arms", "Peasant_Gloves", "Peasant_Feet", "Peasant_Shafts", "Peasant_Legs", "Hands", "Hair_Long", "Witch_Dress", "Witch_Sleeves", "Witch_Cuffs", "Witch_Skirt", "Witch_Overskirt", "Witch_Cord", "Witch_Shawl", "Witch_Hood", "Witch_Scarf" },
        looks = {
            ["witch"] = { "Peasant_Feet", "Peasant_Legs", "Hands", "Hair_Long", "Witch_Dress", "Witch_Sleeves", "Witch_Cuffs", "Witch_Skirt", "Witch_Overskirt", "Witch_Cord", "Witch_Shawl", "Witch_Hood", "Witch_Scarf" },
            ["witch, hood down"] = { "Peasant_Feet", "Peasant_Legs", "Hands", "Hair_Long", "Witch_Dress", "Witch_Sleeves", "Witch_Cuffs", "Witch_Skirt", "Witch_Overskirt", "Witch_Cord", "Witch_Shawl", "Witch_Scarf" },
        },
    },
}
