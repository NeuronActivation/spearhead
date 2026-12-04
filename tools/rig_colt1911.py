"""Rig the Colt M1911 for first-person use and author its animations.

Run headless from the repository root:

    blender -b --factory-startup -P tools/rig_colt1911.py -- assets/colt1911.gltf assets/colt1911_fp.gltf

The source model already has bones for the slide, hammer, trigger, grip safety and a loose
cartridge, but its magazine is only the base plate and is skinned to the frame. This script:

- adds a magazine body and a top cartridge, and a joint_magazine bone that carries them and the
  base plate,
- adds a muzzle flash (alpha blended, its texture is generated) on a joint_flash bone,
- replaces the showcase animation with first-person clips: Idle, Fire, FireLast (slide locks back),
  Reload (tactical) and ReloadEmpty (from slide lock, ends with a slide release),
- exports a .gltf + .bin next to the original textures.

The loose cartridge (joint_bullet_05) is the ejected casing in the fire clips and is scaled to zero
otherwise, as is the muzzle flash. Every clip keys every bone, so a clip never inherits another clip's pose.
"""

import json
import math
import os
import sys

import bmesh
import bpy
from mathutils import Matrix, Quaternion, Vector

FPS = 60

argv = sys.argv[sys.argv.index("--") + 1 :]
SOURCE, OUTPUT = os.path.abspath(argv[0]), os.path.abspath(argv[1])

bpy.ops.wm.read_factory_settings(use_empty=True)
for obj in list(bpy.data.objects):
    bpy.data.objects.remove(obj)
bpy.ops.import_scene.gltf(filepath=SOURCE)
scene = bpy.context.scene
scene.render.fps = FPS

armature = next(o for o in bpy.data.objects if o.type == "ARMATURE")
# The importer also adds an icosphere for bone display; the gun is the skinned mesh.
gun = next(o for o in bpy.data.objects if o.type == "MESH" and o.vertex_groups)
for action in list(bpy.data.actions):
    bpy.data.actions.remove(action)
if armature.animation_data:
    armature.animation_data.action = None

# The importer keeps the glTF node transforms in the pose, which differ from the bind pose. Bake
# that pose into the mesh and make it the rest pose, so an identity pose is the assembled gun.
bpy.context.view_layer.objects.active = gun
modifier = next(m for m in gun.modifiers if m.type == "ARMATURE")
bpy.ops.object.modifier_apply(modifier=modifier.name)
bpy.context.view_layer.objects.active = armature
bpy.ops.object.mode_set(mode="POSE")
bpy.ops.pose.select_all(action="SELECT")
bpy.ops.pose.armature_apply(selected=False)
bpy.ops.object.mode_set(mode="OBJECT")
modifier = gun.modifiers.new("Armature", "ARMATURE")
modifier.object = armature

# Blender space here: the muzzle points to -X, +Z is up and +Y is the gun's right side.
FORWARD = Vector((-1.0, 0.0, 0.0))
UP = Vector((0.0, 0.0, 1.0))
RIGHT = Vector((0.0, 1.0, 0.0))

CORE = "joint_CORE_00"
TRIGGER = "joint_trigger_01"
SLIDE = "joint_slide_02"
HAMMER = "joint_hammer_03"
GRIP_SAFETY = "joint_gripsafety_04"
CASING = "joint_bullet_05"
MAGAZINE = "joint_magazine"

# --- Geometry -------------------------------------------------------------------------------

bm = bmesh.new()
bm.from_mesh(gun.data)
bm.verts.ensure_lookup_table()
deform = bm.verts.layers.deform.verify()
uv_layer = bm.loops.layers.uv.active
groups = {g.name: g.index for g in gun.vertex_groups}


