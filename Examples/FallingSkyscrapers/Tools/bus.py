"""Rebuild the FUNKE city bus with blender -b --factory-startup --python Tools/bus.py."""

import json
import math
from pathlib import Path

import bpy


ROOT = Path(__file__).resolve().parents[1]
MODELS = ROOT / "Assets/Models"
SOURCE = ROOT / "Art/Bus.blend"
MODELS.mkdir(parents=True, exist_ok=True)
SOURCE.parent.mkdir(parents=True, exist_ok=True)
palette = json.loads((ROOT / "Design/palette.json").read_text(encoding="utf-8"))["tokens"]
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.context.preferences.filepaths.save_version = 0


def paint(token):
    def linear(channel):
        x = channel / 255
        return x / 12.92 if x <= .04045 else ((x + .055) / 1.055) ** 2.4

    color = (*map(linear, bytes.fromhex(palette[token][1:])), 1)
    material = bpy.data.materials.new(token)
    if not material.node_tree:
        material.use_nodes = True
    material.diffuse_color = color
    shader = material.node_tree.nodes["Principled BSDF"]
    shader.inputs["Base Color"].default_value = color
    shader.inputs["Roughness"].default_value = .27 if token == "glazing" else .62
    return material


yellow, orange, ivory, ink, glass, sky, red = map(
    paint, ("sunflower", "amber", "cream", "midnight", "glazing", "glint", "signal"))


def group(name):
    collection = bpy.data.collections.new(name)
    bpy.context.scene.collection.children.link(collection)
    return collection


def prism(name, color, profile, z, depth, bevel=0):
    """Extrude a side profile. Bus coordinates are X forward, Y up, Z across."""
    n = len(profile)
    vertices = [(x, -w, y) for w in (z - depth/2, z + depth/2) for x, y in profile]
    faces = [list(reversed(range(n))), list(range(n, 2*n))]
    for i in range(n):
        j = (i + 1) % n
        faces.append((i, j, j+n, i+n))
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(vertices, [], faces)
    mesh.materials.append(color)
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    parts.objects.link(obj)
    if bevel:
        edge = obj.modifiers.new("Edge", "BEVEL")
        edge.width, edge.segments = bevel, 1
    return obj


def box(name, color, x, y, z, width, height, depth, bevel=0):
    return prism(name, color, [(x + i*width/2, y + j*height/2)
                 for i, j in ((-1, -1), (1, -1), (1, 1), (-1, 1))], z, depth, bevel)


def disk(name, color, x, y, z, radius, depth, bevel=0, sides=20):
    angles = [2*math.pi*i/sides for i in range(sides)]
    return prism(name, color, [(x + radius*math.cos(a), y + radius*math.sin(a))
                               for a in angles], z, depth, bevel)


def wordmark(side):
    # Chunky five-row lettering stays legible when the bus is small on screen.
    rows = ["1111 1001 10001 1001 1111",
            "1000 1001 11001 1010 1000",
            "1110 1001 10101 1100 1110",
            "1000 1001 10011 1010 1000",
            "1000 1111 10001 1001 1111"]
    for line, row in enumerate(rows):
        for i, bit in enumerate(row):
            if bit == "1":
                box("FUNKE", ink, side*(i-12)*.046, .632-line*.058, side*.641,
                    .046, .058, .006)


parts = body = group("01 Body")
box("Chassis", ink, 0, .254, 0, 3.25, .16, .97, .035)
outline = [(-1.69, .22)]
for axle in (-1.05, 1.05):
    arc = [(math.cos(i*math.pi/12), math.sin(i*math.pi/12)) for i in range(12, -1, -1)]
    outline += [(axle-.35, .22)] + [(axle+.35*x, .31+.35*y) for x, y in arc] + [(axle+.35, .22)]
    liner = [(axle+.37*x, .31+.37*y) for x, y in arc]
    prism("Wheel well", ink, [(axle-.37, .19), (axle+.37, .19)] + liner[::-1], 0, .98)
    arch = [(axle + r*x, .31 + r*y) for r, path in ((.35, arc), (.38, reversed(arc))) for x, y in path]
    for side in (-1, 1):
        prism("Fender", ink, arch, side*.642, .012)
