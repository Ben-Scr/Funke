"""The buildings. -Y is the front. blender --background --python Tools/blender_town.py"""
import sys; sys.path.insert(0, str(__import__("pathlib").Path(__file__).resolve().parent))
from pix import *
B, BD, BL, BX = "paint", "paint_d", "paint_l", "paint_x"; G = random.Random(4)

def on(m, side, w, d):
    """Turns the helpers below to one wall of a w x d house: 0 front, 1 right, 2 back, 3 left. Returns the width of that wall and its distance from the middle."""
    m.at = Matrix.Rotation(side * math.pi / 2, 4, "Z"); return (w, d / 2) if side % 2 == 0 else (d, w / 2)
def window(m, x, y, z, w=1.2, h=1.1, frame="white", sill=True, glass="win", bars=1):
    m.b(x, -y - .02, z - .1, w + .24, .1, h + .22, frame); m.b(x, -y - .05, z, w, .1, h, glass)
    m.solid([(x - w * .32, -y - .115, z + .1), (x - w * .32 + .16, -y - .115, z + .1), (x - w * .32 + .16, -y - .09, z + .1), (x - w * .32, -y - .09, z + .1)], [(x + w * .05, -y - .115, z + h - .1), (x + w * .05 + .16, -y - .115, z + h - .1), (x + w * .05 + .16, -y - .09, z + h - .1), (x + w * .05, -y - .09, z + h - .1)], "win_l")
    for k in range(bars): m.b(x + (k + 1) * w / (bars + 1) - w / 2, -y - .07, z, .08, .12, h, frame)
    if sill: m.b(x, -y - .12, z - .2, w + .4, .26, .1, frame)
def door(m, x, y, mat="teal", w=1.0, h=2.1, step=True, frame="white"):
    m.b(x, -y - .02, 0, w + .28, .12, h + .14, frame); m.b(x, -y - .06, .06, w, .1, h - .06, mat); m.b(x, -y - .11, 1.2, w * .6, .06, .6, "win"); m.b(x + w * .34, -y - .12, 1.0, .1, .08, .1, "gold")
    if step: m.b(x, -y - .6, 0, w + .7, 1.1, .16, "concrete")
def walls(m, w, d, h, mat=B, line=BD, step=.45, base="concrete_d"):
    m.b(0, 0, 0, w, d, h, mat); m.b(0, 0, 0, w + .1, d + .1, .22, base); z = .22 + step
    while z < h - .2: m.b(0, 0, z, w + .03, d + .03, .075, line); z += step
    for sx in (-1, 1): [m.b(sx * (w / 2 - .04), sy * (d / 2 - .04), .2, .18, .18, h - .2, "white") for sy in (-1, 1)]
def hip(m, w, d, z, rise, over=.55, a="roof_r", b="roof_rd", x=0., y=0., courses=None, flat=0.):
    """Hip roof in courses. flat: length of the ridge that is left when the short side is closed."""
    W, D = w / 2 + over, d / 2 + over; n = courses or max(3, int(D / .42)); run = min(W, D) - .12
    m.b(x, y, z - .1, W * 2 + .08, D * 2 + .08, .16, "white")
    for k in range(n):
        u, v = run * k / n, run * (k + 1) / n; z0, z1 = z + .06 + rise * k / n, z + .06 + rise * (k + 1) / n
        m.frustum(x - W + u, x + W - u, y - D + u, y + D - u, z0, x - W + v, x + W - v, y - D + v, y + D - v, z1, a if k % 2 else b, a)
    for _ in range(int(w * d / 5)):                                     # a few darker tiles
        s = G.choice((0, 1)); k = G.randrange(n - 1); u = run * (k + .5) / n; q = z + .06 + rise * (k + .5) / n; L = (W if s == 0 else D) - u - .5; p = G.uniform(-L, L); e = G.choice((-1, 1)); M = m.at; m.at = M @ Matrix.Translation((x, y, 0)) @ Matrix.Rotation(s * math.pi / 2, 4, "Z"); m.b(p, e * ((D if s == 0 else W) - u), q - .06, .45, .3, .12, b if k % 2 else a); m.at = M
