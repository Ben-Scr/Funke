"""Generate native serialized scenes from a single pixel-space layout. No asset imports."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import re
import shutil
import workloads as work

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
W, H = 1280, 720
CASES = ("sprites-1000", "sprites-10000", "sprites-40000", "cubes-1000", "cubes-10000", "fall-1000", "fall-10000")


def layout(case):
    custom = work.extra_layout(case)
    if custom:
        return custom
    kind, count = case.split("-")
    n = int(count)
    height = 540 if kind == "fall" else H
    cols = math.ceil(math.sqrt(n * W / height))
    rows = math.ceil(n / cols)
    step = min(W // cols, height // rows)
    side = 2 * max(1, (step - 1) // 2)
    if side >= step or kind not in ("sprites", "cubes", "fall", "animation", "scripts", "lighting"):
        raise ValueError(f"Unsupported layout {case}")
    origin = (W // 2 - (cols - 1) * step // 2, height // 2 - (rows - 1) * step // 2)
    extra = {}
    if kind == "lighting":
        extra["lights"] = [[x,y,1.35] for y in (-2.35,2.35) for x in (-6.45,-2.15,2.15,6.45)]
    return dict(case=case, width=W, height=H, side=side, **extra,
                xy=[[origin[0] + i % cols * step, origin[1] + i // cols * step] for i in range(n)])


def funke(data):
    kind = data["case"].split("-")[0]
    fall = kind in ("fall","stack")
    sprite = kind not in ("cubes","lighting","city","traffic")
    unit = 72
    side = data.get("side",0) / unit
    camera = dict(name="Camera", uuid="9700000")
    if sprite:
        camera.update(Transform2D={}, Camera2D=dict(orthoSize=5, zoom=1, clearR=0, clearG=0, clearB=0,
                                                  clearA=1, postProcessing=False))
    else:
        camera.update(Transform3D=dict(posZ=10, scaleX=1, scaleY=1, scaleZ=1),
                      Camera3D=dict(projection=1, orthoSize=5, near=.1, far=100, background=1,
                                    clearColor=dict(r=0, g=0, b=0, a=1), postProcessing=False))
    entities = [camera]
    if "boxes" in data:
        entities.extend(work.city_funke(data, camera))
        return dict(version=1, name=data["case"], entities=entities)
    for i, (x, y) in enumerate(data["xy"]):
        entity = dict(name=f"Item{i}", uuid=str(9800000 + i))
        pose = dict(posX=(x - W / 2) / unit, posY=(H / 2 - y) / unit, scaleX=side, scaleY=side)
        if sprite:
            entity.update(Transform2D=pose, SpriteRenderer=dict(r=1, g=1, b=1, a=1, sortOrder=0))
            if kind == "animation":
                entity["Animator"] = dict(clipAsset=work.CLIP_ID, speed=1, distanceRate=1, cullingMode=0)
            if kind == "scripts":
                entity["Scripts"] = [dict(className="Mover", type="CSharp")]
            if fall:
                entity.update(Rigidbody2D=dict(bodyType=2, gravityScale=1, linearDamping=0, interpolate=False,
                                               mass=1, massOverridden=True),
                              BoxCollider2D=dict(localSizeX=1, localSizeY=1, scaleX=side, scaleY=side))
                if kind == "stack":
                    entity["Rigidbody2D"]["gravityScale"] = data["gravity_scale"]
                    entity["BoxCollider2D"].update(friction=.4,bounciness=0)
        else:
            entity.update(Transform3D=dict(**pose, posZ=0, scaleZ=side),
                          MeshRenderer=dict(mesh=0, lit=kind=="lighting", castShadows=False, color=dict(r=1, g=1, b=1, a=1)))
        entities.append(entity)
    for i, (x,y,w,h) in enumerate(data.get("walls", [])):
        entities.append(dict(name=f"Wall{i}", uuid=str(9900000+i),
            Transform2D=dict(posX=(x-W/2)/unit,posY=(H/2-y)/unit,scaleX=w/unit,scaleY=h/unit),
            Rigidbody2D=dict(bodyType=0), BoxCollider2D=dict(localSizeX=1,localSizeY=1,friction=.4,bounciness=0)))
    for i, (x,y,z) in enumerate(data.get("lights", [])):
        entities.append(dict(name=f"Light{i}", uuid=str(9900000+i), Transform3D=dict(posX=x,posY=y,posZ=z),
            PointLight=dict(range=2.8,intensity=3,castShadows=False,color=dict(r=1,g=1,b=1,a=1))))
    return dict(version=1, name=data["case"], entities=entities)


def godot(data):
    yield '[gd_scene format=3]'
    yield '[ext_resource type="Script" path="res://measure.gd" id="1"]'
    kind = data["case"].split("-")[0]
    if "boxes" in data:
        yield from work.city_godot(data)
        return
    fall = kind in ("fall","stack")
    sprite = kind not in ("cubes","lighting")
    if kind == "scripts":
        yield '[ext_resource type="Script" path="res://Mover.cs" id="2"]'
    if kind == "animation":
        yield from work.animation_resources(data["side"])
    if kind == "stack":
        yield '[sub_resource type="PhysicsMaterial" id="contact"]\nfriction = 0.4\nbounce = 0.0'
        for i, (_,_,w,h) in enumerate(data["walls"]):
            yield f'[sub_resource type="RectangleShape2D" id="wall{i}"]\nsize = Vector2({w},{h})'
    side = data["side"]
    if sprite:
        yield '[sub_resource type="Gradient" id="white"]'
        yield 'colors = PackedColorArray(1,1,1,1,1,1,1,1)'
        yield '[sub_resource type="GradientTexture2D" id="tex"]'
        yield 'gradient = SubResource("white")\nwidth = 2\nheight = 2'
    else:
        yield f'[sub_resource type="StandardMaterial3D" id="white"]\nshading_mode = {1 if kind=="lighting" else 0}'
        yield '[sub_resource type="BoxMesh" id="mesh"]\nmaterial = SubResource("white")'
    if fall:
        yield f'[sub_resource type="RectangleShape2D" id="shape"]\nsize = Vector2({side},{side})'
    yield '[node name="Bench" type="Node"]\nscript = ExtResource("1")'
    if not sprite:
        yield '[node name="Camera" type="Camera3D" parent="."]'
        yield 'position = Vector3(0,0,10)\nprojection = 1\nsize = 10.0\nnear = 0.1\nfar = 100.0\ncurrent = true'
    for i, (x, y) in enumerate(data["xy"]):
        if fall:
            yield f'[node name="Item{i}" type="RigidBody2D" parent="."]'
            yield f'position = Vector2({x},{y})\nlinear_damp_mode = 1\nlinear_damp = 0.0'
            if kind == "stack":
                yield f'gravity_scale = {data["gravity_scale"]}\nangular_damp_mode = 1\nangular_damp = 0.0\nphysics_material_override = SubResource("contact")'
            yield f'[node name="Shape" type="CollisionShape2D" parent="Item{i}"]\nshape = SubResource("shape")'
            yield f'[node name="Image" type="Sprite2D" parent="Item{i}"]'
            yield f'scale = Vector2({side/2},{side/2})\ntexture = SubResource("tex")'
        elif sprite:
            yield f'[node name="Item{i}" type="Sprite2D" parent="."]'
            yield f'position = Vector2({x},{y})\nscale = Vector2({side/2},{side/2})\ntexture = SubResource("tex")'
            if kind == "scripts":
                yield 'script = ExtResource("2")'
            if kind == "animation":
                yield f'[node name="Player" type="AnimationPlayer" parent="Item{i}"]\nlibraries = {{&"": SubResource("library")}}\nautoplay = "pulse"'
        else:
            s = side / 72
            yield f'[node name="Item{i}" type="MeshInstance3D" parent="."]'
            yield f'position = Vector3({(x-W/2)/72},{(H/2-y)/72},0)\nscale = Vector3({s},{s},{s})'
            yield 'cast_shadow = 0\nmesh = SubResource("mesh")'
    for i, (x,y,_,_) in enumerate(data.get("walls", [])):
        yield f'[node name="Wall{i}" type="StaticBody2D" parent="."]\nposition = Vector2({x},{y})\nphysics_material_override = SubResource("contact")'
        yield f'[node name="Shape" type="CollisionShape2D" parent="Wall{i}"]\nshape = SubResource("wall{i}")'
    for i, (x,y,z) in enumerate(data.get("lights", [])):
        yield f'[node name="Light{i}" type="OmniLight3D" parent="."]\nposition = Vector3({x},{y},{z})\nlight_energy = 3.0\nomni_range = 2.8\nshadow_enabled = false'


def write(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, separators=(",", ":"), allow_nan=False), encoding="utf-8")


def generate(root, cases):
    root.mkdir(parents=True, exist_ok=False)
    f, g = root / "funke", root / "godot"
    g.mkdir()
    shutil.copyfile(HERE / "measure.gd", g / "measure.gd")
    version = (ROOT / "Funke-Engine/src/Core/BuildMetadata.generated.hpp").read_text()
    version = re.search(r'#define FNK_VERSION "([^"]+)"', version)[1]
    modules = ["Funke.2D","Funke.3D","Funke.Physics2D"]
    if any(c in work.MANAGED for c in cases):
        modules.append("Funke.Scripting.CSharp")
        from managed import sources
        sources(f,g,traffic="traffic-11520" in cases)
    write(f / "project.json", dict(projectFormatVersion=4, engineVersion=version, name="EngineComparison",
          startupScene=cases[0], lastOpenedScene=cases[0], buildScenes=cases, modules=modules,
          physicsGravity2D=[0,-0.15], physicsTickRate=50, buildWidth=W, buildHeight=H, buildFullscreen=False, buildResizable=False, buildRunInBackground=True,
          buildVsync=False, splashScreen=dict(enabled=False), showRuntimeStats=False, showRuntimeLogs=False,
          devConsole=False, packages=[]))
    write(f / "BuildProfiles/Web.build", dict(name="Web", platform="Web", configuration="Release",
          renderBackend="OpenGLES", showRuntimeStats=False, showRuntimeLogs=False, devConsole=False))
    (g / "start.tscn").write_text('[gd_scene format=3]\n[ext_resource type="Script" path="res://start.gd" id="1"]\n[node name="Start" type="Node"]\nscript = ExtResource("1")\n')
    (g / "start.gd").write_text("""extends Node
