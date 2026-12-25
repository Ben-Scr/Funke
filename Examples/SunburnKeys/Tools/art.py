"""Pictures that are drawn by code: the swatches and the letters for signs. Run through build_all.py."""
import io, json
from PIL import Image, ImageDraw, ImageFont
from funke_kit import *
import palette as pal
def save(name, im, filt="Point", wrap="Clamp"):
    p = ASSETS / "Textures" / f"{name}.png"; g = gid("texture", name); b = io.BytesIO(); im.save(b, "PNG")
    write_json(p.with_name(p.name + ".meta"), {"AssetGUID": g, "uuid": g, "kind": "Texture", "import": {"filter": filt, "wrapU": wrap, "wrapV": wrap, "mipmaps": False}}); write_bytes(p, b.getvalue()); return g
def swatches():
    im = Image.new("RGB", (64, 64), (255, 0, 255)); d = ImageDraw.Draw(im); cell = lambda c, r, h: d.rectangle((c * 4, r * 4, c * 4 + 3, r * 4 + 3), fill=pal.rgb(h))
    for c, r, h in pal.CELLS.values(): cell(c, r, h)
    for n, tones in pal.RAMPS.items():
        for k, h in enumerate(tones): cell(pal.CELLS[n][0] + k, pal.CELLS[n][1], h)
    save("Swatches", im)
def arrows():
    """The goal arrow in eight directions, counted from east against the clock, and the small one of the dialogue box: pink with a dark edge, one light side."""
    import math, numpy as np
    def shape(n, points, k=8): im = Image.new("L", (n * k, n * k)); ImageDraw.Draw(im).polygon([(x * k, y * k) for x, y in points], fill=255); return np.array(im.resize((n, n), Image.BOX)) > 127
    def finish(m, h, w):
        out = Image.new("RGBA", (w, h)); edge = m.copy()
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)): edge |= np.roll(np.roll(m, dx, 1), dy, 0)
        low = m & ~np.roll(m, -1, 0); [out.putpixel((x, y), (*pal.rgb("a93a68" if low[y, x] else "f0699a" if m[y, x] else "231f3a"), 255)) for y in range(h) for x in range(w) if edge[y, x]]; return out
    ids = []
    for i in range(8):
        a = i * math.pi / 4; c, s = math.cos(a), math.sin(a); p = [(9.4, 0), (.6, 8.2), (.6, 3.2), (-8, 3.2), (-8, -3.2), (.6, -3.2), (.6, -8.2)]; ids.append(save(f"Interface/Arrow{i}", finish(shape(23, [(11.5 + x * c + y * s, 11.5 - x * s + y * c) for x, y in p]), 23, 23)))
    m = np.zeros((7, 9), bool); [m.__setitem__((1 + k, slice(1 + k, 8 - k)), True) for k in range(4)]; return ids, save("Interface/Next", finish(m, 7, 9))
def icons():
    """Weapon cards: the models from the side, one picture pixel at a time, with a dark edge. Fists are drawn here."""
    import numpy as np
    W, H = 46, 24; out = {}
    def finish(px):
        a = np.array(px); solid = a[..., 3] > 127; edge = solid.copy()
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)): edge |= np.roll(np.roll(solid, dx, 1), dy, 0)
        a[edge & ~solid] = (*pal.rgb("1b1833"), 255); a[~edge] = 0; return Image.fromarray(a, "RGBA")
    for name, faces in json.loads((PROJECT / "Tools/weapons.json").read_text()).items():
        pts = [p for f, _, _ in faces for p in zip(f[::2], f[1::2])]; x0, x1 = min(p[0] for p in pts), max(p[0] for p in pts); y0, y1 = min(p[1] for p in pts), max(p[1] for p in pts); k = min((W - 4) / (x1 - x0), (H - 4) / (y1 - y0), 62.)
        im = Image.new("RGBA", (W, H)); d = ImageDraw.Draw(im); ox, oy = W / 2 - k * (x0 + x1) / 2, H / 2 + k * (y0 + y1) / 2
        for f, depth, color in sorted(faces, key=lambda f: f[1]):
            q = [(ox + k * a, oy - k * b) for a, b in zip(f[::2], f[1::2])]; w, h = (max(v[i] for v in q) - min(v[i] for v in q) for i in (0, 1))
            if w > .8 and h > .8: d.rectangle((round(min(v[0] for v in q)), round(min(v[1] for v in q)), round(max(v[0] for v in q)) - 1, round(max(v[1] for v in q)) - 1), fill=(*pal.rgb(color), 255))
        a = np.array(im); top = (a[..., 3] > 0) & ~(np.roll(a[..., 3], 1, 0) > 0); a[top, :3] = np.minimum(255, a[top, :3] * 1.18 + 14).astype("uint8"); out[name] = save(f"Interface/Weapons/{name}", finish(Image.fromarray(a, "RGBA")))
    fist = ["..............", "...ssssssss...", "..sLsLsLsLss..", "..sLsLsLsLsss.", "..ssssssssssss", "..dddddddsssss", "..sssssssdssss", "..ssssssssssss", "...ddddddddss.", "...rrrrrrrrr..", "...rRRRRRRrr.."]; im = Image.new("RGBA", (W, H)); tone = dict(s="d99a6c", L="f0c09a", d="a86f4a", r="e8553f", R="b93f3a")
    for y, row in enumerate(fist):
        for x, c in enumerate(row):
            if c in tone: im.putpixel((x + 16, y + 6), (*pal.rgb(tone[c]), 255))
    out["Fists"] = save("Interface/Weapons/Fists", finish(im))
    heart = [".oo...oo.", "ollo.oooo", "oloooooo.", "ooooooooo", ".ooooooo.", "..ooooo..", "...ooo...", "....o...."]; heart[2] = "olooooooo"; im = Image.new("RGBA", (13, 12))
    for y, row in enumerate(heart):
        for x, c in enumerate(row):
            if c != ".": im.putpixel((x + 2, y + 2), (*pal.rgb("ffb3a6" if c == "l" else "e0504a"), 255))
    out["Heart"] = save("Interface/Heart", finish(im)); im = Image.new("RGBA", (15, 15)); white, ink = (*pal.rgb("fbf3dc"), 255), (*pal.rgb("1b1833"), 255)
    for a, b in ((1, 4), (10, 13)): [im.putpixel(p, ink) for v in range(a - 1, b + 2) for w in (6, 7, 8) for p in ((v, w), (w, v)) if 0 <= v < 15]
    for a, b in ((1, 4), (10, 13)): [im.putpixel(p, white) for v in range(a, b + 1) for p in ((v, 7), (7, v))]
    im.putpixel((7, 7), white); out["Aim"] = save("Interface/Aim", im); out["Cursors"] = [save(f"Interface/Cursor{k}", im.resize((15 * k, 15 * k), 0)) for k in (1, 2, 3, 4)]; return out
def letters():
    """Bitmaps of the interface font for signs in the town, as rows of # and dots."""
    f = ImageFont.truetype(str(ASSETS / "Fonts/PressStart2P.ttf"), 8); out = {}
    for ch in "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!&'-$.":
        im = Image.new("1", (8, 8)); ImageDraw.Draw(im).text((0, 0), ch, 1, font=f); rows = ["".join("#" if im.getpixel((x, y)) else "." for x in range(8)) for y in range(8)]; box = im.getbbox(); out[ch] = [r[box[0]:box[2]] for r in rows[:7]]
    out[" "] = ["..."] * 7; (PROJECT / "Tools/letters.json").write_text(json.dumps(out))
if __name__ == "__main__": swatches(); letters()