def gable(m, w, d, z, rise, over=.5, a="roof_n", b="roof_nd", wall=B, x=0., y=0., turn=False, trim="white"):
    """Gable roof, ridge from left to right, or from front to back with turn."""
    M = m.at
    if turn: m.at = M @ Matrix.Translation((x, y, 0)) @ Matrix.Rotation(math.pi / 2, 4, "Z"); w, d = d, w; x = y = 0
    W, D = w / 2 + over, d / 2 + over; n = max(3, int(D / .42)); t = .14
    m.solid([(x - w / 2, y - d / 2, z - .05), (x + w / 2, y - d / 2, z - .05), (x + w / 2, y + d / 2, z - .05), (x - w / 2, y + d / 2, z - .05)], [(x - w / 2, y - .02, z + rise * d / 2 / D), (x + w / 2, y - .02, z + rise * d / 2 / D), (x + w / 2, y + .02, z + rise * d / 2 / D), (x - w / 2, y + .02, z + rise * d / 2 / D)], wall)
    for s in (-1, 1):
        for k in range(n):
            u, v = k / n, (k + 1) / n; y0, y1 = s * D * (1 - u), s * D * (1 - v); z0, z1 = z + rise * u - .12, z + rise * v - .12; e = .05 if k == 0 else 0
            m.solid([(x - W, y + y0, z0), (x + W, y + y0, z0), (x + W, y + y1, z1), (x - W, y + y1, z1)][::-s], [(x - W, y + y0, z0 + t + .05), (x + W, y + y0, z0 + t + .05), (x + W, y + y1, z1 + t), (x - W, y + y1, z1 + t)][::-s], a if k % 2 else b)
        for g in (-1, 1): m.solid([(x + g * (W + .04) - .06, y + s * D, z - .22), (x + g * (W + .04) + .06, y + s * D, z - .22), (x + g * (W + .04) + .06, y, z + rise - .22), (x + g * (W + .04) - .06, y, z + rise - .22)], [(x + g * (W + .04) - .06, y + s * D, z + .02), (x + g * (W + .04) + .06, y + s * D, z + .02), (x + g * (W + .04) + .06, y, z + rise + .03), (x + g * (W + .04) - .06, y, z + rise + .03)], trim)
    m.b(x, y, z + rise - .02, W * 2 + .04, .3, .14, b); m.at = M
def conditioner(m, x, y, z, s=1.): m.b(x, y, z, 1.3 * s, 1.1 * s, .8 * s, "grey1"); m.disc(x, y, z + .8 * s, .42 * s, .05, "grey3", "grey5", 10); m.b(x, y - .56 * s, z + .15, 1. * s, .06, .5 * s, "grey3")
def vent(m, x, y, z, h=.7): m.disc(x, y, z, .16, h, "grey2", "grey4", 8); m.disc(x, y, z + h, .26, .12, "grey3", n=8)
def awning(m, x, y, z, w, out, drop, mats, stripe=.45):
    n = max(2, round(w / stripe)); s = w / n
    for k in range(n):
        a, b_ = x - w / 2 + k * s, x - w / 2 + (k + 1) * s; m.solid([(a, -y - out, z - drop), (b_, -y - out, z - drop), (b_, -y, z), (a, -y, z)], [(a, -y - out, z - drop + .1), (b_, -y - out, z - drop + .1), (b_, -y, z + .1), (a, -y, z + .1)], mats[k % len(mats)]); m.b((a + b_) / 2, -y - out - .02, z - drop - .16, s, .08, .24, mats[k % len(mats)])
def flat_roof(m, w, d, h, edge="white", top="tar", rim=.45):
    line = dict(tar="tar_l", concrete_d="concrete", walk_d="walk", tin_d="tin", grey4="grey3", roof_gd="roof_g").get(top, "tar_l")
    m.b(0, 0, h - .05, w + .3, d + .3, .12, edge); m.b(0, 0, h, w - .3, d - .3, .12, top)
    for sx in (-1, 1): m.b(sx * (w / 2), 0, h, .3, d + .3, rim, edge); m.b(0, sx * (d / 2), h, w + .3, .3, rim, edge)
    for k in range(1, int(w / 4) + 1): m.b(-w / 2 + k * w / (int(w / 4) + 1), 0, h + .1, .09, d - .4, .035, line)

