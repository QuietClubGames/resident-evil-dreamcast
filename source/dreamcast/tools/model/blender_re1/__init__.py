"""RE1 Dreamcast models in Blender.

Install the zip that dreamcast/tools/model/make_blender_addon.py builds
(Edit > Preferences > Add-ons > Install from Disk), then set the two folders
in the add-on's preferences. It adds:

  File > Import > RE1 Model (.emd)    a game model, ready to edit
  File > Export > RE1 Model (.emd)    back to a game model
  the RE1 tab in the 3D view's sidebar (N): a character picker, the checks
  the game needs (with fixes), the animations with a play button and your
  own labels, and sending a model straight to a costume folder.

The conversion is emdtool.py's (the command-line tool), run inside Blender.
"""
bl_info = {
    "name": "RE1 Dreamcast models",
    "author": "RE1 Dreamcast port",
    "version": (1, 1, 0),
    "blender": (4, 0, 0),
    "location": "File > Import/Export > RE1 Model; 3D View > Sidebar > RE1",
    "description": "Resident Evil 1 (PC) models in and out of Blender, for the Dreamcast port",
    "category": "Import-Export",
}

import contextlib
import io
import math
import os
import sys
import tempfile

import bpy
from mathutils import Matrix, Vector
from bpy.props import BoolProperty, CollectionProperty, EnumProperty, IntProperty, StringProperty
from bpy_extras.io_utils import ExportHelper, ImportHelper

from . import emdtool

# The game's models, as the picker offers them: (file, name, playable)
MODELS = [
    ("CHAR10.EMD", "Chris", True),
    ("CHAR11.EMD", "Jill", True),
    ("CHAR12.EMD", "Barry (playable model)", True),
    ("CHAR13.EMD", "Rebecca", True),
    ("EM1020.EMD", "Chris as the partner", False),
    ("EM1021.EMD", "Jill as the partner", False),
    ("EM1022.EMD", "Barry in the story", False),
    ("EM1023.EMD", "Rebecca as the partner", False),
    ("EM1024.EMD", "Wesker", False),
    ("EM1027.EMD", "Richard", False),
    ("EM1028.EMD", "Enrico", False),
    ("EM1000.EMD", "Zombie (white coat)", False),
    ("EM1011.EMD", "Zombie (green coat)", False),
    ("EM1001.EMD", "Zombie (naked)", False),
    ("EM1002.EMD", "Cerberus", False),
    ("EM1005.EMD", "Crow", False),
    ("EM1007.EMD", "Wasp", False),
    ("EM100A.EMD", "Adder", False),
    ("EM1003.EMD", "Web Spinner", False),
    ("EM1006.EMD", "Hunter", False),
    ("EM1009.EMD", "Chimera", False),
    ("EM100B.EMD", "Neptune", False),
    ("EM1004.EMD", "Black Tiger", False),
    ("EM100D.EMD", "Yawn (first)", False),
    ("EM1012.EMD", "Yawn (second)", False),
    ("EM100C.EMD", "Tyrant (laboratory)", False),
    ("EM1010.EMD", "Tyrant (helipad)", False),
]
# Each playable character's weapon files (Players/), as the game picks them
# (g_weaponPathTable): walking, running, aiming and firing live here, one
# file per weapon held; W?0 is empty-handed.
WEAPON_NAMES = {"0": "No weapon (walk, run)", "1": "Knife", "2": "Beretta", "3": "Shotgun", "4": "Colt Python",
                "5": "Flamethrower", "6": "Bazooka", "7": "Rocket launcher", "B": "Weapon 11 (?)"}
WEAPONS = {
    "CHAR10.EMD": ["W00", "W01", "W02", "W03", "W04", "W05", "W06", "W07", "W0B", "W18", "W08"],
    "CHAR11.EMD": ["W10", "W11", "W12", "W13", "W14", "W15", "W16", "W17", "W1B", "W18", "W08"],
    "CHAR12.EMD": ["W00", "W01", "W02", "W03", "W04", "W05", "W06", "W07", "W0B", "W18", "W08"],
    "CHAR13.EMD": ["W30", "W11", "W32", "W13", "W14", "W15", "W16", "W17", "W1B"],
}


def weapon_label(w):
    if w == "W18":
        return "Ingram"
    if w == "W08":
        return "MINIMI"
    return WEAPON_NAMES.get(w[2], w)


TRIANGLE_BUDGET = 1200
# What a playable model's own animations are, read off the contact sheet (a
# "?" where it is a guess). Walking and running are not here: the game takes
# them from the weapon files (Players/Wxx.EMW), one set per weapon held.
PLAYER_LABELS = {0: "stand", 1: "hit?", 2: "hit?", 3: "hit?", 4: "death fall"}
# The same for a weapon file's moves (every weapon file starts with these).
WEAPON_LABELS = {0: "turn on the spot?", 1: "stand", 2: "walk", 3: "run", 4: "kneel (pick up?)",
                 5: "raise the weapon", 6: "aim ahead", 7: "fire ahead", 8: "fire ahead?", 9: "aim up", 10: "fire up",
                 11: "aim down", 12: "fire down", 13: "fire down?", 14: "lower the weapon?"}          # about what the Deadly Silence outfits are


def prefs():
    return bpy.context.preferences.addons[__name__].preferences


class RE1Preferences(bpy.types.AddonPreferences):
    bl_idname = __name__
    game_folder: StringProperty(
        name="Game folder", subtype='DIR_PATH',
        description="The PC game's USA folder (the one with ENEMY in it)",
        default=r"F:\NonSteam\Resident Evil GOG\USA")
    overrides_folder: StringProperty(
        name="Disc overrides folder", subtype='DIR_PATH',
        description="dreamcast/overrides/USA in the re1-dreamcast folder: costumes are written under it",
        default=r"C:\Users\user\Documents\Decomp RE1\re1-dreamcast\dreamcast\overrides\USA")

    def draw(self, context):
        self.layout.prop(self, "game_folder")
        self.layout.prop(self, "overrides_folder")
        self.layout.operator("re1.update_addon", icon='FILE_REFRESH')


def find_file(folder, name):
    """`name` in `folder`, whatever the case of the letters."""
    if not os.path.isdir(folder):
        return None
    for f in os.listdir(folder):
        if f.upper() == name.upper():
            return os.path.join(folder, f)
    return None


def disc_file(sub, name):
    """`sub`/`name` as the disc has it: the port's own copy from the
    overrides folder when there is one (fixed weapon files, the Saturn's
    Tick...), else the PC game's."""
    for root in (prefs().overrides_folder, prefs().game_folder):
        folder = bpy.path.abspath(root)
        d = find_file(folder, sub) if folder else None
        f = find_file(d, name) if d else None
        if f:
            return f
    return None


def game_model_path(name):
    return disc_file("ENEMY", name)


def run_quietly(fn, *args):
    """emdtool prints its notes and stops with SystemExit on a problem:
    -> (ok, the lines it printed or the problem)."""
    out = io.StringIO()
    try:
        with contextlib.redirect_stdout(out):
            fn(*args)
    except SystemExit as e:
        return False, str(e) or out.getvalue()
    return True, out.getvalue()


def re1_armature(context):
    """The RE1 armature being worked on: the active object's, or the only one."""
    ob = context.active_object
    while ob is not None:
        if ob.type == 'ARMATURE' and "re1_base" in ob:
            return ob
        ob = ob.parent
    arms = [o for o in context.scene.objects if o.type == 'ARMATURE' and "re1_base" in o]
    return arms[0] if len(arms) == 1 else None


def meshes_of(arm):
    """The meshes that go into the game (not a New human's reference body)."""
    return [o for o in arm.children_recursive if o.type == 'MESH' and not o.get("re1_reference")]


# The game's front is +X in its own space; every model is shown turned a
# quarter so it faces -Y, Blender's front (numpad 1 shows its face). The
# turn is the skeleton object's own rotation, taken off while exporting.
FRONT_TURN = -1.5707963267948966
# Blender units per real metre at the game's scale (Chris, 1.8 m, stands 2.95)
GAME_SIZE = 1.64


def face_front(arm):
    arm.rotation_mode = 'XYZ'
    arm.rotation_euler = (0.0, 0.0, FRONT_TURN)


def to_game(p):
    """A point given facing -Y in metres -> the game's space (facing +X)
    at the game's size."""
    x, y, z = p
    return (-y * GAME_SIZE, x * GAME_SIZE, z * GAME_SIZE)


BONE_COLOURS = {"L": 'THEME04', "R": 'THEME01'}       # left blue, right red; the middle yellow


def dress_bones(arm):
    """Bones you can read: octahedral, in front of the body, coloured by
    side (left blue, right red, the middle yellow)."""
    arm.data.display_type = 'STICK'      # thin lines on top of the body, not spikes hiding it
    arm.show_in_front = True
    for b in arm.data.bones:
        side = b.name.split("_")[1] if "_" in b.name else ""
        palette = BONE_COLOURS.get(side, 'THEME09')
        try:
            b.color.palette = palette
            arm.pose.bones[b.name].color.palette = palette
        except AttributeError:
            pass
    for pb in arm.pose.bones:
        pb.custom_shape = None          # the glTF importer's grey balls


def action_fcurves(act):
    """An action's F-curves (Blender 4.4 and later keep them in slots)."""
    if hasattr(act, "fcurves"):
        return list(act.fcurves)
    out = []
    for layer in getattr(act, "layers", []):
        for strip in layer.strips:
            for bag in getattr(strip, "channelbags", []):
                out.extend(bag.fcurves)
    return out


def part_points(arm):
    """Each bone's body part: its vertices (rest pose, armature space)."""
    inv = arm.matrix_world.inverted()
    pts = {}
    for m in arm.children_recursive:
        if m.type != 'MESH' or m.get("re1_reference"):
            continue
        groups = {g.index: g.name for g in m.vertex_groups}
        for v in m.data.vertices:
            g = max(v.groups, key=lambda g: g.weight, default=None)
            if g is not None and g.weight > 0 and g.group in groups:
                pts.setdefault(groups[g.group], []).append(inv @ (m.matrix_world @ v.co))
    return pts


def bone_tails(arm):
    """Where each bone should end so it runs through its own body part:
    to its one child's joint (shoulder to elbow, hip to knee); otherwise
    (the chest, the hips, the head, hands and feet) towards its children
    or the middle of its part, as far as the part reaches."""
    from mathutils import Vector
    pts = part_points(arm)
    out = {}
    for b in arm.data.bones:
        head = b.head_local
        kids = [c.head_local for c in b.children if (c.head_local - head).length > 1e-4]
        if len(kids) == 1:
            out[b.name] = kids[0].copy()
            continue
        mine = pts.get(b.name, [])
        aim = (sum(kids, Vector()) / len(kids) - head) if kids else Vector()
        if aim.length < 0.02 and mine:
            aim = sum(mine, Vector()) / len(mine) - head
        if aim.length < 1e-4:
            continue
        aim.normalize()
        reach = max((max((p - head).dot(aim) for p in mine) * 0.9) if mine else 0.0, b.length * 0.35, 0.03)
        out[b.name] = head + aim * reach
    return out


def aim_bones(arm, actions):
    """Point every bone through its body part (the glTF importer leaves the
    chest and head as stubs and the feet pointing down through the floor),
    then fix `actions` so every pose is exactly what it was: a bone's moves
    are kept relative to its new direction."""
    from mathutils import Quaternion, Vector
    ctx = bpy.context
    tails = bone_tails(arm)
    old = {b.name: b.matrix_local.to_3x3() for b in arm.data.bones}
    try:
        keep = ctx.view_layer.objects.active
        ctx.view_layer.objects.active = arm
        bpy.ops.object.mode_set(mode='EDIT')
        for eb in arm.data.edit_bones:
            eb.use_connect = False
        for eb in arm.data.edit_bones:
            t = tails.get(eb.name)
            if t is not None and (t - eb.head).length > 1e-4:
                z = eb.z_axis.copy()
                eb.tail = t
                eb.align_roll(z)        # its sideways turn kept as near as it can be
        bpy.ops.object.mode_set(mode='OBJECT')
        ctx.view_layer.objects.active = keep
    except RuntimeError:
        return
    # each bone's move in its own frame: rest @ move = rest' @ move', so
    # move' = C^-1 move C with C = rest^-1 rest'
    turn = {}
    for b in arm.data.bones:
        c = old[b.name].inverted() @ b.matrix_local.to_3x3()
        if any(abs(c[i][j] - (i == j)) > 1e-6 for i in range(3) for j in range(3)):
            turn[b.name] = c
    for act in actions:
        curves = {}
        for fc in action_fcurves(act):
            if fc.data_path.startswith('pose.bones["'):
                name = fc.data_path.split('"')[1]
                prop = fc.data_path.rsplit(".", 1)[-1]
                if name in turn and prop in ("location", "rotation_quaternion"):
                    curves.setdefault((name, prop), {})[fc.array_index] = fc
        for (name, prop), chans in curves.items():
            c = turn[name]
            size = 3 if prop == "location" else 4
            frames = sorted({k.co.x for fc in chans.values() for k in fc.keyframe_points})
            rest_val = [0.0, 0.0, 0.0] if size == 3 else [1.0, 0.0, 0.0, 0.0]
            vals = [[chans[i].evaluate(f) if i in chans else rest_val[i] for i in range(size)] for f in frames]
            if size == 3:
                ci = c.inverted()
                new = [list(ci @ Vector(v)) for v in vals]
            else:
                cq = c.to_quaternion()
                new = [list(cq.inverted() @ Quaternion(v) @ cq) for v in vals]
            for i in range(size):
                fc = chans.get(i)
                if fc is None:
                    fc = act.fcurves.new('pose.bones["%s"].%s' % (name, prop), index=i, action_group=name)                         if hasattr(act, "fcurves") else None
                    if fc is None:
                        continue
                interp = fc.keyframe_points[0].interpolation if len(fc.keyframe_points) else 'LINEAR'
                fc.keyframe_points.clear()
                fc.keyframe_points.add(len(frames))
                for k, (f, v) in enumerate(zip(frames, new)):
                    kp = fc.keyframe_points[k]
                    kp.co = (f, v[i])
                    kp.interpolation = interp
                fc.update()


def import_glb(path):
    """Blender's glTF importer, each bone then aimed through its own body
    part (its default points limbs backwards, which looks like bones
    jutting out of the body); the conversion back does not depend on it."""
    before, before_act = set(bpy.data.objects), set(bpy.data.actions)
    bpy.ops.import_scene.gltf(filepath=path, bone_heuristic='TEMPERANCE')
    for o in bpy.data.objects:
        if o not in before and o.type == 'ARMATURE':
            dress_bones(o)
            aim_bones(o, [a for a in bpy.data.actions if a not in before_act])
            face_front(o)
            if o.animation_data:
                o.animation_data.action = None
            for pb in o.pose.bones:                 # its rest pose, not the last animation's
                pb.location = (0, 0, 0)
                pb.rotation_quaternion = (1, 0, 0, 0)
                pb.scale = (1, 1, 1)
        elif o not in before and o.type == 'MESH' and o.name.startswith("Icosphere"):
            o.hide_set(True)            # the importer's bone shape, not part of the model


def import_model(context, path, title=None):
    """A game model into the scene: emdtool's .glb, read by Blender's glTF
    importer, tagged with where it came from."""
    context.scene.render.fps = 30
    context.scene.render.fps_base = 1.0
    data = open(path, "rb").read()
    title = title or os.path.splitext(os.path.basename(path))[0]
    tmp = os.path.join(tempfile.gettempdir(), "re1_import_%s.glb" % title)
    ok, text = run_quietly(emdtool.export, emdtool.Emd(data), tmp, title)
    if not ok:
        return None, text
    before = set(bpy.data.objects)
    import_glb(tmp)
    arm = next((o for o in bpy.data.objects if o not in before and o.type == 'ARMATURE'), None)
    if arm is None:
        return None, "the model came in without an armature"
    arm["re1_base"] = path
    arm["re1_player"] = os.path.basename(path).upper().startswith("CHAR")
    arm.name = title + " skeleton"
    if arm["re1_player"]:
        for act in bpy.data.actions:
            n = anim_number(act)
            if n is not None and not act.re1_label:
                act.re1_label = PLAYER_LABELS.get(n, "aim pose, two hands?" if 5 <= n <= 19 else
                                                  "aim pose, wide stance?" if 20 <= n <= 31 else
                                                  "aim pose, shoulder weapon?" if 32 <= n <= 34 else "")
    if arm.animation_data and arm.animation_data.action:
        arm.animation_data.action = None    # the rest pose, not whichever action came last
    context.scene.frame_set(0)
    suggest_plan(arm)           # where each part is painted, and the free space
    return arm, text.strip()


def export_model(context, arm, out_path, animations):
    """`arm` and its meshes as a game model at out_path (emdtool's import,
    from a .glb Blender's glTF exporter writes)."""
    context.scene.render.fps = 30
    animations = animations or bool(arm.get("re1_new_skeleton"))    # a new creature has only its own moves
    tmp = os.path.join(tempfile.gettempdir(), "re1_export.glb")
    saved_sel = [o for o in context.selected_objects]
    saved_active = context.view_layer.objects.active
    saved_action = arm.animation_data.action if arm.animation_data else None
    saved_pose = {pb.name: (pb.location.copy(), pb.rotation_quaternion.copy()) for pb in arm.pose.bones}
    on = [k for k, v in controls_state(arm).items() if v] if has_controls(arm) else []
    if on:
        for act in [x for x in bpy.data.actions if is_anim(x) and not x.get("re1_library")]:
            bones_follow(context, arm, act, on)
        controls_set(arm, 0, on)
    for o in context.selected_objects:
        o.select_set(False)
    arm.select_set(True)
    for m in meshes_of(arm):
        m.select_set(True)
    context.view_layer.objects.active = arm
    if arm.animation_data:
        arm.animation_data.action = None
    for pb in arm.pose.bones:                   # its own pose (not a T-pose) while it is written
        pb.location = (0, 0, 0)
        pb.rotation_quaternion = (1, 0, 0, 0)
    context.scene.frame_set(0)
    shown = arm.matrix_world.copy()
    arm.matrix_world = Matrix.Identity(4)       # the game's own space, not turned to face -Y
    context.view_layer.update()
    try:
        bpy.ops.export_scene.gltf(filepath=tmp, export_format='GLB', use_selection=True,
                                  export_animation_mode='ACTIONS', export_animations=animations,
                                  export_def_bones=has_controls(arm))      # not the controls
    finally:
        arm.matrix_world = shown
        context.view_layer.update()
        for o in context.selected_objects:
            o.select_set(False)
        for o in saved_sel:
            o.select_set(True)
        context.view_layer.objects.active = saved_active
        if arm.animation_data:
            arm.animation_data.action = saved_action
        for pb in arm.pose.bones:
            pb.location, pb.rotation_quaternion = saved_pose[pb.name]
        if on:
            controls_set(arm, 1, on)
        context.scene.frame_set(0)
    base = arm.get("re1_base")
    if not base or not os.path.isfile(base):
        return False, "the model it replaces (%s) is not there any more" % base
    fresh = bool(arm.get("re1_new_skeleton"))
    weapon = arm.get("re1_weapon")
    if weapon:
        return run_quietly(emdtool.do_import, tmp, base, out_path, animations, False, False, weapon)
    return run_quietly(emdtool.do_import, tmp, base, out_path, animations or fresh,
                       bool(arm.get("re1_player")), fresh)


def report_lines(op, ok, text):
    for line in (text or "").strip().splitlines():
        op.report({'INFO'} if ok else {'ERROR'}, line.strip())


# ----------------------------------------------------------------------------
# File menu
# ----------------------------------------------------------------------------
class RE1_OT_import(bpy.types.Operator, ImportHelper):
    """Open a Resident Evil 1 model (Enemy/*.EMD) to edit"""
    bl_idname = "re1.import_model"
    bl_label = "Import RE1 Model"
    filename_ext = ".emd"
    filter_glob: StringProperty(default="*.emd;*.EMD", options={'HIDDEN'})

    def execute(self, context):
        arm, text = import_model(context, self.filepath)
        if arm is None:
            self.report({'ERROR'}, text)
            return {'CANCELLED'}
        self.report({'INFO'}, text)
        return {'FINISHED'}


class RE1_OT_export(bpy.types.Operator, ExportHelper):
    """Save the RE1 model being worked on as a game model (.EMD)"""
    bl_idname = "re1.export_model"
    bl_label = "Export RE1 Model"
    filename_ext = ".EMD"
    filter_glob: StringProperty(default="*.emd;*.EMD", options={'HIDDEN'})
    animations: BoolProperty(name="Include animations", default=False,
                             description="Take the animations from Blender too (actions named anim_NN)")

    def invoke(self, context, event):
        arm = re1_armature(context)
        if arm is not None:
            self.filepath = os.path.basename(arm.get("re1_weapon") or arm["re1_base"])
        return super().invoke(context, event)

    def execute(self, context):
        arm = re1_armature(context)
        if arm is None:
            self.report({'ERROR'}, "select the RE1 model (its armature or mesh) first")
            return {'CANCELLED'}
        ok, text = export_model(context, arm, self.filepath, self.animations)
        report_lines(self, ok, text)
        return {'FINISHED'} if ok else {'CANCELLED'}


def menu_import(self, context):
    self.layout.operator(RE1_OT_import.bl_idname, text="RE1 Model (.emd)")


def menu_export(self, context):
    self.layout.operator(RE1_OT_export.bl_idname, text="RE1 Model (.emd)")


# ----------------------------------------------------------------------------
# The sidebar
# ----------------------------------------------------------------------------
def model_items(self, context):
    return [(f, n, f) for f, n, p in MODELS]


# Outfit folders as Extras > Costumes names them (EntityModelLoader.cpp
# s_extraCostumes), and the outfits kept in dreamcast/outfits/ that are not
# on the disc (start points to work from).
OUTFIT_NAMES = {
    "DC": "Director's Cut", "SATURN": "Saturn", "HUNK": "Hunk", "RE3": "RE3", "REGINA": "Regina",
    "ALICE": "Alice", "DSNINJA": "DS Ninja", "DSPOLICE": "DS Police", "DSCHEER": "DS Cheerleader",
    "CLOSET": "Closet one", "CLOSET2": "Closet two", "CUSTOM1": "Custom one", "CUSTOM2": "Custom two",
    "CUSTOM3": "Custom three", "CUSTOM4": "Custom four", "NURSE": "Nurse", "ZERO": "Zero",
    "AGENT": "Agent", "XWESKER": "Wesker (Extreme Battle)", "COCKTAIL": "Cocktail",
    "TRIAL_DRESS": "Trial edition dress (Jan 1996, not on the disc)",
}


def outfit_choices(model):
    """[(id, label, model file or None)] for one character: its normal look,
    then every costume folder that dresses it, then the kept outfits."""
    out = [("NORMAL", "Normal (the game's own)", None)]
    over = bpy.path.abspath(prefs().overrides_folder)
    places = [("COSTUME", find_file(over, "Costume") if os.path.isdir(over) else None),
              ("KEPT", os.path.join(repo_folder(), "dreamcast", "outfits"))]
    for kind, base in places:
        if not base or not os.path.isdir(base):
            continue
        for folder in sorted(os.listdir(base)):
            path = os.path.join(base, folder)
            f = find_file(path, model) if os.path.isdir(path) else None
            if f and folder.upper() != "CREATURE":
                out.append(("%s:%s" % (kind, folder.upper()), OUTFIT_NAMES.get(folder.upper(), folder), f))
    return out


_outfit_items = []      # Blender needs the strings kept alive


def outfit_items(self, context):
    global _outfit_items
    _outfit_items = [(i, label, path or "The character's own model from the game folder")
                     for i, label, path in outfit_choices(context.scene.re1_model)]
    return _outfit_items


def model_changed(self, context):
    self.re1_outfit = "NORMAL"


def picked_outfit(context):
    """(model file, its folder or None, a short title part) for the chosen
    character in the chosen outfit."""
    sc = context.scene
    for i, label, path in outfit_choices(sc.re1_model):
        if i == sc.re1_outfit and path:
            return path, os.path.dirname(path), i.split(":", 1)[1]
    return game_model_path(sc.re1_model), None, ""


def weapon_items(self, context):
    files = WEAPONS.get(context.scene.re1_model, [])
    return [(w, "%s (%s)" % (weapon_label(w), w), "Players/%s.EMW" % w) for w in files] or         [("", "This character has no weapon files", "")]


def players_path(name):
    return disc_file("PLAYERS", name)


class RE1_OT_import_weapon(bpy.types.Operator):
    """Bring the character in holding the chosen weapon: that weapon's moves (walk, run, aim, fire) and its hand-and-gun part"""
    bl_idname = "re1.import_weapon"
    bl_label = "Bring in holding it"

    def execute(self, context):
        sc = context.scene
        body, folder, outfit = picked_outfit(context)
        # an outfit folder may carry its own weapon files (the DS outfits)
        weapon = None
        if sc.re1_weapon:
            weapon = (find_file(folder, sc.re1_weapon + ".EMW") if folder else None) or \
                players_path(sc.re1_weapon + ".EMW")
        if body is None or weapon is None:
            self.report({'ERROR'}, "the character's model or the weapon file is not in the game folder")
            return {'CANCELLED'}
        context.scene.render.fps = 30
        title = "%s %s" % (os.path.splitext(sc.re1_model)[0] + (" " + outfit if outfit else ""), sc.re1_weapon)
        tmp = os.path.join(tempfile.gettempdir(), "re1_import_%s.glb" % sc.re1_weapon)
        view = emdtool.weapon_view(emdtool.Emd(open(body, "rb").read()), open(weapon, "rb").read())
        ok, text = run_quietly(emdtool.export, view, tmp, title)
        if not ok:
            self.report({'ERROR'}, text)
            return {'CANCELLED'}
        before = set(bpy.data.objects)
        import_glb(tmp)
        arm = next((o for o in bpy.data.objects if o not in before and o.type == 'ARMATURE'), None)
        arm["re1_base"] = body
        arm["re1_weapon"] = weapon
        arm["re1_player"] = False
        arm.name = title + " skeleton"
        if arm.animation_data:
            arm.animation_data.action = None
        for act in bpy.data.actions:
            n = anim_number(act)
            if n is not None and not act.re1_label:
                act.re1_label = WEAPON_LABELS.get(n, "?")
        context.scene.frame_set(0)
        suggest_plan(arm)
        self.report({'INFO'}, "%s holding %s: its moves are the actions; the right hand is the weapon's "
                              "hand-and-gun part. Saving writes %s.EMW" % (os.path.splitext(sc.re1_model)[0],
                                                                          weapon_label(sc.re1_weapon), sc.re1_weapon))
        return {'FINISHED'}


class RE1_OT_import_picked(bpy.types.Operator):
    """Bring the chosen character in from the game folder"""
    bl_idname = "re1.import_picked"
    bl_label = "Bring into Blender"

    def execute(self, context):
        name = context.scene.re1_model
        path, folder, outfit = picked_outfit(context)
        if path is None:
            self.report({'ERROR'}, "%s is not in the game folder - set it in the add-on's preferences" % name)
            return {'CANCELLED'}
        title = os.path.splitext(name)[0] + (" " + outfit if outfit else "")
        arm, text = import_model(context, path, title)
        if arm is None:
            self.report({'ERROR'}, text)
            return {'CANCELLED'}
        self.report({'INFO'}, text)
        return {'FINISHED'}


def problems(arm):
    """What would stop the model going back into the game, as
    (description, count) - with the triangle and material counts."""
    bones = {b.name for b in arm.data.bones}
    loose = 0
    tris = 0
    materials = set()
    images = set()
    for m in meshes_of(arm):
        groups = {g.index: g.name for g in m.vertex_groups}
        for v in m.data.vertices:
            if not any(g.weight > 0 and groups.get(g.group) in bones for g in v.groups):
                loose += 1
        for p in m.data.polygons:
            tris += len(p.vertices) - 2
        for slot in m.material_slots:
            if slot.material:
                materials.add(slot.material.name)
                if slot.material.use_nodes:
                    for n in slot.material.node_tree.nodes:
                        if n.type == 'TEX_IMAGE' and n.image:
                            images.add(n.image.name)
    return loose, tris, materials, images


def empty_bones(arm):
    """Bones with no face of their own (all of a face's corners on them):
    the game needs every part to have triangles."""
    used = set()
    for m in meshes_of(arm):
        names = {g.index: g.name for g in m.vertex_groups}
        best = []
        for v in m.data.vertices:
            g = max(v.groups, key=lambda g: g.weight, default=None)
            best.append(names.get(g.group) if g is not None and g.weight > 0 else None)
        for p in m.data.polygons:
            owners = [best[i] for i in p.vertices]
            used.add(max(set(owners), key=owners.count))
    return [b.name for b in game_bones(arm) if b.name not in used]


class RE1_OT_select_loose(bpy.types.Operator):
    """Select the vertices that follow no bone (the game needs every one to follow one)"""
    bl_idname = "re1.select_loose"
    bl_label = "Select them"

    def execute(self, context):
        arm = re1_armature(context)
        bones = {b.name for b in arm.data.bones}
        found = 0
        if context.mode != 'OBJECT':
            bpy.ops.object.mode_set(mode='OBJECT')
        for m in meshes_of(arm):
            groups = {g.index: g.name for g in m.vertex_groups}
            for v in m.data.vertices:
                v.select = not any(g.weight > 0 and groups.get(g.group) in bones for g in v.groups)
                found += v.select
            m.data.polygons.foreach_set("select", [False] * len(m.data.polygons))
            m.data.edges.foreach_set("select", [False] * len(m.data.edges))
        mesh = next((m for m in meshes_of(arm)), None)
        if mesh is not None:
            context.view_layer.objects.active = mesh
            bpy.ops.object.mode_set(mode='EDIT')
            bpy.ops.mesh.select_mode(type='VERT')
        self.report({'INFO'}, "%d vertices selected" % found)
        return {'FINISHED'}


class RE1_OT_attach_loose(bpy.types.Operator):
    """Give every vertex that follows no bone to the bone nearest it"""
    bl_idname = "re1.attach_loose"
    bl_label = "Attach to nearest bone"

    def execute(self, context):
        arm = re1_armature(context)
        if context.mode != 'OBJECT':
            bpy.ops.object.mode_set(mode='OBJECT')
        bones = list(arm.data.bones)
        names = {b.name for b in bones}
        done = 0
        for m in meshes_of(arm):
            to_arm = arm.matrix_world.inverted() @ m.matrix_world
            groups = {g.index: g.name for g in m.vertex_groups}
            for v in m.data.vertices:
                if any(g.weight > 0 and groups.get(g.group) in names for g in v.groups):
                    continue
                p = to_arm @ v.co
                best, dist = None, None
                for b in bones:
                    a, c = b.head_local, b.tail_local
                    ab = c - a
                    t = 0.0 if ab.length_squared == 0 else max(0.0, min(1.0, (p - a).dot(ab) / ab.length_squared))
                    d = (a + ab * t - p).length
                    if dist is None or d < dist:
                        best, dist = b.name, d
                group = m.vertex_groups.get(best) or m.vertex_groups.new(name=best)
                group.add([v.index], 1.0, 'REPLACE')
                done += 1
        self.report({'INFO'}, "%d vertices attached" % done)
        return {'FINISHED'}


