"""Textures, card faces and UI sprites. Drawn at 3x and scaled down."""
import io, math, random
import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter
from kit import *

FONT = str(ASSETS / "Fonts/LilitaOne-Regular.ttf")
BODY = str(ROOT.parents[1] / "Funke-Runtime/FunkeAssets/Fonts/Rubik-Variable.ttf")
INK, PLUM, MUSTARD, TOMATO, TEAL, CREAM, SLATE = "#1d1426", "#6b3f86", "#f2b134", "#e2533a", "#2fa79b", "#fbefd5", "#4b6c9e"


def body(size, weight=600):
    f = ImageFont.truetype(BODY, size)
    f.set_variation_by_axes([weight])
    return f


def png(img):
    b = io.BytesIO(); img.save(b, "PNG", optimize=True); return b.getvalue()


# ── tiling surfaces ─────────────────────────────────────────────────────────
def normal_from(h, strength):
    dx, dy = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) * strength, (np.roll(h, -1, 0) - np.roll(h, 1, 0)) * strength
    n = np.dstack([-dx, dy, np.ones_like(h)]); n /= np.linalg.norm(n, axis=2, keepdims=True)
    return Image.fromarray(((n * .5 + .5) * 255).astype("uint8"))


def fbm(size, seed, base=4, octaves=5):
    rng = np.random.default_rng(seed); out = np.zeros((size, size)); amp = 1
    for o in range(octaves):
        n = base * 2 ** o; g = rng.random((n, n)); c = np.arange(size) / size * n; i = c.astype(int); f = c - i; f = f * f * (3 - 2 * f)
        a, b = g[np.ix_(i % n, i % n)], g[np.ix_(i % n, (i + 1) % n)]; d, e = g[np.ix_((i + 1) % n, i % n)], g[np.ix_((i + 1) % n, (i + 1) % n)]
        fx, fy = f[None, :], f[:, None]
        out += amp * ((a * (1 - fx) + b * fx) * (1 - fy) + (d * (1 - fx) + e * fx) * fy); amp *= .5
    return (out - out.min()) / (out.max() - out.min())


def surface(name, h, tint, dark, light, strength):
    d, l = (np.array([int(c[i:i + 2], 16) for i in (1, 3, 5)], float) for c in (dark, light))
    k = np.clip(h * .72 + tint * .28, 0, 1)[..., None]
    asset(f"Textures/{name}.png", png(Image.fromarray((d * (1 - k) + l * k).astype("uint8"))), {"import": {"filter": "Trilinear", "wrapU": "Repeat", "wrapV": "Repeat"}})
    asset(f"Textures/{name}_n.png", png(normal_from(h, strength)), {"import": {"filter": "Trilinear", "wrapU": "Repeat", "wrapV": "Repeat"}})


def bricks(size=512, rows=6, cols=3):
    y, x = np.mgrid[0:size, 0:size] / size; w = (fbm(size, 1) - .5) * .02; rng = np.random.default_rng(2)
    r = ((y + w) * rows) % rows; ri = r.astype(int); shift = np.array([.0, .5, .2, .7, .1, .6])[ri % 6]
    c = ((x + w) * cols + shift) % cols; ci = c.astype(int)
    fx, fy = c - ci, r - ri
    edge = np.minimum(np.minimum(fx, 1 - fx) / cols, np.minimum(fy, 1 - fy) / rows) * rows * 2
    h = np.clip(edge * 3.4, 0, 1) ** .6 * .8 + fbm(size, 3, 8) * .2
    return h, rng.random((rows, cols))[ri, ci]