def diner():
    m = P(); w, d, h = 17, 11, 3.9; m.b(0, 0, 0, w, d, h, B); m.b(0, 0, 0, w + .12, d + .12, .5, "white"); [m.b(0, 0, .62 + k * .16, w + .06, d + .06, .08, "chrome") for k in range(2)]; m.b(0, 0, h - .62, w + .1, d + .1, .3, "teal"); flat_roof(m, w, d, h, "white", "tar", .5)
    for x in (-6.6, -3.9, 3.9, 6.6): window(m, x, d / 2, 1.05, 2.3, 1.9, "chrome", False, "win_shop", 2)
    for x in (-.65, .65): door(m, x, d / 2, "red", 1.15, 2.4, False, "chrome")
    m.b(0, -d / 2 - 1.1, 0, 4.2, 2.1, .14, "concrete"); m.b(0, -d / 2 - 1.2, 3.0, 5.2, 2.6, .22, "white", "red"); m.b(0, -d / 2 - 2.5, 2.96, 5.3, .1, .3, "red"); [m.rod((s * 2.3, -d / 2 - 2.3, 0), (s * 2.3, -d / 2 - 2.3, 3.0), .09, "chrome") for s in (-1, 1)]
    for s, n in ((1, 3), (3, 3)):
        W, y = on(m, s, w, d); [window(m, (k - 1) * 3.2, y, 1.05, 2.1, 1.9, "chrome", False, "win_shop", 1) for k in range(n)]
    W, y = on(m, 2, w, d); door(m, 5, y, "grey4", 1.1, 2.2, False, "grey2"); window(m, -2, y, 1.6, 1.4, .8); m.b(-6, -y - .6, 0, 1.7, 1.1, 1.5, "steel"); on(m, 0, w, d)
    # the sign on the roof
    m.b(0, -d / 2 + 1.0, h + .4, 11.8, .34, 2.3, "teal_d"); m.b(0, -d / 2 + .82, h + .55, 11.4, .1, 2.0, "teal"); m.letters("PELICAN", 0, h + 1.06, -d / 2 + .77, "neon_w", .19, .12); [m.b((k - 17.5) * .32, -d / 2 + .8, h + (.55 if q else 2.45), .1, .14, .1, "bulb") for k in range(36) for q in (0, 1)]
    for s in (-1, 1): m.rod((s * 4.6, -d / 2 + 1.1, h + .1), (s * 4.6, -d / 2 + 3.4, h + .1), .07, "steel_d"); m.rod((s * 4.6, -d / 2 + 3.4, h + .1), (s * 4.6, -d / 2 + 1.2, h + 2.3), .07, "steel_d")
    conditioner(m, -4.6, 2.2, h + .1, 1.35); conditioner(m, 3.6, 3.2, h + .1, 1.1); vent(m, .4, 3.4, h + .1, 1.0); vent(m, 6.6, .4, h + .1); m.b(-.8, .6, h + .1, 1.5, 1.5, .4, "grey2", "glass_l")
    m.b(6.9, -d / 2 - .5, 0, 1.0, .8, 1.9, "red"); m.b(6.9, -d / 2 - .92, 1.1, .7, .06, .5, "neon_w"); m.b(5.6, -d / 2 - .5, 0, 1.3, .8, 1.2, "white", "sky"); return m
def motel():
    m = P(); w, d, h = 30, 8.5, 3.3; walls(m, w, d, h, B, BD, .6); n = 6; s = w / n
    for k in range(n):
        x = -w / 2 + (k + .5) * s; door(m, x - 1.3, d / 2, ("teal", "red")[k % 2], 1.0, 2.1, False); window(m, x + .85, d / 2, .95, 1.7, 1.2); m.b(x + .85, -d / 2 - .2, .42, 1.0, .5, .42, "grey1"); m.letters(str(k + 1), x - .5, 1.75, -d / 2 - .03, "ink", .075, .05)
        W, y = on(m, 2, w, d); window(m, -x, y, 1.5, 1.0, .8, bars=0); on(m, 0, w, d)
    m.b(0, -d / 2 - 1.1, 0, w + .4, 2.2, .14, "concrete"); [m.b(-w / 2 + k * s, -d / 2 - 1.9, .14, .16, .16, h - .2, "white") for k in range(n + 1)]
    for s_ in (1, 3): W, y = on(m, s_, w, d); window(m, 0, y, 1.0, 1.6, 1.2); on(m, 0, w, d)
    m.at = Matrix.Translation((0, -.95, 0)); hip(m, w, d + 1.9, h + .1, 1.75, .5, "roof_r", "roof_rd"); m.at = Matrix.Identity(4); [vent(m, x, .8, h + 1.3, .8) for x in (-9, 0, 9)]; m.b(12.6, -d / 2 - .7, .14, .9, .8, 1.8, "blue"); m.b(12.6, -d / 2 - 1.12, .8, .6, .06, .9, "neon_b"); return m
