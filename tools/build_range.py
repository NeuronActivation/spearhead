"""Build the shooting range environment and the steel target.

    blender -b --factory-startup -P tools/build_range.py -- assets

Writes:
- range.gltf: the range (concrete floor, block walls, sand berm, roofed shooting line, props).
  Every solid piece has a matching empty named "collider.*": an axis aligned box whose scale is
  its half extents. The game turns those into static physics boxes.
- target.gltf: a steel popper on a stand. The plate hangs from the "hinge" node, animated by the
  clips Idle, Hit (knocked back) and Reset (springs back up).
- textures/range_*.png and textures/target_*.png: procedural textures.

Blender space: +Z up and the range runs downrange along +Y. The glTF export turns that into
+Y up with downrange along -Z, the engine camera's default forward.
1 unit is about half a metre: the player's eye height is 3.
"""

import math
import os
import sys

import bmesh
import bpy
import numpy as np
from mathutils import Euler, Vector

argv = sys.argv[sys.argv.index("--") + 1 :]
OUT_DIR = os.path.abspath(argv[0])
TEXTURE_DIR = os.path.join(OUT_DIR, "textures")
os.makedirs(TEXTURE_DIR, exist_ok=True)
rng = np.random.default_rng(7)
FPS = 60


def reset_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj)
    bpy.context.scene.render.fps = FPS


# --- Procedural textures --------------------------------------------------------------------


def value_noise(size, cells):
    """Smooth tileable noise in [0, 1]."""
    grid = rng.random((cells, cells))
    coords = np.arange(size) * cells / size
    i0 = np.floor(coords).astype(int)
    f = coords - i0
    f = f * f * (3 - 2 * f)
    i1 = (i0 + 1) % cells
    a = grid[np.ix_(i0, i0)]
    b = grid[np.ix_(i0, i1)]
    c = grid[np.ix_(i1, i0)]
    d = grid[np.ix_(i1, i1)]
    fx = f[None, :]
    fy = f[:, None]
    return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy


def fractal(size, base=4, octaves=5):
    total = np.zeros((size, size))
    amp = 1.0
    norm = 0.0
    for o in range(octaves):
        total += value_noise(size, base * 2**o) * amp
        norm += amp
        amp *= 0.5
    return total / norm


def save_texture(name, rgb):
    size = rgb.shape[0]
    rgba = np.ones((size, rgb.shape[1], 4), np.float32)
    rgba[..., :3] = np.clip(rgb, 0, 1)
    image = bpy.data.images.new(name, rgb.shape[1], size, alpha=False)
    image.pixels = rgba[::-1].ravel()
    image.filepath_raw = os.path.join(TEXTURE_DIR, name + ".png")
    image.file_format = "PNG"
    image.save()
    return image


def tint(base, color, variation):
    return np.stack([base * c for c in color], axis=-1) + variation[..., None]


