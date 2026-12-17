"""Generate independent warehouse props. Placement and gameplay live in Pixie."""

from array import array
from math import atan2, floor, pi, sin, cos, tau
from pathlib import Path
import sys

import bpy
from mathutils import Matrix


HERE = Path(__file__).resolve().parent
OUTPUT = Path(sys.argv[sys.argv.index("--") + 1]).resolve()
OUTPUT.mkdir(parents=True, exist_ok=True)
bpy.ops.object.select_all(action="SELECT")
bpy.ops.object.delete(use_global=False)
bpy.context.scene.unit_settings.system = "METRIC"


def surface(name, color, roughness=0.6, metallic=0.0, image=None):
    material = bpy.data.materials.new(name)
    material.diffuse_color = color
    material.use_nodes = True
    shader = material.node_tree.nodes.get("Principled BSDF")
    shader.inputs["Base Color"].default_value = color
    shader.inputs["Roughness"].default_value = roughness
    shader.inputs["Metallic"].default_value = metallic
    shader.inputs["Alpha"].default_value = color[3]
    if color[3] < 1:
        material.surface_render_method = "BLENDED"
    if image:
        node = material.node_tree.nodes.new("ShaderNodeTexImage")
        node.image = image
        material.node_tree.links.new(node.outputs["Color"], shader.inputs["Base Color"])
    return material


def texture(name, color, pattern):
    edge = 256
    image = bpy.data.images.new(name, width=edge, height=edge, alpha=False)
    pixels = array("f")
    for j in range(edge):
        y = tau * j / edge
        for i in range(edge):
            x = tau * i / edge
            detail = pattern(x, y)
            pixels.extend([min(1, max(0, c * detail)) for c in color] + [1])
    image.pixels.foreach_set(pixels)
    image.pack()
    return image


def noise(x, y, period, seed):
    u, v = x * period / tau, y * period / tau
    i, j = floor(u), floor(v)
    u, v = u - i, v - j
    u, v = u*u*(3-2*u), v*v*(3-2*v)

    def hash_at(a, b):
        value = (a % period) * 1619 + (b % period) * 31337 + seed * 1013
        value = ((value << 13) ^ value)
        return ((value * (value * value * 15731 + 789221) + 1376312589) & 0x7fffffff) / 0x7fffffff

    bottom = (1-u)*hash_at(i, j) + u*hash_at(i+1, j)
    top = (1-u)*hash_at(i, j+1) + u*hash_at(i+1, j+1)
    return (1-v)*bottom + v*top


def aggregate(x, y):
    return 0.52 + 0.32*noise(x, y, 8, 4) + 0.29*noise(x, y, 27, 9) + 0.25*noise(x, y, 101, 12)


def cement(x, y):
    aggregate_color = aggregate(x, y)
    streak = 0.11 * (noise(x * 6, y, 5, 1) - 0.5)
    pits = max(0, noise(x, y, 117, 15) - 0.69)
    return aggregate_color + streak - 0.43 * pits


def oak(x, y, planks):
    across = x * planks
    grain = noise(x * 5, y, 13, 19) * 0.18 + sin(55*x + 2*sin(y + 2*x))*0.035
    joint = 0.38 if cos(across) > 0.998 else 0
    return 0.78 + grain - joint + 0.05*cos(6*x)


def plate(x, y):
    seams = 0.30 if (cos(4*x) > 0.997 or cos(4*y) > 0.997) else 0
    tread = max(0, cos(20*x)*cos(16*y)) ** 18
    return 0.78 + 0.13*noise(x * 9, y, 13, 18) + 0.12*tread - seams


dirt = surface("Silt and gravel", (1, 1, 1, 1), 0.93, image=texture("Silt", (0.29, 0.183, 0.108), aggregate))
concrete = surface("Weathered cast concrete", (1, 1, 1, 1), 0.82,
                   image=texture("Cast concrete", (0.30, 0.33, 0.33), cement))
steel = surface("Brushed tread plate", (1, 1, 1, 1), 0.48, 0.43,
                texture("Tread plate", (0.27, 0.34, 0.37), plate))
door_wood = surface("Dark stained pine", (1, 1, 1, 1), 0.58,
                    image=texture("Stained pine", (0.43, 0.19, 0.070), lambda x, y: oak(x, y, 4)))
