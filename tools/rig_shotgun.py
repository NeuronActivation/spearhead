"""Build a first-person pump shotgun with its animations.

Run headless from the repository root:

    blender -b --factory-startup -P tools/rig_shotgun.py -- assets/shotgun_fp.gltf

The gun is modelled from boxes, cylinders and a hull, in one skinned mesh with these bones:

- root: the whole gun (kick, tilts),
- pump: the wooden forend, racked back and forth,
- shell: a shell being thumbed into the loading port (LoadShell),
- hull: the spent hull thrown from the ejection port (Fire),
- flash: the muzzle flash, reusing textures/muzzle_flash.png from tools/rig_colt1911.py.

Clips: Idle, Fire (shot, then a full pump cycle), LoadShell (one shell into the tube, from a
tilted pose) and Pump (back to the hip from LoadShell, chambering a round). The shell, hull and
flash are scaled to zero when not in use. Every clip keys every bone, so a clip never inherits
another clip's pose. Textures are generated into textures/shotgun_*.png.
"""

import json
import math
import os
import sys

import bmesh
import bpy
import numpy as np
from mathutils import Matrix, Quaternion, Vector

FPS = 60

argv = sys.argv[sys.argv.index("--") + 1 :]
OUTPUT = os.path.abspath(argv[0])
OUT_DIR = os.path.dirname(OUTPUT)
TEXTURE_DIR = os.path.join(OUT_DIR, "textures")
os.makedirs(TEXTURE_DIR, exist_ok=True)
rng = np.random.default_rng(12)

bpy.ops.wm.read_factory_settings(use_empty=True)
for obj in list(bpy.data.objects):
    bpy.data.objects.remove(obj)
scene = bpy.context.scene
scene.render.fps = FPS

# Blender space, as in rig_colt1911.py: the muzzle points to -X, +Z is up and +Y is the gun's
# right side. About one unit per centimetre.
FORWARD = Vector((-1.0, 0.0, 0.0))
UP = Vector((0.0, 0.0, 1.0))
RIGHT = Vector((0.0, 1.0, 0.0))

ROOT = "root"
PUMP = "pump"
SHELL = "shell"
HULL = "hull"
FLASH = "flash"
BONES = [ROOT, PUMP, SHELL, HULL, FLASH]
HIDDEN = (SHELL, HULL, FLASH)

BARREL_Z = 1.3
TUBE_Z = -1.0
MUZZLE = Vector((-58.0, 0.0, BARREL_Z))
SHELL_LENGTH = 6.0
SHELL_RADIUS = 0.95
# Where the loading shell and the spent hull sit at rest.
SHELL_REST = Vector((8.0, 0.0, -3.6))
HULL_REST = Vector((9.0, 1.9, 1.4))

# --- Textures -------------------------------------------------------------------------------


def value_noise(width, height, cells_x, cells_y):
    grid = rng.random((cells_y + 1, cells_x + 1))
    ys = np.linspace(0, cells_y, height, endpoint=False)
    xs = np.linspace(0, cells_x, width, endpoint=False)
    y0 = np.floor(ys).astype(int)
    x0 = np.floor(xs).astype(int)
    fy = (ys - y0)[:, None]
    fx = (xs - x0)[None, :]
    fy = fy * fy * (3 - 2 * fy)
    fx = fx * fx * (3 - 2 * fx)
    a = grid[np.ix_(y0, x0)]
    b = grid[np.ix_(y0, x0 + 1)]
    c = grid[np.ix_(y0 + 1, x0)]
    d = grid[np.ix_(y0 + 1, x0 + 1)]
    return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy


def save_texture(name, rgb):
    height, width = rgb.shape[:2]
    rgba = np.ones((height, width, 4), np.float32)
    rgba[..., :3] = np.clip(rgb, 0, 1)
    image = bpy.data.images.new(name, width, height, alpha=False)
    image.pixels = rgba[::-1].ravel()
    image.filepath_raw = os.path.join(TEXTURE_DIR, name + ".png")
    image.file_format = "PNG"
    image.save()
    return image


def steel_texture(size=128):
    """Worn bluing: near black with blue-grey mottling."""
    n = value_noise(size, size, 8, 8) * 0.6 + value_noise(size, size, 32, 32) * 0.4
    base = 0.11 + (n - 0.5) * 0.06
    return np.stack([base * 0.95, base * 1.0, base * 1.12], axis=-1)