def motel_sign():
    m = P(); [m.b(s * 1.5, 0, 0, .3, .3, 7.2, "white") for s in (-1, 1)]; m.b(0, 0, 5.0, 5.2, .5, 2.4, "teal_d"); m.b(0, 0, 5.1, 5.0, .6, 2.2, "teal"); m.letters("MOTEL", 0, 5.6, -.28, "neon_w", .15, .12); m.b(0, 0, 3.7, 4.2, .4, 1.1, "white"); m.letters("VACANCY", 0, 4.02, -.18, "red", .075, .08); m.b(2.9, 0, 5.4, .5, .4, 2.6, "red"); m.solid([(2.3, -.22, 7.8), (4.1, -.22, 7.8), (4.1, .22, 7.8), (2.3, .22, 7.8)], [(3.1, -.2, 8.9), (3.3, -.2, 8.9), (3.3, .2, 8.9), (3.1, .2, 8.9)], "red"); m.b(0, 0, 0, 4.4, 1.4, .5, "brick", "grass_d"); return m
def bait():
    m = P(); w, d, h = 8, 6.5, 3.1; walls(m, w, d, h, B, BD, .4); m.b(0, -d / 2 + .1, h, w + .3, .4, 1.3, "white"); m.b(0, -d / 2 - .08, h + .15, w - .2, .12, 1.0, "navy"); m.letters("BAIT", 0, h + .26, -d / 2 - .14, "butter", .11, .1); flat_roof(m, w, d, h, "white", "tar", .3)
    door(m, -2.4, d / 2, "butter", 1.1, 2.2); window(m, 1.2, d / 2, 1.0, 3.6, 1.4, "white", True, "win_shop", 2); awning(m, .6, d / 2 + .02, 2.95, 6.4, 1.4, .55, ("red", "white")); m.b(1.4, -d / 2 - .8, 0, 1.5, .9, .8, "wood", "sky"); m.b(3.2, -d / 2 - .8, 0, .9, .9, 1.3, "white", "red")
    for k, c in enumerate(("orange", "teal", "pink")): m.solid([(-w / 2 - .12 - k * .02, -1.2 + k * .8, .1), (-w / 2 - .3, -1.2 + k * .8, .1), (-w / 2 - .3, -.8 + k * .8, .1), (-w / 2 - .12, -.8 + k * .8, .1)], [(-w / 2 - .06, -1.1 + k * .8, 2.4), (-w / 2 - .16, -1.1 + k * .8, 2.4), (-w / 2 - .16, -.9 + k * .8, 2.4), (-w / 2 - .06, -.9 + k * .8, 2.4)], c)
    for s in (1, 2): W, y = on(m, s, w, d); window(m, .4, y, 1.1, 1.4, 1.1); on(m, 0, w, d)
    conditioner(m, 1.6, 1.2, h + .1, .9); vent(m, -2.2, 1.4, h + .1); return m
def garage():
    m = P(); w, d, h = 15, 10, 4.4; walls(m, w, d, h, B, BD, .5); flat_roof(m, w, d, h, "white", "tin", .4); [m.b(-w / 2 + .6 + k * .75, 0, h + .1, .09, d - .4, .05, "tin_d") for k in range(19)]
    for x in (-5, 0): m.b(x, -d / 2 - .03, 0, 4.2, .16, 3.5, "white"); m.b(x, -d / 2 - .06, 0, 3.7, .16, 3.2, "ink"); m.b(x, -d / 2 - .1, 2.5, 3.7, .2, .7, "grey1"); [m.b(x, -d / 2 - .21, 2.6 + k * .2, 3.7, .04, .05, "grey3") for k in range(3)]; m.b(x, -d / 2 + .2, 0, 3.4, .5, .3, "grey4"); m.b(x, -d / 2 - .7, 0, 4.4, 1.3, .06, "concrete")
    door(m, 3.7, d / 2, "orange", 1.0, 2.1); window(m, 5.8, d / 2, 1.0, 1.8, 1.4, "white", True, "win_shop"); m.b(0, -d / 2 - .1, 3.55, w, .12, .75, "white"); m.b(0, -d / 2 - .14, 3.6, w - .3, .12, .65, "red"); m.letters("TIRES & REPAIR", 0, 3.67, -d / 2 - .2, "white", .075, .1)
    for s, k in ((1, 2), (3, 2)): W, y = on(m, s, w, d); [window(m, (q - .5) * 4, y, 1.6, 1.8, 1.0) for q in range(k)]; on(m, 0, w, d)
    W, y = on(m, 2, w, d); [window(m, (q - 1) * 4.2, y, 1.8, 1.6, .9) for q in range(3)]; on(m, 0, w, d); conditioner(m, 4.6, 2.4, h + .1, 1.1); vent(m, -3, 2.6, h + .1); vent(m, 0, 2.6, h + .1)
    for z in range(4): m.disc(7.0 + .05 * (z % 2), -d / 2 - 1.0, z * .24, .42, .22, "tyre", "ink", 10)
    return m
