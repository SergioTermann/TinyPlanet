# Generates the explorer as a rigged human with MPFB (the open-source MakeHuman plugin for Blender) and exports
# it for Unreal: out/explorer.fbx + out/textures/*.png + out/info.json, plus preview renders.
#
#   cd Tools/Character
#   BLENDER_USER_RESOURCES="$PWD/blender_user" /Applications/Blender.app/Contents/MacOS/Blender -b --python make_human.py
#
# TP_STYLE=toon makes the cartoon version instead (out_toon/): the same body and skeleton with an animation head
# (toon_head.py): a larger head whose face is smoothed into a simple form with a narrow chin and a small nose,
# eyes, brows and mouth drawn on it, and hair modelled as solid locks instead of hair cards. It uses the flat
# textures that toon_textures.py writes to out_toon/gen, so run that first (python3 toon_textures.py).
# TP_EYES scales the drawn eyes.
#
# The isolated BLENDER_USER_RESOURCES folder holds the MPFB extension and the CC0 "makehuman system assets" pack,
# so nothing in the normal Blender profile is touched.

import json
import math
import os
import shutil
import sys

import bpy
from mathutils import Vector

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from bl_ext.blender_org.mpfb.services.humanservice import HumanService
from bl_ext.blender_org.mpfb.services.locationservice import LocationService
from bl_ext.blender_org.mpfb.services.targetservice import TargetService

HERE = os.path.dirname(os.path.abspath(__file__))
TOON = os.environ.get("TP_STYLE", "") == "toon"
OUT = os.path.join(HERE, "out_toon" if TOON else "out")
TEX = os.path.join(OUT, "textures")
os.makedirs(TEX, exist_ok=True)

DATA = LocationService.get_user_data()
SYS_TARGETS = LocationService.get_mpfb_data("targets")


def asset(*parts):
    p = os.path.join(DATA, *parts)
    if not os.path.exists(p):
        raise RuntimeError("missing asset " + p)
    return p


# ---------------------------------------------------------------- the person
bpy.ops.wm.read_factory_settings(use_empty=True)

macro = TargetService.get_default_macro_info_dict()
macro.update({"gender": 1.0, "age": 0.5, "muscle": 0.62, "weight": 0.47, "proportions": 0.6, "height": float(os.environ.get("TP_HEIGHT", "0.59"))})
if TOON:
    macro.update({"muscle": 0.5, "weight": 0.42})
macro["race"] = {"asian": 1.0, "caucasian": 0.0, "african": 0.0}
body = HumanService.create_human(scale=0.1, macro_detail_dict=macro)
body.name = "Body"

# A few detail targets on top of the macro shape: (folder, target, weight)
DETAILS = [
    ("eyes", "l-eye-scale-incr", 0.3), ("eyes", "r-eye-scale-incr", 0.3),
    ("eyes", "l-eye-height2-incr", 0.45), ("eyes", "r-eye-height2-incr", 0.45),
    ("chin", "chin-jaw-drop-decr", 0.2),
    ("head", "head-oval", 0.3),
]
if TOON:
    # The head shape of an animation character: larger and younger, with soft cheeks and a narrow chin. (The nose
    # and mouth targets only make the face flatter before toon_head smooths it; its eyes and mouth are drawn on.)
    DETAILS = [
        ("head", "head-age-decr", 0.25), ("head", "head-scale-horiz-incr", 0.35), ("head", "head-scale-vert-incr", 0.4), ("head", "head-scale-depth-incr", 0.4),
        ("head", "head-oval", 0.5), ("head", "head-invertedtriangular", 0.25),
        ("chin", "chin-width-decr", 0.4), ("chin", "chin-bones-decr", 0.5), ("chin", "chin-prominent-decr", 0.5), ("chin", "chin-height-decr", 0.3),
        ("cheek", "l-cheek-bones-decr", 0.7), ("cheek", "r-cheek-bones-decr", 0.7), 
        ("nose", "nose-scale-horiz-decr", 0.8), ("nose", "nose-scale-depth-decr", 1.0), ("nose", "nose-scale-vert-decr", 0.6), ("nose", "nose-volume-decr", 0.8),
        ("nose", "nose-nostrils-width-decr", 0.4), ("nose", "nose-flaring-decr", 0.5), ("nose", "nose-point-up", 0.3), ("nose", "nose-hump-decr", 0.5),
        ("mouth", "mouth-scale-horiz-decr", 0.45), ("mouth", "mouth-scale-depth-decr", 0.6), ("mouth", "mouth-upperlip-volume-decr", 1.0), ("mouth", "mouth-lowerlip-volume-decr", 1.0),
        ("mouth", "mouth-upperlip-height-decr", 0.5), ("mouth", "mouth-lowerlip-height-decr", 0.5), ("mouth", "mouth-angles-up", 0.4), ("mouth", "mouth-laugh-lines-out", 0.6),
    ]
