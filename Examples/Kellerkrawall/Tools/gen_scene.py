"""Materials, the cellar scene, project.json and the C++ header with the asset ids.

The room (walls, props, lamps, camera) is authored here. Heroes, monsters, doors and the HUD are created by the
scripts, because their number and look change during play."""
import math, random
from kit import *
import gen_meshes

M = {}


def material(name, **v):
    M[name] = asset(f"Materials/{name}.material", json.dumps({"type": "Material", "version": 1, **v}, indent=2))


def tex(n): return gid(f"Textures/{n}.png")


def materials():
    material("Wall", lit=True, baseColorTexture=tex("Wall"), normalTexture=tex("Wall_n"), roughness=.92, metallic=0)
    material("Floor", lit=True, baseColorTexture=tex("Floor"), normalTexture=tex("Floor_n"), roughness=.62, metallic=0)
    material("Wood", lit=True, baseColorTexture=tex("Wood"), normalTexture=tex("Wood_n"), roughness=.7, metallic=0)
    material("Matte", lit=True, roughness=.85, metallic=0)
    material("Satin", lit=True, roughness=.32, metallic=0)
    material("Metal", lit=True, roughness=.34, metallic=.45)
    material("Glow", lit=False)
    material("Glass", lit=True, roughness=.08, metallic=0, surface=1, transparentShadows=1, baseColor=col("ffffff", .34))


class Scene:
    def __init__(s): s.e, s.n = [], 100

    def add(s, name, parent=None, pos=(0, 0, 0), rot=(0, 0, 0), scale=(1, 1, 1), **comps):
        s.n += 1
        if not isinstance(scale, tuple): scale = (scale,) * 3
        t = dict(zip(("posX", "posY", "posZ", "rotX", "rotY", "rotZ", "scaleX", "scaleY", "scaleZ"), (*pos, *rot, *scale)))
        s.e.append({"name": name, "uuid": str(s.n), **({"parentUuid": parent} if parent else {}), "Transform3D": t, **comps})
        return str(s.n)

    def mesh(s, name, mesh, mat, colour, parent=None, pos=(0, 0, 0), scale=1, rot=(0, 0, 0), shadow=True):
        return s.add(name, parent, pos, rot, scale, MeshRenderer={"customMesh": gid(f"Meshes/{mesh}.obj"), "material": M[mat], "color": col(colour), "castShadows": shadow})


def script(cls): return {"Scripts": [{"className": cls, "type": "Native"}]}


def lamp(s, name, pos, yaw):
    r = s.add(name, pos=pos, rot=(0, yaw, 0))
    s.mesh("Arm", "Cyl", "Metal", "3c3a4a", r, (0, -.12, .16), (.05, .42, .05), (70, 0, 0)); s.mesh("Bowl", "Pot", "Metal", "4a4656", r, (0, -.08, .34), (.3, .22, .3))
    s.mesh("Ember", "Ball", "Glow", "ffb347", r, (0, .08, .34), (.2, .12, .2), shadow=False)
    fire = {"shape": 2, "radius": .07, "coneAngle": 9, "speed": .9, "speedVariation": .3, "lifetime": .62, "lifetimeVariation": .3, "size": .27, "emitOverTime": 34, "blendMode": 1, "maxParticles": 60,
            "color": col("ff8b2e"), "scaleOverLifetimeEnabled": True, "scaleOverLifetimeKeys": [{"x": 0, "y": 1}, {"x": 1, "y": .1}],
            "colorOverLifetimeEnabled": True, "colorOverLifetimeColorKeys": [{"t": 0, "r": 1, "g": .82, "b": .45}, {"t": 1, "r": 1, "g": .25, "b": .08}], "colorOverLifetimeAlphaKeys": [{"t": 0, "a": .9}, {"t": 1, "a": 0}]}
    s.add("Fire", r, (0, .06, .34), ParticleSystem3D=fire)
    s.add("Light", r, (0, .35, .75), PointLight={"color": col("ffa04d"), "intensity": 7, "range": 8.5}, **script("TorchFlicker"))