table_wood = surface("Pale laminated ash", (1, 1, 1, 1), 0.51,
                     image=texture("Laminated ash", (0.58, 0.365, 0.153), lambda x, y: oak(y, x, 11)))
dark = surface("Blackened steel", (0.070, 0.096, 0.105, 1), 0.48, 0.42)
copper = surface("Copper patina", (0.39, 0.17, 0.075, 1), 0.35, 0.62)
cream = surface("Ivory ceramic", (0.68, 0.64, 0.48, 1), 0.42, 0.08)
ochre = surface("Ochre powder coat", (0.72, 0.33, 0.045, 1), 0.47, 0.13)
avatar_gold = surface("Ochre workwear", (0.62, 0.28, 0.065, 1), 0.80)
avatar_blue = surface("Blue canvas", (0.085, 0.188, 0.27, 1), 0.88)


def box(name, at, size, material, bevel=0):
    bpy.ops.mesh.primitive_cube_add(size=1, location=at)
    obj = bpy.context.object
    obj.name = name
    obj.dimensions = size
    bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
    obj.data.materials.append(material)
    if bevel:
        edge = obj.modifiers.new("Rounded edges", "BEVEL")
        edge.width = bevel
        edge.segments = 2
        bpy.ops.object.modifier_apply(modifier=edge.name)
        normal = obj.modifiers.new("Weighted normals", "WEIGHTED_NORMAL")
        bpy.ops.object.modifier_apply(modifier=normal.name)
    return obj


def cylinder(name, at, radius, length, material, radius_top=None):
    bpy.ops.mesh.primitive_cone_add(vertices=40, radius1=radius, radius2=radius if radius_top is None else radius_top,
                                   depth=length, end_fill_type="TRIFAN", location=at)
    obj = bpy.context.object
    obj.name = name
    obj.data.materials.append(material)
    for face in obj.data.polygons:
        face.use_smooth = len(face.vertices) == 4
    return obj


def asset(name, objects, role=""):
    collection = bpy.data.collections.new(name)
    bpy.context.scene.collection.children.link(collection)
    root = bpy.data.objects.new(name, None)
    collection.objects.link(root)
    if role:
        root["role"] = role
    bpy.ops.object.select_all(action="DESELECT")
    root.select_set(True)
    for item in objects:
        for owner in list(item.users_collection):
            owner.objects.unlink(item)
        collection.objects.link(item)
        item.parent = root
        item.select_set(True)
    bpy.context.view_layer.objects.active = root
    result = bpy.ops.export_scene.gltf(
        filepath=str(OUTPUT / (name + ".glb")), use_selection=True, export_format="GLB",
        export_yup=True, export_extras=True)
    if result != {"FINISHED"}:
        raise RuntimeError(f"Could not export {name}")
    collection.hide_viewport = True
    collection.hide_render = True


def sphere(name, material):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=40, ring_count=24, radius=1)
    obj = bpy.context.object
    obj.name = "Sphere"
    obj.data.materials.append(material)
    for face in obj.data.polygons:
        face.use_smooth = True
    asset(name, [obj])


terrain = box("Dirt slab", (0, 0, -0.5), (1, 1, 1), dirt)
for uv in terrain.data.uv_layers.active.data:
    uv.uv *= 90
asset("dirt", [terrain])
for name, mat in [("concrete", concrete), ("deck", steel), ("steel", dark), ("stripe", ochre),
                  ("body-gold", avatar_gold), ("body-blue", avatar_blue), ("body-dark", dark)]:
    asset(name, [box(name, (0, 0, 0), (1, 1, 1), mat)])

door = [box("Door leaf", (1.1, 0, 1.40), (2.20, 0.16, 2.8), door_wood, 0.022)]
for i in range(1, 7):
    door.append(box("Plank joint", (i * 2.2 / 7, -0.083, 1.40), (0.014, 0.012, 2.73), dark))
for height in (0.37, 2.39):
    door.append(box("Pine cross rail", (1.10, -0.10, height), (2.00, 0.09, 0.20), door_wood, 0.012))
    door.append(box("Copper hinge", (0.09, -0.16, height), (0.18, 0.06, 0.15), copper, 0.01))