def concrete(size=512):
    n = fractal(size, 4, 6)
    speck = (rng.random((size, size)) > 0.985) * -0.08
    base = 0.62 + (n - 0.5) * 0.25 + speck
    # Expansion joints every half texture.
    joint = np.zeros((size, size))
    for k in (0, size // 2):
        joint[k : k + 2, :] = -0.18
        joint[:, k : k + 2] = -0.18
    return tint(base + joint, (0.92, 0.9, 0.86), np.zeros((size, size)))


def blocks(size=512):
    n = fractal(size, 8, 5)
    base = 0.6 + (n - 0.5) * 0.22
    rows = 4
    h = size // rows
    w = size // 2
    mortar = np.zeros((size, size), bool)
    for r in range(rows):
        y0 = r * h
        mortar[y0 : y0 + 4, :] = True
        offset = (w // 2) * (r % 2)
        for x in range(offset, size + w, w):
            mortar[y0 : y0 + h, (x % size) : (x % size) + 4] = True
        # Per block brightness.
        for x in range(offset - w, size, w):
            xs = slice(max(0, x), min(size, x + w))
            base[y0 : y0 + h, xs] += rng.uniform(-0.05, 0.05)
    base[mortar] = 0.42 + n[mortar] * 0.1
    return tint(base, (0.9, 0.9, 0.88), np.zeros((size, size)))


def sand(size=512):
    n = fractal(size, 6, 6)
    grain = rng.random((size, size)) * 0.08
    base = 0.55 + (n - 0.5) * 0.35 + grain
    return tint(base, (0.86, 0.7, 0.5), np.zeros((size, size)))


def wood(size=512):
    y = np.linspace(0, 1, size)[:, None]
    x = np.linspace(0, 1, size)[None, :]
    n = fractal(size, 4, 4)
    grain = np.sin((y * 40 + n * 6) * math.pi) * 0.5 + 0.5
    base = 0.5 + grain * 0.12 + (n - 0.5) * 0.15
    planks = (np.floor(y * 4) % 2) * 0.05
    seams = (np.abs((y * 4) % 1) < 0.012) * -0.25
    base = base + planks + seams + 0 * x
    return tint(base, (0.78, 0.55, 0.33), np.zeros((size, size)))


def steel(size=256):
    n = fractal(size, 8, 4)
    base = 0.32 + (n - 0.5) * 0.12
    return tint(base, (0.85, 0.88, 0.92), np.zeros((size, size)))


def target_paint(size=256):
    """Painted steel: white with a red scoring zone, slightly chipped."""
    y, x = np.mgrid[0:size, 0:size] / (size - 1) * 2 - 1
    n = fractal(size, 8, 4)
    rgb = np.ones((size, size, 3)) * (0.88 + (n[..., None] - 0.5) * 0.1)
    zone = np.sqrt(x * x + (y * 1.1 + 0.05) ** 2) < 0.42
    rgb[zone] = np.array([0.8, 0.12, 0.08]) + (n[zone, None] - 0.5) * 0.08
    ring = np.abs(np.sqrt(x * x + (y * 1.1 + 0.05) ** 2) - 0.42) < 0.025
    rgb[ring] = 0.1
    chips = (fractal(size, 16, 3) > 0.72) & (rng.random((size, size)) > 0.3)
    rgb[chips] = 0.35
    return rgb


def hazard(size=256):
    y, x = np.mgrid[0:size, 0:size] / size
    stripes = ((x + y) * 6 % 1) < 0.5
    rgb = np.zeros((size, size, 3))
    rgb[stripes] = (0.85, 0.65, 0.08)
    rgb[~stripes] = (0.08, 0.08, 0.08)
    return rgb * (0.9 + fractal(size, 8, 3)[..., None] * 0.2)


def material(name, image):
    mat = bpy.data.materials.new(name)
    bsdf = mat.node_tree.nodes.get("Principled BSDF")
    tex = mat.node_tree.nodes.new("ShaderNodeTexImage")
    tex.image = image
    mat.node_tree.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
    bsdf.inputs["Roughness"].default_value = 0.9
    return mat


# --- Geometry helpers -----------------------------------------------------------------------


def box_mesh(name, center, half, mat, texel=8.0, rotation=(0.0, 0.0, 0.0), collider=True, parent=None):
    """A box with world-scale planar UVs: the texture repeats every texel units."""
    mesh = bpy.data.meshes.new(name)
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=2.0)
    for v in bm.verts:
        v.co = Vector((v.co.x * half[0], v.co.y * half[1], v.co.z * half[2]))
    rot = Euler(rotation).to_matrix()
    uv = bm.loops.layers.uv.new()
    for face in bm.faces:
        n = rot @ face.normal
        axis = max(range(3), key=lambda i: abs(n[i]))
        for loop in face.loops:
            p = rot @ loop.vert.co + Vector(center)
            u_axis, v_axis = [(1, 2), (0, 2), (0, 1)][axis]
            loop[uv].uv = (p[u_axis] / texel, p[v_axis] / texel)
    bm.to_mesh(mesh)
    bm.free()
    mesh.materials.append(mat)
    obj = bpy.data.objects.new(name, mesh)
    obj.location = center
    obj.rotation_euler = rotation
    bpy.context.scene.collection.objects.link(obj)
    if parent:
        obj.parent = parent
    if collider:
        add_collider(name, center, half, rotation)
    return obj


def add_collider(name, center, half, rotation=(0.0, 0.0, 0.0)):
    empty = bpy.data.objects.new("collider." + name, None)
    empty.empty_display_type = "CUBE"
    empty.location = center
    empty.rotation_euler = rotation
    empty.scale = half
    bpy.context.scene.collection.objects.link(empty)
    return empty


def cylinder_mesh(name, center, radius, height, mat, texel=4.0, segments=16):
    mesh = bpy.data.meshes.new(name)
    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=True, segments=segments, radius1=radius, radius2=radius, depth=height)
    uv = bm.loops.layers.uv.new()
    for face in bm.faces:
        for loop in face.loops:
            p = loop.vert.co
            if abs(face.normal.z) > 0.5:
                loop[uv].uv = (p.x / texel, p.y / texel)
            else:
                loop[uv].uv = (math.atan2(p.y, p.x) * radius / texel, p.z / texel)
    bm.to_mesh(mesh)
    bm.free()
    mesh.materials.append(mat)
    obj = bpy.data.objects.new(name, mesh)
    obj.location = center
    bpy.context.scene.collection.objects.link(obj)
    add_collider(name, center, (radius, radius, height / 2))
    return obj