def garage_door(m, x, y, w=2.9, h=2.3): m.b(x, -y - .03, 0, w + .3, .12, h + .16, "white"); m.b(x, -y - .06, 0, w, .12, h, "cream"); [m.b(x, -y - .13, .5 + k * .55, w, .04, .075, "walk_d") for k in range(3)]; [m.b(x + (k - 1.5) * w / 4, -y - .13, 1.75, .45, .04, .3, "win") for k in range(4)]
def house_hip():
    m = P(); w, d, h = 13, 9.5, 2.9; walls(m, w, d, h, B, BD, .42); garage_door(m, -w / 2 + 2.3, d / 2); door(m, .4, d / 2, "red"); window(m, 3.6, d / 2, .95, 2.2, 1.3, bars=2); [m.b(3.6 + s * 1.5, -d / 2 - .06, .85, .34, .1, 1.5, "teal_d") for s in (-1, 1)]
    for s, xs in ((1, (-2.4, 1.8)), (2, (-4, .2, 3.8)), (3, (0,))): W, y = on(m, s, w, d); [window(m, x, y, 1.0) for x in xs]; on(m, 0, w, d)
    hip(m, w, d, h, 2.1, .6, "roof_n", "roof_nd"); m.b(2.9, 1.2, h + .6, .9, .9, 2.0, "brick", "ink"); m.b(2.9, 1.2, h + 2.5, 1.1, 1.1, .16, "concrete"); vent(m, -3, 1.4, h + 1.0, .6)
    m.at = Matrix.Translation((.6, -d / 2 - .5, 0)); m.b(0, .1, h - .32, 2.6, 1.6, .14, "white", "roof_nd"); [m.b(s * 1.15, -.55, 0, .14, .14, h - .3, "white") for s in (-1, 1)]; m.at = Matrix.Identity(4); conditioner(m, w / 2 + .8, 2.6, 0, .8); return m
def house_gable():
    m = P(); w, d, h = 11, 9, 2.8; walls(m, w, d, h, B, BD, .42); door(m, -1.4, d / 2, "teal"); window(m, 1.9, d / 2, .95, 2.4, 1.3, bars=2); window(m, -4, d / 2, .95, 1.3, 1.3); [m.b(x + s * (ww / 2 + .3), -d / 2 - .06, .85, .32, .1, 1.5, "navy") for x, ww in ((1.9, 2.4), (-4, 1.3)) for s in (-1, 1)]
    for s, xs in ((1, (-2, 1.6)), (2, (-3.4, .4, 3.4)), (3, (-2, 1.8))): W, y = on(m, s, w, d); [window(m, x, y, 1.0) for x in xs]; [m.b(0, -y - .05, h + .6, .9, .1, .7, "white") if s in (1, 3) else None]; on(m, 0, w, d)
    gable(m, w, d, h, 2.5, .55, "roof_r", "roof_rd"); gable(m, 3.4, 2.2, h - .35, 1.0, .3, "roof_r", "roof_rd", "white", -1.4, -d / 2 - .6, True); [m.b(-1.4 + s * 1.5, -d / 2 - 1.55, .16, .16, .16, h - .5, "white") for s in (-1, 1)]; m.b(-1.4, -d / 2 - .95, 0, 3.6, 1.7, .16, "wood_l"); m.b(3.4, 2.2, h + .9, .8, .8, 1.9, "brick_d", "ink"); vent(m, -3.4, 1.8, h + 1.2, .5); conditioner(m, w / 2 + .8, 1.6, 0, .8); return m
