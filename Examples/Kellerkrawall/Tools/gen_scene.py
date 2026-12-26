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


def shaded(name, shader, **props):
    M[name] = asset(f"Materials/{name}.material", json.dumps({"type": "Material", "version": 1, "shader": gid(f"Shaders/{shader}.wgsl"), "properties": props}, indent=2))


def materials():
    for f in sorted((ASSETS / "Shaders").glob("*.wgsl")): meta(f"Shaders/{f.name}")
    material("Wall", lit=True, baseColorTexture=tex("Wall"), normalTexture=tex("Wall_n"), roughness=.92, metallic=0)
    material("Floor", lit=True, baseColorTexture=tex("Floor"), normalTexture=tex("Floor_n"), roughness=.5, metallic=0)
    material("Wood", lit=True, baseColorTexture=tex("Wood"), normalTexture=tex("Wood_n"), roughness=.7, metallic=0)
    shaded("Matte", "Toy", rough=.85, rim=.75)
    shaded("Cloth", "Toy", rough=.95, rim=.9, grain=1)
    shaded("Satin", "Toy", rough=.32, rim=.6, shine=.5)
    shaded("Metal", "Toy", rough=.32, metal=.45, rim=.6, shine=1)
    material("Glow", lit=False, emissiveColor=col("000000"), emissiveIntensity=1)
    material("Glass", lit=True, roughness=.08, metallic=0, surface=1, transparentShadows=1, baseColor=col("ffffff", .34))
    shaded("Shade", "Decal", kind=0); shaded("Marker", "Decal", kind=1); shaded("Shock", "Decal", kind=2); shaded("Pool", "Decal", kind=3)
    shaded("Beam", "Beam"); shaded("Gloom", "Gloom"); shaded("Rug", "Rug"); shaded("Banner", "Banner")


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
    s.add("Main Camera", pos=(0, 3.9, 8.8), rot=(-15, 0, 0), Camera3D={"fov": 46, "near": .1, "far": 80, "background": 1, "clearColor": col("120c1c"), "fog": True, "fogColor": col("1a1128"), "fogStart": 13, "fogEnd": 34}, PostProcessing2D={
        "bloom": {"enabled": True, "threshold": .92, "intensity": .85, "scatter": .35, "taps": 33, "tint": col("ffffff")},
        "colorGrading": {"enabled": True, "exposure": -0.12, "contrast": 1.04, "saturation": 1.0, "temperature": .06, "tint": 0, "colorFilter": col("ffffff")},
        "vignette": {"enabled": True, "color": col("0b0614"), "intensity": .3, "smoothness": .45, "roundness": .8, "centerX": .5, "centerY": .5}})
    s.add("Skylight", rot=(-52, 24, 0), DirectionalLight={"color": col("b9c4ff"), "intensity": 1.15, "ambient": col("5b4d78"), "castShadows": True})
    s.add("Hearth Glow", pos=(0, 3.6, 4.6), PointLight={"color": col("ffd9a0"), "intensity": 7.5, "range": 11})
    room = s.add("Room")
    s.mesh("Floor", "Floor", "Floor", "ffffff", room, shadow=False)
    c, si = math.cos(math.radians(25)), math.sin(math.radians(25))
    mods = [(-2.2 - 2.2 * c, -4.6 + 2.2 * si, 25), (0, -4.6, 0), (2.2 + 2.2 * c, -4.6 + 2.2 * si, -25)]
    for i, (x, z, yaw) in enumerate(mods):
        w = s.add(f"Door Wall {i + 1}", room, (x, 0, z), (0, yaw, 0))
        s.mesh("Wall", "ArchWall", "Wall", "b9aec4", w); s.mesh("Stones", "ArchStones", "Matte", ["8f86a0", "9c8f9a", "8f86a0"][i], w)
        s.mesh("Gloom", "Block", "Gloom", ["7a4fb0", "5a55c0", "9a4a8a"][i], w, (0, 1.9, -3.3), (6, 5, 1), shadow=False)
        s.mesh("Step", "Block", "Wall", "b8aac6", w, (0, .05, .28), (2.5, .1, .5))
        # A caged lamp over every arch
        s.mesh("Hook", "Cyl", "Metal", "3c3a4a", w, (0, 3.62, .2), (.05, .36, .05), (62, 0, 0)); s.mesh("Cap", "Cone", "Metal", "4a4656", w, (0, 3.62, .38), (.3, .16, .3)); s.mesh("Bulb", "Ball", "Glow", "ffd98a", w, (0, 3.47, .38), (.18, .22, .18), shadow=False)
        for k in range(4): s.mesh("Cage", "Cyl", "Metal", "3c3a4a", w, (.12 * math.cos(k * math.pi / 2), 3.46, .38 + .12 * math.sin(k * math.pi / 2)), (.018, .28, .018))
        s.mesh("Beam", "Block", "Wood", "8a6a58", w, (0, 4.75, .14), (4.5, .34, .34))
    ex, ez = 2.2 + 4.4 * c, -4.6 + 4.4 * si; a = math.radians(74)
    for k in (-1, 1): s.mesh("Side Wall", "SideWall", "Wall", "aaa0ba", room, (k * (ex + 5 * math.cos(a)), 0, ez + 5 * math.sin(a)), 1, (0, -k * 74, 0))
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
    # The arena: a worn carpet, puddles and a moonbeam through a barred window
    s.mesh("Rug", "Quad", "Rug", "ffffff", room, (0, .012, .35), (6.4, 1, 4.6), shadow=False)
    for x, z, k in ((-4.6, 2.9, 1.5), (4.9, 3.3, 1.9), (2.6, -3.3, 1.1)): s.mesh("Puddle", "Quad", "Pool", "8fb4ff", room, (x, .011, z), (k * 1.5, 1, k), shadow=False); s.e[-1]["MeshRenderer"]["color"]["a"] = .30
    for x, lean in ((-4.35, 24), (-3.75, 24)): s.mesh("Moonbeam", "Tube", "Beam", "9fb6ff", room, (x + .5, 2.6, .4), (1.0, 6.2, 1.0), (0, 0, lean), shadow=False); s.e[-1]["MeshRenderer"]["color"]["a"] = .17
    s.mesh("Moonlight", "Quad", "Pool", "a9bcff", room, (-2.7, .014, .4), (2.6, 1, 1.9), shadow=False); s.e[-1]["MeshRenderer"]["color"]["a"] = .22
    # Banners between the doors and on the side walls
    for x, z, yaw, colour in ((-3.02, -4.05, 18, "7c2b52"), (3.02, -4.05, -18, "1f6660"), (-6.15, -.55, 74, "2f4f86"), (6.15, -.55, -74, "7c2b33")):
        b = s.add("Banner", room, (x, 4.25, z), (0, yaw, 0)); s.mesh("Rod", "Cyl", "Wood", "c79f78", b, rot=(0, 0, 90), scale=(.07, 1.25, .07)); s.mesh("Cloth", "Cloth", "Banner", colour, b, (0, -.02, .03), (1.0, 1.55, 1))
        for k in (-1, 1): s.mesh("Knob", "Ball", "Metal", "f2c14e", b, (k * .64, 0, 0), .13)
    # A shelf of odd bottles, cobwebs, pipes with a drip, bones and a chandelier made of a cart wheel
    for k, (x, z, yaw) in enumerate(((-6.05, .95, 74), (6.05, .95, -74))):
        sh = s.add("Shelf", room, (x, 1.75, z), (0, yaw, 0))
        for y in (0, .72): s.mesh("Board", "Block", "Wood", "b98a62", sh, (0, y, .2), (1.9, .07, .4))
        for i in range(9):
            y = 0 if i < 5 else .72; bx = -.75 + (i % 5) * .37; colour = rnd.choice(["6fbf73", "e2a13a", "b96fd0", "5fb8d8", "e2533a"]); h = rnd.uniform(.42, .58)
            if rnd.random() < .6: s.mesh("Bottle", "Bottle", "Satin", colour, sh, (bx, y + .035 + h / 2, .2), (h * .8, h, h * .8)); s.mesh("Cork", "Cyl", "Matte", "c79f78", sh, (bx, y + .06 + h, .2), (.05, .07, .05))
            else: s.mesh("Tin", "Cyl", "Metal", colour, sh, (bx, y + .2, .2), (.26, .32, .26)); s.mesh("Label", "Hoop", "Cloth", "fbefd5", sh, (bx, y + .2, .2), (.27, .16, .27))
    for x, y, z, rot, k in ((-2.9, 4.9, -4.3, (0, 12, -90), 1.1), (2.9, 4.9, -4.3, (0, -12, 180), 1.0), (6.1, 4.9, -1.6, (0, -74, 180), 1.4), (-6.1, 4.9, -1.6, (0, 74, -90), 1.3)): s.mesh("Cobweb", "Web", "Cloth", "cfc6dc", room, (x, y, z), k, rot, shadow=False)
    for x, y, z, L, rot in ((6.42, 4.35, 1.0, 5.4, (90, 16, 0)), (-6.42, 4.5, 1.0, 5.4, (90, -16, 0))): s.mesh("Pipe", "Cyl", "Metal", "8c6a58", room, (x, y, z), (.17, L, .17), rot)
    for x, z, yaw in ((-3.25, -3.5, 20), (3.7, -3.55, 70)):
        b = s.add("Bone", room, (x, .07, z), (0, yaw, 90)); s.mesh("Shaft", "Cyl", "Matte", "efe4d2", b, scale=(.07, .42, .07))
        for y in (-.22, .22):
            for q in (-1, 1): s.mesh("End", "Ball", "Matte", "efe4d2", b, (q * .045, y, 0), .11)
    ch = s.add("Chandelier", room, (0, 5.0, -1.6)); s.mesh("Wheel", "Ring", "Wood", "a5765a", ch, scale=(1.7, 1.5, 1.7)); s.mesh("Hub", "Cyl", "Metal", "3c3a4a", ch, scale=(.2, .24, .2))
    for i in range(3): s.mesh("Spoke", "Cyl", "Wood", "8d6a50", ch, (0, 0, 0), (.06, 1.66, .06), (90, i * 60, 0))
    for i in range(6): a = i * math.pi / 3; s.mesh("Candle", "Cyl", "Satin", "fff3dd", ch, (.85 * math.cos(a), .2, .85 * math.sin(a)), (.09, .26, .09)); s.mesh("Flame", "Bean", "Glow", "ffc24a", ch, (.85 * math.cos(a), .41, .85 * math.sin(a)), (.09, .18, .09), shadow=False)
    s.mesh("Chain", "Cyl", "Metal", "3c3a4a", ch, (0, 1.4, 0), (.04, 2.8, .04))
    s.add("Dust Motes", room, (0, 2.2, .5), ParticleSystem3D={"shape": 3, "boxSizeX": 11, "boxSizeY": 4, "boxSizeZ": 6, "speed": .06, "speedVariation": .8, "lifetime": 9, "lifetimeVariation": .4, "size": .035, "sizeVariation": .5, "emitOverTime": 9, "blendMode": 1, "maxParticles": 110,
        "color": col("ffe2b0", .5), "colorOverLifetimeEnabled": True, "colorOverLifetimeColorKeys": [{"t": 0, "r": 1, "g": 1, "b": 1}, {"t": 1, "r": 1, "g": 1, "b": 1}], "colorOverLifetimeAlphaKeys": [{"t": 0, "a": 0}, {"t": .3, "a": 1}, {"t": .7, "a": 1}, {"t": 1, "a": 0}]})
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
        "graphics": {"shadowQuality": "Medium", "shadowDistance": 24, "antiAliasing": "MSAA4x", "maxLights": 20, "exposure": 1.12, "toneMapping": "ACES", "ambientOcclusion": "Low", "ambientOcclusionRadius": .5, "softShadows": "Low"}}, indent=2))


if __name__ == "__main__":
    meta("Fonts/LilitaOne-Regular.ttf"); materials(); cellar(); ids(); project(); print("scene ok")