def islands():
    """Connected vertex sets, welding vertices that share a position."""
    parent = list(range(len(bm.verts)))

    def find(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i

    seen = {}
    for v in bm.verts:
        key = tuple(round(c, 4) for c in v.co)
        if key in seen:
            parent[find(v.index)] = find(seen[key])
        else:
            seen[key] = v.index
    for e in bm.edges:
        parent[find(e.verts[0].index)] = find(e.verts[1].index)
    result = {}
    for v in bm.verts:
        result.setdefault(find(v.index), []).append(v)
    return list(result.values())


def main_group(v):
    return max(v[deform].items(), key=lambda item: item[1])[0] if v[deform] else None


def bounds(verts):
    lo = Vector([min(v.co[i] for v in verts) for i in range(3)])
    hi = Vector([max(v.co[i] for v in verts) for i in range(3)])
    return lo, hi


parts = islands()
# The magazine base plate is the lowest island of the frame.
plate = min((p for p in parts if main_group(p[0]) == groups[CORE]), key=lambda p: bounds(p)[0].z)
casing = next(p for p in parts if main_group(p[0]) == groups[CASING])
# The grip panels give the grip's angle: compare the mean x of their lowest and highest vertices.
panel = next(p for p in parts if main_group(p[0]) == groups[CORE] and bounds(p)[0].y > 1.0)
panel_sorted = sorted(panel, key=lambda v: v.co.z)
n = max(1, len(panel_sorted) // 10)
low = sum((v.co for v in panel_sorted[:n]), Vector()) / n
high = sum((v.co for v in panel_sorted[-n:]), Vector()) / n
grip_up = Vector((high.x - low.x, 0.0, high.z - low.z)).normalized()
grip_back = Vector((grip_up.z, 0.0, -grip_up.x))  # perpendicular to grip_up, pointing to the rear (+X)
if grip_back.x < 0.0:
    grip_back = -grip_back

plate_lo, plate_hi = bounds(plate)
plate_center = (plate_lo + plate_hi) * 0.5
print("grip up", grip_up, "plate", plate_lo, plate_hi)

# A flat dark steel texel for the magazine body: the middle of the slide's side.
slide_uv = None
for face in bm.faces:
    if all(main_group(v) == groups[SLIDE] for v in face.verts) and abs(face.normal.y) > 0.95:
        slide_uv = face.loops[0][uv_layer].uv.copy()
        break


def set_weight(v, group):
    v[deform].clear()
    v[deform][groups[group]] = 1.0


gun.vertex_groups.new(name=MAGAZINE)
groups[MAGAZINE] = gun.vertex_groups[MAGAZINE].index
for v in plate:
    set_weight(v, MAGAZINE)

# Magazine body: a tube along the grip from the top of the base plate to just under the slide.
MAG_DEPTH = 3.9
MAG_HALF_WIDTH = 0.62
MAG_LENGTH = 9.0
mag_bottom = Vector((plate_center.x - 0.15, 0.0, plate_hi.z - 0.05))
mag_top = mag_bottom + grip_up * MAG_LENGTH
corners = []
for along in (mag_bottom, mag_top):
    for back in (-0.5, 0.5):
        for side in (-1.0, 1.0):
            corners.append(along + grip_back * (back * MAG_DEPTH) + RIGHT * (side * MAG_HALF_WIDTH))
new_verts = [bm.verts.new(c) for c in corners]
for v in new_verts:
    set_weight(v, MAGAZINE)
# Corner index = along * 4 + back * 2 + side.
quads = [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]
for quad in quads:
    face = bm.faces.new([new_verts[i] for i in quad])
    for loop in face.loops:
        loop[uv_layer].uv = slide_uv
bm.normal_update()
for face in bm.faces[-6:]:
    center = face.calc_center_median()
    middle = (mag_bottom + mag_top) * 0.5
    if face.normal.dot(center - middle) < 0.0:
        face.normal_flip()

# Top cartridge: a copy of the loose cartridge resting on the magazine lips, nose forward.
casing_lo, casing_hi = bounds(casing)
casing_center = (casing_lo + casing_hi) * 0.5
cartridge_center = mag_top + grip_up * ((casing_hi.z - casing_lo.z) * 0.5) - grip_back * 0.2
copied = bmesh.ops.duplicate(bm, geom=list({f for v in casing for f in v.link_faces}))
for elem in copied["geom"]:
    if isinstance(elem, bmesh.types.BMVert):
        elem.co = elem.co - casing_center + cartridge_center
        set_weight(elem, MAGAZINE)

# Ejection port: on the right of the slide, a little behind its middle.
slide_verts = [v for v in bm.verts if v[deform] and main_group(v) == groups[SLIDE]]
slide_lo, slide_hi = bounds(slide_verts)
CASING_PORT = Vector((slide_lo.x + (slide_hi.x - slide_lo.x) * 0.62, slide_hi.y + 0.3,
                      slide_lo.z + (slide_hi.z - slide_lo.z) * 0.75))
# Muzzle: the middle of the slide's front face.
front = [v for v in slide_verts if v.co.x < slide_lo.x + 0.3]
front_lo, front_hi = bounds(front)
MUZZLE = Vector((slide_lo.x, 0.0, (front_lo.z + front_hi.z) * 0.5))
print("slide", slide_lo, slide_hi, "port", CASING_PORT, "muzzle", MUZZLE)

bm.to_mesh(gun.data)
bm.free()
gun.data.update()

# --- Muzzle flash ---------------------------------------------------------------------------


def flash_image(path):
    """RGBA atlas: a radial star on the left half, a flame cone (seen from the side) on the right."""
    import numpy as np

    size = 256
    rng = np.random.default_rng(45)
    y, x = np.mgrid[0:size, 0:size].astype(np.float32) / (size - 1) * 2.0 - 1.0
    radius = np.sqrt(x * x + y * y)
    angle = np.arctan2(y, x)
    spikes = 0.55 + 0.45 * np.abs(np.sin(angle * 4.0 + 0.4)) ** 6 + 0.15 * np.sin(angle * 11.0)
    star = np.clip(1.0 - radius / spikes, 0.0, 1.0) ** 1.6
    core = np.clip(1.0 - radius / 0.35, 0.0, 1.0)
    # Cone: u runs from the muzzle (0) outwards (1), v across.
    u = (x + 1.0) * 0.5
    width = 0.25 + 0.55 * u * (1.0 - u) * 2.0
    jag = 1.0 + 0.25 * np.sin(u * 37.0 + rng.uniform(0, 6)) * np.sin(u * 13.0)
    cone = np.clip(1.0 - np.abs(y) / (width * jag), 0.0, 1.0) ** 1.4 * np.clip(1.0 - u, 0.0, 1.0) ** 0.7
    cone_core = np.clip(1.0 - np.abs(y) / (width * 0.35), 0.0, 1.0) * np.clip(1.0 - u * 1.6, 0.0, 1.0)

    def colorize(intensity, hot):
        rgba = np.zeros((size, size, 4), np.float32)
        rgba[..., 0] = np.clip(intensity * 1.6, 0, 1)
        rgba[..., 1] = np.clip(intensity * 1.05 + hot * 0.5, 0, 1)
        rgba[..., 2] = np.clip(intensity * 0.35 + hot * 0.8, 0, 1)
        rgba[..., 3] = np.clip(intensity * 1.3, 0, 1)
        return rgba

    atlas = np.concatenate([colorize(star, core), colorize(cone, cone_core)], axis=1)
    image = bpy.data.images.new("muzzle_flash", size * 2, size, alpha=True)
    image.pixels = atlas[::-1].ravel()  # Blender rows start at the bottom
    image.filepath_raw = path
    image.file_format = "PNG"
    image.save()
    return image


flash_path = os.path.join(os.path.dirname(OUTPUT), "textures", "muzzle_flash.png")
flash_material = bpy.data.materials.new("muzzle_flash")
flash_material.use_nodes = True
flash_material.surface_render_method = "BLENDED"
flash_material.use_backface_culling = False
nodes = flash_material.node_tree.nodes
bsdf = nodes.get("Principled BSDF")
tex = nodes.new("ShaderNodeTexImage")
tex.image = flash_image(flash_path)
flash_material.node_tree.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
flash_material.node_tree.links.new(tex.outputs["Alpha"], bsdf.inputs["Alpha"])
gun.data.materials.append(flash_material)
flash_slot = len(gun.data.materials) - 1

FLASH = "joint_flash"
gun.vertex_groups.new(name=FLASH)
groups[FLASH] = gun.vertex_groups[FLASH].index
bm = bmesh.new()
bm.from_mesh(gun.data)
deform = bm.verts.layers.deform.verify()
uv_layer = bm.loops.layers.uv.active


def flash_quad(corners, uvs):
    verts = [bm.verts.new(c) for c in corners]
    for v in verts:
        v[deform][groups[FLASH]] = 1.0
    face = bm.faces.new(verts)
    face.material_index = flash_slot
    for loop, uv in zip(face.loops, uvs):
        loop[uv_layer].uv = uv


FLASH_LENGTH = 7.0
FLASH_RADIUS = 1.7
star = MUZZLE + FORWARD * 0.4
flash_quad([star + RIGHT * -FLASH_RADIUS + UP * -FLASH_RADIUS, star + RIGHT * FLASH_RADIUS + UP * -FLASH_RADIUS,
            star + RIGHT * FLASH_RADIUS + UP * FLASH_RADIUS, star + RIGHT * -FLASH_RADIUS + UP * FLASH_RADIUS],
           [(0.0, 0.0), (0.5, 0.0), (0.5, 1.0), (0.0, 1.0)])
for across in (UP, RIGHT):
    near, far = MUZZLE, MUZZLE + FORWARD * FLASH_LENGTH
    half = across * (FLASH_RADIUS * 0.9)
    flash_quad([near - half, far - half, far + half, near + half],
               [(0.5, 0.0), (1.0, 0.0), (1.0, 1.0), (0.5, 1.0)])
bm.to_mesh(gun.data)
bm.free()
gun.data.update()

# --- Bone -----------------------------------------------------------------------------------

bpy.context.view_layer.objects.active = armature
bpy.ops.object.mode_set(mode="EDIT")
edit_bones = armature.data.edit_bones
mag_bone = edit_bones.new(MAGAZINE)
mag_bone.head = plate_center
mag_bone.tail = plate_center + grip_up * 3.0
mag_bone.roll = 0.0
mag_bone.parent = edit_bones[CORE]
flash_bone = edit_bones.new(FLASH)
flash_bone.head = MUZZLE
flash_bone.tail = MUZZLE + FORWARD * 2.0
flash_bone.parent = edit_bones[CORE]
bpy.ops.object.mode_set(mode="POSE")

for pose_bone in armature.pose.bones:
    pose_bone.rotation_mode = "QUATERNION"

# --- Animation helpers ----------------------------------------------------------------------

BONES = [CORE, TRIGGER, SLIDE, HAMMER, GRIP_SAFETY, CASING, MAGAZINE, FLASH]
HIDDEN = (CASING, FLASH)

# Pose offsets, in armature space at the rest pose.
SLIDE_TRAVEL = 3.4
TRIGGER_PULL = 0.35
HAMMER_DROP = -52.0
MAG_OUT = 12.0


def to_local(bone_name, vector):
    """Armature-space direction into the bone's rest frame."""
    rest = armature.data.bones[bone_name].matrix_local.to_3x3()
    return rest.inverted() @ vector


def rotation(bone_name, axis, degrees):
    return Quaternion(to_local(bone_name, axis).normalized(), math.radians(degrees))


class Clip:
    def __init__(self, name):
        self.action = bpy.data.actions.new(name)
        self.name = name
        armature.animation_data_create()
        armature.animation_data.action = self.action
        self.last = 0

    def key(self, frame, bone, location=None, rotation_q=None, scale=None, interpolation=None):
        """Location in armature space; rotation as a quaternion in the bone's rest frame."""
        pose_bone = armature.pose.bones[bone]
        pose_bone.location = to_local(bone, location) if location is not None else Vector()
        pose_bone.rotation_quaternion = rotation_q if rotation_q is not None else Quaternion()
        pose_bone.scale = Vector((scale, scale, scale)) if scale is not None else Vector((1.0, 1.0, 1.0))
        for path in ("location", "rotation_quaternion", "scale"):
            pose_bone.keyframe_insert(path, frame=frame, group=bone)
        self.last = max(self.last, frame)
        if interpolation:
            for curve in self._curves(bone):
                for point in curve.keyframe_points:
                    if point.co.x == frame:
                        point.interpolation = interpolation

    def _curves(self, bone):
        prefix = f'pose.bones["{bone}"].'
        layer_curves = []
        for layer in self.action.layers:
            for strip in layer.strips:
                for bag in strip.channelbags:
                    layer_curves.extend(bag.fcurves)
        return [c for c in layer_curves if c.data_path.startswith(prefix)]

    def rest(self, frame, bones=BONES):
        for bone in bones:
            self.key(frame, bone, scale=0.0 if bone in HIDDEN else None)

    def finish(self):
        # Every bone is keyed at the first and last frame.
        armature.animation_data.action = None
        track = armature.animation_data.nla_tracks.new()
        track.name = self.name
        track.strips.new(self.name, 0, self.action)
        print(f"clip {self.name}: {self.last} frames, {self.last / FPS:.2f} s")


def pitch(degrees):
    """Muzzle up for positive degrees."""
    return rotation(CORE, RIGHT, -degrees)


def gun_pose(pitch_deg=0.0, roll_deg=0.0, yaw_deg=0.0):
    q = rotation(CORE, RIGHT, -pitch_deg)
    q = rotation(CORE, FORWARD, roll_deg) @ q
    q = rotation(CORE, UP, yaw_deg) @ q
    return q


def key_core(clip, frame, offset=(0.0, 0.0, 0.0), pitch_deg=0.0, roll_deg=0.0, yaw_deg=0.0):
    clip.key(frame, CORE, location=Vector(offset), rotation_q=gun_pose(pitch_deg, roll_deg, yaw_deg))


def key_slide(clip, frame, travel, interpolation=None):
    clip.key(frame, SLIDE, location=Vector((travel, 0.0, 0.0)), interpolation=interpolation)


def key_hammer(clip, frame, degrees, interpolation=None):
    clip.key(frame, HAMMER, rotation_q=rotation(HAMMER, RIGHT, degrees), interpolation=interpolation)


def key_trigger(clip, frame, pull):
    clip.key(frame, TRIGGER, location=Vector((pull, 0.0, 0.0)))


def key_magazine(clip, frame, out, scale=1.0, interpolation=None):
    clip.key(frame, MAGAZINE, location=-grip_up * out, scale=scale, interpolation=interpolation)


def key_casing(clip, frame, offset, spin=0.0, scale=1.0, interpolation=None):
    clip.key(frame, CASING, location=offset - casing_center, rotation_q=rotation(CASING, UP, spin), scale=scale,
             interpolation=interpolation)


# --- Clips ----------------------------------------------------------------------------------

idle = Clip("Idle")
idle.rest(0)
idle.rest(1)
idle.finish()


def fire(name, lock_back):
    clip = Clip(name)
    clip.rest(0)
    # Trigger break, hammer falls.
    key_trigger(clip, 1, TRIGGER_PULL)
    key_hammer(clip, 1, 0.0)
    key_hammer(clip, 2, HAMMER_DROP, "LINEAR")
    # Shot: the slide blows back and recocks the hammer, the gun kicks up and back.
    key_slide(clip, 2, 0.0, "LINEAR")
    key_slide(clip, 4, SLIDE_TRAVEL, "LINEAR")
    key_hammer(clip, 4, 6.0)
    key_hammer(clip, 6, 0.0)
    key_core(clip, 2)
    key_core(clip, 5, (1.1, 0.0, 0.5), pitch_deg=9.0)
    key_core(clip, 12, (0.25, 0.0, 0.1), pitch_deg=2.0)
    key_core(clip, 22)
    # The casing leaves the ejection port up and to the right, spinning.
    key_casing(clip, 3, CASING_PORT, scale=0.0, interpolation="CONSTANT")
    key_casing(clip, 4, CASING_PORT, interpolation="LINEAR")
    key_casing(clip, 10, CASING_PORT + Vector((3.0, 9.0, 6.0)), spin=400.0, interpolation="LINEAR")
    key_casing(clip, 16, CASING_PORT + Vector((5.0, 17.0, 4.0)), spin=800.0, interpolation="CONSTANT")
    key_casing(clip, 17, CASING_PORT, scale=0.0)
    if lock_back:
        key_slide(clip, 22, SLIDE_TRAVEL)
    else:
        key_slide(clip, 5, SLIDE_TRAVEL, "LINEAR")
        key_slide(clip, 8, 0.0)
        key_slide(clip, 22, 0.0)
    key_trigger(clip, 10, TRIGGER_PULL)
    key_trigger(clip, 16, 0.0)
    for bone in (TRIGGER, GRIP_SAFETY, MAGAZINE):
        clip.key(22, bone)
    key_hammer(clip, 22, 0.0)
    key_casing(clip, 22, CASING_PORT, scale=0.0)
    # Muzzle flash for the two frames after the shot, at a random roll.
    roll = rotation(FLASH, FORWARD, 37.0)
    clip.key(1, FLASH, scale=0.0, interpolation="CONSTANT")
    clip.key(2, FLASH, rotation_q=roll, scale=1.0, interpolation="CONSTANT")
    clip.key(3, FLASH, rotation_q=roll, scale=1.25, interpolation="CONSTANT")
    clip.key(4, FLASH, scale=0.0, interpolation="CONSTANT")
    clip.key(22, FLASH, scale=0.0)
    clip.finish()


fire("Fire", lock_back=False)
fire("FireLast", lock_back=True)


def reload(name, from_lock):
    clip = Clip(name)
    slide = SLIDE_TRAVEL if from_lock else 0.0
    clip.rest(0)
    key_slide(clip, 0, slide)
    # Tilt the gun to show the magazine well.
    key_core(clip, 14, (0.0, 0.0, 1.0), pitch_deg=12.0, roll_deg=-28.0, yaw_deg=8.0)
    # Magazine release: the empty magazine drops free and falls out of view.
    key_magazine(clip, 14, 0.0)
    key_magazine(clip, 17, 1.2, interpolation="LINEAR")
    key_magazine(clip, 28, MAG_OUT * 3.0, interpolation="CONSTANT")
    key_magazine(clip, 29, MAG_OUT * 3.0, scale=0.0, interpolation="CONSTANT")
    # A fresh magazine comes up from below and is seated with a push.
    key_magazine(clip, 44, MAG_OUT * 1.6, scale=0.0, interpolation="CONSTANT")
    key_magazine(clip, 45, MAG_OUT * 1.6)
    key_magazine(clip, 60, 2.2)
    key_magazine(clip, 66, 0.9)
    key_magazine(clip, 68, -0.12, interpolation="LINEAR")
    key_magazine(clip, 71, 0.0)
    key_core(clip, 44, (0.0, 0.0, 0.8), pitch_deg=10.0, roll_deg=-25.0, yaw_deg=6.0)
    key_core(clip, 66, (0.0, 0.0, 0.8), pitch_deg=10.0, roll_deg=-25.0, yaw_deg=6.0)
    key_core(clip, 69, (0.0, 0.0, 1.6), pitch_deg=14.0, roll_deg=-23.0, yaw_deg=6.0)
    end = 96
    if from_lock:
        # Thumb the slide stop: the slide slams home and the gun bucks.
        key_slide(clip, 80, slide, "LINEAR")
        key_slide(clip, 83, 0.0)
        key_core(clip, 78, (0.0, 0.0, 0.6), pitch_deg=6.0, roll_deg=-10.0, yaw_deg=3.0)
        key_core(clip, 84, (0.4, 0.0, 0.9), pitch_deg=9.0, roll_deg=-8.0, yaw_deg=2.0)
        end = 108
    key_core(clip, end)
    key_slide(clip, end, 0.0)
    key_magazine(clip, end, 0.0)
    for bone in (HAMMER, TRIGGER, GRIP_SAFETY):
        clip.key(end, bone)
    key_casing(clip, end, CASING_PORT, scale=0.0)
    clip.key(end, FLASH, scale=0.0)
    clip.finish()


reload("Reload", from_lock=False)
reload("ReloadEmpty", from_lock=True)

bpy.ops.object.mode_set(mode="OBJECT")

# --- Export ---------------------------------------------------------------------------------

out_dir = os.path.dirname(OUTPUT)
textures = os.path.join(out_dir, "textures")
existing = set(os.listdir(textures)) if os.path.isdir(textures) else set()
bpy.ops.export_scene.gltf(
    filepath=OUTPUT,
    export_format="GLTF_SEPARATE",
    export_texture_dir="textures",
    export_animations=True,
    export_animation_mode="ACTIONS",
    export_force_sampling=True,
    export_frame_step=1,
    export_anim_single_armature=True,
    export_reset_pose_bones=True,
    export_def_bones=False,
    export_tangents=False,
    export_extras=True,
    export_yup=True,
)

# Point the images back at the source model's textures instead of re-encoded copies.
with open(OUTPUT) as f:
    gltf = json.load(f)
source_dir = os.path.dirname(SOURCE)
with open(SOURCE) as f:
    source_images = [img["uri"] for img in json.load(f).get("images", [])]
for image in gltf.get("images", []):
    uri = image.get("uri", "")
    name = os.path.basename(uri)
    if name == "muzzle_flash.png":
        image["uri"] = "textures/muzzle_flash.png"
        continue
    match = next((s for s in source_images if os.path.splitext(os.path.basename(s))[0] == os.path.splitext(name)[0]),
                 None)
    if match:
        if name not in existing and os.path.exists(os.path.join(out_dir, uri)):
            os.remove(os.path.join(out_dir, uri))
        image["uri"] = os.path.relpath(os.path.join(source_dir, match), out_dir)
        image.pop("mimeType", None)
for material in gltf.get("materials", []):
    if material.get("name") == "muzzle_flash":
        material["alphaMode"] = "BLEND"
        material["doubleSided"] = True
gltf.setdefault("asset", {})["extras"] = {
    "title": "Colt M1911 (first-person rig)",
    "author": "Ole Gunnar Isager (https://sketchfab.com/FrenchBaguette)",
    "license": "CC-BY-4.0 (http://creativecommons.org/licenses/by/4.0/)",
    "source": "https://sketchfab.com/3d-models/colt-m1911-26adfd631730494ab0fc80c806eada77",
    "modifications": "Magazine body, top cartridge, magazine bone and first-person animations added for Spearhead.",
}
with open(OUTPUT, "w") as f:
    json.dump(gltf, f, indent=1)
print("wrote", OUTPUT, [a["name"] for a in gltf.get("animations", [])])
