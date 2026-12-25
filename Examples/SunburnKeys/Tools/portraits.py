"""Faces for the dialogue box, drawn by code: 48 x 48 pixels, one picture for each mood. A new speaker is one more function in FACES. Run through build_all.py; alone it writes a sheet into ArtSource."""
from PIL import Image, ImageDraw
import palette as pal
INK, BACK, BACK2 = "231f3a", "2f9c97", "44b3a8"; MOODS = ("calm", "happy", "angry", "worried")
class Face:
    def __init__(self): self.im = Image.new("RGBA", (48, 48)); self.d = ImageDraw.Draw(self.im)
    def poly(self, c, *p): self.d.polygon(p, fill="#" + c)
    def box(self, c, x, y, w=1, h=1): self.d.rectangle((x, y, x + w - 1, y + h - 1), fill="#" + c)
    def rows(self, c, x, y, *rows): [self.box(c, x + k, y + j) for j, r in enumerate(rows) for k, ch in enumerate(r) if ch == "#"]
    def finish(self):
        """A thin dark outline around the figure, on turquoise with a lighter corner."""
        a = self.im.getchannel("A"); out = Image.new("RGBA", (48, 48), "#" + BACK); d = ImageDraw.Draw(out); d.polygon([(0, 0), (30, 0), (0, 30)], fill="#" + BACK2); d.polygon([(34, 0), (39, 0), (0, 39), (0, 34)], fill="#" + BACK2); edge = Image.new("RGBA", (48, 48), "#" + INK)
        for x, y in ((1, 0), (-1, 0), (0, 1), (0, -1)): m = Image.new("L", (48, 48)); m.paste(a, (x, y)); out.paste(edge, (0, 0), m)
        out.paste(self.im, (0, 0), a); return out.convert("RGB")
def eyes(f, mood, x0, x1, y, brow, lid="", iris="5a3a2a"):
    for k, x in enumerate((x0, x1)):
        inner = 1 if k == 0 else -1
        if mood == "happy": f.box(INK, x, y + 1, 5); f.box(INK, x - (k == 0) * 0, y + 2); f.box(INK, x + 4, y + 2); f.box(brow, x, y - 4, 5)
        else:
            f.box("fbf3dc", x, y, 5, 3); f.box(iris, x + 1 + (k == 0), y, 2, 3); f.box(INK, x + 1 + (k == 0), y + 1, 2, 1); f.box(INK, x, y - 1, 5)
            if mood == "calm": f.box(brow, x, y - 4, 5, 1); f.box(brow, x + (4 if k else 0), y - 3)
            elif mood == "angry": f.box(brow, x + (2 if k == 0 else 0), y - 2, 3); f.box(brow, x + (0 if k == 0 else 3), y - 3, 2); f.box(INK, x + (3 if k == 0 else 0), y, 2)
            else: f.box(brow, x + (2 if k == 0 else 0), y - 6, 3); f.box(brow, x + (0 if k == 0 else 3), y - 5, 2)
def mouth(f, mood, x, y, lip, dark="7a2f35"):
    if mood == "calm": f.box(dark, x, y, 7); f.box(dark, x + 7, y - 1); f.box(lip, x + 1, y + 1, 5)
    elif mood == "happy": f.box(dark, x - 1, y - 1, 9, 4); f.box("fbf3dc", x, y - 1, 7, 2); f.box("c9524f", x + 1, y + 2, 5); f.box(lip, x + 1, y + 3, 5)
    elif mood == "angry": f.box(dark, x, y - 1, 7, 3); f.box("fbf3dc", x + 1, y - 1, 5); f.box(lip, x + 1, y + 2, 5)
    else: f.box(dark, x + 1, y - 1, 5, 4); f.box("c9524f", x + 2, y + 1, 3); f.box(lip, x + 2, y + 3, 3)
def nell(mood):
    """Runs the garage: red scarf in dark curls, brown skin, grease on the cheek."""
    f = Face(); skin, shade, light, hair, hair_l = "b06f4a", "8f5439", "c98a5f", "33222c", "54364a"
    for x, y, r in ((10, 17, 6), (38, 17, 6), (8, 24, 6), (40, 24, 6), (10, 31, 5), (38, 31, 5), (15, 11, 6), (33, 11, 6)): f.d.ellipse((x - r, y - r, x + r, y + r), fill="#" + hair)
    for x, y in ((6, 20), (11, 13), (5, 26), (38, 13), (42, 22), (9, 32)): f.box(hair_l, x, y, 3); f.box(hair_l, x, y + 1)
    f.poly("ea8c35", (3, 47), (6, 41), (15, 37), (33, 37), (42, 41), (45, 47)); f.poly("c96f25", (31, 47), (33, 38), (42, 41), (45, 47)); f.poly("3f5f8c", (12, 47), (13, 42), (19, 42), (19, 47)); f.poly("3f5f8c", (29, 47), (29, 42), (35, 42), (36, 47)); f.box("edb53d", 15, 43, 2, 2); f.box("edb53d", 31, 43, 2, 2)     # shirt and overalls
    f.box(shade, 19, 33, 10, 6); f.poly(shade, (19, 38), (29, 38), (24, 42))
    f.poly(skin, (13, 13), (35, 13), (36, 25), (33, 32), (28, 37), (20, 37), (15, 32), (12, 25)); f.poly(shade, (32, 14), (35, 13), (36, 25), (33, 32), (28, 37), (25, 37), (30, 31), (33, 25)); f.box(light, 15, 24, 3, 2); f.box(light, 22, 20, 2, 7)
    f.poly("d24a3e", (12, 14), (14, 7), (21, 4), (28, 4), (34, 7), (36, 14), (24, 12)); f.poly("9f3441", (31, 6), (34, 7), (36, 14), (30, 13)); [f.box("fbf3dc", x, y, 2, 2) for x, y in ((16, 9), (22, 6), (27, 9), (32, 9))]; f.poly("d24a3e", (33, 5), (39, 1), (40, 5), (35, 7)); f.poly("9f3441", (34, 7), (41, 8), (39, 11)); f.poly(hair, (14, 14), (24, 12), (20, 17), (14, 18))
    eyes(f, mood, 15, 26, 21, hair); f.box(shade, 24, 26, 2); f.box(shade, 22, 27, 4); mouth(f, mood, 20, 31, "a04a45")
    f.box("5a4450", 30, 28, 3, 2); f.box("5a4450", 29, 29); [f.box("edb53d", x, 29, 1, 3) for x in (11, 37)]; return f.finish()
FACES = dict(Nell=nell)
def write(save): return {n: [save(f"Faces/{n}{m.title()}", f(m)) for m in MOODS] for n, f in FACES.items()}
if __name__ == "__main__":
    s = Image.new("RGB", (48 * 4 * 4 + 50, 48 * 4 * len(FACES) + 10), "#f3eee0"); [s.paste(f(m).resize((192, 192), 0), (10 + k * 202, 5 + j * 194)) for j, f in enumerate(FACES.values()) for k, m in enumerate(MOODS)]; s.save(pal.__file__.replace("Tools", "ArtSource").replace("palette.py", "sheet_faces.png"))