def house_porch():
    m = P(); w, d, h = 12.5, 9, 3.0; m.at = Matrix.Translation((0, .9, 0)); D = d - 1.8; walls(m, w, D, h, B, BD, .42); y0 = .9
    door(m, .9, D / 2, "orange", step=False); window(m, -2.2, D / 2, .9, 1.9, 1.4, bars=1); window(m, 3.9, D / 2, .9, 1.9, 1.4, bars=1)
    for s, xs in ((1, (0,)), (2, (-3.8, 0, 3.8)), (3, (0,))):
        W, y = on(m, s, w, D); m.at = Matrix.Translation((0, .9, 0)) @ m.at; [window(m, x, y, 1.0, 1.5) for x in xs]
    m.at = Matrix.Identity(4); m.b(0, -d / 2 + .9, 0, w, 2.0, .32, "wood_l", "wood"); [m.b(-w / 2 + .3 + k * (w - .6) / 5, -d / 2 + .15, .3, .16, .16, h - .4, "white") for k in range(6)]; [m.b(x, -d / 2 + .15, .95, ww, .1, .1, "white") for x, ww in ((-3.2, 5.6), (4.4, 3.4))]; [m.b(-w / 2 + .5 + k * .4, -d / 2 + .15, .3, .08, .08, .7, "white") for k in range(30) if not 6.3 < .5 + k * .4 < 8.7]; m.b(1.3, -d / 2 - .4, 0, 1.8, .9, .16, "wood_l")
    gable(m, w, d, h, 2.2, .45, "roof_g", "roof_gd", B, 0, 0); m.b(-3.2, -d / 2 + 1.9, h + .75, 1.7, 1.8, 1.0, "white"); gable(m, 1.7, 2.2, h + 1.75, .7, .2, "roof_g", "roof_gd", "white", -3.2, -d / 2 + 1.8, True); m.b(-3.2, -d / 2 + .97, h + 1.0, .9, .08, .6, "win"); conditioner(m, -w / 2 - .8, 1.6, 0, .8); m.b(-4.6, -d / 2 + 1.0, .32, 1.7, .7, .45, "teal_d"); return m
def shed():
    m = P(); walls(m, 3.4, 2.8, 2.1, "red", "red_d", .35, "wood_d"); m.b(0, -1.42, 0, 1.3, .1, 1.8, "white"); m.b(0, -1.46, .08, 1.1, .1, 1.64, "red_d"); gable(m, 3.4, 2.8, 2.1, .95, .25, "tin", "tin_d", "red"); return m
def pool():
    m = P(); m.b(0, 0, 0, 8, 4.6, .16, "walk", "walk"); m.b(0, 0, .01, 6.6, 3.2, .17, "white", "white"); m.b(0, 0, .02, 6.3, 2.9, .17, "pool", "pool")
    for k in range(9): g = random.Random(k); m.b(g.uniform(-2.6, 2.6), g.uniform(-1.2, 1.2), .15, g.uniform(.3, .8), .09, .05, "pool_l")
    m.b(3.3, 0, .16, .9, .9, .08, "white"); [m.rod((2.9, s * .3, .1), (2.9, s * .3, .75), .05, "chrome") for s in (-1, 1)]
    for x, c in ((-2.4, "orange"), (-.9, "teal")): m.b(x, 2.6, .1, .7, 1.7, .22, "white", c); m.b(x, 3.35, .3, .7, .25, .4, c)
    return m
def tower():
    m = P(); [m.rod((sx * 1.3, sy * 1.3, 0), (sx * 1.05, sy * 1.05, 2.0), .1, "white") for sx in (-1, 1) for sy in (-1, 1)]; m.b(0, 0, 1.9, 3.2, 3.2, .18, "white", "wood_l"); m.b(0, .3, 2.08, 2.2, 1.9, 1.7, "sky"); m.b(0, -.66, 2.7, 1.7, .08, .8, "win"); m.b(0, -.6, 2.08, 2.26, .06, .34, "red"); hip(m, 2.4, 2.2, 3.8, .7, .5, "red", "red_d", 0, .3, 3); [m.b(0, s * 1.55, 2.75, 3.2, .08, .08, "white") if s < 0 else None for s in (-1,)]; m.solid([(-.6, -1.6, 1.9), (.6, -1.6, 1.9), (.6, -1.6, 2.05), (-.6, -1.6, 2.05)], [(-.6, -4.0, 0), (.6, -4.0, 0), (.6, -4.0, .12), (-.6, -4.0, .12)], "wood_l"); m.rod((1.4, 1.4, 3.6), (1.4, 1.4, 6.0), .05, "white"); m.b(1.85, 1.4, 5.3, .9, .06, .6, "red"); return m
MODELS = dict(Diner=diner, Motel=motel, MotelSign=motel_sign, Bait=bait, Garage=garage, HouseHip=house_hip, HouseGable=house_gable, HousePorch=house_porch, Shed=shed, Pool=pool, Tower=tower)
if __name__ == "__main__":
    shown = [done(f(), f"Town/{n}") for n, f in MODELS.items()]; store("town"); sheet("ArtSource/sheet_town.png", shown, 1500, 1050)