def export(path, animations=False):
    bpy.ops.export_scene.gltf(
        filepath=path,
        export_format="GLTF_SEPARATE",
        export_texture_dir="textures",
        export_animations=animations,
        export_animation_mode="ACTIONS",
        export_force_sampling=True,
        export_yup=True,
        export_extras=True,
    )
    print("wrote", path)


# --- Range ----------------------------------------------------------------------------------

reset_scene()
mats = {
    "concrete": material("range_concrete", save_texture("range_concrete", concrete())),
    "blocks": material("range_blocks", save_texture("range_blocks", blocks())),
    "sand": material("range_sand", save_texture("range_sand", sand())),
    "wood": material("range_wood", save_texture("range_wood", wood())),
    "steel": material("range_steel", save_texture("range_steel", steel())),
    "hazard": material("range_hazard", save_texture("range_hazard", hazard())),
}

HALF_WIDTH = 14.0
BACK = -14.0
FAR = 72.0
WALL = 8.0

# Floor and the walls around it.
box_mesh("floor", (0, (BACK + FAR) / 2, -0.5), (HALF_WIDTH + 1, (FAR - BACK) / 2 + 1, 0.5), mats["concrete"], 16.0)
for side in (-1, 1):
    box_mesh(f"wall_{'left' if side < 0 else 'right'}", (side * (HALF_WIDTH + 0.5), (BACK + FAR) / 2, WALL / 2),
             (0.5, (FAR - BACK) / 2, WALL / 2), mats["blocks"], 8.0)
box_mesh("wall_back", (0, BACK - 0.5, WALL / 2), (HALF_WIDTH + 1, 0.5, WALL / 2), mats["blocks"], 8.0)
box_mesh("wall_far", (0, FAR + 0.5, WALL / 2 + 2), (HALF_WIDTH + 1, 0.5, WALL / 2 + 2), mats["blocks"], 8.0)

# Sand berm behind the targets: a slope and a flat top.
box_mesh("berm", (0, FAR - 3.0, 3.0), (HALF_WIDTH, 3.0, 3.0), mats["sand"], 10.0)
box_mesh("berm_slope", (0, FAR - 7.0, 0.6), (HALF_WIDTH, 4.5, 2.2), mats["sand"], 10.0, rotation=(math.radians(-28), 0, 0))

# Covered shooting line: roof slab on columns, a counter and booth dividers.
ROOF = 7.0
box_mesh("roof", (0, -5.0, ROOF + 0.4), (HALF_WIDTH, 7.0, 0.4), mats["concrete"], 16.0, collider=False)
for x in (-9.0, 9.0):
    box_mesh(f"column_{int(x)}", (x, 1.4, ROOF / 2), (0.5, 0.5, ROOF / 2), mats["concrete"], 8.0)
box_mesh("roof_edge", (0, 1.8, ROOF - 0.3), (HALF_WIDTH, 0.3, 0.5), mats["hazard"], 4.0, collider=False)
# The counter leaves a gap at each wall to walk downrange.
box_mesh("counter", (0, 0.6, 1.9), (10.5, 0.7, 0.1), mats["wood"], 6.0)
for x in (-7.0, 0.0, 7.0):
    box_mesh(f"counter_leg_{int(x)}", (x, 0.6, 0.9), (0.15, 0.6, 0.9), mats["steel"], 4.0, collider=False)
for x in (-4.5, 4.5):
    box_mesh(f"divider_{int(x)}", (x, -0.8, 3.0), (0.1, 1.6, 2.0), mats["wood"], 6.0)

# Overhead baffles downrange and their posts.
for y in (22.0, 44.0):
    box_mesh(f"baffle_{int(y)}", (0, y, 9.0), (HALF_WIDTH, 0.6, 1.2), mats["concrete"], 8.0, collider=False)
    box_mesh(f"baffle_band_{int(y)}", (0, y - 0.62, 9.0), (HALF_WIDTH, 0.02, 0.25), mats["hazard"], 3.0,
             collider=False)

# Props: crates, sandbag walls, barrels.
for i, (x, y, s) in enumerate([(-10.5, 12.0, 1.0), (-9.0, 12.4, 0.8), (-10.0, 12.2, 0.7), (10.5, 30.0, 1.0),
                              (9.2, 31.5, 0.9), (-11.0, 38.0, 1.1), (11.2, 52.0, 1.0), (-6.0, -10.0, 0.9),
                              (-7.8, -10.2, 0.9)]):
    z = s if i != 2 else 2.0 + 0.7
    box_mesh(f"crate_{i}", (x, y, z), (s, s, s), mats["wood"], 2.0 * s, rotation=(0, 0, math.radians(17 * i % 40)))
for i, (x, y) in enumerate([(-3.0, 18.0), (4.0, 34.0), (-5.0, 50.0)]):
    box_mesh(f"sandbags_{i}", (x, y, 0.9), (2.2, 0.8, 0.9), mats["sand"], 3.0)
