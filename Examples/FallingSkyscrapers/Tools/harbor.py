"""Run in Blender background mode. World coordinates below are glTF Y-up, +Z toward the viewer."""
import json
import random
from pathlib import Path

import bpy

ROOT = Path(__file__).resolve().parents[1]
COLORS = json.loads((ROOT / "Design/palette.json").read_text())["tokens"]
rng = random.Random(127)
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.context.preferences.filepaths.save_version = 0


def paint(name):
    if name not in bpy.data.materials:
        mat = bpy.data.materials.new(name)
        rgb = bytes.fromhex(COLORS[name][1:])
        mat.diffuse_color = [((c / 255 + .055) / 1.055) ** 2.4 for c in rgb] + [1]
        if not mat.node_tree:
            mat.use_nodes = True
        shader = mat.node_tree.nodes["Principled BSDF"]
        shader.inputs["Base Color"].default_value = mat.diffuse_color
        shader.inputs["Roughness"].default_value = .78
        mat.roughness = .78
    return bpy.data.materials[name]


# Keep each piece editable in the source. Join by export group only after saving.
groups = {}
def block(name, x, y, z, w, h, d, color, angle=0):
    mesh = bpy.data.meshes.new(name)
    verts = []
    for up in (-h/2, h/2):
        for a, b in ((-w/2,-d/2), (w/2,-d/2), (w/2,d/2), (-w/2,d/2)):
            verts.append((a, b, up))
    mesh.from_pydata(verts, [], [(3,2,1,0), (4,5,6,7), (0,1,5,4), (1,2,6,5), (2,3,7,6), (3,0,4,7)])
    mesh.materials.append(paint(color))
    obj = bpy.data.objects.new(name, mesh)
    obj.location = (x, -z, y)
    obj.rotation_euler.y = -angle
    collection.objects.link(obj)
    groups.setdefault(collection.name, []).append(obj)


def group(name):
    global collection
    collection = bpy.data.collections.new(name)
    bpy.context.scene.collection.children.link(collection)


def make_tower(name, sections):
    # The long right edge becomes the driving surface after a quarter turn.
    group(name)
    height = 2.8 * sections
    block("Core", 0, 0, 0, 2.34, height-.02, 3.08, "brick")
    for side in (-1, 1):
        for i in range(3*sections):
            y = -height/2 + (i+.5) * 2.8 / 3
            block("Spandrel", 0, y, side * 1.56, 2.38, .82, .06, "tower")
            for j in range(3):
                x = (j-1)*.68
                block("Recess", x, y, side * 1.599, .58, .62, .04, "brick")
                block("Pane", x, y+.025, side * 1.63, .49, .505, .035, "glint" if j==i%3 else "glazing")
                block("Reflection", x, y+.205, side*1.65, .49, .115, .018, "glass")
                block("Sill", x, y-.26, side * 1.645, .58, .065, .065, "frame")
            block("Ribbon windows", side*1.184, y+.015, 0, .058, .52, 2.87, "glass")
            for z in (-.96, 0, .96):
                block("Mullion", side*1.215, y, z, .03, .625, .055, "frame")
        for z in (-1.54, 1.54):
            block("Corner pier", side*1.135, 0, z, .18, height-.1, .235, "tower")
    for i in range(sections):
        y = 2.8*i - height/2
        for edge in (.04,2.76):
            block("Cornice", 0, y+edge, 0, 2.45, .08, 3.39, "cream")
    block("Roof", 0, height/2+.006, 0, 2.08, .012, 3.08, "asphalt")


def tree(x, y, z, size):
    block("Trunk", x, y+.53*size, z, .2*size, 1.06*size, .2*size, "trunk")
    for dx, dy, dz, w, tone in ((0,1.3,0,1.12,"pine"),(-.32,1.65,.18,.89,"leaf"),(.28,1.78,0,.92,"lime")):
        block("Canopy", x+dx*size, y+dy*size, z+dz*size, w*size, w*size, w*size, tone)


def road(side):
    # Small cantilevered lip at the left approach clears the sweeping roof.
    edge = 5.6 if side > 0 else 5.92
    x = side*(edge+9)
    block("Deck", x,-.26,0,18,.52,3.8,"asphalt")
    if side < 0:
        block("Lip",-5.78,-.056,0,.29,.112,3.78,"asphalt")
    block("Verge",x,-.26,-3.15,18,.48,2.50,"leaf")
    for z in (-1.83,1.83):
        block("Curb",x,.055,z,18,.13,.18,"curb")
        block("Deck trim",x,-.36,z,18,.1,.18,"sunflower")
        block("Lane edge",x,.009,z*.78,18,.018,.075,"cream")
    for i in range(12):
        block("Dash", side*(edge+.75+1.5*i), .01, -.94,.8,.02,.075,"cream")
    for i in range(4):
        px = side*(edge+1+4.7*i)
        block("Pier cap",px,-.69,0,1.89,.34,3.5,"curb")
        block("Pier",px,-2.62,0,1.28,3.52,2.57,"concrete")
        block("Foot",px,-4.06,0,1.72,.79,3.08,"asphalt")
        block("Water line",px,-4.247,0,2,.03,3.46,"surf")
        for j in range(3):
            block("Safety stripe",px-.42+.42*j,-1.34,1.291,.22,.52,.034,"sunflower",-.42)
        tree(px+.6,-.03,-3.42,rng.uniform(.85,1.38))
    for i in range(2):
        px=side*(edge+3.75+i*7)
        block("Street lamp",px,1.54,-1.9,.091,3.08,.091,"glazing")
        block("Arm",px,3.11,-1.5,.092,.092,.9,"glazing")
        block("Light",px,3.036,-1.08,.2,.1,.58,"cream")
    for i in range(9):
        block("Chevron",side*(edge+.15+i*.26),-.17,1.91,.145,.27,.03,
              "cream" if i%2 else "signal")