for folder, name, weight in DETAILS:
    path = os.path.join(SYS_TARGETS, folder, name + ".target.gz")
    if os.path.exists(path):
        TargetService.load_target(body, path, weight=min(weight, 1.0), name=name)
        if weight > 1.0:
            key = body.data.shape_keys.key_blocks[-1]
            key.slider_max = max(key.slider_max, weight)
            key.value = weight
    else:
        print("TP: no target", path)

TargetService.bake_targets(body)
if TOON:
    import toon_head
    toon_head.shape_face(body)
    toon_face = toon_head.smooth_face(body)

rig = HumanService.add_builtin_rig(body, "game_engine", import_weights=True)
rig.name = "Armature"

HumanService.set_character_skin(asset("skins", "young_asian_male", "young_asian_male.mhmat"), body, skin_type="MAKESKIN")

PARTS = [
    ("Eyes", asset("eyes", "high-poly", "high-poly.mhclo")),
    ("Eyebrows", asset("eyebrows", "eyebrow001", "eyebrow001.mhclo")),
    ("Eyelashes", asset("eyelashes", "eyelashes02", "eyelashes02.mhclo")),
    ("Teeth", asset("teeth", "teeth_base", "teeth_base.mhclo")),
    ("Tongue", asset("tongue", "tongue01", "tongue01.mhclo")),
    ("Hair", asset("hair", os.environ.get("TP_HAIR", "short01"), os.environ.get("TP_HAIR", "short01") + ".mhclo")),   # (the cartoon head grows its own, below)
    ("Clothes", asset("clothes", os.environ.get("TP_SUIT", "male_casualsuit05"), os.environ.get("TP_SUIT", "male_casualsuit05") + ".mhclo")),
    ("Clothes", asset("clothes", os.environ.get("TP_SHOES", "shoes04"), os.environ.get("TP_SHOES", "shoes04") + ".mhclo")),
]
for kind, path in PARTS:
    if TOON and kind != "Clothes":      # the cartoon head has its own hair and a drawn face (no eyeballs, lashes, teeth)
        continue
    before = set(bpy.data.objects)
    HumanService.add_mhclo_asset(path, body, asset_type=kind, subdiv_levels=0, material_type="MAKESKIN")
    for o in set(bpy.data.objects) - before:
        o.name = kind + "_" + os.path.splitext(os.path.basename(path))[0]

if TOON:
    if not os.path.exists(os.path.join(OUT, "gen", "face_diffuse.png")):
        raise RuntimeError("run toon_textures.py first")
    toon_head.build(body, rig, toon_face, os.path.join(OUT, "gen", "face_diffuse.png"), float(os.environ.get("TP_EYES", "1.25")))
    # flat-colour textures from toon_textures.py instead of the photographic ones
    GEN = os.path.join(OUT, "gen")
    for o in bpy.data.objects:
        key = "skin" if o.name == "Body" else ("shoes" if "shoes" in o.name else o.name.split("_")[0].lower())
        img = os.path.join(GEN, key + "_diffuse.png")
        for m in (o.data.materials if o.type == "MESH" else []):
            for n in (m.node_tree.nodes if m and m.use_nodes else []):
                if n.type == "TEX_IMAGE" and n.image and "normal" not in n.image.filepath.lower() and "_ao" not in n.image.filepath.lower():
                    if not os.path.exists(img):
                        raise RuntimeError("run toon_textures.py first: missing " + img)
                    n.image = bpy.data.images.load(img)

meshes = [o for o in bpy.data.objects if o.type == "MESH"]
print("TP: objects", [(o.name, len(o.data.vertices), [m.name for m in o.data.materials], [m.type for m in o.modifiers]) for o in meshes])
print("TP: rig bones", len(rig.data.bones), "height", max((o.matrix_world @ Vector(c)).z for o in meshes for c in o.bound_box))

# ---------------------------------------------------------------- textures + material names
info = {"materials": {}, "bones": {}}
for o in meshes:
    for m in o.data.materials:
        if not m:
            continue
        slot = m.name.split(".")[-1] if o.name == "Body" else ""
        m.name = "MH_" + (("Skin_" + slot) if o.name == "Body" else o.name.split("_")[0] + ("_shoes" if "shoes" in o.name else ""))
        texs = {}
        if m.use_nodes:
            for n in m.node_tree.nodes:
                if n.type == "TEX_IMAGE" and n.image:
                    src = bpy.path.abspath(n.image.filepath)
                    role = "normal" if "normal" in os.path.basename(src).lower() else ("ao" if "_ao" in os.path.basename(src).lower() else "diffuse")
                    if TOON and role != "diffuse":
                        continue
                    dst = os.path.join(TEX, m.name + "_" + role + ".png")
                    if os.path.exists(src):
                        shutil.copyfile(src, dst)
                        texs[role] = os.path.basename(dst)
        info["materials"][m.name] = texs
for b in rig.data.bones:
    h = rig.matrix_world @ b.head_local
    t = rig.matrix_world @ b.tail_local
    info["bones"][b.name] = {"head": [round(v * 100, 2) for v in h], "tail": [round(v * 100, 2) for v in t], "parent": b.parent.name if b.parent else None}