def cobbles(size=512, n=7):
    rng = np.random.default_rng(6); y, x = np.mgrid[0:size, 0:size] / size * n
    d1 = np.full((size, size), 9.0); d2 = d1.copy(); idx = np.zeros((size, size))
    for j in range(n):
        for i in range(n):
            px, py = i + .5 + rng.uniform(-.3, .3) + (.5 if j % 2 else 0), j + .5 + rng.uniform(-.24, .24); v = rng.random()
            dx = np.abs(x - px % n); dx = np.minimum(dx, n - dx); dy = np.abs(y - py); dy = np.minimum(dy, n - dy)
            d = np.sqrt(dx * dx + dy * dy); closer = d < d1
            d2 = np.where(closer, d1, np.minimum(d2, d)); idx = np.where(closer, v, idx); d1 = np.where(closer, d, d1)
    return np.clip((d2 - d1) * 3.0, 0, 1) ** .55 * .85 + fbm(size, 9, 8) * .15, idx


def planks(size=512, n=4):
    y, x = np.mgrid[0:size, 0:size] / size; g = fbm(size, 12, 4)
    grain = .5 + .5 * np.sin((x * 26 + g * 5 + np.sin(y * 6.283) * .3) * 6.283 / 2)
    c = x * n; f = c - c.astype(int)
    return np.clip(np.minimum(f, 1 - f) * 22, 0, 1) * .55 + grain * .3 + g * .15, np.random.default_rng(1).random(n)[c.astype(int) % n]