for y in (-0.135, 0.135):
    door.append(box("Pull handle", (1.94, y, 1.32), (0.23, 0.105, 0.052), copper, 0.014))
asset("door", door, "hinged-door")

asset("window-frame", [
    box("Left jamb", (-0.06, 0, 0.62), (0.16, 0.31, 1.43), door_wood, 0.012),
    box("Right jamb", (1.86, 0, 0.62), (0.16, 0.31, 1.43), door_wood, 0.012),
    box("Window head", (0.9, 0, 1.28), (1.82, 0.31, 0.14), door_wood),
    box("Window sill", (0.9, 0, -0.06), (2.04, 0.49, 0.14), door_wood),
], "window-frame")
asset("window", [
    box("Opaque pine shutter", (0.90, 0, 0.60), (1.80, 0.16, 1.23), door_wood, 0.012),
    box("Upper rail", (0.90, -0.09, 0.93), (1.71, 0.07, 0.16), door_wood),
    box("Lower rail", (0.90, -0.09, 0.28), (1.71, 0.07, 0.16), door_wood),
    box("Copper latch", (1.63, -0.14, 0.62), (0.23, 0.10, 0.05), copper, 0.008),
], "hinged-window")

table = [box("Ash tabletop", (0, 0, 0.94), (2.42, 1.22, 0.12), table_wood, 0.022),
         box("Ash lower shelf", (0, 0, 0.30), (2.24, 1.04, 0.065), table_wood)]
for x in (-1.02, 1.02):
    for y in (-0.48, 0.48):
        table.append(box("Steel table leg", (x, y, 0.44), (0.14, 0.14, 0.88), dark, 0.01))
asset("table", table, "workbench")

torch = [cylinder("Torch grip", (0, 0, 0), 0.049, 0.23, dark),
         cylinder("Tail cap", (0, 0, -0.11), 0.057, 0.026, copper),
         cylinder("Lamp bell", (0, 0, 0.126), 0.052, 0.085, ochre, 0.085),
         cylinder("Glass face", (0, 0, 0.174), 0.072, 0.009, cream)]
for obj in torch:
    obj.matrix_world = Matrix.Rotation(-pi / 2, 4, "X") @ obj.matrix_world
asset("flashlight", torch, "handheld-light")

lamp = [
    cylinder("Ceiling cup", (0, 0, -0.045), 0.175, 0.09, dark),
    cylinder("Suspension rod", (0, 0, -0.48), 0.022, 0.88, dark),
    cylinder("Pendant shade", (0, 0, -1.0), 0.47, 0.32, ochre, 0.18),
    cylinder("Porcelain underside", (0, 0, -1.167), 0.415, 0.016, cream),
]
lit_lamp = []
for item in lamp:
    illuminated = item.copy()
    illuminated.data = item.data.copy()
    bpy.context.collection.objects.link(illuminated)
    lit_lamp.append(illuminated)
diffuser = surface("Energized porcelain", (0.81, 0.59, 0.32, 1), 0.51)
shader = diffuser.node_tree.nodes.get("Principled BSDF")
shader.inputs["Emission Color"].default_value = (1, 0.75, 0.37, 1)
shader.inputs["Emission Strength"].default_value = 1
lit_lamp[-1].data.materials[0] = diffuser
lit_lamp.append(cylinder("Luminous rim", (0, 0, -1.17), 0.475, 0.055, diffuser))
asset("pendant", lamp, "hanging-lamp")
asset("pendant-on", lit_lamp, "hanging-lamp")
for color, rgb in (("red", (1.0, 0.08, 0.045)), ("green", (0.08, 1.0, 0.13)),
                   ("blue", (0.11, 0.28, 1.0))):
    lens = surface(f"{color.capitalize()} energized porcelain", (*rgb, 1), 0.51)
    shader = lens.node_tree.nodes.get("Principled BSDF")
    shader.inputs["Emission Color"].default_value = (*rgb, 1)
    shader.inputs["Emission Strength"].default_value = 1
    parts = []
    for item in lit_lamp:
        copy = item.copy()
        copy.data = item.data.copy()
        bpy.context.collection.objects.link(copy)
        copy.parent = None
        if item.data.materials[0] == diffuser:
            copy.data.materials[0] = lens
        parts.append(copy)
    asset(f"pendant-{color}", parts, "hanging-lamp")