class RE1_OT_check(bpy.types.Operator):
    """Try the conversion without saving anything: every problem and the memory left"""
    bl_idname = "re1.check"
    bl_label = "Check for the game"

    def execute(self, context):
        arm = re1_armature(context)
        out = os.path.join(tempfile.gettempdir(), "re1_check.EMD")
        ok, text = export_model(context, arm, out, context.scene.re1_animations)
        context.scene.re1_last_check = ("OK: " if ok else "PROBLEM: ") + " / ".join(
            line.strip() for line in text.strip().splitlines())
        arm["re1_checked"] = ok
        report_lines(self, ok, text)
        return {'FINISHED'}


def run_weapon_sheets(overrides):
    """Run the repo's make_weapon_sheets.py over the overrides folder (it
    sits in dreamcast/tools, two folders above overrides/USA)."""
    import subprocess
    tool = os.path.normpath(os.path.join(overrides, "..", "..", "tools", "make_weapon_sheets.py"))
    game = bpy.path.abspath(prefs().game_folder)
    if not os.path.isfile(tool):
        return False, "make_weapon_sheets.py not found beside the overrides folder - the weapons keep their old look"
    try:
        r = subprocess.run([sys.executable, tool, game, overrides], capture_output=True, text=True, timeout=900)
    except Exception as e:
        return False, "the weapon sheets were not made: %s" % e
    if r.returncode != 0:
        return False, "the weapon sheets were not made: " + (r.stderr or r.stdout)[-300:]
    return True, "weapon sheets made: the hands holding guns match the outfit"


class RE1_OT_send_costume(bpy.types.Operator):
    """Write the model into the chosen costume folder on the disc (build the disc after)"""
    bl_idname = "re1.send_costume"
    bl_label = "Send to costume folder"

    def execute(self, context):
        arm = re1_armature(context)
        name = os.path.basename(arm["re1_base"]).upper()
        weapon = arm.get("re1_weapon")
        if weapon and name.startswith(("CHAR10", "CHAR11", "CHAR13")):
            # a costume folder may carry its own copy of a weapon file
            name = os.path.basename(weapon).upper()
        elif not name.startswith(("CHAR10", "CHAR11", "CHAR13", "EM1020", "EM1021", "EM1022", "EM1023", "EM102C")):
            self.report({'ERROR'}, "%s is not a model a costume can replace (Chris, Jill, Rebecca, Barry or their partner models)" % name)
            return {'CANCELLED'}
        root = bpy.path.abspath(prefs().overrides_folder)
        if not os.path.isdir(root):
            self.report({'ERROR'}, "set the disc overrides folder in the add-on's preferences")
            return {'CANCELLED'}
        costume = find_file(root, "Costume") or os.path.join(root, "Costume")
        folder = os.path.join(costume, context.scene.re1_costume_slot)
        os.makedirs(folder, exist_ok=True)
        slot = context.scene.re1_costume_slot
        before = back_up(os.path.join(folder, name), slot)
        ok, text = export_model(context, arm, os.path.join(folder, name), context.scene.re1_animations)
        report_lines(self, ok, text)
        if ok:
            # The weapon sheets (dreamcast/tools/make_weapon_sheets.py): the
            # guns in their own colours and the hands in this outfit's, for
            # every weapon the character holds as player or partner.
            ok2, text2 = run_weapon_sheets(root)
            report_lines(self, ok2, text2)
        if ok:
            context.scene["re1_last_sent_" + slot] = name
            context.scene["re1_before_" + slot] = before or ""
            arm["re1_done_try"] = True
            self.report({'INFO'}, "written to %s - build the disc, then Extras > Costumes" % folder)
        return {'FINISHED'} if ok else {'CANCELLED'}


class RE1_OT_test_emulator(bpy.types.Operator):
    """Send the model to the costume folder, build the disc and boot it in Flycast straight into the game wearing it (Chris or Jill models; takes a few minutes)"""
    bl_idname = "re1.test_emulator"
    bl_label = "Test in emulator"

    def execute(self, context):
        import subprocess
        arm = re1_armature(context)
        name = os.path.basename(arm["re1_base"]).upper()
        who = "Chris" if name.startswith(("CHAR10", "EM1020")) else "Jill" if name.startswith(("CHAR11", "EM1021")) else None
        if who is None:
            self.report({'ERROR'}, "the emulator test boots as Chris or Jill: use a Chris or Jill model (Rebecca's: test on the disc)")
            return {'CANCELLED'}
        if bpy.ops.re1.send_costume() != {'FINISHED'}:
            return {'CANCELLED'}
        root = bpy.path.abspath(prefs().overrides_folder)
        script = os.path.normpath(os.path.join(root, "..", "..", "tools", "model", "test_costume.ps1"))
        if not os.path.isfile(script):
            self.report({'ERROR'}, "test_costume.ps1 not found beside the overrides folder (%s)" % script)
            return {'CANCELLED'}
        subprocess.Popen(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script,
                          "-Slot", context.scene.re1_costume_slot, "-Character", who],
                         creationflags=getattr(subprocess, "CREATE_NEW_CONSOLE", 0))
        self.report({'INFO'}, "building the disc in a new window - Flycast opens when it is done")
        return {'FINISHED'}


class RE1_OT_play(bpy.types.Operator):
    """Put this animation on the model and play it"""
    bl_idname = "re1.play"
    bl_label = "Play"
    action: StringProperty()

    def execute(self, context):
        arm = re1_armature(context)
        act = bpy.data.actions.get(self.action)
        if arm is None or act is None:
            return {'CANCELLED'}
        arm.animation_data_create()
        arm.animation_data.action = act
        model_on_pose(arm, False)
        start, end = act.frame_range
        context.scene.frame_start, context.scene.frame_end = int(start), max(int(end), int(start) + 1)
        context.scene.frame_set(int(start))
        if not context.screen.is_animation_playing:
            bpy.ops.screen.animation_play()
        return {'FINISHED'}


class RE1_OT_rest(bpy.types.Operator):
    """Stop and show the model in its rest pose"""
    bl_idname = "re1.rest"
    bl_label = "Rest pose"

    def execute(self, context):
        arm = re1_armature(context)
        if context.screen.is_animation_playing:
            bpy.ops.screen.animation_cancel(restore_frame=False)
        if arm is not None:
            rest_pose(arm)
            model_on_pose(arm, False)
        context.scene.frame_set(0)
        return {'FINISHED'}


class RE1_OT_new_action(bpy.types.Operator):
    """Copy an animation as the start of a new one (named anim_NN after the last)"""
    bl_idname = "re1.new_action"
    bl_label = "Copy as a new animation"
    action: StringProperty()

    def execute(self, context):
        src = bpy.data.actions.get(self.action)
        nums = [int(a.name.split("|")[-1][5:7]) for a in bpy.data.actions
                if a.name.split("|")[-1].startswith("anim_") and a.name.split("|")[-1][5:7].isdigit()]
        new = src.copy()
        new.name = "anim_%02d" % (max(nums) + 1 if nums else 0)
        new.re1_label = "copy of " + (src.re1_label or src.name)
        new.use_fake_user = True
        self.report({'INFO'}, "%s made - it plays only once game code asks for it, or rename it to replace one" % new.name)
        return {'FINISHED'}


def is_anim(a):
    return a.name.split("|")[-1].startswith("anim_")


def anim_number(a):
    tail = a.name.split("|")[-1]
    return int(tail[5:7]) if tail[5:7].isdigit() else None


# ----------------------------------------------------------------------------
# Starting points: a new human, a new creature
# ----------------------------------------------------------------------------
def empty_body(context, arm, name, material):
    """A mesh with nothing in it yet, on `arm` (armature modifier, a vertex
    group per bone), using `material`: the start of a new body."""
    me = bpy.data.meshes.new(name)
    ob = bpy.data.objects.new(name, me)
    context.scene.collection.objects.link(ob)
    ob.parent = arm
    mod = ob.modifiers.new("Armature", 'ARMATURE')
    mod.object = arm
    for b in arm.data.bones:
        ob.vertex_groups.new(name=b.name)
    if material is not None:
        me.materials.append(material)
    return ob


class RE1_OT_new_human(bpy.types.Operator):
    """Start a new person on a game character's skeleton: keeps their bones and every animation, shows their body as a see-through guide, and gives you an empty body to model"""
    bl_idname = "re1.new_human"
    bl_label = "New human"

    def execute(self, context):
        name = context.scene.re1_model
        path = game_model_path(name)
        if path is None:
            self.report({'ERROR'}, "%s is not in the game folder - set it in the add-on's preferences" % name)
            return {'CANCELLED'}
        arm, text = import_model(context, path, os.path.splitext(name)[0])
        if arm is None:
            self.report({'ERROR'}, text)
            return {'CANCELLED'}
        material = None
        for ref in [o for o in arm.children_recursive if o.type == 'MESH']:
            ref["re1_reference"] = True
            ref.name = "%s (guide - not exported)" % os.path.splitext(name)[0]
            ref.display_type = 'WIRE'
            ref.hide_select = True
            ref.hide_render = True
            material = material or (ref.material_slots[0].material if ref.material_slots else None)
        body = empty_body(context, arm, "New body", material)
        context.view_layer.objects.active = body
        self.report({'INFO'}, "model the new body in 'New body', each part in its bone's vertex group; "
                              "the guide is the old body and is never exported")
        return {'FINISHED'}


# A small skeleton to start a creature from: (name, parent, head, tail) in
# metres, Blender's Z up. Rename, move, add or delete bones freely - keep
# the NN_ numbers running from 00 (the root) without gaps.
CREATURE_BONES = [         # two legs, as the playable characters' skeleton (facing -Y, metres)
    ("00_chest", None, (0, 0, 1.0), (0, 0, 1.45)),
    ("01_head", "00_chest", (0, 0, 1.5), (0, 0, 1.78)),
    ("02_hips", "00_chest", (0, 0, 1.0), (0, 0, 0.88)),
    ("03_L_thigh", "02_hips", (0.1, 0, 0.95), (0.1, 0, 0.52)),
    ("04_L_shin", "03_L_thigh", (0.1, 0, 0.52), (0.1, 0, 0.1)),
    ("05_L_foot", "04_L_shin", (0.1, 0, 0.1), (0.1, -0.16, 0.03)),
    ("06_R_thigh", "02_hips", (-0.1, 0, 0.95), (-0.1, 0, 0.52)),
    ("07_R_shin", "06_R_thigh", (-0.1, 0, 0.52), (-0.1, 0, 0.1)),
    ("08_R_foot", "07_R_shin", (-0.1, 0, 0.1), (-0.1, -0.16, 0.03)),
    ("09_L_upperarm", "00_chest", (0.2, 0, 1.45), (0.24, 0, 1.17)),
    ("10_L_forearm", "09_L_upperarm", (0.24, 0, 1.17), (0.27, 0, 0.92)),
    ("11_L_hand", "10_L_forearm", (0.27, 0, 0.92), (0.28, -0.02, 0.78)),
    ("12_R_upperarm", "00_chest", (-0.2, 0, 1.45), (-0.24, 0, 1.17)),
    ("13_R_forearm", "12_R_upperarm", (-0.24, 0, 1.17), (-0.27, 0, 0.92)),
    ("14_R_hand", "13_R_forearm", (-0.27, 0, 0.92), (-0.28, -0.02, 0.78)),
]


class RE1_OT_new_creature(bpy.types.Operator):
    """Start a creature of your own from the chosen kind (two legs, four legs, eight legs, no legs, wings): a skeleton to reshape (bones named 00_..., 01_..., any number), a block on every bone, a texture sheet with its plan, and an idle and a walk to start from"""
    bl_idname = "re1.new_creature"
    bl_label = "New creature"

    def execute(self, context):
        base = game_model_path("EM1000.EMD")
        if base is None:
            self.report({'ERROR'}, "the game folder is not set (add-on preferences): the texture layout comes from it")
            return {'CANCELLED'}
        context.scene.render.fps = 30
        if context.mode != 'OBJECT':
            bpy.ops.object.mode_set(mode='OBJECT')
        data = bpy.data.armatures.new("Creature")
        arm = bpy.data.objects.new("Creature skeleton", data)
        context.scene.collection.objects.link(arm)
        context.view_layer.objects.active = arm
        bpy.ops.object.mode_set(mode='EDIT')
        made = {}
        kind = context.scene.re1_creature_kind
        bones = [(n, par, to_game(h), to_game(t)) for n, par, h, t in CREATURE_TEMPLATES[kind][1]]
        for name, parent, head, tail in bones:
            b = data.edit_bones.new(name)
            b.head, b.tail = head, tail
            if parent:
                b.parent = made[parent]
            made[name] = b
        bpy.ops.object.mode_set(mode='OBJECT')
        dress_bones(arm)
        face_front(arm)
        arm["re1_base"] = base
        arm["re1_player"] = False
        arm["re1_new_skeleton"] = True
        img = bpy.data.images.new("Creature sheet", 256, 256)
        img.generated_color = (0.5, 0.45, 0.4, 1.0)
        mat = bpy.data.materials.new("Creature sheet")
        mat.use_nodes = True
        tex = mat.node_tree.nodes.new('ShaderNodeTexImage')
        tex.image = img
        tex.interpolation = 'Closest'
        bsdf = mat.node_tree.nodes.get("Principled BSDF")
        if bsdf is not None:
            mat.node_tree.links.new(tex.outputs['Color'], bsdf.inputs['Base Color'])
        body = empty_body(context, arm, "Creature body", mat)
        # a block along every bone, so each part has triangles (the game
        # needs that) and there is something to shape
        import bmesh
        from mathutils import Matrix, Vector
        bm = bmesh.new()
        spans = []
        for name, parent, head, tail in bones:
            h, t = Vector(head), Vector(tail)
            first = len(bm.verts)
            made = bmesh.ops.create_cube(bm, size=1.0)["verts"]
            length = max((t - h).length, 0.05)
            axis = (t - h).normalized() if (t - h).length > 0 else Vector((0, 0, 1))
            rot = axis.to_track_quat('Z', 'Y').to_matrix().to_4x4()
            trunk = name.split("_")[-1] in ("body", "body1", "abdomen", "chest", "hips")
            thick = min(0.3 * GAME_SIZE, length * 0.5) if trunk else min(0.12 * GAME_SIZE, length * 0.45)
            m = Matrix.Translation((h + t) / 2) @ rot @ Matrix.Diagonal((thick, thick, length, 1.0))
            bmesh.ops.transform(bm, matrix=m, verts=made)
            spans.append((name, first, first + len(made)))
        bm.to_mesh(body.data)
        bm.free()
        for name, a, b in spans:
            body.vertex_groups[name].add(list(range(a, b)), 1.0, 'REPLACE')
        # each face its own small square, so a new creature starts clean (no
        # face across the middle) and paintable
        uv = body.data.uv_layers.new(name="UVMap")
        cols, rows = 6, 12
        for k, poly in enumerate(body.data.polygons):
            cx, cy = (k % cols) / cols * 0.5, (k // cols) / rows
            cw, ch = 0.5 / cols, 1.0 / rows
            corners = [(0.1, 0.1), (0.9, 0.1), (0.9, 0.9), (0.1, 0.9)]
            for li, (fx, fy) in zip(poly.loop_indices, corners):
                uv.data[li].uv = (cx + fx * cw, cy + fy * ch)
        # then each bone's faces into its own area of the texture plan
        template_plan(arm)
        layout_parts(arm)
        # its first moves: standing (anim_00) and walking (anim_01)
        key_template_moves(arm, kind)
        arm["re1_creature_kind"] = kind
        context.view_layer.objects.active = arm
        self.report({'INFO'}, "a new creature: reshape the skeleton, model in 'Creature body', paint 'Creature sheet', "
                              "animate as anim_00, anim_01 ...; its behaviour in the game is code (ask Claude)")
        return {'FINISHED'}


# ----------------------------------------------------------------------------
# The game's look, and a contact sheet of the animations
# ----------------------------------------------------------------------------
class RE1_OT_game_look(bpy.types.Operator):
    """Show the model as the game draws it: flat light, the texture's own pixels (no smoothing)"""
    bl_idname = "re1.game_look"
    bl_label = "Game look"
    on: BoolProperty(default=True)

    def execute(self, context):
        for mat in bpy.data.materials:
            if mat.use_nodes:
                for n in mat.node_tree.nodes:
                    if n.type == 'TEX_IMAGE':
                        n.interpolation = 'Closest' if self.on else 'Linear'
        for area in context.screen.areas if context.screen else []:
            if area.type == 'VIEW_3D':
                sh = area.spaces.active.shading
                sh.type = 'SOLID'
                sh.color_type = 'TEXTURE' if self.on else 'MATERIAL'
                sh.light = 'FLAT' if self.on else 'STUDIO'
        context.scene.re1_game_look = self.on
        return {'FINISHED'}


DIGITS = ["111101101101111", "010110010010111", "111001111100111", "111001111001111", "101101111001001",
          "111100111001111", "111100111101111", "111001010010010", "111101111101111", "111101111001111"]


def stamp_number(sheet, n, x, y_top, scale=4):
    """`n` in 3x5 blocky digits, black on a white patch, top-left at (x,
    y_top) of a numpy RGBA sheet whose row 0 is the bottom."""
    text = str(n)
    w = (len(text) * 4 + 1) * scale
    h = 7 * scale
    rows = sheet.shape[0]
    sheet[rows - y_top - h:rows - y_top, x:x + w] = (1, 1, 1, 1)
    for k, ch in enumerate(text):
        bits = DIGITS[int(ch)]
        for r in range(5):
            for c in range(3):
                if bits[r * 3 + c] == "1":
                    yy = rows - y_top - (r + 1) * scale - scale
                    xx = x + (1 + k * 4 + c) * scale
                    sheet[yy:yy + scale, xx:xx + scale] = (0, 0, 0, 1)


def contact_sheet(context, arm, path, columns=4, tile=192):
    """Every anim_NN action at `columns` moments, one row each, the model
    seen from the front-left, into one PNG at `path`. -> rows written."""
    import math
    import numpy as np
    from mathutils import Vector
    scene = context.scene
    acts = sorted((a for a in bpy.data.actions if is_anim(a)), key=lambda a: anim_number(a) or 0)
    if not acts:
        return 0
    meshes = meshes_of(arm) or [o for o in arm.children_recursive if o.type == 'MESH']
    saved = (scene.camera, scene.render.engine, scene.render.resolution_x, scene.render.resolution_y,
             scene.render.resolution_percentage, scene.render.filepath, scene.frame_current,
             arm.animation_data.action if arm.animation_data else None)
    pts = [arm.matrix_world @ p for b in arm.data.bones for p in (b.head_local, b.tail_local)]
    lo = Vector((min(p.x for p in pts), min(p.y for p in pts), min(p.z for p in pts)))
    hi = Vector((max(p.x for p in pts), max(p.y for p in pts), max(p.z for p in pts)))
    lo.z = min(lo.z, 0.0)       # down to the floor
    size = max(hi - lo) * 1.35 or 2.0
    target = bpy.data.objects.new("re1_sheet_target", None)
    scene.collection.objects.link(target)
    cam = bpy.data.objects.new("re1_sheet_cam", bpy.data.cameras.new("re1_sheet_cam"))
    cam.data.type = 'ORTHO'
    cam.data.ortho_scale = size
    scene.collection.objects.link(cam)
    con = cam.constraints.new('TRACK_TO')
    con.target = target
    con.track_axis = 'TRACK_NEGATIVE_Z'
    con.up_axis = 'UP_Y'
    scene.camera = cam
    scene.render.engine = 'BLENDER_WORKBENCH'
    scene.display.shading.color_type = 'TEXTURE'
    scene.display.shading.light = 'FLAT'
    scene.render.resolution_x = scene.render.resolution_y = tile
    scene.render.resolution_percentage = 100
    root = next(b for b in arm.pose.bones if b.parent is None)
    sheet = np.zeros(((len(acts)) * tile, columns * tile, 4), dtype=np.float32)
    shot = os.path.join(tempfile.gettempdir(), "re1_sheet_tile.png")
    arm.animation_data_create()
    try:
        for row, act in enumerate(acts):
            arm.animation_data.action = act
            start, end = act.frame_range
            for col in range(columns):
                f = start + (end - start) * col / max(1, columns - 1)
                scene.frame_set(int(round(f)))
                centre = arm.matrix_world @ root.head
                target.location = (centre.x, centre.y, (lo.z + hi.z) / 2)
                d = size * 2
                cam.location = (target.location.x - d * math.sin(math.radians(35)),
                                target.location.y - d * math.cos(math.radians(35)), target.location.z + d * 0.25)
                scene.render.filepath = shot
                bpy.ops.render.render(write_still=True)
                img = bpy.data.images.load(shot, check_existing=False)
                px = np.array(img.pixels[:], dtype=np.float32).reshape(tile, tile, 4)
                bpy.data.images.remove(img)
                y0 = (len(acts) - 1 - row) * tile
                sheet[y0:y0 + tile, col * tile:(col + 1) * tile] = px
            stamp_number(sheet, anim_number(act) or row, 2, row * tile + 2)
    finally:
        (scene.camera, scene.render.engine, scene.render.resolution_x, scene.render.resolution_y,
         scene.render.resolution_percentage, scene.render.filepath, frame, action) = saved
        scene.frame_set(frame)
        arm.animation_data.action = action
        bpy.data.objects.remove(cam)
        bpy.data.objects.remove(target)
    out = bpy.data.images.new("RE1 contact sheet", columns * tile, len(acts) * tile, alpha=True)
    out.pixels[:] = sheet.ravel()
    out.filepath_raw = path
    out.file_format = 'PNG'
    out.save()
    with open(os.path.splitext(path)[0] + ".txt", "w") as f:
        for row, act in enumerate(acts):
            f.write("row %d: %s %s\n" % (row + 1, act.name.split("|")[-1], act.re1_label))
    return len(acts)


class RE1_OT_contact_sheet(bpy.types.Operator):
    """One picture with every animation at four moments, a row each (top: anim_00), to find the walk, the idle and so on at a glance"""
    bl_idname = "re1.contact_sheet"
    bl_label = "Contact sheet of animations"

    def execute(self, context):
        arm = re1_armature(context)
        folder = bpy.path.abspath("//") if bpy.data.filepath else tempfile.gettempdir()
        path = os.path.join(folder, "%s_animations.png" % arm.name.replace(" skeleton", ""))
        rows = contact_sheet(context, arm, path)
        if context.screen:
            img = bpy.data.images.load(path, check_existing=True)
            for area in context.screen.areas:
                if area.type == 'IMAGE_EDITOR':
                    area.spaces.active.image = img
                    break
        self.report({'INFO'}, "%d animations drawn into %s (open it in an Image Editor)" % (rows, path))
        return {'FINISHED'}


# ----------------------------------------------------------------------------
# Building the disc, updating the add-on
# ----------------------------------------------------------------------------
def repo_folder():
    """The re1-dreamcast folder, from the overrides folder setting."""
    root = bpy.path.abspath(prefs().overrides_folder)
    return os.path.normpath(os.path.join(root, "..", "..", ".."))


class RE1_OT_build_disc(bpy.types.Operator):
    """Build the Dreamcast disc (RESIDENT EVIL 1.cdi) in a new window - the same as double-clicking 'Build disc.bat'"""
    bl_idname = "re1.build_disc"
    bl_label = "Build disc"

    def execute(self, context):
        import subprocess
        script = os.path.join(repo_folder(), "dreamcast", "tools", "build_disc.ps1")
        if not os.path.isfile(script):
            self.report({'ERROR'}, "build_disc.ps1 not found - check the overrides folder in the add-on's preferences")
            return {'CANCELLED'}
        subprocess.Popen(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script],
                         creationflags=getattr(subprocess, "CREATE_NEW_CONSOLE", 0))
        self.report({'INFO'}, "building in a new window - it says DONE and where the disc is")
        return {'FINISHED'}


class RE1_OT_update_addon(bpy.types.Operator):
    """Install this add-on again from the re1-dreamcast folder (after Claude changes it), then restart Blender"""
    bl_idname = "re1.update_addon"
    bl_label = "Update add-on"

    def execute(self, context):
        import zipfile
        src = os.path.join(repo_folder(), "dreamcast", "tools", "model")
        files = {"blender_re1/__init__.py": os.path.join(src, "blender_re1", "__init__.py"),
                 "blender_re1/emdtool.py": os.path.join(src, "emdtool.py"),
                 "blender_re1/rimage.py": os.path.join(src, "rimage.py"),
                 "blender_re1/classic.py": os.path.join(src, "classic.py")}     # as make_blender_addon.py
        if not all(os.path.isfile(f) for f in files.values()):
            self.report({'ERROR'}, "the add-on's files are not in %s" % src)
            return {'CANCELLED'}
        out = os.path.join(tempfile.gettempdir(), "RE1_Blender_Addon.zip")
        with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
            for arc, f in files.items():
                z.write(f, arc)
        bpy.ops.preferences.addon_install(filepath=out, overwrite=True)
        self.report({'INFO'}, "updated - restart Blender to use the new version")
        return {'FINISHED'}


# ----------------------------------------------------------------------------
# The texture sheet's two pages
# ----------------------------------------------------------------------------
def sheet_width(arm):
    return sheet_size(arm)[0]


def page_problems(arm):
    """(faces stretching across the middle of a two-page sheet, faces with
    UVs off the sheet) - the game draws each triangle from one 128-pixel page."""
    w = sheet_width(arm)
    half = 0.5
    eps = 0.5 / w
    across = off = 0
    for m in meshes_of(arm):
        uv = m.data.uv_layers.active
        if uv is None:
            continue
        for p in m.data.polygons:
            us = [uv.data[i].uv.x for i in p.loop_indices]
            vs = [uv.data[i].uv.y for i in p.loop_indices]
            if w >= 256 and min(us) < half - eps and max(us) > half + eps:
                across += 1
            if min(us) < -eps or max(us) > 1 + eps or min(vs) < -eps or max(vs) > 1 + eps:
                off += 1
    return across, off


def select_faces(context, arm, test):
    if context.mode != 'OBJECT':
        bpy.ops.object.mode_set(mode='OBJECT')
    found = 0
    first = None
    for m in meshes_of(arm):
        uv = m.data.uv_layers.active
        for v in m.data.vertices:
            v.select = False
        for e in m.data.edges:
            e.select = False
        for p in m.data.polygons:
            p.select = bool(uv) and test([uv.data[i].uv for i in p.loop_indices], m, p)
            found += p.select
            if p.select and first is None:
                first = m
    if first is not None:
        for o in context.selected_objects:
            o.select_set(False)
        first.select_set(True)
        context.view_layer.objects.active = first
        bpy.ops.object.mode_set(mode='EDIT')
        bpy.ops.mesh.select_mode(type='FACE')
    return found


class RE1_OT_select_across(bpy.types.Operator):
    """Select the faces whose texture stretches across the sheet's middle line (or off the sheet)"""
    bl_idname = "re1.select_across"
    bl_label = "Select them"

    def execute(self, context):
        arm = re1_armature(context)
        w = sheet_width(arm)
        eps = 0.5 / w

        def bad(uvs, *_):
            us = [u.x for u in uvs]
            vs = [u.y for u in uvs]
            return ((w >= 256 and min(us) < 0.5 - eps and max(us) > 0.5 + eps) or min(us) < -eps or max(us) > 1 + eps
                    or min(vs) < -eps or max(vs) > 1 + eps)
        self.report({'INFO'}, "%d faces selected" % select_faces(context, arm, bad))
        return {'FINISHED'}


class RE1_OT_fit_pages(bpy.types.Operator):
    """Move the UV islands so none stretches across the middle: each island goes wholly to the page most of it is on, each page's islands squeezed to fit their half. Best done before painting - the painted pixels do not move with them"""
    bl_idname = "re1.fit_pages"
    bl_label = "Fit UVs into the two pages"

    def execute(self, context):
        arm = re1_armature(context)
        if context.mode != 'OBJECT':
            bpy.ops.object.mode_set(mode='OBJECT')
        moved = 0
        for m in meshes_of(arm):
            uv = m.data.uv_layers.active
            if uv is None:
                continue
            # UV islands: faces joined where they share a vertex at the same UV
            parent = list(range(len(m.data.polygons)))

            def root(i):
                while parent[i] != i:
                    parent[i] = parent[parent[i]]
                    i = parent[i]
                return i
            seen = {}
            for p in m.data.polygons:
                for li, vi in zip(p.loop_indices, p.vertices):
                    key = (vi, round(uv.data[li].uv.x, 5), round(uv.data[li].uv.y, 5))
                    if key in seen:
                        parent[root(p.index)] = root(seen[key])
                    else:
                        seen[key] = p.index
            islands = {}
            for p in m.data.polygons:
                islands.setdefault(root(p.index), []).append(p)
            sides = {0: [], 1: []}
            for faces in islands.values():
                us = [uv.data[i].uv.x for p in faces for i in p.loop_indices]
                sides[1 if sum(us) / len(us) >= 0.5 else 0].append(faces)
            for side, group in sides.items():
                loops = [i for faces in group for p in faces for i in p.loop_indices]
                if not loops:
                    continue
                xs = [uv.data[i].uv.x for i in loops]
                ys = [uv.data[i].uv.y for i in loops]
                x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
                sx = 0.49 / max(x1 - x0, 1e-6)
                sy = 0.99 / max(y1 - y0, 1e-6)
                s = min(sx, sy, 1.0) if x1 - x0 <= 0.5 and y1 - y0 <= 1 else min(sx, sy)
                for i in loops:
                    u = uv.data[i].uv
                    u.x = side * 0.5 + 0.005 + (u.x - x0) * s
                    u.y = 0.005 + (u.y - y0) * s
                moved += len(group)
        self.report({'INFO'}, "%d UV islands placed into the two pages" % moved)
        return {'FINISHED'}