func _ready() -> void:
    var args := OS.get_cmdline_user_args()
    if args.size() != 1 or not args[0].is_valid_filename():
        get_tree().quit(2)
        return
    get_tree().change_scene_to_file.call_deferred("res://" + args[0] + ".tscn")
""")
    (g / "project.godot").write_text(f"""config_version=5
[application]
config/name="EngineComparison"
run/main_scene="res://start.tscn"
boot_splash/show_image=false
[display]
window/size/viewport_width={W}
window/size/viewport_height={H}
window/size/resizable=false
window/vsync/vsync_mode=0
[physics]
common/physics_ticks_per_second=50
2d/default_gravity=10.8
[rendering]
renderer/rendering_method="forward_plus"
renderer/rendering_method.web="gl_compatibility"
environment/defaults/default_clear_color=Color(0,0,0,1)
anti_aliasing/quality/msaa_2d=0
anti_aliasing/quality/msaa_3d=0
""", encoding="utf-8")
    for case in cases:
        data = layout(case)
        if case.startswith("animation"):
            clip = f / "Assets/Pulse.anim"
            write(clip, work.animation_clip(data["side"]))
            write(Path(str(clip)+".meta"), {"AssetGUID": work.CLIP_ID})
        write(root / (case + ".json"), data)
        path = f / f"Assets/Scenes/{case}.scene"
        write(path, funke(data))
        write(Path(str(path) + ".meta"), {"AssetGUID": str(int(hashlib.sha256(case.encode()).hexdigest()[:14],16))})
        (g / f"{case}.tscn").write_text("\n\n".join(godot(data)), encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    parser.add_argument("--cases", nargs="+", choices=CASES+work.EXTENDED+work.MANAGED, default=CASES)
    args = parser.parse_args()
    generate(args.output, args.cases)