def cellar():
    s = Scene(); rnd = random.Random(5)
    s.add("Main Camera", pos=(0, 3.9, 8.8), rot=(-15, 0, 0), Camera3D={"fov": 46, "near": .1, "far": 80, "background": 1, "clearColor": col("120c1c"), "fog": True, "fogColor": col("1a1128"), "fogStart": 13, "fogEnd": 34})
    s.add("Skylight", rot=(-52, 24, 0), DirectionalLight={"color": col("b9c4ff"), "intensity": 1.15, "ambient": col("5b4d78"), "castShadows": True})
    s.add("Hearth Glow", pos=(0, 3.6, 4.6), PointLight={"color": col("ffd9a0"), "intensity": 7.5, "range": 11})
    room = s.add("Room")
    s.mesh("Floor", "Floor", "Floor", "ffffff", room, shadow=False)
    c, si = math.cos(math.radians(25)), math.sin(math.radians(25))
    mods = [(-2.2 - 2.2 * c, -4.6 + 2.2 * si, 25), (0, -4.6, 0), (2.2 + 2.2 * c, -4.6 + 2.2 * si, -25)]
    for i, (x, z, yaw) in enumerate(mods):
        w = s.add(f"Door Wall {i + 1}", room, (x, 0, z), (0, yaw, 0))
        s.mesh("Wall", "ArchWall", "Wall", "ffffff", w); s.mesh("Stones", "ArchStones", "Matte", ["8f86a0", "9c8f9a", "8f86a0"][i], w)
        s.mesh("Dark", "Block", "Glow", "0b0712", w, (0, 1.9, -3.3), (6, 5, 1), shadow=False)
        s.mesh("Beam", "Block", "Wood", "8a6a58", w, (0, 4.75, .14), (4.5, .34, .34))
    ex, ez = 2.2 + 4.4 * c, -4.6 + 4.4 * si; a = math.radians(74)
    for k in (-1, 1): s.mesh("Side Wall", "SideWall", "Wall", "e6dcf2", room, (k * (ex + 5 * math.cos(a)), 0, ez + 5 * math.sin(a)), 1, (0, -k * 74, 0))
    for x, z, yaw in ((-2.2, -4.45, 12), (2.2, -4.45, -12), (-6.35, -1.9, 74), (6.35, -1.9, -74)): lamp(s, "Wall Lamp", (x, 2.55, z), yaw)

    def barrel(x, z, h=1.25, yaw=0, colour="b98a62", lie=False):
        b = s.add("Barrel", room, (x, h * .36 if lie else h / 2, z), (0, yaw, 90 if lie else 0), (h * .78, h, h * .78))
        s.mesh("Staves", "Barrel", "Wood", colour, b)
        for y in (-.33, .33): s.mesh("Hoop", "Hoop", "Metal", "55586b", b, (0, y, 0), (.96, .07, .96))
    barrel(-5.75, -1.35, 1.35, 20); barrel(-6.1, .1, 1.2, 70); barrel(-5.2, -2.45, 1.0, 40, "a77f63"); barrel(5.95, -1.2, 1.4, 10, "a5765a"); barrel(6.3, .35, 1.1, 60, lie=True)

    def crate(x, y, z, k, yaw):
        b = s.add("Crate", room, (x, y + k / 2, z), (0, yaw, 0), k)
        s.mesh("Box", "Block", "Wood", "c79f78", b, scale=.94)
        for sx in (-1, 1):
            for sz in (-1, 1): s.mesh("Post", "Block", "Wood", "8d6a50", b, (sx * .45, 0, sz * .45), (.12, 1, .12))
        for y2 in (-.44, .44):
            for sz in (-1, 1): s.mesh("Rail", "Block", "Wood", "8d6a50", b, (0, y2, sz * .46), (.9, .12, .1))
    crate(5.15, 0, -2.45, .95, 18); crate(5.25, .95, -2.5, .62, -12); crate(-6.5, 0, 1.75, 1.05, 60); crate(6.55, 0, 1.9, .9, -20)
    # Glowing mushrooms, jars, sacks and a hanging pan rack
    def shroom(x, z, k, colour, glow):
        b = s.add("Mushroom", room, (x, 0, z), (rnd.uniform(-8, 8), rnd.uniform(0, 360), rnd.uniform(-8, 8)), k)
        s.mesh("Stem", "Bean", "Matte", "efe4d2", b, (0, .28, 0), (.32, .62, .32)); s.mesh("Cap", "Shroom", "Satin", colour, b, (0, .46, 0), (.9, .8, .9)); s.mesh("Gills", "Ball", "Glow", glow, b, (0, .47, 0), (.62, .07, .62), shadow=False)
    for x, z, k in ((-4.7, -2.75, .7), (-4.35, -2.95, .45), (4.45, -3.0, .6), (-6.2, 2.75, .85), (-5.85, 3.05, .5), (5.9, 2.7, .7), (6.3, 3.0, .45)): shroom(x, z, k, rnd.choice(["3fb5a6", "5b7fe0", "9b5bd6"]), "8ff5e2")
    for k in (-1, 1): s.add("Mushroom Light", room, (k * 5.6, .7, 2.6), PointLight={"color": col("5fe0d0"), "intensity": 2.6, "range": 4.2})
    for x, z, k in ((-6.35, .95, .8), (6.5, -.55, .75)):
        s.mesh("Sack", "Dumpling", "Matte", "b59a72", room, (x, .33 * k, z), (.9 * k, .85 * k, .8 * k)); s.mesh("Sack Tie", "Bean", "Matte", "8d7654", room, (x, .74 * k, z), (.26 * k, .3 * k, .26 * k))
    for i, (x, colour) in enumerate(((5.02, "e2533a"), (5.42, "5fae4e"))):
        s.mesh("Jar", "Jar", "Glass", colour, room, (x, 1.76, -2.5 + i * .1), (.24, .34, .24)); s.mesh("Jar Lid", "Cyl", "Satin", "f2b134", room, (x, 1.94, -2.5 + i * .1), (.2, .05, .2)); s.mesh("Pickle", "Bean", "Satin", colour, room, (x, 1.74, -2.5 + i * .1), (.11, .24, .11), (0, 0, 14))
    for x, y in ((-3.3, 4.1), (-3.9, 3.95), (3.5, 4.05)): s.mesh("Rope", "Cyl", "Matte", "6d5a48", room, (x, y + .45, -2.4), (.03, .9, .03)); s.mesh("Ham", "Bean", "Satin", "b4574c", room, (x, y - .25, -2.4), (.38, .62, .34), (180, 0, 6))
    s.add("Game Director", **script("GameDirector"))
    asset("Scenes/Keller.scene", json.dumps({"version": 1, "name": "Keller", "systems": [], "entities": s.e}, indent=1))