# 5x7 letters for the texture map's labels
FONT = {
    'A': "01110100011000111111100011000110001", 'B': "11110100011000111110100011000111110",
    'C': "01110100011000010000100001000101110", 'D': "11110100011000110001100011000111110",
    'E': "11111100001000011110100001000011111", 'F': "11111100001000011110100001000010000",
    'G': "01110100011000010111100011000101111", 'H': "10001100011000111111100011000110001",
    'I': "01110001000010000100001000010001110", 'J': "00111000100001000010000101001001100",
    'K': "10001100101010011000101001001010001", 'L': "10000100001000010000100001000011111",
    'M': "10001110111010110101100011000110001", 'N': "10001100011100110101100111000110001",
    'O': "01110100011000110001100011000101110", 'P': "11110100011000111110100001000010000",
    'Q': "01110100011000110001101011001001101", 'R': "11110100011000111110101001001010001",
    'S': "01111100001000001110000010000111110", 'T': "11111001000010000100001000010000100",
    'U': "10001100011000110001100011000101110", 'V': "10001100011000110001100010101000100",
    'W': "10001100011000110101101011010101010", 'X': "10001100010101000100010101000110001",
    'Y': "10001100010101000100001000010000100", 'Z': "11111000010001000100010001000011111",
    '0': "01110100011001110101110011000101110", '1': "00100011000010000100001000010001110",
    '2': "01110100010000100010001000100011111", '3': "11111000100010000010000011000101110",
    '4': "00010001100101010010111110001000010", '5': "11111100001111000001000011000101110",
    '6': "00110010001000011110100011000101110", '7': "11111000010001000100010000100001000",
    '8': "01110100011000101110100011000101110", '9': "01110100011000101111000010001001100",
    '_': "00000000000000000000000000000011111", '/': "00001000100010001000100000000000000", ' ': "0" * 35, '-': "00000000000000011111000000000000000",
}
PART_COLOURS = [(0.95, 0.80, 0.25), (0.95, 0.55, 0.55), (0.80, 0.60, 0.95), (0.40, 0.65, 1.00),
                (0.30, 0.50, 0.95), (0.20, 0.35, 0.85), (1.00, 0.45, 0.40), (0.90, 0.30, 0.30),
                (0.75, 0.20, 0.20), (0.45, 0.85, 0.95), (0.30, 0.70, 0.90), (0.20, 0.55, 0.80),
                (1.00, 0.70, 0.40), (0.95, 0.55, 0.25), (0.85, 0.40, 0.15)]


def draw_text(px, w, h, text, x, y, colour, scale=2):
    """`text` in 5x7 letters into an RGBA float list (row 0 at the bottom),
    top-left at (x, y) counted from the top."""
    for k, ch in enumerate(text.upper()):
        bits = FONT.get(ch, FONT[' '])
        for r in range(7):
            for c in range(5):
                if bits[r * 5 + c] == "1":
                    for dy in range(scale):
                        for dx in range(scale):
                            xx = x + (k * 6 + c) * scale + dx
                            yy = h - 1 - (y + r * scale + dy)
                            if 0 <= xx < w and 0 <= yy < h:
                                i = (yy * w + xx) * 4
                                px[i:i + 4] = [colour[0], colour[1], colour[2], 1.0]