with open(os.path.join(OUT, "info.json"), "w") as f:
    json.dump(info, f, indent=1)

# ---------------------------------------------------------------- skin ambient occlusion
# The game has no global illumination, so nostrils, eye sockets, ears and the skin under the collar would be lit by
# the open sky like any other surface. Bake how enclosed each bit of skin is and let the material darken it.
if os.environ.get("TP_BAKE_AO", "1") == "1" and not TOON:   # (flat cartoon skin has no use for it)
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = 128
    if not scene.world:
        scene.world = bpy.data.worlds.new("BakeWorld")
    scene.world.light_settings.distance = 0.06
    # hair cards, brows and lashes are mostly transparent: as occluders they would print dark rectangles on the skin
    cards = [o for o in meshes if o.name.split("_")[0] in ("Eyebrows", "Eyelashes", "Hair")]
    for o in cards:
        o.hide_render = True
    img = bpy.data.images.new("SkinAO", 2048, 2048, alpha=False)
    img.generated_color = (1, 1, 1, 1)
    img.colorspace_settings.name = "Non-Color"
    added = []
    for m in body.data.materials:
        if m and m.use_nodes:
            n = m.node_tree.nodes.new("ShaderNodeTexImage")
            n.image = img
            m.node_tree.nodes.active = n
            added.append((m, n))
    bpy.ops.object.select_all(action="DESELECT")
    body.select_set(True)
    bpy.context.view_layer.objects.active = body
    bpy.ops.object.bake(type="AO", margin=8, use_clear=False)
    img.filepath_raw = os.path.join(TEX, "MH_Skin_body_ao.png")
    img.file_format = "PNG"
    img.save()
    for m, n in added:
        m.node_tree.nodes.remove(n)
    for o in cards:
        o.hide_render = False
    info["materials"].setdefault("MH_Skin_body", {})["ao"] = "MH_Skin_body_ao.png"
    with open(os.path.join(OUT, "info.json"), "w") as f:
        json.dump(info, f, indent=1)
    print("TP: baked skin AO")

# ---------------------------------------------------------------- preview renders
if os.environ.get("TP_PREVIEW", "1") == "1":
    scene = bpy.context.scene
    scene.render.engine = "BLENDER_WORKBENCH"
    scene.display.shading.light = "STUDIO"
    scene.display.shading.color_type = "TEXTURE"
    scene.display.shading.show_specular_highlight = not TOON
    scene.display.shading.show_backface_culling = TOON     # as the game draws it
    scene.render.resolution_x = 900
    scene.render.resolution_y = 1200
    scene.render.film_transparent = False
    world = bpy.data.worlds.new("W")
    scene.world = world
    cam_data = bpy.data.cameras.new("Cam")
    cam = bpy.data.objects.new("Cam", cam_data)
    scene.collection.objects.link(cam)
    scene.camera = cam

    def shot(name, target, dist, yaw_deg, lens=70):
        cam_data.lens = lens
        yaw = math.radians(yaw_deg)
        pos = Vector(target) + Vector((math.sin(yaw) * dist, -math.cos(yaw) * dist, 0.02))
        cam.location = pos
        d = Vector(target) - pos
        cam.rotation_euler = d.to_track_quat("-Z", "Y").to_euler()
        scene.render.filepath = os.path.join(OUT, name + os.environ.get("TP_TAG", "") + ".png")
        bpy.ops.render.render(write_still=True)

    top = max((o.matrix_world @ Vector(c)).z for o in meshes for c in o.bound_box)
    shot("preview_face", (0, 0, top - 0.13), 0.85, 0)
    shot("preview_face34", (0, 0, top - 0.13), 0.85, 35)
    shot("preview_body", (0, 0, top * 0.52), 3.6, 20, 60)
    shot("preview_back", (0, 0, top * 0.52), 3.6, 160, 60)
    bpy.data.objects.remove(cam)

# ---------------------------------------------------------------- export
if os.environ.get("TP_EXPORT", "1") != "1":
    sys.exit(0)
# One level of subdivision on the skin and clothes: the base meshes are coarse enough to show facets up close.
for o in meshes:
    if o.name == "Body" or o.name.startswith("Clothes"):
        sub = o.modifiers.new("TPSubdiv", "SUBSURF")
        sub.levels = 1
        sub.render_levels = 1
        sub.use_custom_normals = True   # keeps the cartoon head's rounded shading normals
bpy.ops.object.select_all(action="DESELECT")
for o in meshes + [rig]:
    o.select_set(True)
bpy.context.view_layer.objects.active = rig
bpy.ops.export_scene.fbx(
    filepath=os.path.join(OUT, "explorer.fbx"), use_selection=True, object_types={"ARMATURE", "MESH"},
    use_mesh_modifiers=True, mesh_smooth_type="FACE", add_leaf_bones=False, bake_anim=False,
    use_armature_deform_only=False, primary_bone_axis="Y", secondary_bone_axis="X",
    apply_scale_options="FBX_SCALE_NONE", axis_forward="-Z", axis_up="Y", path_mode="AUTO")
print("TP: done")