for i, (x, y) in enumerate([(12.0, 14.0), (12.5, 16.0), (-12.3, 26.0), (12.0, -10.0)]):
    cylinder_mesh(f"barrel_{i}", (x, y, 1.5), 0.9, 3.0, mats["steel"], 3.0)

export(os.path.join(OUT_DIR, "range.gltf"))

# --- Target ---------------------------------------------------------------------------------

reset_scene()
steel_mat = material("target_steel", save_texture("target_steel", steel()))
paint_mat = material("target_paint", save_texture("target_paint", target_paint()))

PLATE_BOTTOM = 2.0
box_mesh("base", (0, 0, 0.1), (1.4, 0.8, 0.1), steel_mat, 2.0, collider=False)
box_mesh("post", (0, 0.3, 1.0), (0.12, 0.12, 0.9), steel_mat, 2.0, collider=False)
box_mesh("axle", (0, 0.3, PLATE_BOTTOM - 0.05), (0.7, 0.1, 0.1), steel_mat, 2.0, collider=False)

hinge = bpy.data.objects.new("hinge", None)
hinge.location = (0, 0.3, PLATE_BOTTOM - 0.05)
bpy.context.scene.collection.objects.link(hinge)
hinge.rotation_mode = "XYZ"

# Popper silhouette: a body plate, a neck and a round head, faced with paint toward the shooter
# (-Y). UVs span the whole silhouette so the scoring zone sits on the chest.
mesh = bpy.data.meshes.new("plate")
bm = bmesh.new()
uv = bm.loops.layers.uv.new()
THICK = 0.08
WIDTH = 1.0
HEIGHT = 3.2


def outline():
    """Counter-clockwise silhouette in the x-z plane: body, rounded shoulders, neck and head."""
    shoulder = WIDTH * 0.55
    head_r = 0.45
    neck = 0.3
    neck_top = 2.75 - math.sqrt(head_r**2 - neck**2)
    pts = [(-WIDTH, 0.0), (WIDTH, 0.0), (WIDTH, 1.6)]
    for i in range(1, 7):
        a = i / 6 * math.pi / 2
        pts.append((WIDTH - shoulder + shoulder * math.cos(a), 1.6 + shoulder * math.sin(a)))
    pts.append((neck, 1.6 + shoulder))
    start = math.atan2(neck_top - 2.75, neck)
    end = math.pi - start
    for i in range(0, 17):
        a = start + (end - start) * i / 16
        pts.append((head_r * math.cos(a), 2.75 + head_r * math.sin(a)))
    pts.append((-neck, 1.6 + shoulder))
    for i in range(0, 6):
        a = math.pi / 2 + i / 6 * math.pi / 2
        pts.append((-(WIDTH - shoulder) + shoulder * math.cos(a), 1.6 + shoulder * math.sin(a)))
    return pts


points = outline()
front = [bm.verts.new((x, -THICK, z)) for x, z in points]
back = [bm.verts.new((x, THICK, z)) for x, z in points]
face_front = bm.faces.new(list(reversed(front)))
face_back = bm.faces.new(back)
for i in range(len(points)):
    j = (i + 1) % len(points)
    bm.faces.new([front[i], front[j], back[j], back[i]])
bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
for face in bm.faces:
    for loop in face.loops:
        p = loop.vert.co
        loop[uv].uv = ((p.x + WIDTH) / (2 * WIDTH), p.z / HEIGHT)
# Triangulate the concave outline here so the export does not have to guess.
bmesh.ops.triangulate(bm, faces=bm.faces[:], quad_method="BEAUTY", ngon_method="EAR_CLIP")
bm.to_mesh(mesh)
bm.free()
mesh.materials.append(paint_mat)
plate = bpy.data.objects.new("plate", mesh)
plate.parent = hinge
plate.location = (0, -0.3, 0.1)
bpy.context.scene.collection.objects.link(plate)

hinge.animation_data_create()


def clip(name, keys):
    """keys: (frame, degrees back)."""
    action = bpy.data.actions.new(name)
    hinge.animation_data.action = action
    for frame, degrees in keys:
        hinge.rotation_euler = (math.radians(-degrees), 0, 0)
        hinge.keyframe_insert("rotation_euler", frame=frame)
    hinge.animation_data.action = None
    track = hinge.animation_data.nla_tracks.new()
    track.name = name
    track.strips.new(name, 0, action)


clip("Idle", [(0, 0), (1, 0)])
clip("Hit", [(0, 0), (3, 25), (12, 84), (16, 74), (20, 82), (23, 79), (26, 80)])
clip("Reset", [(0, 80), (14, 30), (20, -6), (25, 3), (30, 0)])
hinge.rotation_euler = (0, 0, 0)
export(os.path.join(OUT_DIR, "target.gltf"), animations=True)