def texture_map(arm, size=512):
    """A picture of the texture sheet: each body part's area in its own
    colour and named, the two pages split, the free space chequered, and a
    key down the right. -> the Blender image."""
    meshes = meshes_of(arm)
    w, h = size + 230, size
    px = [0.0] * (w * h * 4)
    owner = [-1] * (size * size)
    names = {}
    centre = {}             # (mesh, island) -> [sum x, sum y, count, area, part]
    for mi, m in enumerate(meshes):
        uv = m.data.uv_layers.active
        if uv is None:
            continue
        # UV islands, so each separate patch gets its own label
        parent = list(range(len(m.data.polygons)))

        def root(i):
            while parent[i] != i:
                parent[i] = parent[parent[i]]
                i = parent[i]
            return i
        seen = {}
        for p in m.data.polygons:
            for li, vi in zip(p.loop_indices, p.vertices):
                key = (vi, round(uv.data[li].uv.x, 4), round(uv.data[li].uv.y, 4))
                if key in seen:
                    parent[root(p.index)] = root(seen[key])
                else:
                    seen[key] = p.index
        groups = {g.index: g.name for g in m.vertex_groups}
        best = []
        for v in m.data.vertices:
            g = max(v.groups, key=lambda g: g.weight, default=None)
            best.append(groups.get(g.group) if g is not None else None)
        for p in m.data.polygons:
            owners = [best[i] for i in p.vertices]
            name = max(set(owners), key=owners.count) or "?"
            n = bone_number(name)
            n = n if n is not None else 99
            names[n] = name
            pts = [(uv.data[i].uv.x * size, uv.data[i].uv.y * size) for i in p.loop_indices]
            for t in range(1, len(pts) - 1):
                (ax, ay), (bx, by), (cx, cy) = pts[0], pts[t], pts[t + 1]
                den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
                if abs(den) < 1e-9:
                    continue
                for y in range(max(0, int(min(ay, by, cy))), min(size, int(max(ay, by, cy)) + 1)):
                    for x in range(max(0, int(min(ax, bx, cx))), min(size, int(max(ax, bx, cx)) + 1)):
                        l1 = ((by - cy) * (x + 0.5 - cx) + (cx - bx) * (y + 0.5 - cy)) / den
                        l2 = ((cy - ay) * (x + 0.5 - cx) + (ax - cx) * (y + 0.5 - cy)) / den
                        if l1 >= -0.01 and l2 >= -0.01 and 1 - l1 - l2 >= -0.01:
                            owner[y * size + x] = n
                key = (mi, root(p.index), n)
                c = centre.setdefault(key, [0.0, 0.0, 0, 0.0, n])
                area = abs(den) / 2
                c[0] += (ax + bx + cx) / 3 * area
                c[1] += (ay + by + cy) / 3 * area
                c[3] += area
    for y in range(size):
        for x in range(size):
            n = owner[y * size + x]
            i = (y * w + x) * 4
            if n < 0:
                c = 0.93 if ((x // 16) + (y // 16)) % 2 else 0.86      # free space
                px[i:i + 4] = [c, c, c, 1.0]
            else:
                r, g, b = PART_COLOURS[n % len(PART_COLOURS)]
                px[i:i + 4] = [r, g, b, 1.0]
    for x in range(w - 230, w):
        for y in range(h):
            i = (y * w + x) * 4
            px[i:i + 4] = [0.12, 0.12, 0.13, 1.0]
    for y in range(size):                                       # the middle line
        for x in (size // 2 - 1, size // 2):
            i = (y * w + x) * 4
            px[i:i + 4] = [0.85, 0.0, 0.0, 1.0]
    draw_text(px, w, h, "LEFT PAGE", 8, 6, (0.6, 0.0, 0.0))
    draw_text(px, w, h, "RIGHT PAGE", size // 2 + 8, 6, (0.6, 0.0, 0.0))
    # the texture plan's areas: outlined, the free ones named
    SW, SH = sheet_size(arm)
    for z in arm.re1_zones:
        x0, y0 = int(z.x * size / SW), int(z.y * size / SH)
        x1, y1 = min(size - 1, int((z.x + z.w) * size / SW) - 1), min(size - 1, int((z.y + z.h) * size / SH) - 1)
        free = not zone_parts(z)
        colour = [0.1, 0.55, 0.1, 1.0] if free else [0.15, 0.15, 0.15, 1.0]
        for xx in range(x0, x1 + 1):
            for yy in (y0, y1):
                i = ((h - 1 - yy) * w + xx) * 4
                px[i:i + 4] = colour
        for yy in range(y0, y1 + 1):
            for xx in (x0, x1):
                i = ((h - 1 - yy) * w + xx) * 4
                px[i:i + 4] = colour
        if free and x1 - x0 > 60 and y1 - y0 > 20:
            draw_text(px, w, h, "FREE %s" % z.name.split()[1] if len(z.name.split()) > 1 else "FREE",
                      x0 + 4, max(y0 + 4, 26), (0.1, 0.45, 0.1), 2)
    # one label per island big enough to hold it; islands of different
    # parts on the same spot (left and right sharing pixels) share a label
    biggest = {}
    for (mi, isl, n), (sx, sy, cnt, area, part) in centre.items():
        if area > biggest.get(part, (0,))[0]:
            biggest[part] = (area, sx / area, sy / area)
    spots = []
    for part, (area, x, y) in sorted(biggest.items()):
        for spot in spots:
            if abs(spot[0] - x) < 40 and abs(spot[1] - y) < 20:
                spot[2].add(part)
                break
        else:
            spots.append([x, y, {part}])
    for x, y, parts in spots:
        label = "/".join("%02d" % k for k in sorted(parts))
        tw = len(label) * 12
        lx = max(2, min(size - tw - 2, int(x) - tw // 2))
        draw_text(px, w, h, label, lx, size - int(y) - 7, (0.05, 0.05, 0.05), 2)
    y = 8
    draw_text(px, w, h, "KEY", size + 12, y, (1, 1, 1), 2)
    y += 24
    for n in sorted(names):
        r, g, b = PART_COLOURS[n % len(PART_COLOURS)]
        for yy in range(y, y + 14):
            for xx in range(size + 12, size + 26):
                i = ((h - 1 - yy) * w + xx) * 4
                px[i:i + 4] = [r, g, b, 1.0]
        draw_text(px, w, h, names[n].replace("_", " ")[:16], size + 32, y, (1, 1, 1), 2)
        y += 22
    y += 8
    for yy in range(y, y + 14):
        for xx in range(size + 12, size + 26):
            i = ((h - 1 - yy) * w + xx) * 4
            c = 0.93 if ((xx // 4) + (yy // 4)) % 2 else 0.8
            px[i:i + 4] = [c, c, c, 1.0]
    draw_text(px, w, h, "FREE SPACE", size + 32, y, (1, 1, 1), 2)
    name = "%s texture map" % arm.name.replace(" skeleton", "")
    img = bpy.data.images.get(name) or bpy.data.images.new(name, w, h)
    if img.size[0] != w or img.size[1] != h:
        img.scale(w, h)
    img.pixels[:] = px
    return img


class RE1_OT_texture_map(bpy.types.Operator):
    """A picture of the texture sheet showing where each body part is painted, the two pages and the free space - open it in an Image Editor beside your painting"""
    bl_idname = "re1.texture_map"
    bl_label = "Texture map"

    def execute(self, context):
        arm = re1_armature(context)
        img = texture_map(arm)
        shown = False
        for area in (context.screen.areas if context.screen else []):
            if area.type == 'IMAGE_EDITOR':
                area.spaces.active.image = img
                shown = True
                break
        self.report({'INFO'}, "'%s' made%s" % (img.name, "" if shown else
                                                  " - open it in an Image Editor (UV Editing or Texture Paint tab)"))
        return {'FINISHED'}


class RE1Panel:
    """The RE1 tab in the 3D view's sidebar."""
    bl_space_type = 'VIEW_3D'
    bl_region_type = 'UI'
    bl_category = "RE1"


# ----------------------------------------------------------------------------
# The texture plan: an area of the sheet for each body part, and free areas
# ----------------------------------------------------------------------------
class RE1Zone(bpy.types.PropertyGroup):
    """One area of the texture sheet, in pixels from its top-left corner."""
    name: StringProperty(name="Name")
    parts: StringProperty(name="Parts",
                          description="The bone numbers painted here, e.g. '09 12' when both upper arms share it; "
                                      "empty for free space")
    x: IntProperty(name="Left", min=0, max=1024, description="Its left edge, in pixels from the sheet's left")
    y: IntProperty(name="Top", min=0, max=1024, description="Its top edge, in pixels from the sheet's top")
    w: IntProperty(name="Width", min=1, max=1024, default=32)
    h: IntProperty(name="Height", min=1, max=1024, default=32)


def zone_parts(z):
    return {int(t) for t in z.parts.replace(",", " ").replace("/", " ").split() if t.isdigit()}


def sheet_size(arm):
    """The texture sheet's (width, height) in pixels."""
    for m in arm.children_recursive:
        if m.type != 'MESH':
            continue
        for slot in m.material_slots:
            if slot.material and slot.material.use_nodes:
                for n in slot.material.node_tree.nodes:
                    if n.type == 'TEX_IMAGE' and n.image and n.image.size[0]:
                        return n.image.size[0], n.image.size[1]
    return 256, 256


def face_parts(m):
    """Each face's body part: the bone number most of its corners are on."""
    groups = {g.index: g.name for g in m.vertex_groups}
    best = []
    for v in m.data.vertices:
        g = max(v.groups, key=lambda g: g.weight, default=None)
        best.append(groups.get(g.group) if g is not None and g.weight > 0 else None)
    out = []
    for p in m.data.polygons:
        owners = [best[i] for i in p.vertices]
        n = bone_number(max(set(owners), key=owners.count) or "")
        out.append(n if n is not None else -1)
    return out


def islands_of(faces):
    """faces {id: [(vertex, u, v), ...]} -> lists of ids, one per UV island
    (faces joined where they share a vertex at the same place)."""
    parent = {k: k for k in faces}

    def root(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i
    seen = {}
    for k, corners in faces.items():
        for v, u, w in corners:
            key = (v, round(u, 5), round(w, 5))
            if key in seen:
                parent[root(k)] = root(seen[key])
            else:
                seen[key] = k
    out = {}
    for k in faces:
        out.setdefault(root(k), []).append(k)
    return list(out.values())


def free_areas(taken, W, H, cell=8, most=10):
    """The biggest empty rectangles left beside `taken` [(x0, y0, x1, y1)],
    each within one page: [(x, y, w, h)]."""
    out = []
    pages = [(0, W // 2), (W // 2, W)] if W >= 256 else [(0, W)]
    for px0, px1 in pages:
        cols, rows = (px1 - px0) // cell, H // cell
        busy = [[any(x0 < px0 + (c + 1) * cell and x1 > px0 + c * cell and
                     y0 < (r + 1) * cell and y1 > r * cell for x0, y0, x1, y1 in taken)
                 for c in range(cols)] for r in range(rows)]
        found = 0
        while found < most:
            best = None
            heights = [0] * cols
            for r in range(rows):
                for c in range(cols):
                    heights[c] = 0 if busy[r][c] else heights[c] + 1
                for c in range(cols):           # the widest run at least this tall
                    h = heights[c]
                    if not h:
                        continue
                    c0 = c
                    while c0 > 0 and heights[c0 - 1] >= h:
                        c0 -= 1
                    c1 = c
                    while c1 + 1 < cols and heights[c1 + 1] >= h:
                        c1 += 1
                    area = (c1 - c0 + 1) * h
                    if best is None or area > best[0]:
                        best = (area, c0, r - h + 1, c1 - c0 + 1, h)
            if best is None or best[3] < 2 or best[4] < 2 or best[0] < 6:
                break
            _, c0, r0, cw, ch = best
            for r in range(r0, r0 + ch):
                for c in range(c0, c0 + cw):
                    busy[r][c] = True
            out.append((px0 + c0 * cell, r0 * cell, cw * cell, ch * cell))
            found += 1
    out.sort(key=lambda a: -a[2] * a[3])
    return out[:most]


PART_WORDS = {"upperarm": "upper arm", "forearm": "forearm", "foot": "foot"}
PLURALS = {"foot": "feet", "upper arm": "upper arms"}


def part_title(parts, arm):
    """'Head', 'Upper arms (L+R)', 'Shins + feet (L+R)'... from the bone names."""
    if not parts:
        return "Free"
    names = {bone_number(b.name): b.name for b in arm.data.bones}
    bases, sides = [], {}
    for n in sorted(parts):
        bits = names.get(n, "%02d_part" % n).split("_")[1:]
        side = bits.pop(0) if bits and bits[0] in ("L", "R") else ""
        base = PART_WORDS.get(" ".join(bits), " ".join(bits)) or "part"
        if base not in bases:
            bases.append(base)
        sides.setdefault(base, set()).add(side)
    both = all(sides[b] >= {"L", "R"} for b in bases if sides[b] - {""})
    words = []
    for b in bases:
        two = sides[b] >= {"L", "R"}
        words.append(PLURALS.get(b, b + "s") if two else b)
    title = " + ".join(words) if len(words) <= 2 else "%s + %d more" % (words[0], len(words) - 1)
    one = {s for b in bases for s in sides[b]} - {""}
    if one and both:
        title += " (L+R)"
    elif one:
        title += " (%s)" % "+".join(sorted(one))
    return title[:1].upper() + title[1:]


def plan_faces(arm):
    """The meshes the plan is read from: the body, or a New human's guide."""
    own = [m for m in meshes_of(arm) if len(m.data.polygons) and m.data.uv_layers.active]
    if own:
        return own
    return [o for o in arm.children_recursive if o.type == 'MESH' and o.get("re1_reference")
            and len(o.data.polygons) and o.data.uv_layers.active]


def paint_polygon(owner, pts, bit, W, H):
    """Mark the pixels a polygon (pixel corners, y from the top) covers."""
    mx, my = sum(x for x, _ in pts) / len(pts), sum(y for _, y in pts) / len(pts)
    for x, y in pts:                    # the corners (a little inside), so no face is missed
        x, y = x + (mx - x) * 0.02, y + (my - y) * 0.02
        k = (min(W - 1, max(0, int(x))), min(H - 1, max(0, int(y))))
        owner[k] = owner.get(k, 0) | bit
    for t in range(1, len(pts) - 1):
        (ax, ay), (bx, by), (cx, cy) = pts[0], pts[t], pts[t + 1]
        den = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
        if abs(den) < 1e-9:
            continue
        for y in range(max(0, int(min(ay, by, cy))), min(H, int(max(ay, by, cy)) + 1)):
            for x in range(max(0, int(min(ax, bx, cx))), min(W, int(max(ax, bx, cx)) + 1)):
                l1 = ((by - cy) * (x + 0.5 - cx) + (cx - bx) * (y + 0.5 - cy)) / den
                l2 = ((cy - ay) * (x + 0.5 - cx) + (ax - cx) * (y + 0.5 - cy)) / den
                if l1 >= -0.05 and l2 >= -0.05 and 1 - l1 - l2 >= -0.05:
                    owner[(x, y)] = owner.get((x, y), 0) | bit


def paint_faces(meshes, W, H):
    """Which parts each pixel of the sheet is painted for: {(x, y): bits}
    (y from the top; bit n for part n)."""
    owner = {}
    for m in meshes:
        uv = m.data.uv_layers.active
        for p, n in zip(m.data.polygons, face_parts(m)):
            if n >= 0:
                paint_polygon(owner, [(uv.data[i].uv.x * W, (1 - uv.data[i].uv.y) * H) for i in p.loop_indices],
                              1 << n, W, H)
    return owner


GUNS = 31           # the plan's own bit for the weapon files' pixels


def paint_weapons(arm, owner, W, H):
    """A playable character's weapon files paint their hand-and-gun from
    the same sheet: mark those pixels too (bit GUNS), so the plan keeps
    them. -> how many weapon files were read."""
    name = os.path.basename(arm.get("re1_base", "")).upper()
    read = 0
    body = None
    for w in WEAPONS.get(name, []):
        path = players_path(w + ".EMW")
        if path is None:
            continue
        try:
            body = body or emdtool.Emd(open(arm["re1_base"], "rb").read())
            prims = emdtool.weapon_view(body, open(path, "rb").read()).objects[emdtool.HAND][2]
        except Exception:
            continue
        for c, uv, cba, tsb in prims:
            paint_polygon(owner, [((tsb & 0xF) * 128 + u, t) for u, t in uv], 1 << GUNS, W, H)
        read += 1
    return read


def suggest_plan(arm):
    """A plan read off where the model's parts are painted now: parts that
    share pixels (left and right arms...) are one group; each group's
    painted patches, joined where they are close, make its areas; then the
    biggest free rectangles. A new creature gets a tidy grid instead."""
    W, H = sheet_size(arm)
    meshes = plan_faces(arm)
    if not meshes or (arm.get("re1_new_skeleton") and not arm.get("re1_body_from")):
        return template_plan(arm)
    owner = paint_faces(meshes, W, H)
    paint_weapons(arm, owner, W, H)
    # parts painted on the same pixels go together
    count, shared = {}, {}
    for bits in owner.values():
        parts = [n for n in range(32) if bits >> n & 1]
        for a in parts:
            count[a] = count.get(a, 0) + 1
            for b in parts:
                if a < b:
                    shared[(a, b)] = shared.get((a, b), 0) + 1
    group = {n: n for n in count}

    def root(n):
        while group[n] != n:
            n = group[n]
        return n
    for (a, b), c in shared.items():
        if c >= 0.3 * min(count[a], count[b]) and GUNS not in (a, b):     # the guns kept apart
            group[root(b)] = root(a)
    groups = {}
    for n in count:
        groups.setdefault(root(n), set()).add(n)
    # each group's patches, joined across gaps of up to two 4-pixel cells
    cell = 4
    zones = []
    for parts in groups.values():
        mask = sum(1 << n for n in parts)
        cells = {}
        for (x, y), bits in owner.items():
            if bits & mask:
                c = (x // cell, y // cell)
                box = cells.get(c)
                cells[c] = (min(box[0], x), min(box[1], y), max(box[2], x), max(box[3], y)) if box else (x, y, x, y)
        left = set(cells)
        mine = []
        while left:
            todo = [left.pop()]
            comp = list(todo)
            while todo:
                cx, cy = todo.pop()
                reach = 1 if GUNS in parts else 2       # the guns are scattered: join them less
                for dx in range(-reach, reach + 1):
                    for dy in range(-reach, reach + 1):
                        c = (cx + dx, cy + dy)
                        if c in left and (cx < W // 2 // cell) == (c[0] < W // 2 // cell):
                            left.discard(c)
                            todo.append(c)
                            comp.append(c)
            boxes = [cells[c] for c in comp]
            mine.append([min(b[0] for b in boxes), min(b[1] for b in boxes),
                         max(b[2] for b in boxes) + 1, max(b[3] for b in boxes) + 1])
        # specks (a few pixels) join the nearest bigger patch of the group
        mine.sort(key=lambda b: -(b[2] - b[0]) * (b[3] - b[1]))
        kept = []
        for b in mine:
            if (b[2] - b[0]) * (b[3] - b[1]) < (24 if GUNS in parts else 48) and kept:
                near = min(kept, key=lambda k: max(k[0] - b[2], b[0] - k[2], k[1] - b[3], b[1] - k[3], 0))
                if max(near[0] - b[2], b[0] - near[2], near[1] - b[3], b[1] - near[3]) <= 24 and                         (near[0] < W // 2) == (b[0] < W // 2):
                    near[:] = [min(near[0], b[0]), min(near[1], b[1]), max(near[2], b[2]), max(near[3], b[3])]
                    continue
            kept.append(b)
        zones.extend([sorted(parts)] + b for b in kept)
    zones.sort(key=lambda z: (z[0][0], -(z[3] - z[1]) * (z[4] - z[2])))
    arm.re1_zones.clear()
    for parts, x0, y0, x1, y1 in zones:
        z = arm.re1_zones.add()
        body = set(parts) - {GUNS}
        if GUNS in parts:           # the weapon files' hand-and-gun is on the right hand's bone
            z.name = (part_title(body, arm) + " + guns") if body else "Guns (weapon files)"
            body.add(14)
        else:
            z.name = part_title(body, arm)
        z.parts = " ".join("%02d" % n for n in sorted(body))
        z.x, z.y, z.w, z.h = x0, y0, x1 - x0, y1 - y0
    for k, (x, y, w, h) in enumerate(free_areas([(x0, y0, x1, y1) for _, x0, y0, x1, y1 in zones], W, H)):
        z = arm.re1_zones.add()
        z.name, z.parts = "Free %d" % (k + 1), ""
        z.x, z.y, z.w, z.h = x, y, w, h
    arm.re1_zone_index = 0
    return len(arm.re1_zones)


def template_plan(arm):
    """A new creature's plan: the left page shared out between its bones
    in a grid, the right page left free for whatever comes next."""
    import math
    W, H = sheet_size(arm)
    nums = sorted(n for n in (bone_number(b.name) for b in arm.data.bones) if n is not None)
    left = W // 2 if W >= 256 else W
    cols = 2
    rows = max(1, math.ceil(len(nums) / cols))
    cw, ch = left // cols, H // rows
    arm.re1_zones.clear()
    for k, n in enumerate(nums):
        z = arm.re1_zones.add()
        z.parts = "%02d" % n
        z.name = part_title({n}, arm)
        z.x, z.y, z.w, z.h = (k % cols) * cw, (k // cols) * ch, cw, ch
    if W >= 256:
        z = arm.re1_zones.add()
        z.name, z.parts = "Free 1 (the right page)", ""
        z.x, z.y, z.w, z.h = W // 2, 0, W - W // 2, H
    arm.re1_zone_index = 0
    return len(arm.re1_zones)


def pack_into(islands, rect, W, H, fill):
    """Lay UV islands (lists of UV vectors, changed in place) out in rows
    inside rect (x, y, w, h: pixels from the top-left), all scaled alike:
    as big as fits when `fill`, else their size now (smaller if need be).
    -> False when they cannot fit."""
    gap, pad = 2.0, 1.0
    boxes = []
    for uvs in islands:
        xs = [u.x * W for u in uvs]
        ys = [(1 - u.y) * H for u in uvs]
        boxes.append((min(xs), min(ys), max(max(xs) - min(xs), 0.5), max(max(ys) - min(ys), 0.5)))
    rx, ry, rw, rh = rect
    order = sorted(range(len(boxes)), key=lambda i: -boxes[i][3])

    def place(s):
        x = y = pad
        shelf = 0.0
        spots = {}
        for i in order:
            w, h = boxes[i][2] * s, boxes[i][3] * s
            if w > rw - 2 * pad:
                return None
            if x + w > rw - pad:
                x, y, shelf = pad, y + shelf + gap, 0.0
            spots[i] = (x, y)
            x += w + gap
            shelf = max(shelf, h)
        return spots if y + shelf <= rh - pad else None
    if not boxes:
        return True
    if not fill and place(1.0):
        s = 1.0
    else:
        hi = 1.0 if not fill else 4.0 * max(rw, rh) / max(min(min(b[2], b[3]) for b in boxes), 0.5)
        lo = 0.0
        for _ in range(40):
            mid = (lo + hi) / 2
            lo, hi = (mid, hi) if place(mid) else (lo, mid)
        s = lo
    spots = place(s) if s > 0 else None
    if not spots:
        return False
    for i, uvs in enumerate(islands):
        bx, by = boxes[i][0], boxes[i][1]
        sx, sy = spots[i]
        for u in uvs:
            px = rx + sx + (u.x * W - bx) * s
            py = ry + sy + ((1 - u.y) * H - by) * s
            u.x, u.y = px / W, 1 - py / H
    return True


def zone_rects(arm):
    return [(zone_parts(z), z.x, z.y, z.x + z.w, z.y + z.h) for z in arm.re1_zones]


def in_its_area(rects, part, uvs, W, H):
    """Does a face of `part` lie inside an area for it (or a free one)?"""
    xs = [u.x * W for u in uvs]
    ys = [(1 - u.y) * H for u in uvs]
    for parts, x0, y0, x1, y1 in rects:
        if (not parts or part in parts) and min(xs) >= x0 - 1 and max(xs) <= x1 + 1 \
                and min(ys) >= y0 - 1 and max(ys) <= y1 + 1:
            return True
    return False


def outside_plan(arm):
    """How many faces are not inside an area of the plan for their part."""
    if not len(arm.re1_zones):
        return 0
    W, H = sheet_size(arm)
    rects = zone_rects(arm)
    bad = 0
    for m in meshes_of(arm):
        uv = m.data.uv_layers.active
        if uv is None:
            continue
        for p, n in zip(m.data.polygons, face_parts(m)):
            if not in_its_area(rects, n, [uv.data[i].uv for i in p.loop_indices], W, H):
                bad += 1
    return bad


def arm_ready(op, context):
    arm = re1_armature(context)
    if arm is None:
        op.report({'ERROR'}, "select the model first")
    return arm


class RE1_OT_plan_suggest(bpy.types.Operator):
    """Mark out the texture sheet: an area for each body part (from where it is painted now; a new creature gets a grid) and the free space left. Replaces the plan you have"""
    bl_idname = "re1.plan_suggest"
    bl_label = "Suggest a plan"
    bl_options = {'UNDO'}

    def execute(self, context):
        arm = arm_ready(self, context)
        if arm is None:
            return {'CANCELLED'}
        n = suggest_plan(arm)
        context.scene.re1_show_plan = True
        self.report({'INFO'}, "%d areas marked out (%d of them free)" % (
            n, sum(1 for z in arm.re1_zones if not zone_parts(z))))
        return {'FINISHED'}


def selected_islands(context, arm):
    """The UV islands of the faces selected in Edit Mode -> (islands, the
    meshes to write back, the parts they are)."""
    import bmesh
    islands, meshes, parts = [], [], set()
    for ob in context.objects_in_mode or []:
        if ob.type != 'MESH':
            continue
        bm = bmesh.from_edit_mesh(ob.data)
        bm.faces.ensure_lookup_table()
        uvl = bm.loops.layers.uv.verify()
        deform = bm.verts.layers.deform.active
        groups = {g.index: g.name for g in ob.vertex_groups}
        faces = {f.index: [(l.vert.index, l[uvl].uv.x, l[uvl].uv.y) for l in f.loops] for f in bm.faces if f.select}
        for f in (bm.faces[k] for k in faces):
            if deform is not None:
                owners = []
                for v in f.verts:
                    g = max(v[deform].items(), key=lambda kv: kv[1], default=None)
                    owners.append(groups.get(g[0]) if g else None)
                n = bone_number(max(set(owners), key=owners.count) or "")
                if n is not None:
                    parts.add(n)
        for group in islands_of(faces):
            islands.append([l[uvl].uv for k in group for l in bm.faces[k].loops])
        if faces:
            meshes.append(ob.data)
    return islands, meshes, parts


class RE1_OT_plan_put(bpy.types.Operator):
    """Move the selected faces' UVs into this area, laid out side by side (Edit Mode: select the faces first). The painted pixels do not move with them, so do it before painting"""
    bl_idname = "re1.plan_put"
    bl_label = "Put selected faces here"
    bl_options = {'REGISTER', 'UNDO'}
    fill: BoolProperty(name="Fill the area", default=True,
                       description="As big as the area allows; off keeps their size (shrinking them only if need be)")

    def execute(self, context):
        import bmesh
        arm = arm_ready(self, context)
        if arm is None or not len(arm.re1_zones):
            return {'CANCELLED'}
        if context.mode != 'EDIT_MESH':
            self.report({'ERROR'}, "go into Edit Mode (Tab) and select the faces to move first")
            return {'CANCELLED'}
        z = arm.re1_zones[min(arm.re1_zone_index, len(arm.re1_zones) - 1)]
        islands, meshes, parts = selected_islands(context, arm)
        if not islands:
            self.report({'ERROR'}, "no faces selected")
            return {'CANCELLED'}
        W, H = sheet_size(arm)
        if not pack_into(islands, (z.x, z.y, z.w, z.h), W, H, self.fill):
            self.report({'ERROR'}, "they do not fit in '%s'" % z.name)
            return {'CANCELLED'}
        for me in meshes:
            bmesh.update_edit_mesh(me)
        theirs = zone_parts(z)
        if theirs and parts - theirs:
            self.report({'WARNING'}, "moved into '%s', which is planned for other parts - add %s to its parts if that is "
                                     "what you want" % (z.name, " ".join("%02d" % n for n in sorted(parts - theirs))))
        else:
            self.report({'INFO'}, "%d UV islands put in '%s'" % (len(islands), z.name))
        return {'FINISHED'}


def layout_parts(arm):
    """Every part's UV islands packed into its own (biggest) area.
    -> (parts with no area, areas they did not fit in)."""
    W, H = sheet_size(arm)
    home = {}           # part -> its biggest area
    for k, z in enumerate(arm.re1_zones):
        for n in zone_parts(z):
            if n not in home or z.w * z.h > arm.re1_zones[home[n]].w * arm.re1_zones[home[n]].h:
                home[n] = k
    by_zone, homeless = {}, set()
    for m in meshes_of(arm):
        uv = m.data.uv_layers.active
        if uv is None:
            continue
        parts = face_parts(m)
        faces = {p.index: [(vi, uv.data[li].uv.x, uv.data[li].uv.y)
                           for li, vi in zip(p.loop_indices, p.vertices)] for p in m.data.polygons}
        for group in islands_of(faces):
            by_part = {}
            for k in group:
                by_part.setdefault(parts[k], []).append(k)
            for n, ks in by_part.items():
                if n not in home:
                    homeless.add(n)
                    continue
                loops = [i for k in ks for i in m.data.polygons[k].loop_indices]
                by_zone.setdefault(home[n], []).append([uv.data[i].uv for i in loops])
    tight = []
    for k, islands in by_zone.items():
        z = arm.re1_zones[k]
        if not pack_into(islands, (z.x, z.y, z.w, z.h), W, H, True):
            tight.append(z.name)
    return homeless, tight


class RE1_OT_plan_layout(bpy.types.Operator):
    """Put every part's UVs in its own area of the plan (for a new body, before painting - the painted pixels do not move with them)"""
    bl_idname = "re1.plan_layout"
    bl_label = "Put every part in its area"
    bl_options = {'REGISTER', 'UNDO'}

    def invoke(self, context, event):
        return context.window_manager.invoke_confirm(self, event)

    def execute(self, context):
        arm = arm_ready(self, context)
        if arm is None or not len(arm.re1_zones):
            return {'CANCELLED'}
        if context.mode != 'OBJECT':
            bpy.ops.object.mode_set(mode='OBJECT')
        homeless, tight = layout_parts(arm)
        msg = "every part put in its area"
        if homeless:
            msg = "parts with no area of their own were left where they are: %s" % " ".join(
                "%02d" % n for n in sorted(homeless))
        if tight:
            msg += "; too many pieces for: " + ", ".join(tight)
        self.report({'WARNING'} if homeless or tight else {'INFO'}, msg)
        return {'FINISHED'}


class RE1_OT_plan_add(bpy.types.Operator):
    """Add an area: around the selected faces' UVs (in Edit Mode), else in the biggest free space"""
    bl_idname = "re1.plan_add"
    bl_label = "Add area"
    bl_options = {'UNDO'}

    def execute(self, context):
        arm = arm_ready(self, context)
        if arm is None:
            return {'CANCELLED'}
        W, H = sheet_size(arm)
        islands, meshes, parts = selected_islands(context, arm) if context.mode == 'EDIT_MESH' else ([], [], set())
        taken = [(x0, y0, x1, y1) for _, x0, y0, x1, y1 in zone_rects(arm)]
        z = arm.re1_zones.add()
        if islands:
            xs = [u.x * W for uvs in islands for u in uvs]
            ys = [(1 - u.y) * H for uvs in islands for u in uvs]
            z.x, z.y = max(0, int(min(xs))), max(0, int(min(ys)))
            z.w, z.h = max(1, int(max(xs) + 0.999) - z.x), max(1, int(max(ys) + 0.999) - z.y)
            z.parts = " ".join("%02d" % n for n in sorted(parts))
            z.name = part_title(parts, arm) if parts else "New area"
        else:
            spot = (free_areas(taken, W, H, most=1) or [(0, 0, 32, 32)])[0]
            z.x, z.y, z.w, z.h = spot
            z.name, z.parts = "New area", ""
        arm.re1_zone_index = len(arm.re1_zones) - 1
        return {'FINISHED'}


class RE1_OT_plan_remove(bpy.types.Operator):
    """Remove the chosen area from the plan (the UVs stay where they are)"""
    bl_idname = "re1.plan_remove"
    bl_label = "Remove area"
    bl_options = {'UNDO'}

    def execute(self, context):
        arm = arm_ready(self, context)
        if arm is None or not len(arm.re1_zones):
            return {'CANCELLED'}
        arm.re1_zones.remove(arm.re1_zone_index)
        arm.re1_zone_index = max(0, min(arm.re1_zone_index, len(arm.re1_zones) - 1))
        return {'FINISHED'}


class RE1_OT_plan_select_outside(bpy.types.Operator):
    """Select the faces that are not inside an area planned for their part"""
    bl_idname = "re1.plan_select_outside"
    bl_label = "Select them"

    def execute(self, context):
        arm = arm_ready(self, context)
        if arm is None:
            return {'CANCELLED'}
        W, H = sheet_size(arm)
        rects = zone_rects(arm)
        parts = {m.name: face_parts(m) for m in meshes_of(arm)}
        found = select_faces(context, arm, lambda uvs, m, p: not in_its_area(rects, parts[m.name][p.index], uvs, W, H))
        self.report({'INFO'}, "%d faces selected" % found)
        return {'FINISHED'}


class RE1_OT_open_uv(bpy.types.Operator):
    """Switch to the UV Editing tab with the model's body ready, the plan drawn over the sheet"""
    bl_idname = "re1.open_uv"
    bl_label = "Open the UV editor"

    def execute(self, context):
        arm = arm_ready(self, context)
        ws = bpy.data.workspaces.get("UV Editing")
        if arm is None:
            return {'CANCELLED'}
        if ws is None:
            self.report({'ERROR'}, "this Blender file has no 'UV Editing' tab")
            return {'CANCELLED'}
        body = next((m for m in meshes_of(arm) if len(m.data.polygons)), None)
        if context.mode != 'OBJECT':
            bpy.ops.object.mode_set(mode='OBJECT')
        if body is not None:
            for o in context.selected_objects:
                o.select_set(False)
            body.hide_set(False)
            body.select_set(True)
            context.view_layer.objects.active = body
        context.scene.re1_show_plan = True
        context.window.workspace = ws
        sheet = None
        for m in meshes_of(arm) + [o for o in arm.children_recursive if o.type == 'MESH']:
            for slot in m.material_slots:
                if slot.material and slot.material.use_nodes:
                    sheet = sheet or next((n.image for n in slot.material.node_tree.nodes
                                           if n.type == 'TEX_IMAGE' and n.image), None)
        for screen in ws.screens:
            for area in screen.areas:
                if area.type == 'IMAGE_EDITOR' and sheet is not None:
                    area.spaces.active.image = sheet         # the model's texture under its UVs
                    area.spaces.active.show_region_ui = True  # and the plan's panel (RE1 tab)
        return {'FINISHED'}


class RE1_UL_zones(bpy.types.UIList):
    def draw_item(self, context, layout, data, item, icon, active_data, active_propname, index):
        free = not zone_parts(item)
        r = layout.row(align=True)
        r.label(text=item.name, icon='CHECKBOX_DEHLT' if free else 'TEXTURE')
        r.label(text=item.parts or "free")
        r.label(text="%dx%d" % (item.w, item.h))


def draw_plan_panel(layout, context):
    sc = context.scene
    arm = re1_armature(context)
    if arm is None:
        layout.label(text="Bring in or select a model first", icon='INFO')
        return
    r = layout.row(align=True)
    r.operator(RE1_OT_plan_suggest.bl_idname, icon='GRID')
    r.prop(sc, "re1_show_plan", text="Show", toggle=True, icon='HIDE_OFF' if sc.re1_show_plan else 'HIDE_ON')
    if context.area and context.area.type == 'VIEW_3D':
        layout.operator(RE1_OT_open_uv.bl_idname, icon='UV')
    if not len(arm.re1_zones):
        layout.label(text="No plan yet - press Suggest a plan", icon='INFO')
        return
    layout.template_list("RE1_UL_zones", "", arm, "re1_zones", arm, "re1_zone_index", rows=5)
    r = layout.row(align=True)
    r.operator(RE1_OT_plan_add.bl_idname, icon='ADD')
    r.operator(RE1_OT_plan_remove.bl_idname, icon='REMOVE')
    z = arm.re1_zones[min(arm.re1_zone_index, len(arm.re1_zones) - 1)]
    box = layout.box()
    box.prop(z, "name")
    box.prop(z, "parts", text="Parts (bone numbers)")
    r = box.row(align=True)
    r.prop(z, "x")
    r.prop(z, "y")
    r = box.row(align=True)
    r.prop(z, "w")
    r.prop(z, "h")
    box.operator(RE1_OT_plan_put.bl_idname, text="Put selected faces in '%s'" % z.name, icon='IMPORT')
    layout.operator(RE1_OT_plan_layout.bl_idname, icon='MOD_UVPROJECT')
    bad = outside_plan(arm)
    r = layout.row()
    r.alert = bad > 0
    r.label(text=("%d faces outside their areas" % bad) if bad else "Every face is inside its area",
            icon='ERROR' if bad else 'CHECKMARK')
    if bad:
        r.operator(RE1_OT_plan_select_outside.bl_idname, text="Select them")


class RE1_PT_plan(RE1Panel, bpy.types.Panel):
    """Where each part goes on the texture sheet, and the free space."""
    bl_label = "Texture plan"
    bl_options = {'DEFAULT_CLOSED'}

    @classmethod
    def poll(cls, context):
        return re1_armature(context) is not None

    def draw(self, context):
        draw_plan_panel(self.layout, context)


class RE1_PT_plan_uv(bpy.types.Panel):
    """The texture plan, beside the UVs."""
    bl_space_type = 'IMAGE_EDITOR'
    bl_region_type = 'UI'
    bl_category = "RE1"
    bl_label = "Texture plan"

    @classmethod
    def poll(cls, context):
        return re1_armature(context) is not None

    def draw(self, context):
        draw_plan_panel(self.layout, context)


def zone_colour(z):
    parts = zone_parts(z)
    if not parts:
        return (0.55, 1.0, 0.55)
    return PART_COLOURS[min(parts) % len(PART_COLOURS)]


def draw_plan_overlay():
    """The plan over the image editor: each area outlined in its part's
    colour and named (as much of the name as fits), the free areas in
    green, the chosen one thicker."""
    import blf
    import gpu
    from gpu_extras.batch import batch_for_shader
    context = bpy.context
    if not getattr(context.scene, "re1_show_plan", False):
        return
    arm = re1_armature(context)
    if arm is None or not len(arm.re1_zones):
        return
    W, H = sheet_size(arm)
    v2d = context.region.view2d
    shader = gpu.shader.from_builtin('UNIFORM_COLOR')
    font = 0
    blf.size(font, 12)
    blf.enable(font, blf.SHADOW)
    blf.shadow(font, 3, 0.0, 0.0, 0.0, 1.0)
    active = arm.re1_zone_index
    order = [k for k in range(len(arm.re1_zones)) if k != active] + [active]
    for k in order:
        if k >= len(arm.re1_zones):
            continue
        z = arm.re1_zones[k]
        x0, y0 = v2d.view_to_region(z.x / W, 1 - (z.y + z.h) / H, clip=False)
        x1, y1 = v2d.view_to_region((z.x + z.w) / W, 1 - z.y / H, clip=False)
        r, g, b = zone_colour(z)
        edge = [(x0, y0), (x1, y0), (x1, y0), (x1, y1), (x1, y1), (x0, y1), (x0, y1), (x0, y0)]
        gpu.state.line_width_set(4.0 if k == active else 1.5)
        shader.bind()
        shader.uniform_float("color", (1.0, 1.0, 1.0, 1.0) if k == active else (r, g, b, 1.0))
        batch_for_shader(shader, 'LINES', {"pos": edge}).draw(shader)
        parts = zone_parts(z)
        for label in ((z.name if parts else "%s  %dx%d" % (z.name, z.w, z.h)),
                      ("/".join("%02d" % n for n in sorted(parts)) if parts else z.name.replace("Free ", "F"))):
            tw, th = blf.dimensions(font, label)
            if tw <= (x1 - x0) - 6 and th <= (y1 - y0) - 4:
                blf.color(font, r, g, b, 1.0)
                blf.position(font, x0 + 4, y1 - th - 4, 0)
                blf.draw(font, label)
                break
    blf.disable(font, blf.SHADOW)
    gpu.state.line_width_set(1.0)


# ----------------------------------------------------------------------------
# Body parts: which bone each piece follows, by name, by colour, by itself
# ----------------------------------------------------------------------------
PART_NAME_WORDS = {"upperarm": "upper arm", "frontleg": "front leg", "frontpaw": "front paw",
                   "backleg": "back leg", "backpaw": "back paw", "wingtip": "wing tip"}


def friendly(name):
    """'09_L_upperarm' -> 'Left upper arm'."""
    import re
    bits = name.split("_")[1:] if bone_number(name) is not None else name.split("_")
    side = ""
    if bits and bits[0] in ("L", "R"):
        side = "Left " if bits.pop(0) == "L" else "Right "
    words = " ".join(PART_NAME_WORDS.get(b, b) for b in bits)
    words = re.sub(r"([a-z])(\d)", r"\1 \2", words)
    text = side + words
    return text[:1].upper() + text[1:] if text else name


def bone_list(arm):
    """The skeleton's bones in number order (the game's, not the controls)."""
    return sorted(game_bones(arm), key=lambda b: (bone_number(b.name) if bone_number(b.name) is not None else 99, b.name))


BONE_COLOUR_LAYER = "RE1 bone colours"


def paint_bone_colours(arm):
    """Colour every point of the body by the bone it follows (the texture
    map's colours); points on no bone bright pink."""
    names = {b.name for b in arm.data.bones}
    for m in meshes_of(arm):
        me = m.data
        attr = me.color_attributes.get(BONE_COLOUR_LAYER) or \
            me.color_attributes.new(BONE_COLOUR_LAYER, 'FLOAT_COLOR', 'POINT')
        groups = {g.index: g.name for g in m.vertex_groups}
        for v in me.vertices:
            g = max((g for g in v.groups if g.weight > 0 and groups.get(g.group) in names),
                    key=lambda g: g.weight, default=None)
            if g is None:
                colour = (1.0, 0.0, 0.85, 1.0)
            else:
                n = bone_number(groups[g.group])
                r, gg, b = PART_COLOURS[(n if n is not None else 0) % len(PART_COLOURS)]
                colour = (r, gg, b, 1.0)
            attr.data[v.index].color = colour
        me.color_attributes.active_color = attr


def clear_bone_colours(arm):
    for m in meshes_of(arm):
        attr = m.data.color_attributes.get(BONE_COLOUR_LAYER)
        if attr is not None:
            m.data.color_attributes.remove(attr)


def set_view_colours(context, mode):
    for area in context.screen.areas if context.screen else []:
        if area.type == 'VIEW_3D':
            sh = area.spaces.active.shading
            if sh.type == 'SOLID':
                sh.color_type = mode


def refresh_bone_colours(context, arm):
    """After a change, while Colour by bone is on (from Edit Mode too)."""
    if not context.scene.re1_bone_colours:
        return
    edit = context.mode == 'EDIT_MESH'
    if edit:
        bpy.ops.object.mode_set(mode='OBJECT')
    paint_bone_colours(arm)
    if edit:
        bpy.ops.object.mode_set(mode='EDIT')


class RE1_OT_bone_colours(bpy.types.Operator):
    """Colour the body by the bone each part follows (pink: on no bone yet), to see what moves with what"""
    bl_idname = "re1.bone_colours"
    bl_label = "Colour by bone"
    on: BoolProperty(default=True)

    def execute(self, context):
        arm = arm_ready(self, context)
        if arm is None:
            return {'CANCELLED'}
        edit = context.mode == 'EDIT_MESH'
        if edit:
            bpy.ops.object.mode_set(mode='OBJECT')
        if self.on:
            paint_bone_colours(arm)
            for area in context.screen.areas if context.screen else []:
                if area.type == 'VIEW_3D':
                    area.spaces.active.shading.type = 'SOLID'
            set_view_colours(context, 'VERTEX')
        else:
            clear_bone_colours(arm)
            set_view_colours(context, 'TEXTURE' if context.scene.re1_game_look else 'MATERIAL')
        context.scene.re1_bone_colours = self.on
        if edit:
            bpy.ops.object.mode_set(mode='EDIT')
        return {'FINISHED'}


def posed_moves(arm):
    """While the model stands in its T-pose: how each bone moves a point
    from where it is stored to where it is seen. None otherwise."""
    if not tpose_on(arm):
        return None
    return {pb.name: pb.matrix @ arm.data.bones[pb.name].matrix_local.inverted() for pb in arm.pose.bones}


def edit_meshes(context, arm):
    """The model's meshes being edited now."""
    mine = set(meshes_of(arm))
    return [o for o in (context.objects_in_mode or []) if o in mine]


class RE1_OT_make_quads(bpy.types.Operator):
    """Join the body's triangles into four-sided faces where two make a fair quad, for easier seams, loops and unwrapping. Only triangles on the same bone are joined, and never across a texture edge, so the paint stays put. The game still gets triangles: saving splits them again"""
    bl_idname = "re1.make_quads"
    bl_label = "Make quads"
    bl_options = {'REGISTER', 'UNDO'}
    angle: bpy.props.FloatProperty(
        name="How flat", default=0.523599, min=0.0, max=3.14159, subtype='ANGLE',
        description="How far two triangles may bend from flat and still become one face")

    def execute(self, context):
        import bmesh
        arm = arm_ready(self, context)
        if arm is None:
            return {'CANCELLED'}
        edit = context.mode == 'EDIT_MESH'
        if edit:
            bpy.ops.object.mode_set(mode='OBJECT')
        before = after = left = 0
        for m in meshes_of(arm):
            bm = bmesh.new()
            bm.from_mesh(m.data)
            deform = bm.verts.layers.deform.verify()
            groups = {g.index for g in m.vertex_groups}

            def bone_of(v):
                d = v[deform]
                best = max(((k, w) for k, w in d.items() if k in groups), key=lambda kw: kw[1], default=None)
                return best[0] if best else None
            before += sum(1 for f in bm.faces if len(f.verts) == 3)
            by_bone = {}
            for f in bm.faces:
                if len(f.verts) == 3:
                    owners = {bone_of(v) for v in f.verts}
                    if len(owners) == 1:
                        by_bone.setdefault(owners.pop(), []).append(f)
            for faces in by_bone.values():
                bmesh.ops.join_triangles(bm, faces=faces, cmp_seam=True, cmp_sharp=False, cmp_uvs=True,
                                         cmp_vcols=False, cmp_materials=True,
                                         angle_face_threshold=self.angle, angle_shape_threshold=self.angle)
            after += sum(1 for f in bm.faces if len(f.verts) == 4)
            left += sum(1 for f in bm.faces if len(f.verts) == 3)
            bm.to_mesh(m.data)
            bm.free()
            m.data.update()
        if edit:
            bpy.ops.object.mode_set(mode='EDIT')
        self.report({'INFO'}, "%d quads made from %d triangles; %d triangles left (no fair partner)" % (
            after, before - left, left))
        return {'FINISHED'}


class RE1_OT_assign_part(bpy.types.Operator):
    """The selected points follow this bone (and no other)"""
    bl_idname = "re1.assign_part"
    bl_label = "Assign"
    bl_options = {'UNDO'}
    bone: StringProperty()

    def execute(self, context):
        import bmesh
        arm = arm_ready(self, context)
        if arm is None:
            return {'CANCELLED'}
        names = {b.name for b in arm.data.bones}
        moves = posed_moves(arm)
        done = 0
        for ob in edit_meshes(context, arm):
            group = ob.vertex_groups.get(self.bone) or ob.vertex_groups.new(name=self.bone)
            bone_groups = {g.index for g in ob.vertex_groups if g.name in names}
            gname = {g.index: g.name for g in ob.vertex_groups}
            to_arm = arm.matrix_world.inverted() @ ob.matrix_world
            bm = bmesh.from_edit_mesh(ob.data)
            deform = bm.verts.layers.deform.verify()
            for v in bm.verts:
                if v.select:
                    d = v[deform]
                    was = max(((k, w) for k, w in d.items() if k in bone_groups), key=lambda kw: kw[1], default=None)
                    if moves:                       # in the T-pose: kept where it is seen
                        before = moves.get(gname[was[0]]) if was else None
                        p = to_arm @ v.co
                        seen = before @ p if before is not None else p
                        v.co = to_arm.inverted() @ (moves[self.bone].inverted() @ seen)
                    for k in [k for k in d.keys() if k in bone_groups]:
                        del d[k]
                    d[group.index] = 1.0
                    done += 1
            bmesh.update_edit_mesh(ob.data)
        if not done:
            self.report({'ERROR'}, "select some of the body first (Edit Mode)")
            return {'CANCELLED'}
        refresh_bone_colours(context, arm)
        self.report({'INFO'}, "%d points now follow %s" % (done, friendly(self.bone)))
        return {'FINISHED'}


class RE1_OT_select_part(bpy.types.Operator):
    """Select the points that follow this bone"""
    bl_idname = "re1.select_part"
    bl_label = "Select"
    bone: StringProperty()

    def execute(self, context):
        import bmesh
        arm = arm_ready(self, context)
        if arm is None:
            return {'CANCELLED'}
        found = 0
        for ob in edit_meshes(context, arm):
            group = ob.vertex_groups.get(self.bone)
            bm = bmesh.from_edit_mesh(ob.data)
            deform = bm.verts.layers.deform.verify()
            for v in bm.verts:
                d = v[deform]
                best = max(d.items(), key=lambda kv: kv[1], default=None)
                v.select_set(group is not None and best is not None and best[0] == group.index and best[1] > 0)
                found += v.select
            bm.select_flush_mode()
            bmesh.update_edit_mesh(ob.data)
        self.report({'INFO'}, "%d points follow %s" % (found, friendly(self.bone)))
        return {'FINISHED'}


def nearest_bone(bones, p):
    best, dist = None, None
    for b in bones:
        a, c = b.head_local, b.tail_local
        ab = c - a
        t = 0.0 if ab.length_squared == 0 else max(0.0, min(1.0, (p - a).dot(ab) / ab.length_squared))
        d = (a + ab * t - p).length
        if dist is None or d < dist:
            best, dist = b, d
    return best


class RE1_OT_assign_pieces(bpy.types.Operator):
    """Give each separate piece of the body to the bone through its middle (a piece that spans several bones is shared out point by point)"""
    bl_idname = "re1.assign_pieces"
    bl_label = "Assign every piece automatically"
    bl_options = {'REGISTER', 'UNDO'}
    only_new: BoolProperty(name="Only pieces on no bone yet", default=True,
                           description="Leave pieces that already follow a bone as they are")

    def execute(self, context):
        arm = arm_ready(self, context)
        if arm is None:
            return {'CANCELLED'}
        if context.mode != 'OBJECT':
            bpy.ops.object.mode_set(mode='OBJECT')
        from mathutils import Vector
        bones = list(arm.data.bones)
        names = {b.name for b in bones}
        whole = split = 0
        moves = posed_moves(arm)
        if moves:                                   # bones as seen in the T-pose
            class Seen:
                def __init__(self, b):
                    self.name, self.length = b.name, b.length
                    self.head_local = moves[b.name] @ b.head_local
                    self.tail_local = moves[b.name] @ b.tail_local
            seen_bones = [Seen(b) for b in bones]
        else:
            seen_bones = bones

        def nearest_seen(p):
            return nearest_bone(seen_bones, p)

        def seen(v, to_arm):
            p = to_arm @ v.co
            g = max((g for g in v.groups if groups.get(g.group) in names), key=lambda g: g.weight, default=None)
            return moves[groups[g.group]] @ p if moves and g is not None else p
        for m in meshes_of(arm):
            me = m.data
            to_arm = arm.matrix_world.inverted() @ m.matrix_world
            groups = {g.index: g.name for g in m.vertex_groups}
            parent = list(range(len(me.vertices)))

            def root(i):
                while parent[i] != i:
                    parent[i] = parent[parent[i]]
                    i = parent[i]
                return i
            for e in me.edges:
                a, b = root(e.vertices[0]), root(e.vertices[1])
                if a != b:
                    parent[a] = b
            pieces = {}
            for v in me.vertices:
                pieces.setdefault(root(v.index), []).append(v)
            for verts in pieces.values():
                if self.only_new and all(any(g.weight > 0 and groups.get(g.group) in names for g in v.groups)
                                         for v in verts):
                    continue
                ps = [seen(v, to_arm) for v in verts]
                near = [nearest_seen(p).name for p in ps]
                middle = sum(ps, Vector()) / len(ps)
                top = nearest_seen(middle)                  # the bone through the piece's middle
                size = max(max(p[k] for p in ps) - min(p[k] for p in ps) for k in range(3))
                if size <= 1.6 * max(top.length, 1e-3):     # not much longer than its bone: all of it
                    top = top.name
                    near = [top] * len(near)
                    whole += 1
                else:
                    split += 1
                for v, name, p in zip(verts, near, ps):
                    if moves:                       # in the T-pose: kept where it is seen
                        v.co = to_arm.inverted() @ (moves[name].inverted() @ p)
                for v in verts:
                    for g in [g for g in v.groups if groups.get(g.group) in names]:
                        m.vertex_groups[g.group].remove([v.index])
                for v, name in zip(verts, near):
                    group = m.vertex_groups.get(name) or m.vertex_groups.new(name=name)
                    group.add([v.index], 1.0, 'REPLACE')
        refresh_bone_colours(context, arm)
        self.report({'INFO'}, "%d pieces given to a bone%s" % (
            whole, (", %d shared out point by point" % split) if split else ""))
        return {'FINISHED'}


def side_axis(arm):
    """The skeleton's left-right line: (a point on the middle, the unit
    direction towards the left), from its pairs of L and R bones."""
    from mathutils import Vector
    by = {}
    for b in game_bones(arm):
        bits = b.name.split("_")
        if len(bits) >= 3 and bits[1] in ("L", "R"):
            by.setdefault("_".join(bits[2:]), {})[bits[1]] = b
    pairs = [(d["L"], d["R"]) for d in by.values() if "L" in d and "R" in d]
    if not pairs:
        return None, None
    axis = sum(((l.head_local - r.head_local) for l, r in pairs), Vector())
    if axis.length < 1e-6:
        return None, None
    mid = sum(((l.head_local + r.head_local) / 2 for l, r in pairs), Vector()) / len(pairs)
    return mid, axis.normalized()


def mirror_name(name, arm):
    """The other side's bone for an L or R bone ('09_L_upperarm' ->
    '12_R_upperarm'); the bone itself for a middle one."""
    bits = name.split("_")
    if len(bits) < 3 or bits[1] not in ("L", "R"):
        return name
    want = "R" if bits[1] == "L" else "L"
    tail = "_".join(bits[2:])
    for b in arm.data.bones:
        bb = b.name.split("_")
        if len(bb) >= 3 and bb[1] == want and "_".join(bb[2:]) == tail:
            return b.name
    return name


class RE1_OT_mirror(bpy.types.Operator):
    """Model one side, get both: the other side is replaced by a mirror copy of this one, its parts put on the other side's bones. The copy's faces are left selected"""
    bl_idname = "re1.mirror"
    bl_label = "Mirror sides"
    bl_options = {'REGISTER', 'UNDO'}
    direction: EnumProperty(name="Copy", items=[
        ('LR', "Left side to right", "The character's own left onto its right"),
        ('RL', "Right side to left", "The character's own right onto its left")])
    own_pixels: BoolProperty(
        name="Its own pixels", default=False,
        description="Off: both sides use the same pixels (as the original's arms and legs do). "
                    "On: the copy is then packed into the biggest free area of the texture plan")

    def invoke(self, context, event):
        return context.window_manager.invoke_props_dialog(self)

    def execute(self, context):
        import bmesh
        arm = arm_ready(self, context)
        if arm is None:
            return {'CANCELLED'}
        mid, axis = side_axis(arm)
        if axis is None:
            self.report({'ERROR'}, "the skeleton has no left and right bones (names like 03_L_arm and 04_R_arm)")
            return {'CANCELLED'}
        if self.direction == 'RL':
            axis = -axis
        if context.mode != 'OBJECT':
            bpy.ops.object.mode_set(mode='OBJECT')
        names = {b.name for b in arm.data.bones}
        made = 0
        for m in meshes_of(arm):
            to_local = (arm.matrix_world.inverted() @ m.matrix_world).inverted()
            c = to_local @ mid
            ax = (to_local.to_3x3() @ axis).normalized()
            size = max((v.co - c).length for v in m.data.vertices) if len(m.data.vertices) else 1.0
            eps = 1e-4 * max(size, 1e-3)
            # each group's mirror group, made if missing
            other = {}
            for g in list(m.vertex_groups):
                if g.name in names:
                    twin = mirror_name(g.name, arm)
                    other[g.index] = (m.vertex_groups.get(twin) or m.vertex_groups.new(name=twin)).index
            bm = bmesh.new()
            bm.from_mesh(m.data)
            deform = bm.verts.layers.deform.verify()

            def side(v):
                return (v.co - c).dot(ax)
            gone = [f for f in bm.faces if all(side(v) < -eps for v in f.verts)]
            bmesh.ops.delete(bm, geom=gone, context='FACES')
            loose = [v for v in bm.verts if not v.link_faces and side(v) < -eps]
            bmesh.ops.delete(bm, geom=loose, context='VERTS')
            keep = [f for f in bm.faces if all(side(v) >= -eps for v in f.verts)]
            for f in bm.faces:
                f.select_set(False)
            dup = bmesh.ops.duplicate(bm, geom=keep)
            new_verts = [e for e in dup["geom"] if isinstance(e, bmesh.types.BMVert)]
            new_faces = [e for e in dup["geom"] if isinstance(e, bmesh.types.BMFace)]
            for v in new_verts:
                v.co = v.co - 2 * (v.co - c).dot(ax) * ax
                d = v[deform]
                moved = {other.get(k, k): w for k, w in d.items()}
                for k in list(d.keys()):
                    del d[k]
                for k, w in moved.items():
                    d[k] = w
            bmesh.ops.reverse_faces(bm, faces=new_faces)
            seam = [v for v in bm.verts if abs(side(v)) <= eps * 10]
            bmesh.ops.remove_doubles(bm, verts=seam, dist=eps * 10)
            for f in new_faces:
                if f.is_valid:
                    f.select_set(True)
                    made += 1
            bm.to_mesh(m.data)
            bm.free()
            m.data.update()
        if self.own_pixels and len(arm.re1_zones):
            free = [k for k, z in enumerate(arm.re1_zones) if not zone_parts(z)]
            if free:
                arm.re1_zone_index = max(free, key=lambda k: arm.re1_zones[k].w * arm.re1_zones[k].h)
                body = next((m for m in meshes_of(arm) if len(m.data.polygons)), None)
                if body is not None:
                    context.view_layer.objects.active = body
                    bpy.ops.object.mode_set(mode='EDIT')
                    bpy.ops.re1.plan_put(fill=True)
                    bpy.ops.object.mode_set(mode='OBJECT')
        refresh_bone_colours(context, arm)
        self.report({'INFO'}, "the other side made: %d faces (left selected)" % made)
        return {'FINISHED'}


# ----------------------------------------------------------------------------
# The bend test, the game's colours
# ----------------------------------------------------------------------------
BEND_TEST = "RE1 bend test"         # "RE1 ..." actions are the add-on's own: never exported


class RE1_OT_bend_test(bpy.types.Operator):
    """Stretch every joint in turn (bend one way, the other, then twist) to see where the body gaps or pokes through - not sent to the game"""
    bl_idname = "re1.bend_test"
    bl_label = "Bend test"

    def execute(self, context):
        import math
        from mathutils import Quaternion
        arm = arm_ready(self, context)
        if arm is None:
            return {'CANCELLED'}
        old = bpy.data.actions.get(BEND_TEST)
        if old is not None:
            bpy.data.actions.remove(old)
        if has_controls(arm):
            controls_set(arm, 0)                 # the handles let go: every joint is bent by itself
        act = bpy.data.actions.new(BEND_TEST)
        arm.animation_data_create()
        arm.animation_data.action = act
        model_on_pose(arm, False)
        roots = {b.name for b in arm.data.bones if b.parent is None}
        stages = [((1, 0, 0), 1.0), ((1, 0, 0), -1.0), ((0, 0, 1), 1.0), ((0, 0, 1), -1.0), ((0, 1, 0), 1.0)]
        for pb in arm.pose.bones:
            pb.rotation_mode = 'QUATERNION'
        for k, (axis, sign) in enumerate(stages):
            for f in range(0, 31, 3):
                t = math.sin(math.pi * f / 30)
                for pb in arm.pose.bones:
                    angle = 0.0 if pb.name in roots else sign * t * math.radians(60 if axis != (0, 1, 0) else 40)
                    pb.rotation_quaternion = Quaternion(axis, angle)
                    pb.keyframe_insert("rotation_quaternion", frame=k * 30 + f)
        context.scene.frame_start, context.scene.frame_end = 0, len(stages) * 30
        context.scene.frame_set(0)
        if context.screen and not context.screen.is_animation_playing:
            bpy.ops.screen.animation_play()
        self.report({'INFO'}, "bend test playing - Rest pose stops it")
        return {'FINISHED'}


def model_sheet(arm):
    """The texture image node of the model's material, and its image."""
    for m in meshes_of(arm) + [o for o in arm.children_recursive if o.type == 'MESH']:
        for slot in m.material_slots:
            if slot.material and slot.material.use_nodes:
                for n in slot.material.node_tree.nodes:
                    if n.type == 'TEX_IMAGE' and n.image:
                        return n, n.image
    return None, None


GAME_COLOURS = " (game colours)"


class RE1_OT_game_colours(bpy.types.Operator):
    """Show the texture as the game will have it: each page cut down to its 255 colours (press again to go back to painting)"""
    bl_idname = "re1.game_colours"
    bl_label = "Game colours"
    on: BoolProperty(default=True)

    def execute(self, context):
        from . import rimage
        arm = arm_ready(self, context)
        node, img = model_sheet(arm) if arm else (None, None)
        if node is None:
            self.report({'ERROR'}, "the model has no texture")
            return {'CANCELLED'}
        if not self.on:
            original = bpy.data.images.get(img.name[:-len(GAME_COLOURS)]) if img.name.endswith(GAME_COLOURS) else img
            node.image = original
            context.scene.re1_game_colours = False
            return {'FINISHED'}
        if img.name.endswith(GAME_COLOURS):
            img = bpy.data.images.get(img.name[:-len(GAME_COLOURS)]) or img
        w, h = img.size
        px = list(img.pixels)
        out = list(px)
        for page in range(max(1, w // 128)):
            x0, x1 = page * 128, min(w, page * 128 + 128) if w >= 256 else w
            pic = rimage.Picture(x1 - x0, h)
            pic.px = [tuple(int(px[((h - 1 - y) * w + x) * 4 + c] * 255 + 0.5) for c in range(4))
                      for y in range(h) for x in range(x0, x1)]
            clut, idx = emdtool.quantise(pic)
            for i, k in enumerate(idx):
                y, x = divmod(i, x1 - x0)
                at = ((h - 1 - y) * w + x0 + x) * 4
                if k == 0:
                    out[at:at + 4] = [0.0, 0.0, 0.0, 0.0]
                else:
                    word = clut[k]
                    out[at:at + 4] = [(word & 31) / 31, ((word >> 5) & 31) / 31, ((word >> 10) & 31) / 31, 1.0]
            if w < 256:
                break
        name = img.name + GAME_COLOURS
        preview = bpy.data.images.get(name) or bpy.data.images.new(name, w, h, alpha=True)
        preview.pixels[:] = out
        node.image = preview
        context.scene.re1_game_colours = True
        self.report({'INFO'}, "showing the game's colours - press again to paint")
        return {'FINISHED'}


# ----------------------------------------------------------------------------
# Creature starting points, the usual moves
# ----------------------------------------------------------------------------
def leg_bones(z_hip, x, y, foot_y=0.0):
    return (x, y, z_hip), (x, y + foot_y, 0.05)


CREATURE_TEMPLATES = {
    "BIPED": ("Two legs", CREATURE_BONES),
    "DOG": ("Four legs (dog-like)", [
        ("00_body", None, (0, 0.45, 0.75), (0, -0.45, 0.75)),
        ("01_neck", "00_body", (0, -0.45, 0.8), (0, -0.65, 1.0)),
        ("02_head", "01_neck", (0, -0.65, 1.0), (0, -0.95, 0.94)),
        ("03_L_frontleg", "00_body", (0.15, -0.4, 0.7), (0.15, -0.4, 0.38)),
        ("04_L_frontpaw", "03_L_frontleg", (0.15, -0.4, 0.38), (0.15, -0.46, 0.03)),
        ("05_R_frontleg", "00_body", (-0.15, -0.4, 0.7), (-0.15, -0.4, 0.38)),
        ("06_R_frontpaw", "05_R_frontleg", (-0.15, -0.4, 0.38), (-0.15, -0.46, 0.03)),
        ("07_L_backleg", "00_body", (0.15, 0.4, 0.7), (0.15, 0.46, 0.38)),
        ("08_L_backpaw", "07_L_backleg", (0.15, 0.46, 0.38), (0.15, 0.4, 0.03)),
        ("09_R_backleg", "00_body", (-0.15, 0.4, 0.7), (-0.15, 0.46, 0.38)),
        ("10_R_backpaw", "09_R_backleg", (-0.15, 0.46, 0.38), (-0.15, 0.4, 0.03)),
        ("11_tail", "00_body", (0, 0.45, 0.78), (0, 0.8, 0.92)),
    ]),
    "SPIDER": ("Eight legs (spider-like)", [
        ("00_body", None, (0, 0.2, 0.5), (0, -0.2, 0.5)),
        ("01_head", "00_body", (0, -0.2, 0.5), (0, -0.45, 0.45)),
        ("02_abdomen", "00_body", (0, 0.2, 0.5), (0, 0.7, 0.6)),
    ] + [bone for k, y in enumerate((-0.15, -0.05, 0.05, 0.15)) for s, sx in (("L", 1), ("R", -1)) for bone in (
        ("%02d_%s_leg%d" % (3 + k * 4 + (0 if s == "L" else 2), s, k + 1), "00_body",
         (0.12 * sx, y, 0.5), (0.55 * sx, y * 2.5, 0.75)),
        ("%02d_%s_foot%d" % (4 + k * 4 + (0 if s == "L" else 2), s, k + 1),
         "%02d_%s_leg%d" % (3 + k * 4 + (0 if s == "L" else 2), s, k + 1),
         (0.55 * sx, y * 2.5, 0.75), (0.95 * sx, y * 3.5, 0.02)))]),
    "SNAKE": ("No legs (snake-like)", [
        ("00_body1", None, (0, -0.6, 0.12), (0, -0.9, 0.12)),
        ("01_head", "00_body1", (0, -0.9, 0.12), (0, -1.2, 0.16)),
        ("02_body2", "00_body1", (0, -0.6, 0.12), (0, -0.2, 0.12)),
        ("03_body3", "02_body2", (0, -0.2, 0.12), (0, 0.2, 0.12)),
        ("04_body4", "03_body3", (0, 0.2, 0.12), (0, 0.6, 0.12)),
        ("05_body5", "04_body4", (0, 0.6, 0.12), (0, 1.0, 0.1)),
        ("06_tail", "05_body5", (0, 1.0, 0.1), (0, 1.4, 0.08)),
    ]),
    "ONE": ("One bone: build the skeleton yourself", [
        ("00_body", None, (0, 0, 0.3), (0, 0, 0.8)),
    ]),
    "BIRD": ("Wings (crow-like)", [
        ("00_body", None, (0, 0.15, 0.35), (0, -0.15, 0.35)),
        ("01_head", "00_body", (0, -0.15, 0.38), (0, -0.33, 0.42)),
        ("02_L_wing", "00_body", (0.07, 0, 0.38), (0.38, 0, 0.4)),
        ("03_L_wingtip", "02_L_wing", (0.38, 0, 0.4), (0.7, 0.05, 0.38)),
        ("04_R_wing", "00_body", (-0.07, 0, 0.38), (-0.38, 0, 0.4)),
        ("05_R_wingtip", "04_R_wing", (-0.38, 0, 0.4), (-0.7, 0.05, 0.38)),
        ("06_L_leg", "00_body", (0.05, 0.02, 0.3), (0.05, 0.0, 0.0)),
        ("07_R_leg", "00_body", (-0.05, 0.02, 0.3), (-0.05, 0.0, 0.0)),
        ("08_tail", "00_body", (0, 0.15, 0.35), (0, 0.4, 0.3)),
    ]),
}
USUAL_MOVES = ["idle", "walk", "attack", "hurt", "die"]


def template_moves(kind, bone, t):
    """How a template creature's bone turns at moment t (0..1 of a loop)
    of its walk: [(axis in the world, degrees)] - X across the body, Y
    along it (it faces -Y), Z up."""
    import math
    s = math.sin(2 * math.pi * t)
    bits = bone.split("_")
    side = bits[1] if len(bits) > 2 and bits[1] in ("L", "R") else ""
    sgn = 1 if side == "L" else -1
    what = bits[-1]
    if kind == "BIPED":
        if what == "thigh":
            return [((1, 0, 0), 28 * s * sgn)]
        if what == "shin":
            return [((1, 0, 0), -30 * max(0.0, -s * sgn))]
        if what == "upperarm":
            return [((1, 0, 0), -22 * s * sgn)]
        if what == "chest":
            return [((0, 0, 1), 6 * s)]
    if kind == "DOG":
        phase = 0.0 if bone.startswith(("03", "09", "04", "10")) else 0.5
        s2 = math.sin(2 * math.pi * (t + phase))
        if what.endswith("leg"):
            return [((1, 0, 0), 25 * s2)]
        if what.endswith("paw"):
            return [((1, 0, 0), 20 * max(0.0, -s2))]
        if what == "tail":
            return [((0, 0, 1), 15 * math.sin(4 * math.pi * t))]
        if what == "head":
            return [((1, 0, 0), 4 * math.sin(4 * math.pi * t))]
    if kind == "SPIDER" and (what.startswith("leg") or what.startswith("foot")):
        k = int(what[-1])
        phase = 0.0 if (k % 2 == 1) == (side == "L") else 0.5
        s2 = math.sin(2 * math.pi * (t + phase))
        if what.startswith("leg"):
            return [((0, 0, 1), 18 * s2), ((0, 1, 0), -15 * sgn * max(0.0, s2))]
        return [((0, 1, 0), 10 * sgn * max(0.0, s2))]
    if kind == "SNAKE" and what not in ("head",):
        order = {"body1": 0, "body2": 1, "body3": 2, "body4": 3, "body5": 4, "tail": 5}.get(what, 0)
        return [((0, 0, 1), 22 * math.sin(2 * math.pi * (t - order / 6.0)))]
    if kind == "BIRD":
        if what == "wing":
            return [((0, 1, 0), -40 * s * sgn)]
        if what == "wingtip":
            return [((0, 1, 0), -25 * math.sin(2 * math.pi * (t - 0.12)) * sgn)]
        if what == "leg":
            return [((1, 0, 0), -60)]
    return []


def key_template_moves(arm, kind):
    """anim_00 (idle: a slow breath) and anim_01 (its walk, or a bird's
    flight), keyed from template_moves."""
    import math
    from mathutils import Matrix, Quaternion, Vector
    arm.animation_data_create()
    root = next(b.name for b in arm.data.bones if b.parent is None)
    for number, label, length in ((0, "idle", 60), (1, "fly" if kind == "BIRD" else "walk", 30)):
        act = bpy.data.actions.get("anim_%02d" % number) or bpy.data.actions.new("anim_%02d" % number)
        act.use_fake_user = True
        act.re1_label = label
        arm.animation_data.action = act
        for f in range(0, length + 1, 2):
            t = f / length
            for pb in arm.pose.bones:
                pb.rotation_mode = 'QUATERNION'
                rest = arm.data.bones[pb.name].matrix_local.to_3x3()
                q = Quaternion()
                if number == 1:
                    for axis, deg in template_moves(kind, pb.name, t):
                        axis = (-axis[1], axis[0], axis[2])          # given facing -Y; the skeleton faces +X
                        world = Quaternion(Vector(axis), math.radians(deg)).to_matrix()
                        q = (rest.inverted() @ world @ rest).to_quaternion() @ q
                elif pb.name != root and pb.parent is not None and pb.parent.name == root:
                    world = Quaternion(Vector((0, 1, 0)), math.radians(2.5 * math.sin(2 * math.pi * t))).to_matrix()
                    q = (rest.inverted() @ world @ rest).to_quaternion()
                pb.rotation_quaternion = q
                pb.keyframe_insert("rotation_quaternion", frame=f)
            pb = arm.pose.bones[root]
            pb.location = (0, 0, 0)
            pb.keyframe_insert("location", frame=f)
    arm.animation_data.action = None


class RE1_OT_usual_moves(bpy.types.Operator):
    """Make the usual set of a creature's animations (idle, walk, attack, hurt, die) as empty ones, named and labelled, for any it does not have yet"""
    bl_idname = "re1.usual_moves"
    bl_label = "Add the usual moves"

    def execute(self, context):
        arm = arm_ready(self, context)
        if arm is None:
            return {'CANCELLED'}
        have = {a.re1_label.split()[0].lower() for a in bpy.data.actions if is_anim(a) and a.re1_label}
        made = []
        for label in USUAL_MOVES:
            if label in have or (label == "walk" and "fly" in have):
                continue
            bpy.ops.re1.new_blank()
            act = max((a for a in bpy.data.actions if is_anim(a)), key=lambda a: anim_number(a) or 0)
            act.re1_label = label
            made.append("%s (%s)" % (act.name, label))
        self.report({'INFO'}, ("made " + ", ".join(made)) if made else "it has them all already")
        return {'FINISHED'}


# ----------------------------------------------------------------------------
# The model viewer, backups
# ----------------------------------------------------------------------------
def backup_folder():
    return os.path.join(repo_folder(), "dreamcast", "model_backups")


def back_up(path, slot):
    """A copy of `path` (about to be replaced) in model_backups/<slot>/."""
    import shutil
    import time
    if not os.path.isfile(path):
        return None
    folder = os.path.join(backup_folder(), slot)
    os.makedirs(folder, exist_ok=True)
    out = os.path.join(folder, "%s %s" % (time.strftime("%Y-%m-%d %H%M%S"), os.path.basename(path)))
    shutil.copy2(path, out)
    return out


def latest_backups(slot):
    """The newest backup of each file in a slot: {file name: path}."""
    folder = os.path.join(backup_folder(), slot)
    out = {}
    if os.path.isdir(folder):
        for f in sorted(os.listdir(folder)):
            bits = f.split(" ", 2)
            if len(bits) == 3:
                out[bits[2]] = os.path.join(folder, f)
    return out


def costume_folder(slot):
    root = bpy.path.abspath(prefs().overrides_folder)
    costume = find_file(root, "Costume") or os.path.join(root, "Costume")
    return os.path.join(costume, slot)


class RE1_OT_show_viewer(bpy.types.Operator):
    """Put this model on the disc as 'Your creature' in Extras > Model Viewer (under MADE IN BLENDER), then build the disc in a new window and open it in Flycast"""
    bl_idname = "re1.show_viewer"
    bl_label = "Show in the model viewer"

    def execute(self, context):
        import subprocess
        arm = arm_ready(self, context)
        if arm is None:
            return {'CANCELLED'}
        if arm.get("re1_weapon"):
            self.report({'ERROR'}, "a weapon file cannot be shown on its own - bring the character in without a weapon")
            return {'CANCELLED'}
        folder = costume_folder("CREATURE")
        os.makedirs(folder, exist_ok=True)
        out = os.path.join(folder, "CREATURE.EMD")
        back_up(out, "CREATURE")
        ok, text = export_model(context, arm, out, True)
        report_lines(self, ok, text)
        if not ok:
            return {'CANCELLED'}
        arm["re1_done_try"] = True
        script = os.path.join(repo_folder(), "dreamcast", "tools", "model", "test_viewer.ps1")
        if os.path.isfile(script):
            subprocess.Popen(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", script],
                             creationflags=getattr(subprocess, "CREATE_NEW_CONSOLE", 0))
            self.report({'INFO'}, "building the disc in a new window - Flycast opens on the model viewer when done")
        else:
            self.report({'INFO'}, "written - build the disc, then Extras > Model Viewer > MADE IN BLENDER")
        return {'FINISHED'}


class RE1_OT_undo_send(bpy.types.Operator):
    """Put back what the chosen costume folder held before your last send (or take your model out, if it held nothing)"""
    bl_idname = "re1.undo_send"
    bl_label = "Undo the last send"

    def invoke(self, context, event):
        return context.window_manager.invoke_confirm(self, event)

    def execute(self, context):
        import shutil
        slot = context.scene.re1_costume_slot
        folder = costume_folder(slot)
        sent = context.scene.get("re1_last_sent_" + slot)
        if not sent or not os.path.isfile(os.path.join(folder, sent)):
            self.report({'ERROR'}, "nothing sent to %s from this file to undo" % slot)
            return {'CANCELLED'}
        path = os.path.join(folder, sent)
        before = context.scene.get("re1_before_" + slot)
        back_up(path, slot)
        if before and os.path.isfile(before):
            shutil.copy2(before, path)
            self.report({'INFO'}, "%s put back as it was before" % sent)
        else:
            os.remove(path)
            self.report({'INFO'}, "%s taken out of %s (the game's own model is used)" % (sent, slot))
        context.scene["re1_last_sent_" + slot] = ""
        return {'FINISHED'}


class RE1_OT_empty_slot(bpy.types.Operator):
    """Take every model out of the chosen costume folder (each one is kept in dreamcast/model_backups first)"""
    bl_idname = "re1.empty_slot"
    bl_label = "Empty folder"

    def invoke(self, context, event):
        return context.window_manager.invoke_confirm(self, event)

    def execute(self, context):
        slot = context.scene.re1_costume_slot
        folder = costume_folder(slot)
        gone = 0
        if os.path.isdir(folder):
            for f in os.listdir(folder):
                path = os.path.join(folder, f)
                if os.path.isfile(path):
                    back_up(path, slot)
                    os.remove(path)
                    gone += 1
        self.report({'INFO'}, "%s emptied (%d files, kept in dreamcast/model_backups/%s)" % (slot, gone, slot))
        return {'FINISHED'}


# ----------------------------------------------------------------------------
# Proportions: the skeleton and the body resized together
# ----------------------------------------------------------------------------
class Shape:
    """The skeleton's joints and the body's points in the armature's space,
    changed together and written back. Moving or scaling a bone along its
    own direction keeps its turn, so the animations are untouched (they
    hold only turns, and the root's moves)."""

    def __init__(self, arm):
        self.arm = arm
        self.head = {b.name: b.head_local.copy() for b in arm.data.bones}
        self.tail = {b.name: b.tail_local.copy() for b in arm.data.bones}
        self.kids = {b.name: [c.name for c in b.children] for b in arm.data.bones}
        self.parent = {b.name: (b.parent.name if b.parent else None) for b in arm.data.bones}
        self.points = {b.name: [] for b in arm.data.bones}      # [(mesh, vertex index, position)]
        inv = arm.matrix_world.inverted()
        for m in meshes_of(arm):
            to_arm = inv @ m.matrix_world
            groups = {g.index: g.name for g in m.vertex_groups}
            for v in m.data.vertices:
                g = max(v.groups, key=lambda g: g.weight, default=None)
                name = groups.get(g.group) if g is not None else None
                if name in self.points:
                    self.points[name].append([m, v.index, to_arm @ v.co])

    def tree(self, name):
        out = [name]
        for c in self.kids[name]:
            out += self.tree(c)
        return out

    def move(self, names, delta):
        for n in names:
            self.head[n] += delta
            self.tail[n] += delta
            for p in self.points[n]:
                p[2] = p[2] + delta

    def along(self, name):
        d = self.tail[name] - self.head[name]
        return d.normalized() if d.length > 1e-6 else None

    def lengthen(self, name, f):
        """Bone `name` (and its part) f times as long; what hangs from it moves with its end."""
        u = self.along(name)
        if u is None:
            return
        h = self.head[name]

        def stretch(p):
            q = p - h
            return h + q + u * (q.dot(u) * (f - 1))
        for p in self.points[name]:
            p[2] = stretch(p[2])
        for c in self.kids[name]:
            self.move(self.tree(c), stretch(self.head[c]) - self.head[c])
        self.tail[name] = stretch(self.tail[name])

    def thicken(self, name, f):
        """The part f times as thick around its bone; no joint moves."""
        u = self.along(name)
        h = self.head[name]
        for p in self.points[name]:
            q = p[2] - h
            a = u * q.dot(u) if u is not None else q * 0
            p[2] = h + a + (q - a) * f

    def grow(self, names, centre, f):
        """Joints and points of `names` scaled f times about `centre`."""
        for n in names:
            self.head[n] = centre + (self.head[n] - centre) * f
            self.tail[n] = centre + (self.tail[n] - centre) * f
            for p in self.points[n]:
                p[2] = centre + (p[2] - centre) * f

    def lowest(self):
        zs = [p[2].z for ps in self.points.values() for p in ps]
        return min(zs) if zs else None

    def write(self, context):
        arm = self.arm
        keep = context.view_layer.objects.active
        if context.mode != 'OBJECT':
            bpy.ops.object.mode_set(mode='OBJECT')
        hidden = arm.hide_get()
        arm.hide_set(False)
        context.view_layer.objects.active = arm
        bpy.ops.object.mode_set(mode='EDIT')
        for eb in arm.data.edit_bones:
            eb.use_connect = False
        for eb in arm.data.edit_bones:
            eb.head, eb.tail = self.head[eb.name], self.tail[eb.name]
        bpy.ops.object.mode_set(mode='OBJECT')
        arm.hide_set(hidden)
        context.view_layer.objects.active = keep
        inv = arm.matrix_world.inverted()
        for ps in self.points.values():
            for m, i, p in ps:
                m.data.vertices[i].co = (inv @ m.matrix_world).inverted() @ p
        for m in meshes_of(arm):
            m.data.update()


def chains_of(arm, words):
    """The first bones of the arm or leg chains: bones whose name ends in
    one of `words` and whose parent's does not."""
    out = []
    for b in game_bones(arm):
        w = bone_key(b.name).split("_")[-1].rstrip("0123456789")
        pw = bone_key(b.parent.name).split("_")[-1].rstrip("0123456789") if b.parent else ""
        if w in words and pw not in words:
            out.append(b.name)
    return out


ARM_WORDS = {"upperarm", "forearm", "hand", "arm"}
LEG_WORDS = {"thigh", "shin", "foot", "leg", "frontleg", "frontpaw", "backleg", "backpaw", "paw"}


def shape_rows(arm):
    """The whole-body rows this model has: [(key, label)]."""
    rows = [("HEIGHT", "Height")]
    if not game_bones(arm):
        return rows
    if chains_of(arm, ARM_WORDS):
        rows += [("SHOULDERS", "Shoulder width"), ("ARMS", "Arm length")]
    if chains_of(arm, LEG_WORDS):
        rows += [("HIPS", "Hip width"), ("LEGS", "Leg length")]
    if any(bone_key(b.name).split("_")[-1] == "head" for b in game_bones(arm)):
        rows.append(("HEAD", "Head size"))
    return rows


def keep_floor(shape, arm):
    floor = arm.get("re1_floor")
    low = shape.lowest()
    if floor is None or low is None:
        return
    root = [n for n, p in shape.parent.items() if p is None]
    for r in root:
        shape.move(shape.tree(r), Vector((0.0, 0.0, floor - low)))


def remember_floor(arm):
    if "re1_floor" not in arm:
        low = Shape(arm).lowest()
        if low is not None:
            arm["re1_floor"] = low


def scale_root_moves(arm, f):
    """The root's own moves (its bob and sway) scaled with the body."""
    roots = {b.name for b in arm.data.bones if b.parent is None}
    for act in bpy.data.actions:
        if not is_anim(act) or act.get("re1_library"):
            continue
        for fc in action_fcurves(act):
            if fc.data_path.endswith(".location") and fc.data_path.split('"')[1] in roots:
                for k in fc.keyframe_points:
                    k.co.y *= f
                    k.handle_left.y *= f
                    k.handle_right.y *= f
                fc.update()


def side_of(name):
    bits = name.split("_")
    return bits[1] if len(bits) > 2 and bits[1] in ("L", "R") else ""


class RE1_OT_shape(bpy.types.Operator):
    """Resize the model: its bones and body together, both sides alike, the feet kept on the floor. The animations still fit (they hold only how far each joint turns)"""
    bl_idname = "re1.shape"
    bl_label = "Resize"
    bl_options = {'UNDO'}
    what: StringProperty()
    sign: bpy.props.IntProperty(default=1)

    @classmethod
    def description(cls, context, props):
        names = {"HEIGHT": "Make the whole model taller or shorter",
                 "SHOULDERS": "Move the arms out or in (the shoulders wider or narrower)",
                 "ARMS": "Longer or shorter arms",
                 "HIPS": "Move the legs out or in (the hips wider or narrower)",
                 "LEGS": "Longer or shorter legs (the feet stay on the floor)",
                 "HEAD": "A bigger or smaller head",
                 "PART_LONG": "The chosen part longer or shorter (what hangs from it moves with it)",
                 "PART_THICK": "The chosen part thicker or thinner (no joint moves)"}
        return names.get(props.what, "Resize")

    def execute(self, context):
        from mathutils import Vector
        arm = arm_ready(self, context)
        if arm is None:
            return {'CANCELLED'}
        if context.mode != 'OBJECT':
            bpy.ops.object.mode_set(mode='OBJECT')
        remember_floor(arm)
        sc = context.scene
        f = 1.0 + self.sign * sc.re1_shape_step / 100.0
        s = Shape(arm)
        roots = [n for n, p in s.parent.items() if p is None]
        what = self.what
        if what == "HEIGHT":
            low = s.lowest() or 0.0
            centre = Vector((s.head[roots[0]].x, s.head[roots[0]].y, low))
            for r in roots:
                s.grow(s.tree(r), centre, f)
            scale_root_moves(arm, f)
        elif what in ("SHOULDERS", "HIPS"):
            mid, axis = side_axis(arm)
            for c in chains_of(arm, ARM_WORDS if what == "SHOULDERS" else LEG_WORDS):
                side = side_of(c)
                if axis is None or not side:
                    continue
                out = (s.head[c] - mid).dot(axis)          # how far out (left positive)
                s.move(s.tree(c), axis * (out * (f - 1)))
        elif what in ("ARMS", "LEGS"):
            words = ARM_WORDS if what == "ARMS" else LEG_WORDS
            for c in chains_of(arm, words):
                chain = [n for n in s.tree(c) if bone_key(n).split("_")[-1].rstrip("0123456789") in words]
                for n in chain:
                    if s.kids[n]:                          # the hands and feet keep their size
                        s.lengthen(n, f)
        elif what == "HEAD":
            for b in game_bones(arm):
                if bone_key(b.name).split("_")[-1] == "head":
                    s.grow(s.tree(b.name), s.head[b.name].copy(), f)
        elif what in ("PART_LONG", "PART_THICK"):
            part = sc.re1_shape_part
            if part not in s.head:
                self.report({'ERROR'}, "choose a part first")
                return {'CANCELLED'}
            parts = [part]
            twin = mirror_name(part, arm)
            if sc.re1_shape_both and twin != part:
                parts.append(twin)
            for n in parts:
                if what == "PART_LONG":
                    s.lengthen(n, f)
                else:
                    s.thicken(n, f)
        if sc.re1_shape_floor:
            keep_floor(s, arm)
        s.write(context)
        return {'FINISHED'}


class RE1_OT_fit_bones(bpy.types.Operator):
    """Move each joint to where its part meets the part above it (the elbow between the upper arm and the forearm...), for a body you have modelled or reshaped. The body stays as it is"""
    bl_idname = "re1.fit_bones"
    bl_label = "Fit bones to my body"
    bl_options = {'UNDO'}

    def execute(self, context):
        arm = arm_ready(self, context)
        if arm is None:
            return {'CANCELLED'}
        if context.mode != 'OBJECT':
            bpy.ops.object.mode_set(mode='OBJECT')
        s = Shape(arm)
        allp = [p[2] for ps in s.points.values() for p in ps]
        if not allp:
            self.report({'ERROR'}, "the model has no body yet")
            return {'CANCELLED'}
        size = max(max(p[k] for p in allp) - min(p[k] for p in allp) for k in range(3))
        near = 0.04 * size
        moved = 0
        for name in s.head:
            par = s.parent[name]
            mine, theirs = [p[2] for p in s.points[name]], [p[2] for p in s.points.get(par, [])] if par else []
            if not mine or not theirs:
                continue
            seam = [p for p in mine if min((p - q).length for q in theirs) < near]
            if not seam:
                continue
            joint = sum(seam, Vector()) / len(seam)
            delta = joint - s.head[name]
            if delta.length > 1e-4:
                s.head[name] += delta                      # this bone only: each is fitted to its own seam
                s.tail[name] += delta
                moved += 1
        s.write(context)
        aim_bones(arm, [a for a in bpy.data.actions if is_anim(a) and not a.get("re1_library")])
        self.report({'INFO'}, "%d joints moved to where the parts meet" % moved)
        return {'FINISHED'}


def shape_part_items(self, context):
    arm = re1_armature(context)
    items = [(b.name, "%s (%s)" % (friendly(b.name), b.name.split("_")[0]), "") for b in bone_list(arm)] if arm else []
    _shape_items[:] = items or [("", "(no model)", "")]
    return _shape_items


_shape_items = []


class RE1_PT_shape(RE1Panel, bpy.types.Panel):
    """Resize the model: bones and body together."""
    bl_label = "Proportions"

    @classmethod
    def poll(cls, context):
        return re1_armature(context) is not None

    def draw(self, context):
        sc = context.scene
        arm = re1_armature(context)
        layout = self.layout
        on = tpose_on(arm)
        layout.operator(RE1_OT_tpose.bl_idname, icon='OUTLINER_OB_ARMATURE', depress=on,
                        text="T-pose on (press to put back)" if on else "T-pose to model in")
        r = layout.row(align=True)
        r.prop(sc, "re1_shape_step", text="Step")
        r.prop(sc, "re1_shape_floor", text="Feet on floor", toggle=True, icon='VIEW_ORTHO')
        box = layout.box()
        box.label(text="Whole body:", icon='ARMATURE_DATA')
        for key, label in shape_rows(arm):
            shape_row(box, label, key)
        box = layout.box()
        box.label(text="One part:", icon='BONE_DATA')
        r = box.row(align=True)
        r.prop(sc, "re1_shape_part", text="")
        r.prop(sc, "re1_shape_both", text="Both sides", toggle=True, icon='MOD_MIRROR')
        shape_row(box, "Longer / shorter", "PART_LONG")
        shape_row(box, "Thicker / thinner", "PART_THICK")
        layout.operator(RE1_OT_fit_bones.bl_idname, icon='SNAP_ON')
        layout.label(text="Ctrl+Z undoes a step.", icon='INFO')


def shape_row(layout, label, key):
    r = layout.row(align=True)
    r.label(text=label)
    op = r.operator(RE1_OT_shape.bl_idname, text="", icon='REMOVE')
    op.what, op.sign = key, -1
    op = r.operator(RE1_OT_shape.bl_idname, text="", icon='ADD')
    op.what, op.sign = key, 1


# ----------------------------------------------------------------------------
# T-pose: arms out and legs straight, to model in (Blender only)
# ----------------------------------------------------------------------------
def bone_chain_order(arm):
    order = [b.name for b in arm.data.bones if b.parent is None]
    k = 0
    while k < len(order):
        order += [c.name for c in arm.data.bones[order[k]].children]
        k += 1
    return order


def pose_from(arm, basis):
    """Each bone's matrix in the armature's space for the given basis
    matrices (missing: none), worked out without Blender's update."""
    out = {}
    for n in bone_chain_order(arm):
        b = arm.data.bones[n]
        local = b.matrix_local if b.parent is None else \
            out[b.parent.name] @ b.parent.matrix_local.inverted() @ b.matrix_local
        out[n] = local @ basis.get(n, Matrix.Identity(4))
    return out


def tpose_targets(arm):
    """Which way each arm or leg bone should point: arms straight out to
    their side, legs straight down."""
    mid, axis = side_axis(arm)
    want = {}
    if axis is None:
        return want
    for c in chains_of(arm, ARM_WORDS):
        side = side_of(c)
        out = axis if side == "L" else -axis if side == "R" else None
        if out is None:
            continue
        stack = [c]
        while stack:
            n = stack.pop()
            if bone_key(n).split("_")[-1].rstrip("0123456789") in ARM_WORDS:
                want[n] = out
                stack += [x.name for x in arm.data.bones[n].children]
    for c in chains_of(arm, LEG_WORDS):
        stack = [c]
        while stack:
            n = stack.pop()
            if arm.data.bones[n].children and bone_key(n).split("_")[-1].rstrip("0123456789") in LEG_WORDS:
                want[n] = Vector((0.0, 0.0, -1.0))
                stack += [x.name for x in arm.data.bones[n].children]
    return want


def tpose_basis(arm):
    """The T-pose as each bone's basis matrix: every arm or leg bone turned
    about its joint to point the way tpose_targets wants."""
    want = tpose_targets(arm)
    basis = {}
    for n in bone_chain_order(arm):
        if n not in want:
            continue
        m = pose_from(arm, basis)[n]
        now = (m.to_3x3() @ Vector((0.0, 1.0, 0.0))).normalized()
        turn = now.rotation_difference(want[n]).to_matrix().to_4x4()
        head = m.translation.copy()
        new = Matrix.Translation(head) @ turn @ Matrix.Translation(-head) @ m
        b = arm.data.bones[n]
        frame = (pose_from(arm, basis)[b.parent.name] @ b.parent.matrix_local.inverted() @ b.matrix_local) \
            if b.parent else b.matrix_local
        basis[n] = frame.inverted() @ new
    return basis


TPOSE = "RE1 T-pose"


def tpose_on(arm):
    return bool(arm.animation_data and arm.animation_data.action and arm.animation_data.action.name == TPOSE)


def model_on_pose(arm, on):
    """Edit Mode shows (and edits) the body as posed, or as stored. Every
    point follows one bone, so an edit made on the pose goes back exactly."""
    for m in arm.children_recursive:
        if m.type == 'MESH':
            for mod in m.modifiers:
                if mod.type == 'ARMATURE':
                    mod.show_in_editmode = on
                    mod.show_on_cage = on


def rest_pose(arm):
    if arm.animation_data:
        arm.animation_data.action = None
    for pb in arm.pose.bones:
        pb.location = (0, 0, 0)
        pb.rotation_quaternion = (1, 0, 0, 0)
        pb.scale = (1, 1, 1)


class RE1_OT_tpose(bpy.types.Operator):
    """Stand the model in a T-pose (arms straight out, legs straight) to model and paint in; press again to put it back. Only for Blender: it is never sent to the game, and the model goes into the game as it always does"""
    bl_idname = "re1.tpose"
    bl_label = "T-pose"
    bl_options = {'UNDO'}

    def execute(self, context):
        arm = arm_ready(self, context)
        if arm is None:
            return {'CANCELLED'}
        if context.screen and context.screen.is_animation_playing:
            bpy.ops.screen.animation_cancel(restore_frame=False)
        if tpose_on(arm):
            rest_pose(arm)
            model_on_pose(arm, False)
            self.report({'INFO'}, "back to its own pose")
            return {'FINISHED'}
        basis = tpose_basis(arm)
        if not basis:
            self.report({'INFO'}, "it has no arms or legs to straighten")
            return {'CANCELLED'}
        if has_controls(arm):
            controls_set(arm, 0)                 # the handles let go while it stands in the T-pose
        rest_pose(arm)
        act = bpy.data.actions.get(TPOSE)
        if act is not None:
            bpy.data.actions.remove(act)
        act = bpy.data.actions.new(TPOSE)
        arm.animation_data_create()
        arm.animation_data.action = act
        for pb in arm.pose.bones:
            pb.rotation_mode = 'QUATERNION'
            m = basis.get(pb.name)
            if m is not None:
                pb.rotation_quaternion = m.to_quaternion()
                pb.keyframe_insert("rotation_quaternion", frame=0)
        model_on_pose(arm, True)
        context.scene.frame_set(0)
        self.report({'INFO'}, "in a T-pose to model in (Blender only) - press T-pose again to put it back")
        return {'FINISHED'}


# ----------------------------------------------------------------------------
# Controls: a rig of handles over the game's bones (never exported)
# ----------------------------------------------------------------------------
CTL = "CTL_"                    # control bones: not the game's, never exported
CTL_COLLECTION = "RE1 controls"
CTL_SHAPES = "RE1 control shapes"
LOOK = "Look at"


def game_bones(arm):
    """The game's own bones (not the controls)."""
    return [b for b in arm.data.bones if not b.name.startswith(CTL)]


def has_controls(arm):
    return any(b.name.startswith(CTL) for b in arm.data.bones)


def control_props(arm):
    """The rig's switches: [(property, label)]."""
    return [(k, k) for k in arm.keys() if k.startswith("IK ") or k == LOOK]


def controls_state(arm):
    return {k: arm[k] for k, _ in control_props(arm)}


def controls_set(arm, value, keys=None):
    for k, _ in control_props(arm):
        if keys is None or k in keys:
            arm[k] = value
    arm.update_tag()


def limb_chains(arm):
    """The arms and legs an IK handle can drive: [(solver bones parent
    first, end bone, side, kind)]; a two-bone chain solves one bone."""
    out = []
    for words, kind in ((ARM_WORDS, "arm"), (LEG_WORDS, "leg")):
        for c in chains_of(arm, words):
            chain = [c]
            while True:
                kids = [k.name for k in arm.data.bones[chain[-1]].children
                        if bone_key(k.name).split("_")[-1].rstrip("0123456789") in words]
                if len(kids) != 1:
                    break
                chain.append(kids[0])
            if len(chain) < 2:
                continue
            out.append((chain[:-1], chain[-1], side_of(c), kind))
    return out


def limb_label(arm, solver, end, side, kind):
    name = friendly(solver[0]).lower().replace("upper arm", "arm").replace("thigh", "leg")
    return "IK " + name


def control_shape(kind, size):
    """A mesh for a control's look: ring, box or diamond, in a hidden collection."""
    import bmesh
    coll = bpy.data.collections.get(CTL_SHAPES)
    if coll is None:
        coll = bpy.data.collections.new(CTL_SHAPES)
        bpy.context.scene.collection.children.link(coll)
        coll.hide_viewport = True
        coll.hide_render = True
    name = "RE1 shape " + kind
    ob = bpy.data.objects.get(name)
    if ob is None:
        me = bpy.data.meshes.new(name)
        bm = bmesh.new()
        if kind == "ring":
            bmesh.ops.create_circle(bm, cap_ends=False, radius=1.0, segments=24)
        elif kind == "box":
            bmesh.ops.create_cube(bm, size=1.0)
            bmesh.ops.delete(bm, geom=list(bm.faces), context='FACES_ONLY')
        else:                                   # diamond
            v = [bm.verts.new(p) for p in ((0, 0, 1), (0, 0, -1), (1, 0, 0), (-1, 0, 0), (0, 1, 0), (0, -1, 0))]
            for a_, b_ in ((0, 2), (0, 3), (0, 4), (0, 5), (1, 2), (1, 3), (1, 4), (1, 5), (2, 4), (4, 3), (3, 5), (5, 2)):
                bm.edges.new((v[a_], v[b_]))
        bm.to_mesh(me)
        bm.free()
        ob = bpy.data.objects.new(name, me)
        coll.objects.link(ob)
        ob.hide_render = True
    return ob


def signed_angle(a, b, axis):
    import math
    ang = a.angle(b, 0.0)
    return ang if a.cross(b).dot(axis) >= 0 else -ang


def pole_angle_for(base, ik, pole):
    """The IK constraint's pole angle that leaves the rest pose alone."""
    normal = (ik.tail_local - base.head_local).cross(pole - base.head_local)
    projected = normal.cross(base.tail_local - base.head_local)
    x_axis = base.matrix_local.to_3x3().col[0]
    return signed_angle(x_axis, projected, base.tail_local - base.head_local)


def place_limb_handles(context, arm, solver, end, tgt, pl, height):
    """This limb's handle and pole put where its bones are now."""
    from mathutils import Matrix
    pose = arm.pose.bones
    pose[tgt].matrix = pose[end].matrix.copy()
    context.view_layer.update()
    if pl is None:
        return
    hip, ankle = pose[solver[0]].head, pose[end].head
    bend = pose[solver[-1]].head
    away = bend - (hip + ankle) / 2
    if away.length < 0.02 * height:            # a straight limb: the pole's rest side, carried along
        away = pose[solver[0]].matrix.to_3x3() @ pole_side(arm, solver, pl)
    pose[pl].matrix = Matrix.Translation(bend + away.normalized() * (0.35 * height)) @ \
        pose[pl].bone.matrix_local.to_3x3().to_4x4()
    context.view_layer.update()


def bend_limb(context, arm, chain, pole_rest, theta, toward_pole=True):
    """`chain` (twin bones, parent first) bent in one flat plane by theta
    about the hip, the last bone turned back twice as far about the knee,
    the knee towards the pole. -> the joints wanted: heads then the tail."""
    from mathutils import Matrix
    pose = arm.pose.bones
    base, last = arm.data.bones[chain[0]], arm.data.bones[chain[-1]]
    toward = pole_rest - last.head_local
    along = last.tail_local - base.head_local
    axis = along.cross(toward)
    if axis.length < 1e-6:
        axis = Vector((0.0, 1.0, 0.0))
    axis.normalize()

    def about(point, angle):
        return Matrix.Translation(point) @ Matrix.Rotation(angle, 4, axis) @ Matrix.Translation(-point)
    hip, knee = base.head_local.copy(), last.head_local.copy()
    if (((about(hip, theta).to_3x3() @ (knee - hip) + hip) - knee).dot(toward) < 0) == toward_pole:
        theta = -theta
    for n in chain:
        pose[n].location = (0, 0, 0)
        pose[n].rotation_quaternion = (1, 0, 0, 0)
    context.view_layer.update()
    pose[chain[0]].matrix = about(hip, theta) @ pose[chain[0]].matrix
    context.view_layer.update()
    if len(chain) > 1:
        pose[chain[-1]].matrix = about(pose[chain[-1]].head.copy(), -2 * theta) @ pose[chain[-1]].matrix
        context.view_layer.update()
    return [pose[n].head.copy() for n in chain] + [pose[chain[-1]].tail.copy()]


def tune_pole(context, arm, con, prop, solver, end, tgt, pl, height):
    """The pole angle that makes the IK reproduce a bent limb exactly, found
    by trying: the limb's own bones are bent (the twins cannot be posed by
    hand - the IK owns them), the handles placed as the switch would place
    them, the switch turned on, and the angle that brings the limb back to
    that bend kept; checked at a second bend. -> the check's error."""
    import math
    pose = arm.pose.bones
    names = solver + [end, tgt, pl]
    saved = {n: (pose[n].location.copy(), pose[n].rotation_quaternion.copy()) for n in names}
    pole_rest = arm.data.bones[pl].head_local.copy()

    def err_at(theta, search, toward_pole=True):
        arm[prop] = 0
        arm.update_tag()
        want = bend_limb(context, arm, solver, pole_rest, theta, toward_pole)
        place_limb_handles(context, arm, solver, end, tgt, pl, height)
        arm[prop] = 1
        arm.update_tag()

        def error():
            context.view_layer.update()
            return sum((pose[n].head - want[i]).length for i, n in enumerate(solver)) + \
                (pose[solver[-1]].tail - want[-1]).length
        if search:
            best = (None, con.pole_angle)
            start = con.pole_angle
            for k in range(144):
                con.pole_angle = start + k * (2 * math.pi / 144)
                arm.update_tag()
                e = error()
                if best[0] is None or e < best[0]:
                    best = (e, con.pole_angle)
            con.pole_angle = best[1]
            arm.update_tag()
        return error()
    err_at(0.6, True)
    check = err_at(0.45, False, toward_pole=False)      # a different bend, opening the limb
    arm[prop] = 0
    for n, (loc, rot) in saved.items():
        pose[n].location, pose[n].rotation_quaternion = loc, rot
    arm.update_tag()
    context.view_layer.update()
    return check


def drive(con, arm, prop):
    """A constraint's influence follows the armature's switch `prop` (0/1)."""
    fc = con.driver_add("influence")
    drv = fc.driver
    drv.type = 'AVERAGE'
    for v in list(drv.variables):
        drv.variables.remove(v)
    var = drv.variables.new()
    var.name = "on"
    var.type = 'SINGLE_PROP'
    var.targets[0].id_type = 'OBJECT'
    var.targets[0].id = arm
    var.targets[0].data_path = '["%s"]' % prop


def roll_twins(context, arm, twins, quarter):
    """The twin chain's roll turned a quarter (the hinge axis was the other one)."""
    import math
    keep = context.view_layer.objects.active
    if context.mode != 'OBJECT':
        bpy.ops.object.mode_set(mode='OBJECT')
    context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='EDIT')
    for n in twins:
        arm.data.edit_bones[n].roll += quarter * math.pi / 2
    bpy.ops.object.mode_set(mode='OBJECT')
    context.view_layer.objects.active = keep


def add_controls(context, arm):
    """Handles over the game's bones: a root ring that moves the whole
    body, an IK handle and a knee/elbow pole for every arm and leg (solved
    on a hidden twin of the limb that the limb copies while its switch is
    on), a look-at target for the head; each with a switch on the skeleton
    object. -> how many handles."""
    if has_controls(arm):
        return 0
    bones = game_bones(arm)
    names = [b.name for b in bones]              # names only past here: Edit Mode invalidates bones
    pts = part_points(arm)
    allp = [p for ps in pts.values() for p in ps] or [b.head_local for b in bones]
    floor = min(p.z for p in allp)
    height = max(0.3, max(p.z for p in allp) - floor)
    forward = Vector((1.0, 0.0, 0.0))            # the game's front in the armature's space
    roots = [b.name for b in bones if b.parent is None]
    centre = sum((arm.data.bones[r].head_local for r in roots), Vector()) / len(roots)
    limbs = limb_chains(arm)
    head = next((b.name for b in bones if bone_key(b.name).split("_")[-1] == "head"), None)
    rest = {b.name: (b.head_local.copy(), b.tail_local.copy(), b.matrix_local.copy(),
                     b.parent.name if b.parent else None) for b in bones}
    arm["re1_pole_fit"] = 0.0
    # the control bones
    keep = context.view_layer.objects.active
    if context.mode != 'OBJECT':
        bpy.ops.object.mode_set(mode='OBJECT')
    hidden = arm.hide_get()
    arm.hide_set(False)
    context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='EDIT')
    eb = arm.data.edit_bones
    made = []

    def new_bone(name, h, t, parent=None, roll=None):
        b = eb.new(name)
        b.head, b.tail = h, t
        b.use_deform = False
        if parent:
            b.parent = eb[parent]
        if roll is not None:
            b.align_roll(roll)
        made.append(name)
        return b
    root_pos = Vector((centre.x, centre.y, floor))
    new_bone(CTL + "root", root_pos, root_pos + forward * (0.2 * height))
    plan = []                                   # what to constrain, after Edit Mode
    for solver, end, side, kind in limbs:
        tag = (side + "_" if side else "") + bone_key(end).split("_")[-1]
        h, t, m, par = rest[end]
        new_bone(CTL + tag + "_IK", h, t, CTL + "root")
        pole = None
        twins = []
        if len(solver) > 1:                     # a knee or elbow to aim
            bend = rest[solver[-1]][0]
            away = bend - (rest[solver[0]][0] + rest[end][0]) / 2
            if away.length > 0.02 * height:     # bent at rest (a crouching creature): its own hinge
                out = away.normalized()
            else:
                out = forward if kind == "leg" else -forward
            pole = bend + out * (0.35 * height)
            new_bone(CTL + tag + "_pole", pole, pole + Vector((0, 0, 0.08 * height)), CTL + "root")
            normal = (rest[solver[-1]][1] - rest[solver[0]][0]).cross(pole - rest[solver[0]][0])
            for i, n in enumerate(solver):      # the hidden twin chain the IK is solved on
                parent = rest[n][3] if i == 0 else twins[-1]
                twins.append(new_bone(CTL + tag + "_ik%d" % (i + 1), rest[n][0], rest[n][1], parent, normal).name)
        plan.append((solver, end, side, kind, tag, pole, twins))
    if head is not None:
        h, t, m, par = rest[head]
        look = (h + t) / 2 + forward * (0.5 * height)
        new_bone(CTL + "look", look, look + Vector((0, 0, 0.1 * height)), CTL + "root")
    bpy.ops.object.mode_set(mode='OBJECT')
    arm.hide_set(hidden)
    context.view_layer.objects.active = keep
    # switches, shapes, colours, constraints
    coll = arm.data.collections.get(CTL_COLLECTION) or arm.data.collections.new(CTL_COLLECTION)
    for n in made:
        coll.assign(arm.data.bones[n])
        side = n.split("_")[1] if n.count("_") >= 2 and n.split("_")[1] in ("L", "R") else ""
        palette = BONE_COLOURS.get(side, 'THEME09')
        try:
            arm.data.bones[n].color.palette = palette
            arm.pose.bones[n].color.palette = palette
        except AttributeError:
            pass
    pose = arm.pose.bones
    pb = pose[CTL + "root"]
    pb.custom_shape = control_shape("ring", 1)
    pb.custom_shape_scale_xyz = (0.3 * height,) * 3
    pb.custom_shape_rotation_euler = (1.5707963, 0, 0)          # flat on the floor
    for r in roots:
        con = pose[r].constraints.new('CHILD_OF')
        con.name = "RE1 root control"
        con.target = arm
        con.subtarget = CTL + "root"
        con.inverse_matrix = arm.data.bones[CTL + "root"].matrix_local.inverted()
    for solver, end, side, kind, tag, pole, twins in plan:
        prop = limb_label(arm, solver, end, side, kind)
        arm[prop] = 0
        arm.id_properties_ui(prop).update(min=0, max=1, description="1: the %s follows its handle" % prop[3:])
        tgt = pose[CTL + tag + "_IK"]
        tgt.custom_shape = control_shape("ring", 1)
        tgt.custom_shape_scale_xyz = (0.07 * height,) * 3
        con = pose[end].constraints.new('COPY_ROTATION')
        con.name = "RE1 IK hand"
        con.target = arm
        con.subtarget = CTL + tag + "_IK"
        drive(con, arm, prop)
        if not twins:                           # one bone: it points at the handle itself
            con = pose[solver[-1]].constraints.new('IK')
            con.name = "RE1 IK"
            con.target = arm
            con.subtarget = CTL + tag + "_IK"
            con.chain_count = 1
            drive(con, arm, prop)
            continue
        for n in twins:
            arm.data.bones[n].hide = True
            pose[n].lock_ik_y = True            # no twist along the bone: the pole then holds the plane
        pose[twins[-1]].lock_ik_x = True        # the knee or elbow a plain hinge (about its Z, the hinge axis)
        pl = pose[CTL + tag + "_pole"]
        pl.custom_shape = control_shape("box", 1)
        pl.custom_shape_scale_xyz = (0.04 * height,) * 3
        con = pose[twins[-1]].constraints.new('IK')
        con.name = "RE1 IK"
        con.target = arm
        con.subtarget = CTL + tag + "_IK"
        con.chain_count = len(twins)
        con.pole_target = arm
        con.pole_subtarget = CTL + tag + "_pole"
        con.pole_angle = pole_angle_for(arm.data.bones[twins[0]], arm.data.bones[twins[-1]], pole)
        for n, tw in zip(solver, twins):        # the limb copies its twin while the switch is on
            c = pose[n].constraints.new('COPY_TRANSFORMS')
            c.name = "RE1 IK follow"
            c.target = arm
            c.subtarget = tw
            drive(c, arm, prop)
        check = tune_pole(context, arm, con, prop, solver, end, CTL + tag + "_IK", CTL + tag + "_pole", height)
        if check > 0.005 * height:              # the hinge may be the other axis: try a quarter turn, keep the better
            first = (check, con.pole_angle)
            roll_twins(context, arm, twins, 1)
            pose = arm.pose.bones
            con = next(c for c in pose[twins[-1]].constraints if c.type == 'IK')
            check = tune_pole(context, arm, con, prop, solver, end, CTL + tag + "_IK", CTL + tag + "_pole", height)
            if check > first[0]:
                roll_twins(context, arm, twins, -1)
                pose = arm.pose.bones
                con = next(c for c in pose[twins[-1]].constraints if c.type == 'IK')
                con.pole_angle = first[1]
                check = first[0]
        arm["re1_pole_fit"] = max(arm["re1_pole_fit"], check)
    pose = arm.pose.bones
    if head is not None:
        arm[LOOK] = 0
        arm.id_properties_ui(LOOK).update(min=0, max=1, description="1: the head looks at its handle")
        lk = pose[CTL + "look"]
        lk.custom_shape = control_shape("diamond", 1)
        lk.custom_shape_scale_xyz = (0.05 * height,) * 3
        hb = arm.data.bones[head]
        axes = {'TRACK_X': 0, 'TRACK_Y': 1, 'TRACK_Z': 2, 'TRACK_NEGATIVE_X': 0, 'TRACK_NEGATIVE_Y': 1, 'TRACK_NEGATIVE_Z': 2}
        best, score = 'TRACK_X', -2
        for k, i in axes.items():
            ax = hb.matrix_local.to_3x3().col[i] * (-1 if "NEGATIVE" in k else 1)
            if ax.dot(forward) > score:
                best, score = k, ax.dot(forward)
        con = pose[head].constraints.new('DAMPED_TRACK')
        con.name = "RE1 look at"
        con.target = arm
        con.subtarget = CTL + "look"
        con.track_axis = best
        drive(con, arm, LOOK)
    for r in roots:                             # the game bones a hand grabs most: rings too
        pose[r].custom_shape = control_shape("ring", 1)
        pose[r].custom_shape_scale_xyz = (0.12 * height,) * 3
    for n in names:
        if bone_key(n).split("_")[-1] == "hips":
            pose[n].custom_shape = control_shape("ring", 1)
            pose[n].custom_shape_scale_xyz = (0.11 * height,) * 3
    arm.show_in_front = True
    fit = arm["re1_pole_fit"]
    del arm["re1_pole_fit"]
    arm["re1_controls_fit"] = fit               # how well the IK reproduces a bend (checked by the tests)
    return len([n for n in made if "_ik" not in n])


def remove_controls(context, arm):
    """The handles taken off: the game's bones, poses and moves as they
    are now (IK that is on is baked into the bones first)."""
    if not has_controls(arm):
        return
    if any(v for v in controls_state(arm).values()):
        switch_controls(context, arm, [k for k, v in controls_state(arm).items() if v], False)
    for pb in arm.pose.bones:
        for con in list(pb.constraints):
            if con.name.startswith("RE1 "):
                try:
                    con.driver_remove("influence")
                except Exception:
                    pass
                pb.constraints.remove(con)
        if not pb.name.startswith(CTL):
            pb.custom_shape = None
    for k, _ in control_props(arm):
        del arm[k]
    if "re1_controls_fit" in arm:
        del arm["re1_controls_fit"]
    for act in bpy.data.actions:
        for fc in [fc for fc in action_fcurves(act) if fc.data_path.startswith('pose.bones["' + CTL)]:
            if hasattr(act, "fcurves"):
                act.fcurves.remove(fc)
    keep = context.view_layer.objects.active
    if context.mode != 'OBJECT':
        bpy.ops.object.mode_set(mode='OBJECT')
    hidden = arm.hide_get()
    arm.hide_set(False)
    context.view_layer.objects.active = arm
    bpy.ops.object.mode_set(mode='EDIT')
    for eb in [eb for eb in arm.data.edit_bones if eb.name.startswith(CTL)]:
        arm.data.edit_bones.remove(eb)
    bpy.ops.object.mode_set(mode='OBJECT')
    arm.hide_set(hidden)
    context.view_layer.objects.active = keep
    coll = arm.data.collections.get(CTL_COLLECTION)
    if coll is not None:
        arm.data.collections.remove(coll)


def pole_side(arm, solver, pl):
    """Which way the pole sits from the bend at rest, in the limb's first
    bone's own frame."""
    base = arm.data.bones[solver[0]]
    bend = arm.data.bones[solver[-1]].head_local
    out = arm.data.bones[pl].head_local - bend
    return base.matrix_local.to_3x3().inverted() @ out


def limbs_by_prop(arm):
    out = {}
    for solver, end, side, kind in limb_chains(arm):
        tag = (side + "_" if side else "") + bone_key(end).split("_")[-1]
        out[limb_label(arm, solver, end, side, kind)] = (
            solver, end, CTL + tag + "_IK", CTL + tag + "_pole" if len(solver) > 1 else None)
    return out


def anim_frames(act):
    keyed = [k.co.x for fc in action_fcurves(act) for k in fc.keyframe_points]
    if not keyed:
        return []
    return list(range(int(math.floor(min(keyed))), int(math.ceil(max(keyed))) + 1))


def handles_follow(context, arm, act, keys, frames=None):
    """The handles of the switches in `keys` keyed through `act` to follow
    what the game's bones do (worked out with the switches off), so
    switching on changes nothing."""
    from mathutils import Matrix, Vector
    limbs = limbs_by_prop(arm)
    pose = arm.pose.bones
    saved = controls_state(arm)
    controls_set(arm, 0)
    had = arm.animation_data.action if arm.animation_data else None
    arm.animation_data_create()
    arm.animation_data.action = act
    frames = frames if frames is not None else anim_frames(act)
    height = max(0.3, max((b.tail_local.z for b in game_bones(arm)), default=1.0))
    try:
        for f in frames:
            context.scene.frame_set(f)
            for k in keys:
                if k == LOOK:
                    head = next(b.name for b in game_bones(arm) if bone_key(b.name).split("_")[-1] == "head")
                    con = next(c for c in pose[head].constraints if c.name == "RE1 look at")
                    i = {'X': 0, 'Y': 1, 'Z': 2}[con.track_axis[-1]]
                    ax = pose[head].matrix.to_3x3().col[i] * (-1 if "NEGATIVE" in con.track_axis else 1)
                    where = pose[head].matrix.translation + ax.normalized() * (0.5 * height)
                    lk = pose[CTL + "look"]
                    lk.matrix = Matrix.Translation(where) @ lk.bone.matrix_local.to_3x3().to_4x4()
                    context.view_layer.update()
                    lk.keyframe_insert("location", frame=f)
                    continue
                solver, end, tgt, pl = limbs[k]
                pose[tgt].matrix = pose[end].matrix.copy()
                context.view_layer.update()
                pose[tgt].keyframe_insert("location", frame=f)
                pose[tgt].keyframe_insert("rotation_quaternion", frame=f)
                if pl is None:
                    continue
                hip, ankle = pose[solver[0]].head, pose[end].head
                bend = pose[solver[-1]].head
                away = bend - (hip + ankle) / 2
                if away.length < 0.02 * height:            # a straight limb: the pole's rest side, carried along
                    away = pose[solver[0]].matrix.to_3x3() @ pole_side(arm, solver, pl)
                where = bend + away.normalized() * (0.35 * height)
                pose[pl].matrix = Matrix.Translation(where) @ pose[pl].bone.matrix_local.to_3x3().to_4x4()
                context.view_layer.update()
                pose[pl].keyframe_insert("location", frame=f)
    finally:
        arm.animation_data.action = had
        for k, v in saved.items():
            arm[k] = v
        arm.update_tag()


def bones_follow(context, arm, act, keys):
    """The reverse: the game's bones keyed through `act` with what the
    handles of the switches in `keys` made them do, so switching off
    changes nothing."""
    limbs = limbs_by_prop(arm)
    pose = arm.pose.bones
    which = []
    for k in keys:
        if k == LOOK:
            which.append(next(b.name for b in game_bones(arm) if bone_key(b.name).split("_")[-1] == "head"))
        else:
            which += limbs[k][0] + [limbs[k][1]]
    order = [n for n in bone_chain_order(arm) if n in which]
    had = arm.animation_data.action if arm.animation_data else None
    arm.animation_data_create()
    arm.animation_data.action = act
    frames = anim_frames(act)
    saved = controls_state(arm)
    final = {}
    for f in frames:
        context.scene.frame_set(f)
        final[f] = {n: pose[n].matrix.copy() for n in order}
    controls_set(arm, 0, keys)
    try:
        for f in frames:
            context.scene.frame_set(f)
            for n in order:
                pose[n].matrix = final[f][n]
                context.view_layer.update()
                pose[n].keyframe_insert("rotation_quaternion", frame=f)
    finally:
        arm.animation_data.action = had
        for k, v in saved.items():
            arm[k] = v
        arm.update_tag()


def switch_controls(context, arm, keys, on):
    """Switches `keys` on or off, every animation kept as it looks, and
    the model left standing as it stood."""
    acts = [a for a in bpy.data.actions if is_anim(a) and not a.get("re1_library")]
    scene = context.scene
    frame = scene.frame_current
    playing = arm.animation_data.action if arm.animation_data else None
    stood = {pb.name: (pb.location.copy(), pb.rotation_quaternion.copy()) for pb in arm.pose.bones}

    def back():
        for pb in arm.pose.bones:
            pb.location, pb.rotation_quaternion = stood[pb.name]
        if playing is not None:
            arm.animation_data.action = playing
        scene.frame_set(frame)
        context.view_layer.update()
    if on:
        for act in acts:
            handles_follow(context, arm, act, keys)
        back()
        if playing is None:
            snap_handles(context, arm, keys)
        controls_set(arm, 1, keys)
    else:
        for act in acts:
            bones_follow(context, arm, act, keys)
        back()
        if playing is None:
            snap_bones(context, arm, keys)
        controls_set(arm, 0, keys)
    scene.frame_set(frame)
    context.view_layer.update()


def snap_handles(context, arm, keys):
    """No animation playing: the handles put where the bones are now."""
    from mathutils import Matrix
    limbs = limbs_by_prop(arm)
    pose = arm.pose.bones
    saved = controls_state(arm)
    controls_set(arm, 0)
    context.view_layer.update()
    height = max(0.3, max((b.tail_local.z for b in game_bones(arm)), default=1.0))
    for k in keys:
        if k == LOOK:
            head = next(b.name for b in game_bones(arm) if bone_key(b.name).split("_")[-1] == "head")
            con = next(c for c in pose[head].constraints if c.name == "RE1 look at")
            i = {'X': 0, 'Y': 1, 'Z': 2}[con.track_axis[-1]]
            ax = pose[head].matrix.to_3x3().col[i] * (-1 if "NEGATIVE" in con.track_axis else 1)
            lk = pose[CTL + "look"]
            lk.matrix = Matrix.Translation(pose[head].matrix.translation + ax.normalized() * (0.5 * height)) @ \
                lk.bone.matrix_local.to_3x3().to_4x4()
            context.view_layer.update()
            continue
        solver, end, tgt, pl = limbs[k]
        place_limb_handles(context, arm, solver, end, tgt, pl, height)
    for k, v in saved.items():
        arm[k] = v
    arm.update_tag()


def snap_bones(context, arm, keys):
    """No animation playing: the bones keep the pose the handles gave them."""
    limbs = limbs_by_prop(arm)
    pose = arm.pose.bones
    which = []
    for k in keys:
        if k == LOOK:
            which.append(next(b.name for b in game_bones(arm) if bone_key(b.name).split("_")[-1] == "head"))
        else:
            which += limbs[k][0] + [limbs[k][1]]
    order = [n for n in bone_chain_order(arm) if n in which]
    context.view_layer.update()
    final = {n: pose[n].matrix.copy() for n in order}
    controls_set(arm, 0, keys)
    context.view_layer.update()
    for n in order:
        pose[n].matrix = final[n]
        context.view_layer.update()


class RE1_OT_add_controls(bpy.types.Operator):
    """Put handles on the model: a ring on the floor that moves the whole body, a handle for each hand and foot with a knee or elbow box, and a look-at target for the head. Switch each on when you want it. Blender only: the game gets the bones' moves as always"""
    bl_idname = "re1.add_controls"
    bl_label = "Add controls"
    bl_options = {'UNDO'}

    def execute(self, context):
        arm = arm_ready(self, context)
        if arm is None:
            return {'CANCELLED'}
        if has_controls(arm):
            self.report({'INFO'}, "it has controls already")
            return {'CANCELLED'}
        n = add_controls(context, arm)
        if not n:
            self.report({'INFO'}, "nothing to control: no arms, legs or head found")
            return {'CANCELLED'}
        self.report({'INFO'}, "%d handles added - switch IK on for the limbs you want to grab by the hand or foot" % n)
        return {'FINISHED'}


class RE1_OT_remove_controls(bpy.types.Operator):
    """Take the handles off again. What they made the bones do is kept in the moves"""
    bl_idname = "re1.remove_controls"
    bl_label = "Remove controls"
    bl_options = {'UNDO'}

    def execute(self, context):
        arm = arm_ready(self, context)
        if arm is None:
            return {'CANCELLED'}
        remove_controls(context, arm)
        return {'FINISHED'}


class RE1_OT_control_switch(bpy.types.Operator):
    """Switch this handle on or off. On: grab the hand or foot (or the look-at target) and the limb follows. The moves you have are kept as they look either way"""
    bl_idname = "re1.control_switch"
    bl_label = "Switch"
    bl_options = {'UNDO'}
    prop: StringProperty()
    all: BoolProperty(default=False)

    def execute(self, context):
        arm = arm_ready(self, context)
        if arm is None or not has_controls(arm):
            return {'CANCELLED'}
        if context.screen and context.screen.is_animation_playing:
            bpy.ops.screen.animation_cancel(restore_frame=False)
        if self.all:
            keys = [k for k, _ in control_props(arm)]
            on = not all(arm[k] for k in keys)
        else:
            keys = [self.prop]
            on = not arm[self.prop]
        if context.mode != 'OBJECT' and context.mode != 'POSE':
            bpy.ops.object.mode_set(mode='OBJECT')
        switch_controls(context, arm, keys, on)
        self.report({'INFO'}, "%s %s" % (", ".join(keys), "on" if on else "off"))
        return {'FINISHED'}


class RE1_OT_pose_mode(bpy.types.Operator):
    """Go to Pose Mode on the skeleton, to grab the handles"""
    bl_idname = "re1.pose_mode"
    bl_label = "Pose it"

    def execute(self, context):
        arm = arm_ready(self, context)
        if arm is None:
            return {'CANCELLED'}
        if context.mode != 'OBJECT':
            bpy.ops.object.mode_set(mode='OBJECT')
        for o in context.selected_objects:
            o.select_set(False)
        arm.hide_set(False)
        arm.select_set(True)
        context.view_layer.objects.active = arm
        bpy.ops.object.mode_set(mode='POSE')
        return {'FINISHED'}


class RE1_PT_controls(RE1Panel, bpy.types.Panel):
    """Handles to pose the model with."""
    bl_label = "Controls"
    bl_options = {'DEFAULT_CLOSED'}

    @classmethod
    def poll(cls, context):
        return re1_armature(context) is not None

    def draw(self, context):
        arm = re1_armature(context)
        layout = self.layout
        if not has_controls(arm):
            layout.operator(RE1_OT_add_controls.bl_idname, icon='CON_KINEMATIC')
            for line in wrap_text("Handles for the hands, feet and head, and a ring that moves the whole body. "
                                  "Blender only: nothing of them goes to the game.", 40):
                layout.label(text=line)
            return
        r = layout.row(align=True)
        r.operator(RE1_OT_pose_mode.bl_idname, icon='POSE_HLT')
        r.operator(RE1_OT_remove_controls.bl_idname, text="Remove", icon='X')
        props = control_props(arm)
        box = layout.box()
        box.label(text="Grab by the hand or foot (IK):", icon='CON_KINEMATIC')
        for k, label in props:
            if k == LOOK:
                continue
            r = box.row()
            op = r.operator(RE1_OT_control_switch.bl_idname, text=label[3:].capitalize(),
                            icon='CHECKBOX_HLT' if arm[k] else 'CHECKBOX_DEHLT', depress=bool(arm[k]))
            op.prop, op.all = k, False
        if any(k == LOOK for k, _ in props):
            r = box.row()
            op = r.operator(RE1_OT_control_switch.bl_idname, text="Head looks at its target",
                            icon='CHECKBOX_HLT' if arm[LOOK] else 'CHECKBOX_DEHLT', depress=bool(arm[LOOK]))
            op.prop, op.all = LOOK, False
        op = box.operator(RE1_OT_control_switch.bl_idname, text="All on" if not all(arm[k] for k, _ in props) else "All off")
        op.all = True
        layout.label(text="Off: turn the joints yourself, as before.", icon='INFO')


# ----------------------------------------------------------------------------
# Start something new: moves like one thing, body from another
# ----------------------------------------------------------------------------
_bone_names = {}


def model_bone_names(name):
    """A game model's bone names (read once)."""
    if name not in _bone_names:
        path = game_model_path(name)
        try:
            _bone_names[name] = emdtool.Emd(open(path, "rb").read()).names if path else []
        except Exception:
            _bone_names[name] = []
    return _bone_names[name]


def fits(body_names, skeleton_names):
    """Can a body with these bones go onto that skeleton (most of its
    bones have a partner of the same name)?"""
    keys = {bone_key(n) for n in skeleton_names}
    mine = [bone_key(n) for n in body_names]
    return bool(mine) and sum(k in keys for k in mine) >= 0.8 * len(mine)


def moves_items(self, context):
    out = [(f, name, "Its skeleton, every one of its animations, and how it behaves in the game") for f, name, _ in MODELS]
    for k, (label, _) in CREATURE_TEMPLATES.items():
        out.append(("NEW_" + k, "Something new: " + label.lower(),
                    "A new skeleton with moves of your own; how it behaves in the game is code (ask Claude)"))
    return out


def body_items(self, context):
    moves = context.scene.re1_moves_like
    if moves.startswith("NEW_"):
        out = [("BLOCKS", "Blocks on the bones, to shape", "A simple block on every bone, to model from"),
               ("EMPTY", "Nothing: model it from scratch", "An empty body, one vertex group per bone")]
        target = [n for n, _, _, _ in CREATURE_TEMPLATES.get(moves[4:], ("", []))[1]]
    else:
        out = [("OWN", "Its own body, to change", "Change this model's own body"),
               ("GUIDE", "Nothing: its body as a see-through guide", "An empty body to model over its old one")]
        target = model_bone_names(moves)
    for f, name, _ in MODELS:
        if f != moves and fits(model_bone_names(f), target):
            out.append((f, name + "'s body", "%s's body fitted onto this skeleton, to change" % name))
    return out


def start_summary(context):
    sc = context.scene
    moves, body = sc.re1_moves_like, sc.re1_body_from
    names = {f: n for f, n, _ in MODELS}
    if moves.startswith("NEW_"):
        kind = CREATURE_TEMPLATES[moves[4:]][0].lower()
        start = {"BLOCKS": "a block on every bone to shape", "EMPTY": "an empty body"}.get(
            body, "%s's body with the skeleton fitted to it" % names.get(body, body))
        return ("A new creature (%s) with %s, a texture sheet and an idle and a walk to start from. "
                "How it behaves in the game is code: ask Claude." % (kind, start))
    who = names.get(moves, moves)
    if body == "OWN":
        return "Change %s itself: the same moves and the same behaviour in the game." % who
    if body == "GUIDE":
        return "Model a new body over %s's (shown see-through). It moves and behaves like %s." % (who, who)
    size = "its own size" if sc.re1_fit_mode == 'KEEP' else "made as tall as %s" % who
    return "%s's body, %s, with %s's skeleton fitted to it. It moves and behaves like %s." % (
        names.get(body, body), size, who, who)


def transplant(context, arm, name):
    """Game model `name`'s body onto `arm`, each part to the bone of the
    same name (else the nearest): its limbs turned into the skeleton's rest
    pose, the skeleton's joints moved to the body's (it keeps its shape and
    size). -> the new body's meshes."""
    from mathutils import Vector
    path = game_model_path(name)
    tmp = os.path.join(tempfile.gettempdir(), "re1_body.glb")
    ok, text = run_quietly(emdtool.export, emdtool.Emd(open(path, "rb").read()), tmp, "body")
    if not ok:
        raise RuntimeError(text)
    before_obj, before_act = set(bpy.data.objects), set(bpy.data.actions)
    import_glb(tmp)
    new = [o for o in bpy.data.objects if o not in before_obj]
    src = next(o for o in new if o.type == 'ARMATURE')
    # each of its bones to the skeleton's of the same name, else the one
    # whose joint is nearest (a zombie has no hips: its body is there)
    # each of its bones to the skeleton's of the same name; the rest to the
    # nearest of the skeleton's bones that have no partner yet (a zombie's
    # body bone is where Rebecca's hips are), else the nearest of all
    by_key = {bone_key(b.name): b for b in game_bones(arm)}
    pair = {b.name: by_key.get(bone_key(b.name)) for b in src.data.bones}
    taken = {d.name for d in pair.values() if d is not None}
    spare = [d for d in game_bones(arm) if d.name not in taken]
    for b in src.data.bones:
        if pair[b.name] is None:
            pool = spare or game_bones(arm)
            pair[b.name] = min(pool, key=lambda d: (d.head_local - b.head_local).length)
            if pair[b.name] in spare:
                spare.remove(pair[b.name])
    pair = {k: d.name for k, d in pair.items()}      # names: editing the skeleton invalidates its bones
    # Its limbs turned to the skeleton's rest directions: a skeleton's moves
    # are measured from its rest pose, and a zombie's rest has its arms out
    # to the sides where Rebecca's hang down. A limb bone takes the turn
    # from its direction to its partner's; a hand, foot or head its
    # parent's; the trunk none.
    from mathutils import Quaternion
    class Joint:                                    # plain copies: editing a skeleton invalidates bones
        def __init__(self, b):
            self.name, self.head, self.tail = b.name, b.head_local.copy(), b.tail_local.copy()
            self.parent = b.parent.name if b.parent else None
            self.kids = [c.name for c in b.children]
    sbones = {b.name: Joint(b) for b in src.data.bones}
    tgt = {b.name: (b.head_local.copy(), b.tail_local.copy(), len(b.children)) for b in arm.data.bones}
    order = [n for n, b in sbones.items() if b.parent is None]
    k = 0
    while k < len(order):
        order += sbones[order[k]].kids
        k += 1
    turn = {}
    for n in order:
        b = sbones[n]
        th, tt, tkids = tgt[pair[n]]
        if len(b.kids) == 1 and tkids == 1:
            ds, dd = b.tail - b.head, tt - th
            turn[n] = ds.rotation_difference(dd) if ds.length > 1e-6 and dd.length > 1e-6 else Quaternion()
        elif not b.kids and b.parent is not None:
            turn[n] = turn[b.parent]
        else:
            turn[n] = Quaternion()
    # where its joints come to, turned that way at its own lengths
    posed = {}
    for n in order:
        b = sbones[n]
        posed[n] = b.head.copy() if b.parent is None else             posed[b.parent] + turn[b.parent] @ (b.head - sbones[b.parent].head)
    if True:
        # the skeleton's joints to the body's: each bone moved (not turned)
        # to its partner's joint; a bone with none moves with its parent
        want = {}
        for sname, d in pair.items():
            if d not in want or bone_key(sname) == bone_key(d):
                want[d] = posed[sname].copy()
        joints = Shape(arm)
        delta = {}
        jorder = [b.name for b in arm.data.bones if b.parent is None]
        k = 0
        while k < len(jorder):
            n = jorder[k]
            k += 1
            jorder += joints.kids[n]
            par = joints.parent[n]
            delta[n] = (want[n] - joints.head[n]) if n in want else delta.get(par, Vector())
            joints.head[n] += delta[n]
            joints.tail[n] += delta[n]
        joints.write(context)
    moved = []
    src_inv = src.matrix_world.inverted()
    for m in [o for o in new if o.type == 'MESH' and not o.name.startswith("Icosphere")]:
        groups = {g.index: g.name for g in m.vertex_groups}
        to_src = src_inv @ m.matrix_world
        for v in m.data.vertices:
            g = max(v.groups, key=lambda g: g.weight, default=None)
            sb = sbones.get(groups.get(g.group)) if g is not None else None
            p = to_src @ v.co
            if sb is None:
                v.co = p
                continue
            v.co = posed[sb.name] + turn[sb.name] @ (p - sb.head)
        # every point on its new bone alone (the game's rule)
        owner = []
        for v in m.data.vertices:
            g = max(v.groups, key=lambda g: g.weight, default=None)
            owner.append(pair.get(groups.get(g.group)) if g is not None else None)
        for g in list(m.vertex_groups):
            m.vertex_groups.remove(g)
        for b in arm.data.bones:
            m.vertex_groups.new(name=b.name)
        for k, bone in enumerate(owner):
            if bone is not None:
                m.vertex_groups[bone].add([k], 1.0, 'REPLACE')
        m.parent = arm
        m.matrix_parent_inverse.identity()
        m.matrix_basis.identity()
        for mod in m.modifiers:
            if mod.type == 'ARMATURE':
                mod.object = arm
        m.name = "%s body" % os.path.splitext(name)[0]
        moved.append(m)
    for o in [o for o in new if o not in moved]:
        bpy.data.objects.remove(o)
    for a in [a for a in bpy.data.actions if a not in before_act]:
        bpy.data.actions.remove(a)
    return moved


class RE1_OT_start_new(bpy.types.Operator):
    """Start something new from the two choices above: what it moves like, and what its body starts from"""
    bl_idname = "re1.start_new"
    bl_label = "Start"

    def execute(self, context):
        return self.start(context)

    def start(self, context):
        sc = context.scene
        moves, body = sc.re1_moves_like, sc.re1_body_from
        if context.mode != 'OBJECT':
            bpy.ops.object.mode_set(mode='OBJECT')
        if moves.startswith("NEW_"):
            sc.re1_creature_kind = moves[4:]
            if bpy.ops.re1.new_creature() != {'FINISHED'}:
                return {'CANCELLED'}
            arm = re1_armature(context)
            if body == "BLOCKS":
                return {'FINISHED'}
            blocks = meshes_of(arm)[0]
            if body == "EMPTY":
                blocks.data.clear_geometry()
                self.report({'INFO'}, "a new creature with an empty body: model in 'Creature body'")
                return {'FINISHED'}
            bpy.data.objects.remove(blocks)
        else:
            path = game_model_path(moves)
            if path is None:
                self.report({'ERROR'}, "%s is not in the game folder - set it in the add-on's preferences" % moves)
                return {'CANCELLED'}
            if body == "GUIDE":
                sc.re1_model = moves
                return bpy.ops.re1.new_human()
            arm, text = import_model(context, path, os.path.splitext(moves)[0])
            if arm is None:
                self.report({'ERROR'}, text)
                return {'CANCELLED'}
            if body == "OWN":
                self.report({'INFO'}, text)
                return {'FINISHED'}
            for old in meshes_of(arm):            # its own body: kept as a hidden guide
                old["re1_reference"] = True
                old.name = "%s (guide - not exported)" % os.path.splitext(moves)[0]
                old.display_type = 'WIRE'
                old.hide_select = True
                old.hide_render = True
                old.hide_set(True)
        inv = arm.matrix_world.inverted()
        guide = [inv @ (o.matrix_world @ v.co) for o in arm.children_recursive
                 if o.type == 'MESH' and o.get("re1_reference") for v in o.data.vertices]
        try:
            transplant(context, arm, body)
        except Exception as e:
            self.report({'ERROR'}, "could not fit that body: %s" % e)
            return {'CANCELLED'}
        arm["re1_body_from"] = body
        aim_bones(arm, [a for a in bpy.data.actions if is_anim(a) and not a.get("re1_library")])
        shape = Shape(arm)
        if guide:
            arm["re1_floor"] = min(p.z for p in guide)      # standing where the creature stood
            low = shape.lowest()
            if sc.re1_fit_mode == 'STRETCH' and low is not None:
                top = max(p[2].z for ps in shape.points.values() for p in ps)
                f = (max(p.z for p in guide) - arm["re1_floor"]) / max(top - low, 1e-6)
                roots = [n for n, par in shape.parent.items() if par is None]
                centre = Vector((shape.head[roots[0]].x, shape.head[roots[0]].y, low))
                for r in roots:
                    shape.grow(shape.tree(r), centre, f)
                scale_root_moves(arm, f)
        remember_floor(arm)
        keep_floor(shape, arm)
        shape.write(context)
        suggest_plan(arm)
        context.view_layer.objects.active = arm
        self.report({'INFO'}, "%s's body is on the skeleton: change it as you like" % body)
        return {'FINISHED'}


# ----------------------------------------------------------------------------
# What's next: the steps, ticked as they are done
# ----------------------------------------------------------------------------
class RE1_OT_step_done(bpy.types.Operator):
    """Tick this step as done (or not)"""
    bl_idname = "re1.step_done"
    bl_label = "Done"
    step: StringProperty()

    def execute(self, context):
        arm = arm_ready(self, context)
        if arm is None:
            return {'CANCELLED'}
        key = "re1_done_" + self.step
        arm[key] = not arm.get(key, False)
        return {'FINISHED'}


class RE1_OT_edit_body(bpy.types.Operator):
    """Select the body and go into Edit Mode on it, ready to model"""
    bl_idname = "re1.edit_body"
    bl_label = "Model the body"

    def execute(self, context):
        arm = arm_ready(self, context)
        body = next(iter(meshes_of(arm)), None) if arm else None
        if body is None:
            self.report({'ERROR'}, "the model has no body to edit")
            return {'CANCELLED'}
        if context.mode != 'OBJECT':
            bpy.ops.object.mode_set(mode='OBJECT')
        for o in context.selected_objects:
            o.select_set(False)
        body.hide_set(False)
        body.select_set(True)
        context.view_layer.objects.active = body
        bpy.ops.object.mode_set(mode='EDIT')
        return {'FINISHED'}


class RE1_OT_open_paint(bpy.types.Operator):
    """Switch to the Texture Paint tab with the model's body ready to paint"""
    bl_idname = "re1.open_paint"
    bl_label = "Paint it"

    def execute(self, context):
        arm = arm_ready(self, context)
        ws = bpy.data.workspaces.get("Texture Paint")
        body = next((m for m in meshes_of(arm) if len(m.data.polygons)), None) if arm else None
        if ws is None or body is None:
            self.report({'ERROR'}, "no Texture Paint tab, or no body to paint")
            return {'CANCELLED'}
        if context.mode != 'OBJECT':
            bpy.ops.object.mode_set(mode='OBJECT')
        for o in context.selected_objects:
            o.select_set(False)
        body.select_set(True)
        context.view_layer.objects.active = body
        context.window.workspace = ws
        return {'FINISHED'}


def model_kind(arm):
    if arm.get("re1_new_skeleton"):
        return "creature"
    if any(o.get("re1_reference") for o in arm.children_recursive):
        return "human"
    return "edit"


def steps_for(context, arm):
    """[(key, title, done, hint, [(operator, text, icon, {props})])]."""
    kind = model_kind(arm)
    loose, tris, materials, images = problems(arm)
    empty = empty_bones(arm)
    faces = sum(len(m.data.polygons) for m in meshes_of(arm))
    across, off = page_problems(arm)
    no_uv = any(len(m.data.polygons) and not m.data.uv_layers for m in meshes_of(arm))
    outside = outside_plan(arm)
    anims = [a for a in bpy.data.actions if is_anim(a) and not a.get("re1_library")]
    name = os.path.basename(arm.get("re1_base", "")).upper()
    costume = name.startswith(("CHAR10", "CHAR11", "CHAR13", "EM1020", "EM1021", "EM1023", "EM102C"))
    out = []
    out.append(("model", "Model the body", faces > 0 and not empty if kind != "edit" else bool(arm.get("re1_done_model")),
                "Every bone needs some body. Model as usual; separate pieces (head, upper arm...) make the next step easy"
                if kind != "edit" else "Change the body as you like, then tick this",
                [("re1.edit_body", "Model the body", 'EDITMODE_HLT', {}),
                 ("re1.make_quads", "Make quads (easier seams)", 'MESH_PLANE', {})] +
                ([("re1.step_done", "Done", 'CHECKMARK', {"step": "model"})] if kind == "edit" else [])))
    out.append(("bones", "Give every part a bone", faces > 0 and loose == 0 and not empty,
                "Each point follows one bone. Use the Body parts section, or let it guess",
                [("re1.assign_pieces", "Assign every piece automatically", 'AUTO', {}),
                 ("re1.bone_colours", "Colour by bone", 'COLOR', {"on": True})]))
    out.append(("uvs", "Unwrap and lay out the UVs", faces > 0 and not no_uv and not across and not off and outside == 0,
                "Mark seams and unwrap as usual, then put every part in its area of the texture plan",
                [("re1.open_uv", "Open the UV editor", 'UV', {}),
                 ("re1.plan_layout", "Put every part in its area", 'MOD_UVPROJECT', {})]))
    out.append(("paint", "Paint the texture", bool(arm.get("re1_done_paint")),
                "Paint in the Texture Paint tab; Game colours shows it as the game will. Tick it when done",
                [("re1.open_paint", "Paint it", 'BRUSH_DATA', {}),
                 ("re1.game_colours", "Game colours", 'COLOR', {"on": not context.scene.re1_game_colours}),
                 ("re1.step_done", "Done", 'CHECKMARK', {"step": "paint"})]))
    if kind == "creature":
        out.append(("anims", "Make its moves", len(anims) >= 2 and bool(arm.get("re1_done_anims")),
                    "Idle, walk, attack, hurt, die... Pose and key in Pose Mode. Tick it when done",
                    [("re1.usual_moves", "Add the usual moves", 'ADD', {}),
                     ("re1.bend_test", "Bend test", 'MOD_SIMPLEDEFORM', {}),
                     ("re1.step_done", "Done", 'CHECKMARK', {"step": "anims"})]))
    else:
        out.append(("anims", "Check the moves", bool(arm.get("re1_done_anims")),
                    "It keeps the game's moves. Run the bend test to see the joints, then tick it",
                    [("re1.bend_test", "Bend test", 'MOD_SIMPLEDEFORM', {}),
                     ("re1.step_done", "Done", 'CHECKMARK', {"step": "anims"})]))
    out.append(("check", "Check for the game", bool(arm.get("re1_checked")),
                "A trial conversion: it says what is wrong, or OK",
                [("re1.check", "Check for the game", 'VIEWZOOM', {})]))
    if costume:
        try_ops = [("re1.send_costume", "Send to costume folder", 'MOD_CLOTH', {})]
        if name.startswith(("CHAR10", "CHAR11", "EM1020", "EM1021")):
            try_ops.append(("re1.test_emulator", "Test in emulator", 'PLAY', {}))
        hint = "Send it to a costume folder, then try it"
    else:
        try_ops = [("re1.show_viewer", "Show in the model viewer", 'PLAY', {})]
        hint = "See it on the Dreamcast: Extras > Model Viewer > MADE IN BLENDER" + \
               ("; how it behaves in the game is code (ask Claude)" if kind == "creature" else "")
    out.append(("try", "Try it in the game", bool(arm.get("re1_done_try")), hint,
                try_ops + [("re1.build_disc", "Build disc", 'DISC', {})]))
    return out


class RE1_PT_steps(RE1Panel, bpy.types.Panel):
    """What to do next, step by step."""
    bl_label = "What's next"

    @classmethod
    def poll(cls, context):
        return re1_armature(context) is not None

    def draw(self, context):
        arm = re1_armature(context)
        steps = steps_for(context, arm)
        nxt = next((k for k, s in enumerate(steps) if not s[2]), None)
        col = self.layout.column(align=True)
        for k, (key, title, done, hint, ops) in enumerate(steps):
            r = col.row(align=True)
            icon = 'CHECKMARK' if done else ('RIGHTARROW' if k == nxt else 'DOT')
            r.label(text="%d. %s" % (k + 1, title), icon=icon)
            if k == nxt:
                box = col.box()
                for line in wrap_text(hint, 34):
                    box.label(text=line)
                for op, text, op_icon, props in ops:
                    o = box.operator(op, text=text, icon=op_icon)
                    for p, v in props.items():
                        setattr(o, p, v)
        if nxt is None:
            self.layout.label(text="All done - well done!", icon='FUND')


def wrap_text(text, width):
    words, lines, line = text.split(), [], ""
    for w in words:
        if line and len(line) + 1 + len(w) > width:
            lines.append(line)
            line = w
        else:
            line = (line + " " + w).strip()
    return lines + ([line] if line else [])


class RE1_PT_parts(RE1Panel, bpy.types.Panel):
    """Which bone each part of the body follows."""
    bl_label = "Body parts"

    @classmethod
    def poll(cls, context):
        return re1_armature(context) is not None

    def draw(self, context):
        sc = context.scene
        arm = re1_armature(context)
        layout = self.layout
        r = layout.row(align=True)
        op = r.operator(RE1_OT_bone_colours.bl_idname, text="Colour by bone", icon='COLOR', depress=sc.re1_bone_colours)
        op.on = not sc.re1_bone_colours
        r.operator(RE1_OT_mirror.bl_idname, icon='MOD_MIRROR')
        r = layout.row(align=True)
        r.operator(RE1_OT_make_quads.bl_idname, icon='MESH_PLANE')
        r.operator(RE1_OT_assign_pieces.bl_idname, text="Assign pieces", icon='AUTO')
        if context.mode != 'EDIT_MESH' or not edit_meshes(context, arm):
            layout.label(text="Tab into Edit Mode on the body and select", icon='INFO')
            layout.label(text="some of it: then click the part it is.")
            layout.operator(RE1_OT_edit_body.bl_idname, text="Edit the body", icon='EDITMODE_HLT')
            return
        layout.label(text="The selection follows:")
        grid = layout.grid_flow(columns=2, even_columns=True, align=True)
        for b in bone_list(arm):
            r = grid.row(align=True)
            op = r.operator(RE1_OT_assign_part.bl_idname, text=friendly(b.name))
            op.bone = b.name
            op = r.operator(RE1_OT_select_part.bl_idname, text="", icon='RESTRICT_SELECT_OFF')
            op.bone = b.name


# ----------------------------------------------------------------------------
# The animation library: other models' moves, copied in
# ----------------------------------------------------------------------------
def lib_weapon_items(self, context):
    files = WEAPONS.get(context.scene.re1_lib_model, [])
    return [("", "Its own model", "The model's own animations")] + \
        [(w, "%s (%s)" % (weapon_label(w), w), "Players/%s.EMW" % w) for w in files]


def bone_key(name):
    """A bone's name without its number: 'L_thigh' for '03_L_thigh'."""
    head, _, tail = name.partition("_")
    return tail if head.isdigit() and tail else name


def bone_number(name):
    head = name.split("_", 1)[0]
    return int(head) if head.isdigit() else None


def next_anim_number():
    nums = [anim_number(a) for a in bpy.data.actions if is_anim(a) and anim_number(a) is not None]
    return max(nums) + 1 if nums else 0


class RE1_OT_lib_open(bpy.types.Operator):
    """Open another model's animations (or a weapon file's) in the library, to copy into yours"""
    bl_idname = "re1.lib_open"
    bl_label = "Open in library"

    def execute(self, context):
        sc = context.scene
        body = game_model_path(sc.re1_lib_model)
        if body is None:
            self.report({'ERROR'}, "%s is not in the game folder" % sc.re1_lib_model)
            return {'CANCELLED'}
        emd = emdtool.Emd(open(body, "rb").read())
        label = os.path.splitext(sc.re1_lib_model)[0]
        names = PLAYER_LABELS if label.startswith("CHAR") else {}
        if sc.re1_lib_weapon:
            wpath = players_path(sc.re1_lib_weapon + ".EMW")
            if wpath is None:
                self.report({'ERROR'}, "%s.EMW is not in the game folder" % sc.re1_lib_weapon)
                return {'CANCELLED'}
            emd = emdtool.weapon_view(emd, open(wpath, "rb").read())
            label += " " + sc.re1_lib_weapon
            names = WEAPON_LABELS
        if any(o.get("re1_library") == label for o in bpy.data.objects):
            self.report({'INFO'}, "%s is already in the library" % label)
            return {'FINISHED'}
        tmp = os.path.join(tempfile.gettempdir(), "re1_library.glb")
        ok, text = run_quietly(emdtool.export, emd, tmp, "lib")
        if not ok:
            self.report({'ERROR'}, text)
            return {'CANCELLED'}
        library_add(context, tmp, label, names)
        self.report({'INFO'}, "%s opened in the library" % label)
        return {'FINISHED'}


def library_add(context, glb, label, names):
    """A .glb of moves into the library under `label`, beside your model."""
    keep_active = context.view_layer.objects.active
    before_obj, before_act = set(bpy.data.objects), set(bpy.data.actions)
    import_glb(glb)
    new_objs = [o for o in bpy.data.objects if o not in before_obj]
    src = next((o for o in new_objs if o.type == 'ARMATURE'), None)
    others = len({o.get("re1_library") for o in bpy.data.objects if o.get("re1_library")} - {None})
    for o in new_objs:
        o["re1_library"] = label
        o.hide_render = True
        if o.name.startswith("Icosphere"):
            o.hide_set(True)
    src.hide_set(True)          # its bones out of the way: you watch the character
    src.name = "Library: " + label
    src.location.x = 1.2 * (others + 1)        # beside your model, to watch its moves
    for act in [a for a in bpy.data.actions if a not in before_act]:
        n = anim_number(act)
        act.name = "lib|%s|%02d" % (label, n if n is not None else 0)
        act.re1_label = names.get(n, "") if n is not None else ""
        act.use_fake_user = True
        act["re1_library"] = label
    if src.animation_data:
        src.animation_data.action = None
    context.view_layer.objects.active = keep_active


class RE1_OT_lib_open_classic(bpy.types.Operator, ImportHelper):
    """Open a Resident Evil 2 or 3 model file's animations in the library (an enemy's
    EMD, or a player's PLD / PLW - double-click "Get RE3 files.bat" for them), to copy
    onto your model. Each animation set in the file comes in on its own; an enemy's set
    of the player's grabbed moves plays on the player's skeleton (PL00.PLD nearby)"""
    bl_idname = "re1.lib_open_classic"
    bl_label = "Open RE2/RE3 file"
    filename_ext = ".emd"
    filter_glob: StringProperty(default="*.emd;*.EMD;*.pld;*.PLD;*.plw;*.PLW", options={'HIDDEN'})

    def execute(self, context):
        from . import classic
        path = self.filepath
        try:
            b = open(path, "rb").read()
            sets = classic.animation_sets(b)
        except Exception as e:      # not a file of that kind
            self.report({'ERROR'}, "%s is not an RE2/RE3 model file (%s)" % (os.path.basename(path), e))
            return {'CANCELLED'}
        if not sets:
            self.report({'ERROR'}, "%s has no animations" % os.path.basename(path))
            return {'CANCELLED'}
        player = classic.find_player_skeleton(path)
        name = os.path.splitext(os.path.basename(path))[0].upper()
        opened = 0
        for k in range(len(sets)):
            label = "%s set %d" % (name, k)
            if any(o.get("re1_library") == label for o in bpy.data.objects):
                continue
            s = classic.sections(b)
            own = classic.read_emr(b, s[sets[k][1]], s[sets[k][1] + 1])['rel'] is not None
            skel = None if own else player
            if not own and skel is None:
                self.report({'WARNING'}, "%s: set %d needs the player's skeleton (PL00.PLD) - skipped" % (name, k))
                continue
            model = classic.Model(path, k, skel)
            tmp = os.path.join(tempfile.gettempdir(), "re1_library.glb")
            ok, text = run_quietly(classic.export, model, tmp, "lib")
            if not ok:
                self.report({'ERROR'}, text)
                continue
            library_add(context, tmp, label, {})
            opened += 1
        self.report({'INFO'}, "%d animation sets of %s opened in the library" % (opened, name))
        return {'FINISHED'}


class RE1_OT_lib_preview(bpy.types.Operator):
    """Play this animation on the library model beside yours, to see it before copying"""
    bl_idname = "re1.lib_preview"
    bl_label = "Preview"
    action: StringProperty()

    def execute(self, context):
        act = bpy.data.actions.get(self.action)
        label = act.get("re1_library") if act else None
        src = next((o for o in bpy.data.objects if o.type == 'ARMATURE' and o.get("re1_library") == label), None)
        if src is None:
            return {'CANCELLED'}
        for o in bpy.data.objects:
            if o.get("re1_library") == label and o.type == 'MESH' and not o.name.startswith("Icosphere"):
                o.hide_set(False)
        src.animation_data_create()
        src.animation_data.action = act
        start, end = act.frame_range
        context.scene.frame_start, context.scene.frame_end = int(start), max(int(end), int(start) + 1)
        context.scene.frame_set(int(start))
        if context.screen and not context.screen.is_animation_playing:
            bpy.ops.screen.animation_play()
        return {'FINISHED'}


class RE1_OT_lib_clear(bpy.types.Operator):
    """Close the library (its models and animations; your copies stay)"""
    bl_idname = "re1.lib_clear"
    bl_label = "Close library"

    def execute(self, context):
        for o in [o for o in bpy.data.objects if o.get("re1_library")]:
            bpy.data.objects.remove(o)
        for a in [a for a in bpy.data.actions if a.get("re1_library")]:
            bpy.data.actions.remove(a)
        return {'FINISHED'}


def retarget(context, src_arm, src_act, dst_arm, name):
    """`src_act` played on `src_arm`, copied onto `dst_arm` as action `name`:
    for each bone of the same name (else number), the same turn in the world (not the
    same numbers), so it fits another body's proportions; the root's height
    scaled to the new body."""
    from mathutils import Matrix
    scene = context.scene
    pairs = {}
    by_key = {bone_key(b.name): b.name for b in src_arm.data.bones}
    for b in dst_arm.data.bones:
        if bone_key(b.name) in by_key:
            pairs[b.name] = by_key[bone_key(b.name)]
    if len(pairs) < len(dst_arm.data.bones) // 2:       # names that do not match: by number
        pairs = {}
        by_num = {bone_number(b.name): b.name for b in src_arm.data.bones}
        for b in dst_arm.data.bones:
            n = bone_number(b.name)
            if n in by_num:
                pairs[b.name] = by_num[n]
    if not pairs:
        return None, 0
    src_root = next(b for b in src_arm.data.bones if b.parent is None)
    dst_root = next(b for b in dst_arm.data.bones if b.parent is None)
    ratio = (dst_root.head_local.z / src_root.head_local.z) if abs(src_root.head_local.z) > 1e-4 else 1.0
    order = sorted(pairs, key=lambda n: len(dst_arm.data.bones[n].parent_recursive))
    src_arm.animation_data_create()
    dst_arm.animation_data_create()
    saved = (src_arm.animation_data.action, dst_arm.animation_data.action, scene.frame_current)
    old = bpy.data.actions.get(name)
    if old is not None:
        old.name = "old_" + name           # kept, but no longer exported
        old.use_fake_user = False
    act = bpy.data.actions.new(name)
    act.use_fake_user = True
    src_arm.animation_data.action = src_act
    dst_arm.animation_data.action = act
    for pb in dst_arm.pose.bones:
        pb.rotation_mode = 'QUATERNION'
    f0, f1 = (int(round(x)) for x in src_act.frame_range)
    try:
        for f in range(f0, f1 + 1):
            scene.frame_set(f)
            delta = {d: src_arm.pose.bones[s].matrix @ src_arm.data.bones[s].matrix_local.inverted()
                     for d, s in pairs.items()}
            src_head = src_arm.pose.bones[pairs[dst_root.name]].head.copy() if dst_root.name in pairs else None
            for n in order:
                pb = dst_arm.pose.bones[n]
                rest = dst_arm.data.bones[n].matrix_local
                m = delta[n].to_quaternion().to_matrix().to_4x4() @ rest
                m.translation = (0, 0, 0)
                if pb.parent is None:
                    m.translation = (src_head * ratio) if src_head is not None else rest.translation
                else:
                    par = dst_arm.data.bones[n].parent
                    m.translation = (pb.parent.matrix @ (par.matrix_local.inverted() @ rest)).translation
                pb.matrix = m
                context.view_layer.update()
                pb.keyframe_insert("rotation_quaternion", frame=f)
                if pb.parent is None:
                    pb.keyframe_insert("location", frame=f)
    finally:
        src_arm.animation_data.action, dst_arm.animation_data.action = saved[0], saved[1]
        scene.frame_set(saved[2])
    return act, len(pairs)


class RE1_OT_lib_copy(bpy.types.Operator):
    """Copy this animation into your model - as a new animation, or in place of the number chosen below"""
    bl_idname = "re1.lib_copy"
    bl_label = "Copy in"
    action: StringProperty()

    def execute(self, context):
        arm = re1_armature(context)
        src_act = bpy.data.actions.get(self.action)
        if arm is None or src_act is None:
            return {'CANCELLED'}
        label = src_act.get("re1_library")
        src_arm = next((o for o in bpy.data.objects if o.type == 'ARMATURE' and o.get("re1_library") == label), None)
        into = context.scene.re1_lib_into
        number = next_anim_number() if into < 0 else into
        name = "anim_%02d" % number
        on = [k for k, v in controls_state(arm).items() if v] if has_controls(arm) else []
        controls_set(arm, 0)
        act, bones = retarget(context, src_arm, src_act, arm, name)
        if on:
            if act is not None:
                handles_follow(context, arm, act, on)
            controls_set(arm, 1, on)
        if act is None:
            self.report({'ERROR'}, "no bones in common (they are matched by name, else by number)")
            return {'CANCELLED'}
        act.re1_label = "from %s %s %s" % (label, src_act.name.split("|")[-1], src_act.re1_label)
        self.report({'INFO'}, "%s made from %s (%d bones matched)%s" % (
            name, src_act.name, bones, "" if into < 0 else " - the old one is kept as 'old_%s'" % name))
        return {'FINISHED'}


class RE1_OT_new_blank(bpy.types.Operator):
    """A brand-new animation of your own: the rest pose for one second, to pose and key from there"""
    bl_idname = "re1.new_blank"
    bl_label = "New empty animation"

    def execute(self, context):
        arm = re1_armature(context)
        arm.animation_data_create()
        act = bpy.data.actions.new("anim_%02d" % next_anim_number())
        act.use_fake_user = True
        act.re1_label = "new"
        saved = arm.animation_data.action
        arm.animation_data.action = act
        for pb in arm.pose.bones:
            pb.rotation_mode = 'QUATERNION'
            pb.location = (0, 0, 0)
            pb.rotation_quaternion = (1, 0, 0, 0)
            for f in (0, 30):
                pb.keyframe_insert("rotation_quaternion", frame=f)
            if pb.parent is None:
                pb.keyframe_insert("location", frame=0)
        arm.animation_data.action = saved
        self.report({'INFO'}, "%s made - play it, then pose and key it" % act.name)
        return {'FINISHED'}


class RE1_PT_panel(RE1Panel, bpy.types.Panel):
    """Bring in a character (and the disc and add-on buttons)."""
    bl_label = "Bring in"

    def draw(self, context):
        layout = self.layout
        sc = context.scene
        r = layout.row(align=True)
        r.operator(RE1_OT_build_disc.bl_idname, icon='DISC')
        r.operator(RE1_OT_update_addon.bl_idname, icon='FILE_REFRESH')
        col = layout.column()
        col.label(text="Change a character or creature from the game:")
        col.prop(sc, "re1_model", text="")
        col.prop(sc, "re1_outfit", text="Outfit")
        col.operator(RE1_OT_import_picked.bl_idname, icon='ARMATURE_DATA')
        if WEAPONS.get(sc.re1_model):
            col.label(text="...or holding a weapon (walk, run, aim, fire):")
            r = col.row(align=True)
            r.prop(sc, "re1_weapon", text="")
            r.operator(RE1_OT_import_weapon.bl_idname, icon='MOD_ARMATURE')
        col.separator()
        box = col.box()
        box.label(text="Start something new:", icon='ADD')
        box.prop(sc, "re1_moves_like", text="Moves like")
        box.prop(sc, "re1_body_from", text="Body from")
        if sc.re1_body_from not in ("OWN", "GUIDE", "BLOCKS", "EMPTY") and not sc.re1_moves_like.startswith("NEW_"):
            box.prop(sc, "re1_fit_mode", expand=True)
        for line in wrap_text(start_summary(context), 40):
            box.label(text=line)
        box.operator(RE1_OT_start_new.bl_idname, icon='PLAY')
        col.separator()
        op = col.operator(RE1_OT_game_look.bl_idname, text="Game look", icon='SHADING_TEXTURE',
                          depress=sc.re1_game_look)
        op.on = not sc.re1_game_look
        if re1_armature(context) is None:
            layout.label(text="Bring in or select a model for the rest", icon='INFO')


class RE1_PT_checks(RE1Panel, bpy.types.Panel):
    bl_label = "Checks"

    @classmethod
    def poll(cls, context):
        return re1_armature(context) is not None

    def draw(self, context):
        sc = context.scene
        box = self.layout
        arm = re1_armature(context)
        what = ("a new creature" if arm.get("re1_new_skeleton") else
                ("a weapon file: " if arm.get("re1_weapon") else "moves like ") +
                os.path.basename(arm.get("re1_weapon") or arm["re1_base"]))
        box.label(text="%s (%s)" % (arm.name, what), icon='OBJECT_DATA')
        loose, tris, materials, images = problems(arm)
        row = box.row()
        row.alert = tris > TRIANGLE_BUDGET
        row.label(text="Triangles: %d (keep near %d or below)" % (tris, TRIANGLE_BUDGET),
                  icon='ERROR' if tris > TRIANGLE_BUDGET else 'CHECKMARK')
        row = box.row()
        row.alert = loose > 0
        row.label(text="Vertices on no bone: %d" % loose, icon='ERROR' if loose else 'CHECKMARK')
        if loose:
            r = box.row(align=True)
            r.operator(RE1_OT_select_loose.bl_idname)
            r.operator(RE1_OT_attach_loose.bl_idname)
        empty = empty_bones(arm)
        row = box.row()
        row.alert = bool(empty)
        row.label(text=("Bones with no body: " + ", ".join(empty[:4]) + (" ..." if len(empty) > 4 else ""))
                  if empty else "Every bone has some body", icon='ERROR' if empty else 'CHECKMARK')
        row = box.row()
        row.alert = len(materials) > 1 or len(images) > 1
        row.label(text="Materials: %d, texture images: %d (the game takes one)" % (len(materials), len(images)),
                  icon='ERROR' if len(materials) > 1 or len(images) > 1 else 'CHECKMARK')
        across, off = page_problems(arm)
        row = box.row()
        row.alert = bool(across or off)
        row.label(text=("Faces across the sheet's middle: %d, off the sheet: %d" % (across, off)) if across or off
                  else "Texture: every face within one page", icon='ERROR' if across or off else 'CHECKMARK')
        if across or off:
            r = box.row(align=True)
            r.operator(RE1_OT_select_across.bl_idname)
            r.operator(RE1_OT_fit_pages.bl_idname)
        r = box.row(align=True)
        r.operator(RE1_OT_texture_map.bl_idname, icon='UV')
        op = r.operator(RE1_OT_game_colours.bl_idname, text="Game colours", icon='COLOR', depress=sc.re1_game_colours)
        op.on = not sc.re1_game_colours
        r.prop(arm.data, "show_names", text="Bone names", toggle=True, icon='BONE_DATA')
        if sc.render.fps != 30:
            row = box.row()
            row.alert = True
            row.label(text="Frame rate is %d - the game's is 30" % sc.render.fps, icon='ERROR')
            row.prop(sc.render, "fps", text="")
        box.operator(RE1_OT_check.bl_idname, icon='VIEWZOOM')
        if sc.re1_last_check:
            for part in sc.re1_last_check.split(" / ")[:6]:
                box.label(text=part)


class RE1_PT_game(RE1Panel, bpy.types.Panel):
    bl_label = "Into the game"

    @classmethod
    def poll(cls, context):
        return re1_armature(context) is not None

    def draw(self, context):
        sc = context.scene
        box = self.layout
        box.prop(sc, "re1_animations")
        box.prop(sc, "re1_costume_slot", text="Costume folder")
        box.operator(RE1_OT_send_costume.bl_idname, icon='MOD_CLOTH')
        box.operator(RE1_OT_test_emulator.bl_idname, icon='PLAY')
        r = box.row(align=True)
        r.operator(RE1_OT_undo_send.bl_idname, icon='LOOP_BACK')
        r.operator(RE1_OT_empty_slot.bl_idname, icon='TRASH')
        box.separator()
        box.label(text="A creature, or any other model:")
        box.operator(RE1_OT_show_viewer.bl_idname, icon='GHOST_ENABLED')
        box.separator()
        box.operator(RE1_OT_export.bl_idname, text="Save as a game file...", icon='FILE_TICK')


class RE1_PT_anims(RE1Panel, bpy.types.Panel):
    bl_label = "Animations"

    @classmethod
    def poll(cls, context):
        return re1_armature(context) is not None

    def draw(self, context):
        box = self.layout
        arm = re1_armature(context)
        r = box.row(align=True)
        r.operator(RE1_OT_contact_sheet.bl_idname, icon='IMAGE_DATA')
        r.operator(RE1_OT_rest.bl_idname, text="Rest pose", icon='ARMATURE_DATA')
        r = box.row(align=True)
        r.operator(RE1_OT_new_blank.bl_idname, icon='ADD')
        r.operator(RE1_OT_bend_test.bl_idname, icon='MOD_SIMPLEDEFORM')
        if model_kind(arm) == "creature":
            box.operator(RE1_OT_usual_moves.bl_idname, icon='PRESET_NEW')
        playing = arm.animation_data.action.name if arm.animation_data and arm.animation_data.action else ""
        for a in sorted((a for a in bpy.data.actions if is_anim(a)), key=lambda a: a.name.split("|")[-1]):
            r = box.row(align=True)
            op = r.operator(RE1_OT_play.bl_idname, text="", icon='PAUSE' if a.name == playing else 'PLAY',
                            depress=a.name == playing)
            op.action = a.name
            r.label(text=a.name.split("|")[-1])
            r.prop(a, "re1_label", text="")
            op = r.operator(RE1_OT_new_action.bl_idname, text="", icon='DUPLICATE')
            op.action = a.name


class RE1_PT_library(RE1Panel, bpy.types.Panel):
    bl_label = "Animation library"

    @classmethod
    def poll(cls, context):
        return re1_armature(context) is not None

    def draw(self, context):
        sc = context.scene
        box = self.layout
        box.label(text="Other models' moves, to reuse or copy:")
        box.prop(sc, "re1_lib_model", text="")
        r = box.row(align=True)
        r.prop(sc, "re1_lib_weapon", text="")
        r.operator(RE1_OT_lib_open.bl_idname, text="Open", icon='FILEBROWSER')
        box.operator(RE1_OT_lib_open_classic.bl_idname, text="Open RE2/RE3 file...", icon='IMPORT')
        lib = sorted((a for a in bpy.data.actions if a.get("re1_library")), key=lambda a: a.name)
        if lib:
            box.prop(sc, "re1_lib_into", text="Copy in as (-1 = a new one)")
            box.label(text="Press play to watch it on the model beside yours:", icon='INFO')
            playing = {o.animation_data.action.name for o in bpy.data.objects
                       if o.get("re1_library") and o.type == 'ARMATURE' and o.animation_data and o.animation_data.action}
            for a in lib:
                r = box.row(align=True)
                op = r.operator(RE1_OT_lib_preview.bl_idname, text="", icon='PAUSE' if a.name in playing else 'PLAY',
                                depress=a.name in playing)
                op.action = a.name
                r.label(text="%s  %s" % (a.name.split("|")[-1], a.re1_label or ""))
                op = r.operator(RE1_OT_lib_copy.bl_idname, text="Copy in", icon='PASTEDOWN')
                op.action = a.name
            box.operator(RE1_OT_lib_clear.bl_idname, icon='X')


CLASSES = (RE1Preferences, RE1_OT_import, RE1_OT_export, RE1_OT_import_picked, RE1_OT_select_loose,
           RE1_OT_attach_loose, RE1_OT_check, RE1_OT_send_costume, RE1_OT_play, RE1_OT_rest,
           RE1_OT_new_action, RE1_OT_new_human, RE1_OT_new_creature, RE1_OT_game_look,
           RE1_OT_contact_sheet, RE1_OT_test_emulator, RE1_OT_import_weapon, RE1_OT_build_disc,
           RE1_OT_update_addon, RE1_OT_select_across, RE1_OT_fit_pages, RE1_OT_lib_open, RE1_OT_lib_open_classic, RE1_OT_lib_clear,
           RE1_OT_lib_copy, RE1_OT_new_blank, RE1_OT_lib_preview, RE1_OT_texture_map, RE1Zone, RE1_OT_plan_suggest, RE1_OT_plan_put, RE1_OT_plan_layout,
           RE1_OT_plan_add, RE1_OT_plan_remove, RE1_OT_plan_select_outside, RE1_OT_open_uv, RE1_UL_zones,
           RE1_OT_bone_colours, RE1_OT_make_quads, RE1_OT_assign_part, RE1_OT_select_part, RE1_OT_assign_pieces, RE1_OT_mirror,
           RE1_OT_bend_test, RE1_OT_game_colours, RE1_OT_usual_moves, RE1_OT_show_viewer, RE1_OT_undo_send,
           RE1_OT_empty_slot, RE1_OT_step_done, RE1_OT_edit_body, RE1_OT_open_paint, RE1_OT_start_new,
           RE1_OT_shape, RE1_OT_fit_bones, RE1_OT_tpose, RE1_OT_add_controls, RE1_OT_remove_controls,
           RE1_OT_control_switch, RE1_OT_pose_mode,
           RE1_PT_panel, RE1_PT_steps, RE1_PT_checks, RE1_PT_parts, RE1_PT_shape, RE1_PT_plan, RE1_PT_game, RE1_PT_anims, RE1_PT_controls,
           RE1_PT_library, RE1_PT_plan_uv)


def register():
    for c in CLASSES:
        bpy.utils.register_class(c)
    bpy.types.Scene.re1_model = EnumProperty(name="Character", items=model_items, update=model_changed)
    bpy.types.Scene.re1_outfit = EnumProperty(
        name="Outfit", items=outfit_items,
        description="Which look to bring in: the game's own, a costume folder's, or a kept outfit (dreamcast/outfits)")
    bpy.types.Scene.re1_weapon = EnumProperty(name="Weapon", items=weapon_items)
    bpy.types.Scene.re1_lib_model = EnumProperty(name="Library character", items=model_items)
    bpy.types.Scene.re1_lib_weapon = EnumProperty(name="Library file", items=lib_weapon_items)
    bpy.types.Scene.re1_lib_into = bpy.props.IntProperty(
        name="Copy in as", default=-1, min=-1, max=99,
        description="-1: a new animation after the last; a number: in place of that animation (the old one kept as old_anim_NN)")
    bpy.types.Scene.re1_costume_slot = EnumProperty(
        name="Costume folder", items=[("CUSTOM%d" % i, "CUSTOM %s" % w, "Costume/CUSTOM%d on the disc" % i)
                                      for i, w in ((1, "ONE"), (2, "TWO"), (3, "THREE"), (4, "FOUR"))])
    bpy.types.Scene.re1_animations = BoolProperty(
        name="Include my animations", default=False,
        description="Take the animations from Blender too; off keeps the game's own")
    bpy.types.Scene.re1_last_check = StringProperty(default="")
    bpy.types.Scene.re1_game_look = BoolProperty(default=False)
    bpy.types.Action.re1_label = StringProperty(name="Label", description="Your own note of what this animation is")
    bpy.types.Object.re1_zones = CollectionProperty(type=RE1Zone)
    bpy.types.Object.re1_zone_index = IntProperty(name="Area", default=0)
    bpy.types.Scene.re1_bone_colours = BoolProperty(default=False)
    bpy.types.Scene.re1_game_colours = BoolProperty(default=False)
    bpy.types.Scene.re1_creature_kind = EnumProperty(
        name="Kind", items=[(k, v[0], "Start from a %s skeleton, with an idle and a walk" % v[0].lower())
                            for k, v in CREATURE_TEMPLATES.items()], default="BIPED")
    bpy.types.Scene.re1_moves_like = EnumProperty(name="Moves like", items=moves_items,
                                                  description="What it moves like: its skeleton, animations and behaviour")
    bpy.types.Scene.re1_body_from = EnumProperty(name="Body from", items=body_items,
                                                 description="What its body starts as")
    bpy.types.Scene.re1_fit_mode = EnumProperty(
        name="Fit", default='KEEP', items=[
            ('KEEP', "Body's own size", "The body stays as it is; the skeleton's joints move to fit it"),
            ('STRETCH', "Skeleton's size", "The body keeps its shape but is made as tall as the creature it moves like")])
    bpy.types.Scene.re1_shape_step = bpy.props.IntProperty(
        name="Step", default=5, min=1, max=25, subtype='PERCENTAGE',
        description="How much each - or + press changes")
    bpy.types.Scene.re1_shape_floor = BoolProperty(
        name="Feet on the floor", default=True, description="After each change, stand the model back on the floor")
    bpy.types.Scene.re1_shape_part = EnumProperty(name="Part", items=shape_part_items,
                                                  description="The part to make longer, shorter, thicker or thinner")
    bpy.types.Scene.re1_shape_both = BoolProperty(
        name="Both sides", default=True, description="Change the other side's part the same way")
    bpy.types.Scene.re1_show_plan = BoolProperty(
        name="Show the plan", default=True, description="Draw the texture plan's areas over the UV editor")
    global _plan_handle
    _plan_handle = bpy.types.SpaceImageEditor.draw_handler_add(draw_plan_overlay, (), 'WINDOW', 'POST_PIXEL')
    bpy.types.TOPBAR_MT_file_import.append(menu_import)
    bpy.types.TOPBAR_MT_file_export.append(menu_export)


_plan_handle = None


def unregister():
    global _plan_handle
    if _plan_handle is not None:
        bpy.types.SpaceImageEditor.draw_handler_remove(_plan_handle, 'WINDOW')
        _plan_handle = None
    del bpy.types.Object.re1_zones
    del bpy.types.Object.re1_zone_index
    del bpy.types.Scene.re1_show_plan
    del bpy.types.Scene.re1_bone_colours
    del bpy.types.Scene.re1_game_colours
    del bpy.types.Scene.re1_creature_kind
    del bpy.types.Scene.re1_moves_like
    for name in ("re1_fit_mode", "re1_shape_step", "re1_shape_floor", "re1_shape_part", "re1_shape_both"):
        delattr(bpy.types.Scene, name)
    del bpy.types.Scene.re1_body_from
    bpy.types.TOPBAR_MT_file_import.remove(menu_import)
    bpy.types.TOPBAR_MT_file_export.remove(menu_export)
    for name in ("re1_model", "re1_outfit", "re1_weapon", "re1_lib_model", "re1_lib_weapon", "re1_lib_into", "re1_costume_slot", "re1_animations", "re1_last_check", "re1_game_look"):
        delattr(bpy.types.Scene, name)
    del bpy.types.Action.re1_label
    for c in reversed(CLASSES):
        bpy.utils.unregister_class(c)