asset("switch", [
    box("Switch cover", (0, 0, 0), (0.38, 0.15, 0.50), dark, 0.018),
    box("Yellow switch plate", (0, -0.085, 0), (0.28, 0.04, 0.38), ochre, 0.008),
    box("Ceramic rocker", (0, -0.123, 0), (0.085, 0.09, 0.17), cream, 0.014),
], "lighting-switch")

stairs = []
for step in range(16):
    y = (step + 0.5) * 4.8 / 16
    z = (step + 1) * 3.0 / 16
    stairs.append(box("Tread", (0, y, z - 0.044), (1.72, 0.302, 0.088), steel))
    stairs.append(box("Safety nosing", (0, y - 0.143, z - 0.022), (1.71, 0.03, 0.044), ochre))
    if step % 3 == 0:
        for x in (-0.85, 0.85):
            stairs.append(box("Railing support", (x, y, z + 0.43), (0.055, 0.055, 0.86), dark))
for x in (-0.85, 0.85):
    rail = box("Sloped handrail", (x, 2.4, 2.42), (0.065, (4.8**2 + 3**2)**0.5, 0.065), dark)
    rail.rotation_euler.x = atan2(3, 4.8)
asset("stairs", stairs, "stair-flight")

sphere("chrome", surface("Polished nickel", (0.84, 0.87, 0.91, 1), 0.095, 0.90))
sphere("amber", surface("Anodized gold", (0.91, 0.49, 0.09, 1), 0.24, 0.70))
sphere("ceramic", surface("Blue glaze", (0.06, 0.34, 0.58, 1), 0.24))
sphere("glass", surface("Clear tinted glass", (0.32, 0.66, 0.91, 0.23), 0.11))
sphere("frost", surface("Frosted resin", (0.71, 0.84, 0.76, 0.61), 0.69))

for finish, rgb, roughness, metal in (
        ("chalk", (0.83, 0.80, 0.72), 0.88, 0.0),
        ("copper", (0.61, 0.22, 0.095), 0.35, 0.54),
        ("slate", (0.105, 0.14, 0.18), 0.7, 0.07)):
    cloth = surface(f"{finish.capitalize()} shinigami", (*rgb, 1), roughness, metal)
    mask = surface("Porcelain mask", (0.78, 0.77, 0.69, 1), 0.45)
    parts = [
        cylinder("Octagonal plinth", (0, 0, 0.11), 0.47, 0.22, dark),
        cylinder("Flaring robe", (0, 0, 0.83), 0.41, 1.28, cloth, 0.25),
        box("Shoulders", (0, 0, 1.46), (0.83, 0.42, 0.30), cloth, 0.08),
        box("Hood", (0, 0.01, 1.87), (0.53, 0.60, 0.66), cloth, 0.12),
        box("Porcelain face", (0, -0.302, 1.89), (0.32, 0.10, 0.38), mask, 0.04),
        box("Left brow", (-0.094, -0.36, 1.96), (0.082, 0.045, 0.06), dark),
        box("Right brow", (0.094, -0.36, 1.96), (0.082, 0.045, 0.06), dark),
    ]
    for side in (-1, 1):
        sleeve = box("Hanging sleeve", (side * 0.44, -0.01, 1.14), (0.24, 0.37, 0.69), cloth, 0.06)
        sleeve.rotation_euler.y = -side * 0.22
        horn = cylinder("Hood finial", (side * 0.225, 0.02, 2.20), 0.09, 0.36, cloth, 0.015)
        horn.rotation_euler.y = side * 0.48
        parts.extend((sleeve, horn))
    asset(f"shinigami-{finish}", parts, "light-test-sculpture")

if len(sys.argv) > sys.argv.index("--") + 2:
    for collection in bpy.data.collections:
        collection.asset_mark()
    bpy.data.collections["door"].hide_viewport = False
    bpy.ops.wm.save_as_mainfile(filepath=str(Path(sys.argv[sys.argv.index("--") + 2]).resolve()))
