"""Shared input for the simulation, animation, lighting and city benchmarks."""
import random

EXTENDED = ("stack-512", "animation-1000", "lighting-1000", "city-11520")
MANAGED = ("scripts-1000", "scripts-10000", "traffic-11520")
WALLS = tuple((640, 178*(i+1)-6, 1280, 12) for i in range(4)) + ((40, 360, 32, 720), (1240, 360, 32, 720))
CLIP_ID = "8123001"
KEYS = [(0, 1), (.12, 1), (.42, .5), (.58, .5), (.88, 1), (1, 1)]
PALETTE = ("343e4c", "96a1a1", "deaa7a", "bd7360", "77a0b7", "d5cebc",
           "405567", "f9d890", "337760", "6fa36a", "e35b45", "f9f0cc")


def city():
    """16 by 10 blocks, with four different roof heights and a road on two sides."""
    rng = random.Random(934)
    boxes = []
    for row in range(10):
        for col in range(16):
            x, z = (col - 7.5) * 1.04, (row - 4.5) * 1.22

            def box(dx, y, dz, w, h, d, material):
                boxes.append([round(v, 6) for v in (x+dx, y, z+dz, w, h, d)] + [material])

            box(0, -.02, 0, 1.04, .04, 1.22, 0)
            box(-.09, .01, -.09, .80, .02, .98, 1)
            for bx, bz in ((-.29,-.34),(.11,-.34),(-.29,.14),(.11,.14)):
                height = rng.uniform(.14, .55)
                box(bx, .02+height/2, bz, .31, height, .35, rng.randrange(2, 6))
                box(bx, .03+height, bz, .33, .02, .37, 6)
                box(bx-.06, .06+height, bz+.05, .09, .04, .12, 1)
                for floor in range(3):
                    for window in range(4):
                        box(bx+(window-1.5)*.069, .02+height*(floor+.5)/3, bz+.179,
                            .044, height*.15, .008, rng.choice((6,6,7)))
            for dx in (-.43,.25):
                box(dx, .08, .35, .02, .12, .02, 6)
                box(dx, .16, .35, .11, .13, .11, rng.choice((8,9)))
            for dz in (-.31,.27):
                lane = rng.choice((.364,.468))
                box(lane, .026, dz, .066, .052, .155, rng.choice((4,10,11)))
                box(lane, .065, dz, .055, .026, .086, 6)
            for dx in (-.28,.17):
                box(dx, .003, .505, .18, .006, .012, 11)
    return boxes


def extra_layout(case):
    if case in ("city-11520", "traffic-11520"):
        data = dict(case=case, boxes=city(), palette=PALETTE)
        if case.startswith("traffic"):
            # Two parts per vehicle, two vehicles per block.
            data["traffic"] = [i for i in range(len(data["boxes"])) if 66 <= i%72 < 70]
        return data
    if case == "stack-512":
        return dict(case=case, side=26, walls=WALLS, gravity_scale=4,
                    xy=[[157+31*(i%32)+15*((i//32)%2), 22+31*((i//32)%4)+178*(i//128)] for i in range(512)])
    return None


def animation_clip(side):
    return dict(type="AnimationClip", version=1, length=1, loop=True, sampleRate=50,
                tracks=[dict(path="", component="Transform2D", property="Scale."+axis,
                             keys=[dict(t=t, v=v*side/72) for t,v in KEYS]) for axis in "xy"])


def animation_resources(side):
    yield '[sub_resource type="Animation" id="pulse"]\nresource_name = "pulse"\nlength = 1.0\nloop_mode = 1'
    for i, axis in enumerate("xy"):
        p = f"tracks/{i}"
        times = ", ".join(str(t) for t,_ in KEYS)
        values = ", ".join(str(float(v*side/2)) for _,v in KEYS)
        yield f"""{p}/type = "value"
{p}/path = NodePath(".:scale:{axis}")
{p}/interp = 1
{p}/keys = {{"times": PackedFloat32Array({times}), "transitions": PackedFloat32Array(1,1,1,1,1,1), "update": 0, "values": [{values}]}}"""
    yield '[sub_resource type="AnimationLibrary" id="library"]\n_data = {&"pulse": SubResource("pulse")}'


def rgb(code):
    return [int(code[i:i+2],16)/255 for i in (0,2,4)]


def city_funke(data, camera):
    camera["Transform3D"].update(posY=10, posZ=10, rotX=-45)
    moving = set(data.get("traffic", ()))
    if moving:
        yield dict(name="Sun", uuid="9900000", Transform3D=dict(rotX=-45),
                   DirectionalLight=dict(color=dict(r=1,g=1,b=1,a=1),intensity=2,
                                         ambient=dict(r=0,g=0,b=0,a=1),castShadows=False))
    for i, (x,y,z,w,h,d,m) in enumerate(data["boxes"]):
        r,g,b = rgb(data["palette"][m])
        item = dict(name=f"Item{i}", uuid=str(9800000+i),
                    Transform3D=dict(posX=x,posY=y,posZ=z,scaleX=w,scaleY=h,scaleZ=d),
                    MeshRenderer=dict(mesh=0,lit=bool(moving),castShadows=False,color=dict(r=r,g=g,b=b,a=1)))
        if i in moving:
            item["Scripts"] = [dict(className="Traffic", type="CSharp")]
        yield item


def city_godot(data):
    moving = set(data.get("traffic", ()))
    if moving:
        yield '[ext_resource type="Script" path="res://Traffic.cs" id="2"]'
    for i, code in enumerate(data["palette"]):
        r,g,b = rgb(code)
        yield f'[sub_resource type="StandardMaterial3D" id="mat{i}"]\nshading_mode = {int(bool(moving))}\nalbedo_color = Color({r},{g},{b},1)'
        yield f'[sub_resource type="BoxMesh" id="mesh{i}"]\nmaterial = SubResource("mat{i}")'
    yield '[node name="Bench" type="Node"]\nscript = ExtResource("1")'
    if moving:
        yield '[node name="Sun" type="DirectionalLight3D" parent="."]\nrotation = Vector3(-0.7853981634,0,0)\nlight_energy = 2.0\nshadow_enabled = false'
    yield '[node name="Camera" type="Camera3D" parent="."]\nposition = Vector3(0,10,10)\nrotation = Vector3(-0.7853981634,0,0)\nprojection = 1\nsize = 10.0\nnear = 0.1\nfar = 100.0\ncurrent = true'
    for i, (x,y,z,w,h,d,m) in enumerate(data["boxes"]):
        yield f'[node name="Item{i}" type="MeshInstance3D" parent="."]\nposition = Vector3({x},{y},{z})\nscale = Vector3({w},{h},{d})\ncast_shadow = 0\nmesh = SubResource("mesh{m}")'
        if i in moving:
            yield 'script = ExtResource("2")'


def counts(case):
    kind, number = case.split("-")
    n = int(number)
    mesh = kind in ("cubes", "lighting", "city", "traffic")
    extra = {"stack": len(WALLS), "lighting": 8, "traffic": 1}.get(kind, 0)
    return n + int(mesh) + extra, n * (12 if mesh else 2), 0 if mesh else n