def make_quay():
    group("Quay")
    for side in (-1,1):
        road(side)
    for z in (-1.84,1.84):
        block("Pivot plate",5.71,-.25,z,1.55,.69,.22,"glazing")
        block("Pin",5.53,-.21,z*1.07,.47,.47,.26,"sunflower",.785)
        block("Bolt",5.53,-.21,z*1.15,.22,.22,.12,"asphalt")
    # Checkered arrival gate.
    for z in (-1.69, 1.69):
        block("Goal post",7.65,1.65,z,.1,3.3,.1,"glazing")
    for row in range(2):
        for i in range(14):
            block("Finish",7.65,2.91+row*.25,-1.625+i*.25,.31,.25,.25,
                  "cream" if (i+row)%2==0 else "midnight")
    for i in range(12):
        block("Finish line",7.65,.01,(i-5.5)*.24,.33,.02,.24,"cream" if i%2 else "midnight")
    for side in (-1,1):
        for i in range(7):
            x = side*(9.6+i*3.1)
            h = rng.uniform(1.7,5.6)
            block("Shop",x,h/2-1,-6,2.9,h+2,3.3,rng.choice(["mist","cream","sand","peach"]))
            block("Lintel",x,h,-6,3,.18,3.5,"cloud")
            for j in range(3):
                for k in range(int(h)):
                    block("Storefront",x-.85+j*.85,.48+k,-4.315,.55,.72,.08,"glint")
            for j in range(9):
                block("Awning",x+(j-4)*.3,1.22,-4.05,.3,.16,.68,
                      "cream" if j%2 else ("tower" if i%2 else "pine"))
            if i%2:
                block("Chimney",x-.77,h+.33,-5.7,.45,.66,.5,"concrete")


def make_bay():
    group("Bay")
    block("Water",0,-4.5,0,220,.46,160,"lagoon")
    for i in range(290):
        block("Ripple",rng.uniform(-32,32),-4.25,rng.uniform(-33,12),
              rng.uniform(.26,2),.026,rng.uniform(.05,.24),rng.choice(["surf","surf","cloud","glass"]))
    for z in (-29,-43,-58):
        block("Quay wall",0,-3.88,z,155,1,7,"concrete")
        x = -64
        while x < 56:
            w = rng.uniform(2.4,5.5)
            h = rng.uniform(4,11 if z==-29 else 16)
            tone=rng.choice(["mist","glint","cream","concrete","haze","peach"])
            block("Skyline",x,h/2-3.4,z,w,h,4.6,tone)
            block("Rooftop",x,h-3.1,z,w*.65,.6,3.1,tone)
            for i in range(int(h/1.35)):
                block("Distant windows",x,i*1.35-2.7,z+2.32,w*.82,.64,.06,"glazing")
            if rng.random() < .32:
                block("Spire",x+.32,h-1.6,z,.11,3.3,.11,"glint")
            x += w+1
    for i in range(28):
        x,z = rng.uniform(-57,46),rng.uniform(-23,-19)
        block("Park",x,-3.75,z,7,1.28,6,"pine")
        tree(x,-3.12,z,rng.uniform(1.2,2.2))
    for i in range(17):
        x,y,z = rng.uniform(-68,40),rng.uniform(7,15),rng.uniform(-52,-29)
        for dx,dy,w in ((-2,0,3.5),(0,.7,3.15),(2.3,.2,2.55)):
            block("Cloud",x+dx,y+dy,z,w,1.25+dy*2,2,"cloud")


make_tower("Tower",4)
make_tower("Floors",1)
group("Chip")
block("Fragment",0,0,0,1,.74,.87,"cream")
make_quay()
make_bay()
(ROOT / "Art").mkdir(exist_ok=True)
(ROOT / "Assets/Models").mkdir(parents=True, exist_ok=True)
for name in ("Floors","Chip","Tower"):
    bpy.data.collections[name].hide_viewport = True
for screen in bpy.data.screens:
    for area in screen.areas:
        if area.type == "VIEW_3D":
            area.spaces.active.shading.color_type = "MATERIAL"
            area.spaces.active.region_3d.view_distance = 30
bpy.ops.wm.save_as_mainfile(filepath=str(ROOT / "Art/Harbor.blend"), compress=True)
for name, objects in groups.items():
    bpy.data.collections[name].hide_viewport = False
    bpy.context.view_layer.update()
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objects:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = objects[0]
    bpy.ops.object.join()
    bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
    bpy.ops.export_scene.gltf(filepath=str(ROOT / f"Assets/Models/{name}.glb"), use_selection=True,
                              export_format="GLB", export_yup=True, export_animations=False)