outline += [(1.69, .22), (1.69, .85), (-1.69, .85)]
prism("Lower coachwork", yellow, outline, 0, 1.28, .018)
box("Sill", orange, 0, .258, 0, 1.36, .061, 1.29)
box("Belt line", orange, 0, .725, 0, 3.385, .054, 1.286)
box("Cab", ink, 0, 1.092, 0, 3.366, .588, 1.267, .034)
for side in (-1, 1):
    wordmark(side)
    for i in range(6):
        x = -1.35 + i*.54
        box("Window", glass, x, 1.097, side*.634, .488, .465, .014, .006)
        box("Sky reflection", sky, x, 1.283, side*.642, .485, .082, .004)
        if i in (0, 3, 5):
            prism("Glint", sky, [(x-.185, .91), (x-.093, .91), (x+.107, 1.242),
                                  (x+.015, 1.242)], side*.642, .004)
    box("Mirror arm", ink, 1.55, 1.26, side*.692, .045, .045, .19)
    box("Mirror", ink, 1.55, 1.16, side*.784, .09, .25, .112, .02)
    box("Mirror cap", yellow, 1.59, 1.16, side*.784, .048, .216, .10, .016)
    box("Bumper", ink, side*1.665, .271, 0, .112, .137, 1.32, .021)
    box("Bumper trim", ivory, side*1.721, .297, 0, .018, .035, 1.162)
    box("Windshield", glass, side*1.682, 1.043, 0, .024, .376, 1.144, .01)
    box("Windshield glint", sky, side*1.696, 1.178, 0, .008, .067, 1.14)
    box("Headlamp surround", ink, 1.692, .502, side*.471, .024, .173, .252, .01)
    box("Headlamp", ivory, 1.707, .502, side*.471, .02, .129, .20, .009)
    box("Stop lamp", red, -1.695, .532, side*.54, .032, .26, .13, .012)
    box("Reflector", red, -1.586, .49, side*.641, .106, .153, .014)
    box("Running light", ivory, 1.577, .494, side*.641, .118, .097, .014)
for y in (.469, .534):
    box("Grille", ink, 1.698, y, 0, .022, .037, .51)
for i in range(6):
    box("Vents", ink, -1.698, .407+.048*i, 0, .022, .026, .69)
for z, width in ((-.335, .335), (-.035, .165), (.343, .132)):
    box("Route board", yellow, 1.687, 1.312, z, .014, .066, width)
box("Roofline", yellow, 0, 1.403, 0, 3.386, .099, 1.287, .017)
box("Roof", ivory, 0, 1.476, 0, 3.392, .079, 1.292, .022)
box("Air unit", ivory, -.61, 1.534, 0, 1.17, .058, .76, .014)
for i in range(7):
    box("Air slots", sky, -.99+i*.09, 1.563, 0, .053, .012, .526)

parts = wheel = group("02 Wheel")
disk("Tire", ink, 0, 0, 0, .31, .213, .026)
disk("Rim", ivory, 0, 0, 0, .195, .218)
disk("Hub", orange, 0, 0, 0, .098, .222)
disk("Hubcap", yellow, 0, 0, 0, .077, .226)
for i in range(6):
    a = i*math.pi/3
    disk("Lug", ink, .145*math.cos(a), .145*math.sin(a), 0, .024, .223, sides=8)

# Keep the wheel editable in one place. Instances show the assembled bus in Blender.
bpy.context.scene.collection.children.unlink(wheel)
for x in (-1.05, 1.05):
    for z in (-.61, .61):
        obj = bpy.data.objects.new("Wheel mount", None)
        obj.instance_type, obj.instance_collection = "COLLECTION", wheel
        obj.location = (x, -z, .31)
        obj.empty_display_size = .08
        bpy.context.scene.collection.objects.link(obj)
for screen in bpy.data.screens:
    for area in screen.areas:
        if area.type == "VIEW_3D":
            area.spaces.active.shading.color_type = "MATERIAL"
            area.spaces.active.region_3d.view_distance = 5
            area.spaces.active.region_3d.view_location = (0, 0, .8)
bpy.ops.wm.save_as_mainfile(filepath=str(SOURCE))


def export(collection, filename):
    bpy.ops.object.select_all(action="DESELECT")
    for obj in collection.objects:
        obj.select_set(True)
        bpy.context.view_layer.objects.active = obj
    bpy.ops.object.convert(target="MESH")
    bpy.ops.object.join()
    bpy.context.object.name = filename
    bpy.ops.export_scene.gltf(filepath=str(MODELS / (filename + ".glb")),
                              use_selection=True, export_yup=True, export_format="GLB")


export(body, "Bus")
bpy.context.scene.collection.children.link(wheel)
bpy.context.view_layer.update()
export(wheel, "Wheel")