# ── card faces ──────────────────────────────────────────────────────────────
S = 3
class Pen:
    """Draws in 260x360 card units with an ink outline."""
    def __init__(s, w, h, bg=(0, 0, 0, 0)): s.im = Image.new("RGBA", (w * S, h * S), bg); s.d = ImageDraw.Draw(s.im)
    def k(s, p): return [(x * S, y * S) for x, y in p]
    def poly(s, p, fill, w=5):
        s.d.polygon(s.k(p), fill=fill)
        if w: s.d.line(s.k(list(p) + [p[0], p[1]]), fill=INK, width=w * S, joint="curve")
    def oval(s, cx, cy, rx, ry, fill, w=5):
        s.poly([(cx + rx * math.cos(a / 40 * math.pi), cy + ry * math.sin(a / 40 * math.pi)) for a in range(80)], fill, w)
    def line(s, p, fill, w):
        s.d.line(s.k(p), fill=fill, width=int(w * S), joint="curve")
        for x, y in (p[0], p[-1]): s.d.ellipse([(x - w / 2) * S, (y - w / 2) * S, (x + w / 2) * S, (y + w / 2) * S], fill=fill)
    def bar(s, p, fill, w): s.line(p, INK, w + 9); s.line(p, fill, w)
    def rect(s, x0, y0, x1, y1, r, fill, w=5): s.d.rounded_rectangle([x0 * S, y0 * S, x1 * S, y1 * S], r * S, fill=fill, outline=INK if w else None, width=w * S)
    def text(s, x, y, t, f, fill, stroke=0, anchor="mm"): s.d.text((x * S, y * S), t, font=f, fill=fill, stroke_width=stroke * S, stroke_fill=INK, anchor=anchor, align="center")
    def eyes(s, x, y, r=11, gap=30, look=(2, 2)):
        for e in (-1, 1): s.oval(x + e * gap / 2, y, r, r, "white", 4); s.oval(x + e * gap / 2 + look[0], y + look[1], r * .42, r * .42, INK, 0)
    def done(s): return s.im.resize((s.im.width // S, s.im.height // S), Image.LANCZOS)


def star_pts(cx, cy, R, k=.5, n=5, rot=-90): return [(cx + (R if i % 2 == 0 else R * k) * math.cos(math.radians(rot + 180 * i / n)), cy + (R if i % 2 == 0 else R * k) * math.sin(math.radians(rot + 180 * i / n))) for i in range(2 * n)]


def mustard(p):
    p.poly([(96, 210), (90, 120), (108, 98), (152, 98), (170, 120), (164, 210)], MUSTARD); p.poly([(112, 98), (122, 62), (138, 62), (148, 98)], TOMATO)
    p.rect(100, 136, 160, 180, 8, CREAM); p.eyes(130, 152, 9, 26); p.line([(120, 170), (130, 174), (140, 170)], INK, 4)
    for x, y in ((66, 92), (196, 84), (60, 140), (202, 138)): p.poly([(x, y - 14), (x + 9, y + 4), (x, y + 13), (x - 9, y + 4)], TOMATO, 4)
def fizz(p):
    p.poly([(98, 212), (98, 128), (118, 104), (118, 80), (142, 80), (142, 104), (162, 128), (162, 212)], "#7fd3e8"); p.rect(98, 142, 162, 184, 2, CREAM); p.poly(star_pts(130, 163, 17), TOMATO, 3)
    for x, y, r in ((130, 62, 16), (108, 54, 11), (152, 50, 12), (128, 40, 10), (86, 78, 7), (176, 74, 8)): p.oval(x, y, r, r, "white", 4)
def potdrum(p):
    p.poly([(80, 128), (180, 128), (172, 204), (88, 204)], "#9aa7bd"); p.oval(130, 128, 50, 14, "#c8d2e2"); p.bar([(84, 58), (124, 116)], "#d59a5b", 9); p.bar([(182, 62), (140, 116)], "#d59a5b", 9)
    p.eyes(130, 160, 10, 32, (0, -3)); p.oval(130, 184, 11, 7, INK, 0)
    for a in (-60, -90, -120): p.line([(130 + 62 * math.cos(math.radians(a)), 106 + 50 * math.sin(math.radians(a))), (130 + 80 * math.cos(math.radians(a)), 106 + 66 * math.sin(math.radians(a)))], INK, 5)
def sock(p):
    p.poly([(104, 54), (158, 54), (158, 146), (196, 168), (202, 196), (180, 212), (134, 200), (104, 172)], TEAL)
    for y in (76, 100, 124): p.poly([(104, y), (158, y), (158, y + 11), (104, y + 11)], CREAM, 0)
    p.poly([(104, 54), (158, 54), (158, 146), (196, 168), (202, 196), (180, 212), (134, 200), (104, 172)], None); p.rect(98, 44, 164, 66, 7, MUSTARD); p.poly(star_pts(78, 84, 16), MUSTARD, 4); p.poly(star_pts(188, 108, 12), MUSTARD, 4)
def cheese(p):
    p.poly([(66, 196), (74, 136), (182, 96), (200, 128), (196, 196)], "#ffd65a"); p.poly([(66, 196), (74, 136), (200, 128), (196, 196)], MUSTARD)
    for x, y, r in ((98, 176, 9), (176, 150, 10), (166, 182, 6)): p.oval(x, y, r, r, "#c98518", 4)
    p.eyes(134, 154, 9, 24, (0, 3))
    for x in (92, 130, 168): p.line([(x, 88), (x - 7, 76), (x + 6, 64), (x - 3, 50)], "#8ac24a", 7)
def smoke(p):
    for x, y, r in ((92, 176, 34), (168, 180, 32), (130, 162, 40), (102, 126, 28), (158, 124, 30), (130, 94, 26)): p.oval(x, y, r, r, "#c9bfd6", 5)
    for x, y, r in ((92, 176, 31), (168, 180, 29), (130, 162, 38), (102, 126, 25), (158, 124, 27), (130, 94, 23)): p.oval(x, y, r, r, "#c9bfd6", 0)
    p.eyes(130, 138, 11, 32, (5, 0)); p.bar([(108, 206), (100, 220)], "#8a5a34", 8); p.bar([(148, 206), (162, 220)], "#8a5a34", 8)
def garlic(p):
    p.poly([(130, 48), (138, 90), (176, 126), (184, 166), (160, 202), (130, 208), (100, 202), (76, 166), (84, 126), (122, 90)], "#f3e6f2")
    p.line([(130, 88), (112, 140), (116, 200)], "#b79ac2", 4); p.line([(130, 88), (148, 140), (144, 200)], "#b79ac2", 4); p.eyes(130, 146, 11, 30, (0, 3))
    p.line([(108, 128), (124, 137)], INK, 5); p.line([(152, 128), (136, 137)], INK, 5); p.poly([(114, 170), (146, 170), (138, 184), (122, 184)], TOMATO, 4)
def alarm(p):
    p.oval(96, 78, 20, 16, MUSTARD); p.oval(164, 78, 20, 16, MUSTARD); p.bar([(98, 190), (88, 208)], TOMATO, 9); p.bar([(162, 190), (172, 208)], TOMATO, 9)
    p.oval(130, 138, 58, 58, TOMATO); p.oval(130, 138, 43, 43, CREAM); p.line([(130, 138), (130, 108)], INK, 6); p.line([(130, 138), (152, 148)], INK, 6); p.oval(130, 138, 6, 6, INK, 0)
    for s in (-1, 1): p.line([(130 + s * 74, 112), (130 + s * 86, 104)], INK, 5); p.line([(130 + s * 76, 134), (130 + s * 92, 134)], INK, 5)
def sieve(p):
    p.poly([(74, 142)] + [(130 - 56 * math.cos(a), 142 - 62 * math.sin(a)) for a in np.linspace(0, math.pi, 20)] + [(186, 142)], "#c8d2e2")
    for r, n in ((22, 5), (42, 8)):
        for i in range(n): a = math.pi * (i + .5) / n; p.oval(130 - r * math.cos(a), 138 - r * math.sin(a), 4, 4, INK, 0)
    p.rect(64, 138, 196, 158, 9, "#9aa7bd"); p.bar([(56, 148), (44, 148)], "#9aa7bd", 8); p.bar([(204, 148), (216, 148)], "#9aa7bd", 8)
def flowerpot(p):
    p.poly([(94, 118), (166, 118), (182, 194), (78, 194)], "#c9683c"); p.rect(68, 188, 192, 210, 6, "#e07f4c")
    for a, L in ((-120, 44), (-90, 58), (-60, 44)): x, y = 130 + L * math.cos(math.radians(a)), 118 + L * math.sin(math.radians(a)); p.line([(130, 118), (x, y)], INK, 11); p.line([(130, 118), (x, y)], "#5fae4e", 5); p.oval(x, y, 12, 12, TOMATO, 4); p.oval(x, y, 4, 4, MUSTARD, 0)
    p.eyes(130, 152, 10, 30)
def candle(p):
    p.poly([(70, 200), (70, 150), (92, 172), (111, 144), (130, 172), (149, 144), (168, 172), (190, 150), (190, 200)], MUSTARD); p.rect(66, 194, 194, 212, 7, "#d8932a")
    for x, h in ((92, 118), (130, 98), (168, 118)): p.rect(x - 9, h, x + 9, 168, 4, CREAM); p.poly([(x, h - 40), (x + 13, h - 14), (x, h - 2), (x - 13, h - 14)], TOMATO, 4); p.oval(x, h - 13, 5, 7, "#ffe27a", 0)
def brush(p):
    p.bar([(82, 206), (150, 112)], CREAM, 13); p.oval(162, 92, 32, 32, "#8fd0ef")
    for i in range(16): a = i * math.pi / 8; p.line([(162 + 24 * math.cos(a), 92 + 24 * math.sin(a)), (162 + 42 * math.cos(a), 92 + 42 * math.sin(a))], INK, 7); p.line([(162 + 24 * math.cos(a), 92 + 24 * math.sin(a)), (162 + 40 * math.cos(a), 92 + 40 * math.sin(a))], "#8fd0ef", 3)
    p.eyes(162, 92, 9, 24)
def pin(p): p.bar([(64, 206), (196, 74)], "#b9763a", 12); p.bar([(92, 178), (168, 102)], "#e6b071", 38); p.line([(104, 154), (156, 102)], "#f5d3a0", 7)
def fork(p):
    p.bar([(76, 212), (144, 118)], "#c8d2e2", 12); p.poly([(120, 122), (150, 146), (174, 128), (200, 84), (190, 78), (166, 110), (184, 66), (173, 60), (150, 100), (164, 52), (153, 48), (128, 88)], "#c8d2e2")
def pillow(p):
    p.poly([(66, 84), (100, 94), (160, 94), (194, 84), (186, 130), (194, 204), (160, 194), (100, 194), (66, 204), (74, 144)], "#f0a7bd"); p.line([(84, 104), (176, 184)], "#d97a97", 5); p.line([(176, 104), (84, 184)], "#d97a97", 5)
    p.oval(130, 144, 9, 9, MUSTARD, 4); p.line([(100, 88), (92, 62)], INK, 6); p.line([(160, 88), (168, 62)], INK, 6)
def lid(p): p.oval(130, 144, 66, 62, "#9aa7bd"); p.oval(130, 144, 48, 45, "#c8d2e2", 4); p.oval(130, 144, 16, 15, INK, 0); p.oval(130, 141, 13, 12, TOMATO, 4); p.line([(98, 122), (112, 108)], "white", 7)
def rocket(p):
    for x in (100, 160):
        p.poly([(x - 14, 188), (x + 14, 188), (x + 6, 226), (x, 212), (x - 8, 222)], MUSTARD, 4); p.poly([(x - 20, 188), (x - 20, 104), (x, 66), (x + 20, 104), (x + 20, 188)], "#c98d5a"); p.rect(x - 23, 112, x + 23, 124, 3, "#9aa7bd", 4); p.rect(x - 23, 164, x + 23, 176, 3, "#9aa7bd", 4)
    p.rect(112, 134, 148, 152, 4, TOMATO)


CARDS = [  # file, title, badge, text, colour, art
    ("Senf", "Scharfer Senf", "+2", "Brennt. Hilft trotzdem.", MUSTARD, mustard), ("Brause", "Brausebombe", "+3", "Schütteln, zielen, jubeln.", MUSTARD, fizz),
    ("Topf", "Topfgetrommel", "+4", "Das weckt sogar Mut auf.", MUSTARD, potdrum), ("Socke", "Glückssocke", "W", "Dein Würfel rollt noch mal.", TEAL, sock),
    ("Kaese", "Stinkekäse", "-3", "Schwächt jedes Monster.", TEAL, cheese), ("Rauch", "Rauchbohne", "!", "Sicher weg, keine Strafe.", TEAL, smoke),
    ("Knoblauch", "Wutknoblauch", "M+3", "Macht Monster stärker.", PLUM, garlic), ("Wecker", "Weckerterror", "M+2", "Nichts hassen sie mehr.", PLUM, alarm),
    ("Sieb", "Nudelsieb", "1", "Kopf. Gut durchlüftet.", SLATE, sieve), ("Blumentopf", "Blumentopfhelm", "2", "Kopf. Bitte täglich gießen.", SLATE, flowerpot), ("Kerzen", "Kerzenkrone", "3", "Kopf. Nicht nicken!", SLATE, candle),
    ("Buerste", "Klobürste", "1", "Hand. Fragt nicht.", SLATE, brush), ("Holz", "Nudelholz", "2", "Hand. Omas Bestes.", SLATE, pin), ("Gabel", "Riesengabel", "3", "Hand. Piekst royal.", SLATE, fork),
    ("Kissen", "Kissenpanzer", "1", "Rücken. Weich, aber stolz.", SLATE, pillow), ("Deckel", "Deckelschild", "2", "Rücken. Dong!", SLATE, lid), ("Rakete", "Rohrraketen", "3", "Rücken. Ohne Garantie.", SLATE, rocket),
]


def wrap(t, f, width):
    lines = [""]
    for w in t.split():
        if f.getlength((lines[-1] + " " + w).strip()) > width * S and lines[-1]: lines.append(w)
        else: lines[-1] = (lines[-1] + " " + w).strip()
    return "\n".join(lines)


def card(title, badge, text, colour, art):
    p = Pen(260, 360); p.rect(3, 3, 257, 357, 24, CREAM, 6); p.rect(15, 15, 245, 238, 15, colour, 5)
    ray = Pen(260, 360); c = Image.new("L", ray.im.size, 0); cd = ImageDraw.Draw(c); cd.rounded_rectangle([18 * S, 18 * S, 242 * S, 235 * S], 12 * S, fill=46)
    for i in range(0, 24, 2): a, b = i * math.pi / 12, (i + 1) * math.pi / 12; ray.poly([(130, 138), (130 + 300 * math.cos(a), 138 + 300 * math.sin(a)), (130 + 300 * math.cos(b), 138 + 300 * math.sin(b))], "white", 0)
    p.im.paste(ray.im, (0, 0), Image.composite(c, Image.new("L", c.size, 0), ray.im.getchannel("A")))
    art(p)
    f = ImageFont.truetype(FONT, 30 * S)
    while f.getlength(title) > 226 * S: f = ImageFont.truetype(FONT, f.size - 3)
    p.text(130, 264, title, f, INK)
    p.text(130, 313, wrap(text, body(21 * S), 212), body(21 * S), "#51405e")
    if badge != "!":
        t = {"W": "W6"}.get(badge, badge if badge[0] in "+-M" else "+" + badge); r = 33 if len(t) < 3 else 40
        p.oval(42, 42, r, 31, "white", 6); p.text(42, 43, t.replace("-", "–"), ImageFont.truetype(FONT, (34 if len(t) < 3 else 29) * S), colour if colour != MUSTARD else "#b8720b")
    return p.done()


def portraits():
    out = {}
    p = Pen(128, 128); p.oval(64, 64, 58, 58, MUSTARD, 6); p.oval(64, 76, 34, 32, "#f3c19a"); p.rect(36, 34, 92, 54, 5, "white"); [p.oval(x, 26, 16, 14, "white", 5) for x in (46, 82, 64)]; p.rect(40, 26, 88, 48, 3, "white", 0); p.eyes(64, 74, 8, 26); p.line([(54, 94), (64, 99), (74, 94)], INK, 5); out["Pola"] = p
    p = Pen(128, 128); p.oval(64, 64, 58, 58, "#5b8fd0", 6); p.oval(64, 80, 32, 30, "#e2a87c"); p.poly([(32, 72), (40, 22), (88, 22), (96, 72)], "#a9b6ca"); p.rect(26, 64, 102, 76, 5, "#c8d2e2"); p.eyes(64, 86, 8, 26); p.line([(52, 102), (76, 102)], INK, 9); out["Ede"] = p
    p = Pen(128, 128); p.oval(64, 64, 58, 58, "#58a65c", 6); p.oval(64, 84, 34, 28, "#a6d37c"); p.poly([(18, 66), (26, 40), (46, 22), (82, 22), (102, 40), (110, 66)], TOMATO); [p.oval(x, y, r, r, CREAM, 0) for x, y, r in ((44, 46, 8), (70, 36, 7), (90, 54, 7))]; p.eyes(64, 82, 9, 28); p.line([(50, 99), (64, 104), (78, 99)], INK, 5); out["Mox"] = p
    return {k: v.done() for k, v in out.items()}


def logo():
    p = Pen(900, 300); random.seed(1)
    def word(t, cy, size, fill, amp):
        f = ImageFont.truetype(FONT, size * S); w = sum(f.getlength(c) for c in t) / S; x = 450 - w / 2
        for i, c in enumerate(t):
            cw = f.getlength(c) / S; g = Image.new("RGBA", (int(cw * S * 2), size * S * 2)); d = ImageDraw.Draw(g); m = (g.width // 2, g.height // 2)
            for dy in (10, 0): d.text((m[0], m[1] + dy * S), c, font=f, fill=INK, stroke_width=11 * S, stroke_fill=INK, anchor="mm")
            d.text(m, c, font=f, fill=fill, anchor="mm"); g = g.rotate([5, -4, 3, -5, 4, -3][i % 6], Image.BICUBIC)
            u = (x + cw / 2 - 450) / (w / 2); p.im.alpha_composite(g, (int((x + cw / 2) * S - m[0]), int((cy + amp * u * u) * S - m[1]))); x += cw
    word("KELLER", 84, 128, MUSTARD, 12); word("KRAWALL", 200, 150, "#ff6f52", 14)
    return p.done()


def main():
    surface("Wall", *bricks(), "#2b2138", "#8f7a92", 5); surface("Floor", *cobbles(), "#1f1a2c", "#8a7a86", 6); surface("Wood", *planks(), "#3a1f14", "#b8733a", 2.5)
    for file, title, badge, text, colour, art in CARDS: asset(f"Textures/Cards/{file}.png", png(card(title, badge, text, colour, art)))
    p = Pen(260, 360); p.rect(3, 3, 257, 357, 24, CREAM, 6); p.rect(15, 15, 245, 345, 15, PLUM, 5); p.poly(star_pts(130, 180, 84), MUSTARD, 7); p.eyes(130, 176, 15, 42); asset("Textures/Cards/Back.png", png(p.done()))
    for n, im in portraits().items(): asset(f"Textures/UI/{n}.png", png(im))
    asset("Textures/UI/Logo.png", png(logo()))
    p = Pen(64, 64); p.rect(2, 2, 62, 62, 18, "white", 0); asset("Textures/UI/Panel.png", png(p.done()))
    p = Pen(96, 96); p.rect(0, 0, 96, 96, 26, INK, 0); p.rect(6, 6, 90, 88, 20, "#b9b9c4", 0); p.rect(6, 6, 90, 78, 20, "white", 0); asset("Textures/UI/Button.png", png(p.done()))
    for n, c in (("Star", MUSTARD), ("StarOff", "#54436a")): p = Pen(64, 64); p.poly(star_pts(32, 34, 27, .54), c, 5); asset(f"Textures/UI/{n}.png", png(p.done()))
    p = Pen(48, 64); p.rect(12, 14, 36, 54, 6, "#ffcf55", 5); p.rect(8, 50, 40, 60, 3, "#8a5a34", 4); p.rect(14, 5, 34, 15, 3, "#8a5a34", 4); asset("Textures/UI/Lamp.png", png(p.done()))
    for n, on in (("SoundOn", True), ("SoundOff", False)):
        p = Pen(64, 64); p.poly([(8, 24), (20, 24), (34, 11), (34, 53), (20, 40), (8, 40)], "white", 4)
        if on: [p.line([(32 + r * math.cos(a), 32 + r * math.sin(a)) for a in np.linspace(-.75, .75, 9)], "white", 5) for r in (13, 23)]
        else: p.line([(42, 24), (57, 40)], "#ff9a86", 6); p.line([(57, 24), (42, 40)], "#ff9a86", 6)
        asset(f"Textures/UI/{n}.png", png(p.done()))
    y, x = np.mgrid[-1:1:96j, -1:1:96j]; d = np.hypot(x, y); a = np.clip((1 - np.abs(d - .84) / .12), 0, 1) * .9 + (d < .84) * .14 + np.clip(1 - np.hypot(x + .38, y + .40) / .2, 0, 1) * .9
    asset("Textures/UI/Bubble.png", png(Image.fromarray(np.dstack([np.full((96, 96, 3), 255), np.clip(a, 0, 1) * 255]).astype("uint8"))))
    y, x = np.mgrid[-1:1:128j, -1:1:128j]; a = np.clip(1 - np.hypot(x, y), 0, 1) ** 1.6; asset("Textures/UI/Glow.png", png(Image.fromarray(np.dstack([np.full((128, 128, 3), 255), a * 255]).astype("uint8"))))
    print("art ok")


if __name__ == "__main__":
    main()
