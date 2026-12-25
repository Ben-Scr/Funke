"""Weapons as they lie around, and their outlines for the icons (Tools/weapons.json). blender --background --python Tools/blender_weapons.py"""
import sys; sys.path.insert(0, str(__import__("pathlib").Path(__file__).resolve().parent))
from pix import *
import weapons
if __name__ == "__main__":
    out = {}; shown = []
    for name, f in weapons.SHAPES.items():
        m = P(); f(m); out[name] = [[[round(v, 4) for v in (*sum(((m.v[i][1], m.v[i][2]) for i in face), ()),)], round(max(m.v[i][0] for i in face), 4), palette.CELLS[mat][2]] for face, mat in zip(m.f, m.m)]; shown.append(done(m, f"Weapons/{name}"))
    (ROOT / "Tools/weapons.json").write_text(json.dumps(out)); sheet("ArtSource/sheet_weapons.png", shown, 120, 60); [setattr(o, "hide_render", False) for o in bpy.data.objects]; store("weapons")