def ids():
    out = ["#pragma once", "// Generated by Tools/gen_scene.py. Do not edit.", "#include <cstdint>", ""]
    groups = {"Meshes": "Mesh", "Materials": "Mat", "Textures/Cards": "CardTex", "Textures/UI": "Tex", "Audio": "Snd", "Fonts": "FontId"}
    for folder, ns in groups.items():
        out.append(f"namespace {ns} {{")
        for f in sorted((ASSETS / folder).iterdir()):
            if f.suffix in KINDS: out.append(f"\tinline constexpr uint64_t {f.stem.split('-')[0]} = {gid(folder + '/' + f.name)}ull;")
        out += ["}", ""]
    write(ASSETS / "Scripts/AssetIds.hpp", "\n".join(out))


def project():
    write(ROOT / "project.json", json.dumps({
        "projectFormatVersion": 4, "name": "Kellerkrawall", "engineVersion": "2026.1.0-beta.1", "startupScene": "Keller", "lastOpenedScene": "Keller",
        "gameViewAspect": "16:9", "gameViewVsync": True, "buildWidth": 1280, "buildHeight": 720, "buildResizable": True, "buildFullscreen": False, "buildVsync": True, "buildRunInBackground": True,
        "uiReferenceWidth": 900, "uiReferenceHeight": 1000, "uiScaleMode": "Fit", "buildVersion": "1.0.0", "splashScreen": {"enabled": False},
        "buildScenes": ["Keller"], "globalSystems": [], "modules": ["Funke.3D"], "assetSerializationFormat": "Json", "showRuntimeStats": False, "showRuntimeLogs": False,
        "graphics": {"shadowQuality": "Medium", "shadowDistance": 24, "antiAliasing": "MSAA4x", "maxLights": 12, "exposure": 1.12, "toneMapping": "ACES"}}, indent=2))


if __name__ == "__main__":
    meta("Fonts/LilitaOne-Regular.ttf"); materials(); cellar(); ids(); project(); print("scene ok")