def wood_texture(size=256):
    """Walnut: grain runs along u, with darker growth rings warped by noise."""
    warp = value_noise(size, size, 3, 12)
    v = np.linspace(0, 1, size)[:, None] + warp * 0.25
    rings = (np.sin(v * 60.0) * 0.5 + 0.5) ** 3
    fine = value_noise(size, size, 64, 4)
    base = 0.34 - rings * 0.09 + (fine - 0.5) * 0.05
    return np.stack([base, base * 0.62, base * 0.38], axis=-1)


def shell_texture(width=128, height=32):
    """u 0..0.72 red plastic hull with ribbing, the rest the brass head."""
    rgb = np.zeros((height, width, 3))
    u = np.linspace(0, 1, width)[None, :].repeat(height, 0)
    v = np.linspace(0, 1, height)[:, None].repeat(width, 1)
    hull = u < 0.72
    rib = 0.9 + 0.1 * np.sin(v * 2 * math.pi * 6)
    rgb[hull] = np.stack([0.62 * rib, 0.07 * rib, 0.05 * rib], axis=-1)[hull]
    rgb[~hull] = (0.78, 0.6, 0.26)
    return rgb


def material(name, image):
    mat = bpy.data.materials.new(name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get("Principled BSDF")
    tex = mat.node_tree.nodes.new("ShaderNodeTexImage")
    tex.image = image
    mat.node_tree.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
    bsdf.inputs["Roughness"].default_value = 0.6
    return mat


steel_mat = material("shotgun_steel", save_texture("shotgun_steel", steel_texture()))
wood_mat = material("shotgun_wood", save_texture("shotgun_wood", wood_texture()))
shell_mat = material("shotgun_shell", save_texture("shotgun_shell", shell_texture()))

flash_path = os.path.join(TEXTURE_DIR, "muzzle_flash.png")
with open(flash_path, "rb") as f:
    flash_bytes = f.read()
flash_mat = bpy.data.materials.new("muzzle_flash")
flash_mat.use_nodes = True
flash_mat.surface_render_method = "BLENDED"
flash_mat.use_backface_culling = False
nodes = flash_mat.node_tree.nodes
bsdf = nodes.get("Principled BSDF")
tex = nodes.new("ShaderNodeTexImage")
tex.image = bpy.data.images.load(flash_path)
flash_mat.node_tree.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
flash_mat.node_tree.links.new(tex.outputs["Alpha"], bsdf.inputs["Alpha"])

MATERIALS = [steel_mat, wood_mat, shell_mat, flash_mat]
STEEL, WOOD, SHELL_MAT, FLASH_MAT = range(4)

# --- Geometry -------------------------------------------------------------------------------

mesh = bpy.data.meshes.new("shotgun")
gun = bpy.data.objects.new("shotgun", mesh)
scene.collection.objects.link(gun)
for mat in MATERIALS:
    mesh.materials.append(mat)
for bone in BONES:
    gun.vertex_groups.new(name=bone)
groups = {g.name: g.index for g in gun.vertex_groups}

bm = bmesh.new()
deform = bm.verts.layers.deform.verify()
uv_layer = bm.loops.layers.uv.new()


def finish_part(verts, faces, mat, bone, uv=None, texel=12.0):
    """Weights, material and UVs for new geometry. Without uv, faces get planar world UVs."""
    for v in verts:
        v[deform][groups[bone]] = 1.0
    for face in faces:
        face.material_index = mat
        if uv:
            for loop in face.loops:
                loop[uv_layer].uv = uv(loop.vert.co)
            continue
        axis = max(range(3), key=lambda i: abs(face.normal[i]))
        u_axis, v_axis = [(1, 2), (0, 2), (0, 1)][axis]
        for loop in face.loops:
            p = loop.vert.co
            loop[uv_layer].uv = (p[u_axis] / texel, p[v_axis] / texel)


def box(lo, hi, mat, bone=ROOT, texel=12.0):
    result = bmesh.ops.create_cube(bm, size=1.0)
    verts = result["verts"]
    lo, hi = Vector(lo), Vector(hi)
    for v in verts:
        v.co = Vector([lo[i] if v.co[i] < 0 else hi[i] for i in range(3)])
    faces = list({f for v in verts for f in v.link_faces})
    bm.normal_update()
    finish_part(verts, faces, mat, bone, texel=texel)


def cylinder(x0, x1, radius, y, z, mat, bone=ROOT, segments=16, uv=None, texel=12.0):
    """A capped cylinder along X."""
    result = bmesh.ops.create_cone(bm, cap_ends=True, segments=segments, radius1=radius, radius2=radius,
                                   depth=abs(x1 - x0))
    verts = result["verts"]
    rot = Matrix.Rotation(math.radians(90.0), 3, "Y")
    center = Vector(((x0 + x1) * 0.5, y, z))
    for v in verts:
        v.co = rot @ v.co + center
    faces = list({f for v in verts for f in v.link_faces})
    bm.normal_update()
    if uv is None:
        # Wrap around the axis, run along X.
        def uv(p):
            return ((p.x - x0) / texel, math.atan2(p.z - z, p.y - y) * radius / texel)

    finish_part(verts, faces, mat, bone, uv=uv)


def hull(points, mat, bone=ROOT, texel=12.0):
    verts = [bm.verts.new(p) for p in points]
    result = bmesh.ops.convex_hull(bm, input=verts)
    for elem in result.get("geom_interior", []) + result.get("geom_unused", []):
        if isinstance(elem, bmesh.types.BMVert):
            bm.verts.remove(elem)
    verts = [v for v in verts if v.is_valid]
    faces = list({f for v in verts for f in v.link_faces})
    bm.normal_update()
    finish_part(verts, faces, mat, bone, texel=texel)


# Receiver, barrel, magazine tube and the band joining them.
box((0.0, -1.7, -2.4), (22.0, 1.7, 2.6), STEEL)
cylinder(-58.0, 0.0, 1.05, 0.0, BARREL_Z, STEEL)
cylinder(-48.0, 0.0, 0.95, 0.0, TUBE_Z, STEEL)
box((-48.5, -1.15, TUBE_Z - 1.0), (-46.0, 1.15, BARREL_Z + 1.1), STEEL)
# Bead front sight and a rail on top of the receiver.
box((-57.6, -0.3, BARREL_Z + 0.9), (-56.8, 0.3, BARREL_Z + 1.5), STEEL)
box((2.0, -0.5, 2.6), (20.0, 0.5, 2.9), STEEL)
# Trigger guard and trigger.
box((8.0, -0.45, -4.4), (16.0, 0.45, -3.8), STEEL)
box((8.0, -0.45, -4.4), (9.0, 0.45, -2.4), STEEL)
box((15.0, -0.45, -4.4), (16.0, 0.45, -2.4), STEEL)
box((11.2, -0.25, -3.9), (11.9, 0.25, -2.4), STEEL)
# Stock: a wooden wedge from the back of the receiver to a rubber butt pad.
hull([(22.0, s * 1.5, z) for s in (-1, 1) for z in (2.3, -2.4)] +
     [(40.0, s * 1.7, z) for s in (-1, 1) for z in (1.4, -5.2)] +
     [(60.0, s * 1.9, z) for s in (-1, 1) for z in (0.9, -8.6)], WOOD, texel=30.0)
box((60.0, -1.95, -8.8), (61.6, 1.95, 1.1), STEEL)
# Forend on the magazine tube, ribbed by alternating rings.
for i, x in enumerate(np.arange(-34.0, -16.0, 1.5)):
    cylinder(x, x + 1.5, 2.0 if i % 2 == 0 else 1.85, 0.0, TUBE_Z + 0.1, WOOD, bone=PUMP, segments=12,
             texel=20.0)


def shell(center, bone):
    """The texture runs along X from the hull mouth (front) to the brass head (back)."""
    x0 = center.x - SHELL_LENGTH * 0.5

    def uv(p):
        return ((p.x - x0) / SHELL_LENGTH, 0.5 + math.atan2(p.z - center.z, p.y - center.y) / (2 * math.pi))

    cylinder(x0, x0 + SHELL_LENGTH, SHELL_RADIUS, center.y, center.z, SHELL_MAT, bone=bone, segments=10, uv=uv)


shell(SHELL_REST, SHELL)
shell(HULL_REST, HULL)


# Muzzle flash: a star facing forward and two crossed quads along the barrel, as on the pistol.
def flash_quad(corners, uvs):
    verts = [bm.verts.new(c) for c in corners]
    for v in verts:
        v[deform][groups[FLASH]] = 1.0
    face = bm.faces.new(verts)
    face.material_index = FLASH_MAT
    for loop, uv in zip(face.loops, uvs):
        loop[uv_layer].uv = uv


FLASH_LENGTH = 11.0
FLASH_RADIUS = 2.8
star = MUZZLE + FORWARD * 0.4
flash_quad([star - RIGHT * FLASH_RADIUS - UP * FLASH_RADIUS, star + RIGHT * FLASH_RADIUS - UP * FLASH_RADIUS,
            star + RIGHT * FLASH_RADIUS + UP * FLASH_RADIUS, star - RIGHT * FLASH_RADIUS + UP * FLASH_RADIUS],
           [(0.0, 0.0), (0.5, 0.0), (0.5, 1.0), (0.0, 1.0)])
for across in (UP, RIGHT):
    near, far = MUZZLE, MUZZLE + FORWARD * FLASH_LENGTH
    half = across * (FLASH_RADIUS * 0.9)
    flash_quad([near - half, far - half, far + half, near + half], [(0.5, 0.0), (1.0, 0.0), (1.0, 1.0), (0.5, 1.0)])

bm.normal_update()
bm.to_mesh(mesh)
bm.free()
mesh.update()

# --- Armature -------------------------------------------------------------------------------

armature_data = bpy.data.armatures.new("shotgun_rig")
armature = bpy.data.objects.new("shotgun_rig", armature_data)
scene.collection.objects.link(armature)
gun.parent = armature
modifier = gun.modifiers.new("Armature", "ARMATURE")
modifier.object = armature

bpy.context.view_layer.objects.active = armature
bpy.ops.object.mode_set(mode="EDIT")
edit_bones = armature_data.edit_bones


def add_bone(name, head, tail, parent=None):
    bone = edit_bones.new(name)
    bone.head = head
    bone.tail = tail
    bone.roll = 0.0
    if parent:
        bone.parent = edit_bones[parent]
    return bone


add_bone(ROOT, Vector((11.0, 0.0, 0.0)), Vector((11.0, 0.0, 6.0)))
add_bone(PUMP, Vector((-25.0, 0.0, TUBE_Z)), Vector((-25.0, 0.0, TUBE_Z + 4.0)), ROOT)
add_bone(SHELL, SHELL_REST, SHELL_REST + UP * 3.0, ROOT)
add_bone(HULL, HULL_REST, HULL_REST + UP * 3.0, ROOT)
add_bone(FLASH, MUZZLE, MUZZLE + FORWARD * 3.0, ROOT)
bpy.ops.object.mode_set(mode="POSE")
for pose_bone in armature.pose.bones:
    pose_bone.rotation_mode = "QUATERNION"

# --- Animation helpers (as in rig_colt1911.py) ------------------------------------------------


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
        armature.animation_data.action = None
        track = armature.animation_data.nla_tracks.new()
        track.name = self.name
        track.strips.new(self.name, 0, self.action)
        print(f"clip {self.name}: {self.last} frames, {self.last / FPS:.2f} s")


def gun_pose(pitch_deg=0.0, roll_deg=0.0, yaw_deg=0.0):
    q = rotation(ROOT, RIGHT, -pitch_deg)
    q = rotation(ROOT, FORWARD, roll_deg) @ q
    q = rotation(ROOT, UP, yaw_deg) @ q
    return q


def key_root(clip, frame, offset=(0.0, 0.0, 0.0), pitch_deg=0.0, roll_deg=0.0, yaw_deg=0.0, interpolation=None):
    clip.key(frame, ROOT, location=Vector(offset), rotation_q=gun_pose(pitch_deg, roll_deg, yaw_deg),
             interpolation=interpolation)


def key_pump(clip, frame, back, interpolation=None):
    clip.key(frame, PUMP, location=-FORWARD * back, interpolation=interpolation)


def key_part(clip, frame, bone, rest, position, spin=0.0, scale=1.0, interpolation=None):
    clip.key(frame, bone, location=Vector(position) - rest, rotation_q=rotation(bone, UP, spin), scale=scale,
             interpolation=interpolation)


PUMP_TRAVEL = 7.5
# Tilted to show the loading port under the receiver.
LOAD_POSE = dict(offset=(0.0, 0.0, 2.0), pitch_deg=8.0, roll_deg=-30.0, yaw_deg=6.0)

# --- Clips ----------------------------------------------------------------------------------

idle = Clip("Idle")
idle.rest(0)
idle.rest(1)
idle.finish()

fire = Clip("Fire")
END = 42
fire.rest(0)
# Shot: a hard kick up and back, settling before the pump.
key_root(fire, 1)
key_root(fire, 4, (3.0, 0.0, 1.2), pitch_deg=13.0)
key_root(fire, 12, (0.8, 0.0, 0.3), pitch_deg=3.0)
key_root(fire, 16, (0.0, 0.0, 0.0), roll_deg=-4.0)
# Pump: back hard, a beat, home again; the gun cants with the stroke.
key_pump(fire, 16, 0.0)
key_pump(fire, 21, PUMP_TRAVEL, "LINEAR")
key_pump(fire, 24, PUMP_TRAVEL)
key_pump(fire, 29, 0.0)
key_root(fire, 22, (0.6, 0.0, -0.3), roll_deg=-8.0, pitch_deg=-2.0)
key_root(fire, 30, (-0.3, 0.0, 0.0), roll_deg=-3.0, pitch_deg=1.0)
key_root(fire, END)
key_pump(fire, END, 0.0)
# The spent hull pops out of the port as the pump comes back, tumbling off to the right.
key_part(fire, 20, HULL, HULL_REST, HULL_REST, scale=0.0, interpolation="CONSTANT")
key_part(fire, 21, HULL, HULL_REST, HULL_REST, interpolation="LINEAR")
key_part(fire, 27, HULL, HULL_REST, HULL_REST + Vector((2.0, 10.0, 7.0)), spin=300.0, interpolation="LINEAR")
key_part(fire, 34, HULL, HULL_REST, HULL_REST + Vector((4.0, 20.0, 4.0)), spin=650.0, interpolation="CONSTANT")
key_part(fire, 35, HULL, HULL_REST, HULL_REST, scale=0.0)
key_part(fire, END, HULL, HULL_REST, HULL_REST, scale=0.0)
# Flash for the two frames after the shot.
roll = rotation(FLASH, FORWARD, 23.0)
fire.key(1, FLASH, scale=0.0, interpolation="CONSTANT")
fire.key(2, FLASH, rotation_q=roll, scale=1.0, interpolation="CONSTANT")
fire.key(3, FLASH, rotation_q=roll, scale=1.3, interpolation="CONSTANT")
fire.key(4, FLASH, scale=0.0, interpolation="CONSTANT")
fire.key(END, FLASH, scale=0.0)
fire.key(END, SHELL, scale=0.0)
fire.finish()

load = Clip("LoadShell")
END = 30
load.rest(0)
key_root(load, 0, **LOAD_POSE)
# A shell comes up from below, into the port and is pushed forward into the tube.
below = SHELL_REST + Vector((1.0, 4.0, -12.0))
port = SHELL_REST
tube = Vector((-1.5, 0.0, TUBE_Z))
key_part(load, 2, SHELL, SHELL_REST, below, scale=0.0, interpolation="CONSTANT")
key_part(load, 3, SHELL, SHELL_REST, below)
key_part(load, 13, SHELL, SHELL_REST, port)
key_part(load, 20, SHELL, SHELL_REST, tube, interpolation="CONSTANT")
key_part(load, 21, SHELL, SHELL_REST, tube, scale=0.0)
key_part(load, END, SHELL, SHELL_REST, SHELL_REST, scale=0.0)
# The thumb's push nudges the gun.
key_root(load, 14, **LOAD_POSE)
offset = Vector(LOAD_POSE["offset"]) + Vector((-0.4, 0.0, 0.3))
key_root(load, 19, tuple(offset), LOAD_POSE["pitch_deg"] + 1.5, LOAD_POSE["roll_deg"], LOAD_POSE["yaw_deg"])
key_root(load, END, **LOAD_POSE)
load.key(END, PUMP)
load.key(END, HULL, scale=0.0)
load.key(END, FLASH, scale=0.0)
load.finish()

pump = Clip("Pump")
END = 32
pump.rest(0)
key_root(pump, 0, **LOAD_POSE)
key_root(pump, 6, (0.0, 0.0, 0.8), pitch_deg=3.0, roll_deg=-12.0, yaw_deg=2.0)
key_pump(pump, 6, 0.0)
key_pump(pump, 11, PUMP_TRAVEL, "LINEAR")
key_pump(pump, 14, PUMP_TRAVEL)
key_pump(pump, 19, 0.0)
key_root(pump, 12, (0.6, 0.0, 0.2), roll_deg=-8.0)
key_root(pump, 20, (-0.3, 0.0, 0.0), roll_deg=-2.0)
key_root(pump, END)
key_pump(pump, END, 0.0)
for bone in HIDDEN:
    pump.key(END, bone, scale=0.0)
pump.finish()

bpy.ops.object.mode_set(mode="OBJECT")

# --- Export ---------------------------------------------------------------------------------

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

# The exporter re-encodes the shared flash texture; keep the original bytes.
with open(flash_path, "wb") as f:
    f.write(flash_bytes)
with open(OUTPUT) as f:
    gltf = json.load(f)
for mat in gltf.get("materials", []):
    if mat.get("name") == "muzzle_flash":
        mat["alphaMode"] = "BLEND"
        mat["doubleSided"] = True
gltf.setdefault("asset", {})["extras"] = {"title": "Pump shotgun (first-person rig)",
                                          "source": "tools/rig_shotgun.py"}
with open(OUTPUT, "w") as f:
    json.dump(gltf, f, indent=1)
print("wrote", OUTPUT, [a["name"] for a in gltf.get("animations", [])])
