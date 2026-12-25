"""The buildings of Downtown, the Strip and the beach hotels. -Y is the front. blender --background --python Tools/blender_city.py"""
import sys; sys.path.insert(0, str(__import__("pathlib").Path(__file__).resolve().parent))
from blender_town import *

def shopfront(m, x, y, w, h=2.6, z=.35, frame="white", n=None):
    """A wide shop window down to the knee, with thin bars."""
    n = n or max(1, round(w / 1.7)); m.b(x, -y - .02, z - .1, w + .24, .12, h + .22, frame); m.b(x, -y - .06, z, w, .1, h, "win_shop"); [m.b(x - w / 2 + (k + 1) * w / (n + 1), -y - .09, z, .09, .1, h, frame) for k in range(n)]
    for k in range(n + 1): a = x - w / 2 + (k + .5) * w / (n + 1); m.solid([(a - .4, -y - .125, z + .2), (a - .22, -y - .125, z + .2), (a - .22, -y - .1, z + .2), (a - .4, -y - .1, z + .2)], [(a + .1, -y - .125, z + h - .2), (a + .28, -y - .125, z + h - .2), (a + .28, -y - .1, z + h - .2), (a + .1, -y - .1, z + h - .2)], "win_l")
def board(m, text, x, z, y, w, h, back, ink, size=.12, frame="white"):
    """A sign on the wall: a frame, a board and letters in its middle."""
    m.b(x, -y - .1, z, w, .22, h, frame); m.b(x, -y - .16, z + .1, w - .2, .18, h - .2, back); m.letters(text, x, z + (h - 7 * size) / 2, -y - .25, ink, size, .08)
def floors(m, w, d, z0, n, step, xs, side=0, ww=1.5, hh=1.3, **k):
    """Rows of windows, one row for each storey."""
    W, y = on(m, side, w, d); [window(m, x, y, z0 + f * step, ww, hh, **k) for f in range(n) for x in xs]; on(m, 0, w, d)
def spread(n, gap): return [(k - (n - 1) / 2) * gap for k in range(n)]
def plain_walls(m, w, d, h, bands=(), mat=B, base="concrete_d"):
    m.b(0, 0, 0, w, d, h, mat); m.b(0, 0, 0, w + .12, d + .12, .35, base); [m.b(0, 0, z, w + .14, d + .14, .16, "white") for z in bands]
def glass_doors(m, x, y, w=2.6, h=2.6, frame="grey2"): m.b(x, -y - .04, 0, w + .3, .16, h + .16, frame); [m.b(x + s * w / 4, -y - .1, .1, w / 2 - .14, .12, h - .14, "win_shop") for s in (-1, 1)]; [m.b(x + s * .14, -y - .2, 1., .08, .08, .7, "chrome") for s in (-1, 1)]; m.b(x, -y - .7, 0, w + .8, 1.4, .1, "concrete")

def police():
    """Two storeys, a wide porch, a star, and the landing place of the helicopter on the roof."""
    m = P(); w, d, h = 34, 20, 8.2; plain_walls(m, w, d, h, (3.9,)); flat_roof(m, w, d, h, "white", "tar", .7); m.b(0, 0, 3.75, w + .2, d + .2, .5, "blue_d")
    floors(m, w, d, 1.1, 1, 0, [x for x in spread(8, 4.) if abs(x) > 5.5], 0, 2., 1.7, frame="white"); floors(m, w, d, 5., 1, 0, [x for x in spread(8, 4.) if abs(x) > 5.5], 0, 2., 1.7); [floors(m, w, d, z, 1, 0, spread(4, 4.2), s, 1.8, 1.5) for s in (1, 3) for z in (1.2, 5.1)]; floors(m, w, d, 5., 1, 0, spread(7, 4.4), 2, 1.8, 1.5); floors(m, w, d, 1.3, 1, 0, (-11, -7, 9), 2, 1.8, 1.3)
    m.b(0, -d / 2 - .4, 0, 11, 1.2, h + 1.4, "white"); m.b(0, -d / 2 - 1.04, 4.2, 10.2, .14, 4.8, B); [m.b(s * 4.6, -d / 2 - 2.6, 0, .7, .7, 3.6, "white") for s in (-1, 1)]; m.b(0, -d / 2 - 2., 3.5, 11, 3.2, .5, "white", "concrete"); glass_doors(m, 0, d / 2 + 1., 3.4, 2.9, "blue_d"); m.b(0, -d / 2 - 2.4, 0, 12, 3., .16, "concrete", "walk"); m.b(0, -d / 2 - 4., 0, 9, .7, .08, "concrete", "walk")
    board(m, "POLICE", 0, 4.75, d / 2 + 1.05, 8.2, 1.9, "blue_d", "neon_w", .19); star = [((.95 if k % 2 == 0 else .42) * math.sin(TAU * k / 10), 7.7 + (.95 if k % 2 == 0 else .42) * math.cos(TAU * k / 10)) for k in range(10)]; m.solid([(x, -d / 2 - 1.1, z) for x, z in star], [(x, -d / 2 - 1.24, z) for x, z in star], "gold", "gold")
    [m.b(s * 3.4, -d / 2 - 3.6, 3.2, .4, .4, .3, "neon_b") for s in (-1, 1)]; W, y = on(m, 2, w, d); m.b(3., -y - .03, 0, 4.6, .16, 3.3, "white"); m.b(3., -y - .08, 0, 4.1, .14, 3., "grey2"); [m.b(3., -y - .16, .4 + k * .5, 4.1, .05, .08, "grey3") for k in range(5)]; door(m, -2, y, "blue_d", 1.1, 2.2); on(m, 0, w, d)
    m.disc(-9.5, 1, h + .1, 5.2, .22, "grey3", "grey4", 20); m.disc(-9.5, 1, h + .3, 4.5, .05, "white", "white", 20); m.disc(-9.5, 1, h + .32, 4.1, .05, "grey4", "grey4", 20); [m.b(-9.5 + s * 1.1, 1, h + .34, .55, 3.4, .06, "white") for s in (-1, 1)]; m.b(-9.5, 1, h + .34, 2.4, .55, .06, "white"); [m.b(-9.5 + 4.9 * math.cos(TAU * k / 8), 1 + 4.9 * math.sin(TAU * k / 8), h + .3, .22, .22, .2, "neon_y") for k in range(8)]
    m.b(6.5, 4, h, 4.6, 3.6, 2.4, B, "tar"); m.b(6.5, 4, h + 2.35, 4.9, 3.9, .16, "white"); m.b(6.5, 2.15, h + .1, 1.1, .12, 2.0, "blue_d"); conditioner(m, 11.5, 3, h + .1, 1.4); conditioner(m, 11.5, -2, h + .1, 1.4); vent(m, 2.2, 4.5, h + .1, 1.); m.rod((8, 5, h + 2.4), (8, 5, h + 8), .1, "white"); [m.rod((8 - u, 5, h + z), (8 + u, 5, h + z), .06, "white") for u, z in ((1.3, 5.2), (1., 6.2), (.6, 7.2))]; return m
def police_box():
    m = P(); w, d, h = 8, 6, 3.4; plain_walls(m, w, d, h); flat_roof(m, w, d, h, "white", "tar", .4); m.b(0, 0, 2.7, w + .16, d + .16, .4, "blue_d"); door(m, -1.6, d / 2, "blue_d", 1.1, 2.2); window(m, 1.6, d / 2, 1.0, 2.6, 1.4, bars=2); board(m, "POLICE", 0, h + .1, d / 2 - .2, 4.2, 1., "blue_d", "neon_w", .1)
    for s in (1, 3): W, y = on(m, s, w, d); window(m, 0, y, 1.0, 1.8, 1.3); on(m, 0, w, d)
    conditioner(m, 1.4, 1.2, h + .1, .9); [m.b(s * .3, 1, h + .9 + .1, .5, .5, .3, c) for s, c in ((-1, "neon_r"), (1, "neon_b"))]; m.b(0, 1, h + .1, 1.4, .6, .9, "grey4"); return m
def bank():
    m = P(); w, d, h = 20, 16, 7.6; plain_walls(m, w, d, h); m.b(0, 0, h - .1, w + .8, d + .8, .5, "white"); flat_roof(m, w, d, h + .4, "white", "tar", .5); m.b(0, -d / 2 - 1.2, 0, 14.6, 3.4, .5, "concrete", "walk"); m.b(0, -d / 2 - 3.1, 0, 13, .6, .26, "concrete", "walk")
    [(m.disc(x, -d / 2 - 1.9, .5, .52, 5.1, "white", n=10, r2=.44), m.b(x, -d / 2 - 1.9, .5, 1.2, 1.2, .22, "white"), m.b(x, -d / 2 - 1.9, 5.5, 1.2, 1.2, .24, "white")) for x in spread(4, 4.)]; m.b(0, -d / 2 - 1.1, 5.7, 14.6, 3., .9, "white"); m.letters("FIRST CORAL BANK", 0, 5.86, -d / 2 - 2.62, "blue_d", .12, .06); m.solid([(-7.3, -d / 2 - 2.6, 6.6), (7.3, -d / 2 - 2.6, 6.6), (7.3, -d / 2 + .3, 6.6), (-7.3, -d / 2 + .3, 6.6)], [(-.2, -d / 2 - 2.6, 8.7), (.2, -d / 2 - 2.6, 8.7), (.2, -d / 2 + .3, 8.7), (-.2, -d / 2 + .3, 8.7)], "white", "roof_g"); m.solid([(-5.4, -d / 2 - 2.62, 6.85), (5.4, -d / 2 - 2.62, 6.85), (5.4, -d / 2 - 2.6, 6.85), (-5.4, -d / 2 - 2.6, 6.85)], [(-.2, -d / 2 - 2.68, 8.35), (.2, -d / 2 - 2.68, 8.35), (.2, -d / 2 - 2.6, 8.35), (-.2, -d / 2 - 2.6, 8.35)], "gold")
    glass_doors(m, 0, d / 2, 3., 3.4, "gold"); [window(m, s * 4.4, d / 2, 1.4, 2., 3., "white", bars=1) for s in (-1, 1)]; [floors(m, w, d, 1.5, 1, 0, spread(3, 4.6), s, 1.8, 3.2) for s in (1, 3)]; floors(m, w, d, 2.5, 1, 0, spread(4, 4.4), 2, 1.6, 2.); conditioner(m, 5, 3, h + .5, 1.5); conditioner(m, 1.6, 3.4, h + .5, 1.5); m.b(-4.4, 1.5, h + .5, 5, 4, .7, "white", "glass_l"); return m
def office_glass():
    m = P(); w, d, n = 18, 16, 4; h = 1. + n * 3.1; m.b(0, 0, 0, w, d, h, "win"); [m.b(0, 0, z, w + .24, d + .24, .7, B) for z in [k * 3.1 + 3. for k in range(n)]]; m.b(0, 0, 0, w + .1, d + .1, .5, "concrete")
    for s, L in ((0, w), (1, d), (2, w), (3, d)): W, y = on(m, s, w, d); [m.b(x, -y - .06, .5, .14, .16, h - .5, "grey1") for x in spread(int(L / 2.2) + 1, L / (int(L / 2.2) + .0))]; [m.solid([(x - .2, -y - .03, .8 + f * 3.1), (x + .05, -y - .03, .8 + f * 3.1), (x + .05, -y - .01, .8 + f * 3.1), (x - .2, -y - .01, .8 + f * 3.1)], [(x + .5, -y - .03, 2.8 + f * 3.1), (x + .75, -y - .03, 2.8 + f * 3.1), (x + .75, -y - .01, 2.8 + f * 3.1), (x + .5, -y - .01, 2.8 + f * 3.1)], "win_l") for f in range(n) for x in spread(4, L / 4.4)]; on(m, 0, w, d)
    flat_roof(m, w, d, h, "white", "grey4", .7); m.b(0, -d / 2 - 1.2, 3.1, 6.4, 2.6, .35, "white", "concrete"); [m.b(s * 2.8, -d / 2 - 2.2, 0, .3, .3, 3.1, "grey1") for s in (-1, 1)]; glass_doors(m, 0, d / 2, 3.2, 2.7, "chrome"); m.b(3.5, 3, h, 5, 4, 2.2, "grey1", "tar"); conditioner(m, -4, 3, h + .1, 1.6); conditioner(m, -4, -.6, h + .1, 1.6); board(m, "PALMCO", 0, h + .5, d / 2 - .5, 8.2, 1.9, "navy", "neon_b", .22); return m
def office_stone():
    m = P(); w, d, n = 20, 14, 3; h = 4.2 + n * 3.; plain_walls(m, w, d, h, (3.9, h - .3)); flat_roof(m, w, d, h, "white", "tar", .8)
    for s, L, c in ((0, w, 6), (1, d, 4), (2, w, 6), (3, d, 4)): W, y = on(m, s, w, d); xs = spread(c, 3.2); [window(m, x, y, 4.7 + f * 3., 1.7, 1.8) for f in range(n) for x in xs]; [m.b(x, -y - .1, 4.2, .4, .26, h - 4.6, BL) for x in spread(c + 1, 3.2)]; on(m, 0, w, d)
    door(m, -4, d / 2, "brick_d", 1.6, 2.6); awning(m, -4, d / 2 + .05, 3.4, 3., 1.5, .5, ("red_d", "red_d")); shopfront(m, 3.8, d / 2, 9.6, 2.5, .6); m.b(3.8, -d / 2 - .1, 3.3, 9.8, .3, .5, "teal_d")
    for s in (1, 3): W, y = on(m, s, w, d); [window(m, x, y, 1.1, 2., 1.8) for x in spread(3, 4.)]; on(m, 0, w, d)
    W, y = on(m, 2, w, d); door(m, 5, y, "grey4"); [window(m, x, y, 1.3, 1.6, 1.4) for x in (-6, -2)]; on(m, 0, w, d); conditioner(m, 5, 2, h + .1, 1.4); m.b(-4.6, 2.4, h, 3.4, 3., 2.2, B, "tar"); m.b(-4.6, .85, h + .1, 1., .1, 1.9, "grey4"); vent(m, 1, 3, h + .1, 1.); return m
def clinic():
    m = P(); w, d, h = 22, 14, 6.6; plain_walls(m, w, d, h, (3.3,)); flat_roof(m, w, d, h, "white", "concrete_d", .5); [floors(m, w, d, 1.0, 2, 3.3, xs, s, 1.9, 1.5) for s, xs in ((1, spread(4, 3.2)), (3, spread(4, 3.2)), (2, spread(6, 3.4)))]; floors(m, w, d, 4.3, 1, 0, [x for x in spread(6, 3.4) if abs(x) > 3], 0, 1.9, 1.5); [window(m, s * 7.4, d / 2, 1., 3.6, 1.6, bars=2) for s in (-1, 1)]
    m.b(0, -d / 2 - 2.2, 3., 8., 4.4, .4, "white", "concrete"); [m.b(s * 3.6, -d / 2 - 4., 0, .35, .35, 3., "red") for s in (-1, 1)]; glass_doors(m, 0, d / 2, 3.4, 2.7, "red"); m.b(0, -d / 2 - 2.2, 0, 8, 4.4, .08, "walk")
    m.b(0, -d / 2 - .3, h - 2.7, 4.6, .8, 4.6, "white"); m.b(0, -d / 2 - .74, h - .1, 2.6, .1, .86, "neon_r"); m.b(0, -d / 2 - .74, h - .97, .86, .1, 2.6, "neon_r"); m.b(0, -d / 2 - .78, 3.42, 4., .1, .1, "red"); m.letters("CLINIC", 7.2, 3.45, -d / 2 - .08, "red", .15, .1); conditioner(m, 6, 2, h + .1, 1.4); conditioner(m, -6, 2.6, h + .1, 1.2); vent(m, -2, 4, h + .1); m.disc(0, -1.6, h + .1, 4.3, .06, "white", "white", 20); m.disc(0, -1.6, h + .12, 3.95, .05, "red", "red", 20); [m.b(s * 1.1, -1.6, h + .13, .55, 3.4, .06, "white") for s in (-1, 1)]; m.b(0, -1.6, h + .13, 2.4, .55, .06, "white"); return m
def apartments():
    m = P(); w, d, n = 20, 12, 3; h = n * 3. + .4; plain_walls(m, w, d, h, [3. * k + .15 for k in range(1, n)]); flat_roof(m, w, d, h, "white", "walk_d", .55)
    for f in range(n):
        z = f * 3. + .3
        for x in (-7.6, -2.4, 2.4, 7.6): window(m, x, d / 2, z + .75, 1.9, 1.4)
        if f:
            for x in (-5, 5): m.b(x, -d / 2 - .8, z - .2, 3.4, 1.6, .22, "white", "concrete"); m.b(x, -d / 2 - .03, z, 1.5, .14, 2.2, "win"); [m.b(x + s * 1.65, -d / 2 - .8, z, .1, 1.6, .95, "grey1") for s in (-1, 1)]; m.b(x, -d / 2 - 1.55, z + .85, 3.4, .1, .1, "white"); [m.b(x + u, -d / 2 - 1.55, z, .08, .06, .9, "white") for u in spread(8, .44)]
    for x, c in ((-5, "teal_d"), (5, "red_d")): door(m, x, d / 2, c, 1.3, 2.3); m.b(x, -d / 2 - .8, 2.62, 2.6, 1.5, .16, "white")
    [floors(m, w, d, 1.05, n, 3., spread(3, 3.4), s, 1.4, 1.3) for s in (1, 3)]; floors(m, w, d, 1.05, n, 3., spread(6, 3.), 2, 1.3, 1.2); conditioner(m, 6, 2, h + .1, 1.1); conditioner(m, 3, 2.5, h + .1, 1.1); vent(m, -3, 2, h + .1); vent(m, -4, 2, h + .1); m.b(-7, 1.6, h, 2.6, 2.6, 2., B, "tar"); m.disc(0, 2.4, h, 1.1, 1.9, "wood", "wood_d", 10); return m
def shop_row(names, awnings):
    def make():
        m = P(); w, d, h = 24, 11, 4.2; plain_walls(m, w, d, h); flat_roof(m, w, d, h, "white", "concrete_d", .4); m.b(0, -d / 2 - .06, 3.1, w + .1, .3, 1.5, BL); [m.b(x, -d / 2 - .1, 0, .5, .4, h + .5, "white") for x in (-12, -4, 4, 12)]
        for x, text, c, (back, ink) in zip((-8, 0, 8), names, awnings, (("navy", "neon_y"), ("red_d", "neon_w"), ("teal_d", "neon_p"))): m.b(x, -d / 2 - .2, 3.3, 7., .16, 1.1, back); m.letters(text, x, 3.52, -d / 2 - .28, ink, .13, .08); shopfront(m, x + 1.1 * (1 if x >= 0 else 1), d / 2, 4.4, 2.2, .5); door(m, x - 2.2 if x else -2.2, d / 2, c, 1.1, 2.3, False); awning(m, x, d / 2 + .1, 3.2, 7., 1.3, .5, (c, "white"))
        W, y = on(m, 2, w, d); [door(m, x, y, "grey4", 1., 2.1, False) for x in (-8, 0, 8)]; [window(m, x + 2.6, y, 1.6, 1.3, .8) for x in (-8, 0, 8)]; on(m, 0, w, d); [conditioner(m, x, 2, h + .1, 1.1) for x in (-7, 1, 8)]; [vent(m, x, 3.2, h + .1) for x in (-4, 4)]; return m
    return make
def gun_shop():
    m = P(); w, d, h = 12, 10, 4.; walls(m, w, d, h, B, BD, .5); flat_roof(m, w, d, h, "wood_l", "tar", .5); door(m, -2.6, d / 2, "wood_d", 1.2, 2.3); shopfront(m, 2.2, d / 2, 4.8, 1.6, 1.1, "wood_l", 3); [m.b(2.2 + x, -d / 2 - .16, 1.1, .08, .08, 1.6, "grey4") for x in spread(9, .55)]
    m.b(0, -d / 2 + .1, h + .1, 9., .5, 2.1, "wood_d"); m.b(0, -d / 2 - .18, h + .25, 8.6, .12, 1.8, "black"); m.letters("BIG IRON", 0, h + .72, -d / 2 - .25, "neon_y", .17, .1); [m.b(s * 4.8, -d / 2 - .3, 2.6, .3, .5, .5, "gold") for s in (-1, 1)]
    for s in (1, 3): W, y = on(m, s, w, d); [window(m, x, y, 1.9, 1.3, .8) for x in (-2.4, 2.4)]; on(m, 0, w, d)
    W, y = on(m, 2, w, d); door(m, 3, y, "grey4"); on(m, 0, w, d); conditioner(m, 2.6, 1.8, h + .1); vent(m, -2.6, 2.6, h + .1); return m
def boutique():
    m = P(); w, d, h = 12, 10, 4.4; plain_walls(m, w, d, h, (3.2,)); flat_roof(m, w, d, h, "white", "roof_gd", .5); door(m, 2.6, d / 2, "ink", 1.3, 2.5, frame="gold"); shopfront(m, -2.4, d / 2, 5.6, 2.4, .35, "gold", 2); awning(m, 0, d / 2 + .05, 3.7, 11.4, 1.5, .55, ("ink", "white")); m.b(0, -d / 2 - .06, 3.9, 9.4, .3, 1.7, "white"); m.b(0, -d / 2 - .2, 4., 9.1, .1, 1.5, "pink_d"); m.letters("THREADS", 0, 4.32, -d / 2 - .26, "neon_w", .17, .1)
    for x, c in ((-4.2, "teal"), (-2.4, "gold"), (-.6, "lilac")): m.b(x, -d / 2 - .14, 1.1, .5, .06, .8, c); m.b(x, -d / 2 - .14, .55, .36, .06, .55, "navy"); m.b(x, -d / 2 - .14, 1.95, .24, .06, .28, "cream")
    for s in (1, 3): W, y = on(m, s, w, d); [window(m, x, y, 1.2, 1.5, 1.6) for x in (-2.4, 2.4)]; on(m, 0, w, d)
    W, y = on(m, 2, w, d); door(m, -3, y, "grey4"); on(m, 0, w, d); conditioner(m, -2.6, 1.8, h + .1); return m
def mini_mart():
    m = P(); w, d, h = 14, 11, 3.8; plain_walls(m, w, d, h); flat_roof(m, w, d, h, "white", "tar", .4); [m.b(0, 0, 2.95 + k * .27, w + .16, d + .16, .27, c) for k, c in enumerate(("green", "gold", "red"))]; door(m, 3.2, d / 2, "green_d", 1.4, 2.5, False, "chrome"); shopfront(m, -2.4, d / 2, 7.6, 2.1, .55, "chrome", 3); board(m, "CORNER MART", 0, h + .1, d / 2 - .1, 11., 1.5, "green_d", "neon_w", .15)
    for x, c in ((-5.4, "red"), (-3.4, "blue"), (.4, "gold")): m.b(x, -d / 2 - .14, .7, .9, .05, .7, c)
    m.b(5.7, -d / 2 - .5, 0, 1., .8, 1.8, "red"); m.b(5.7, -d / 2 - .92, .9, .7, .06, .6, "neon_w"); m.b(4.7, -d / 2 - .5, 0, .8, .8, 1.1, "white", "sky")
    for s in (1, 3): W, y = on(m, s, w, d); [window(m, x, y, 1.6, 1.8, .9) for x in (-2.6, 2.6)]; on(m, 0, w, d)
    W, y = on(m, 2, w, d); door(m, 3, y, "grey4"); m.b(-3, -y - .6, 0, 2., 1.1, 1.3, "green_d", "ink"); on(m, 0, w, d); conditioner(m, 3.6, 2, h + .1, 1.1); conditioner(m, -3., 2.4, h + .1, 1.1); return m
def market():
    m = P(); w, d, h = 24, 16, 5.; plain_walls(m, w, d, h); flat_roof(m, w, d, h, "white", "tin_d", .5); m.b(0, 0, 3.6, w + .16, d + .16, .5, "teal"); [shopfront(m, s * 6.8, d / 2, 7.4, 2.4, .5, "white", 3) for s in (-1, 1)]; glass_doors(m, 0, d / 2 + .2, 4., 2.8, "teal"); m.b(0, -d / 2 - 1.4, 3.05, 7.4, 2.8, .4, "white", "concrete"); [m.b(s * 3.3, -d / 2 - 2.5, 0, .3, .3, 3.05, "white") for s in (-1, 1)]
    m.b(0, -d / 2 + .1, h - .2, 15., .8, 2.7, "white"); m.b(0, -d / 2 - .34, h, 14.6, .12, 2.3, "teal_d"); m.letters("FRESH KEY", 0, h + .55, -d / 2 - .42, "neon_w", .24, .12); [m.b(-8.5 + k * .55, -d / 2 - 1.5, .1, .4, .9, .75, "steel") for k in range(5)]
    for s in (1, 3): W, y = on(m, s, w, d); [window(m, x, y, 2.2, 2.2, 1.) for x in spread(3, 4.4)]; on(m, 0, w, d)
    W, y = on(m, 2, w, d); [(m.b(x, -y - .06, .8, 3., .14, 2.6, "grey2"), m.b(x, -y - .5, 0, 3.4, .9, .8, "concrete")) for x in (-6, 0)]; door(m, 6, y, "grey4"); on(m, 0, w, d); [conditioner(m, x, y, h + .1, 1.6) for x, y in ((-6, 2), (-2, 2.6), (6, 2))]; m.b(2, 3.6, h + .1, 2.4, 2.4, .4, "grey2", "glass_l"); vent(m, 9, 4, h + .1, 1.); return m
def hotel():
    """Art deco: rounded middle, eyebrows over the windows, a fin with the name."""
    m = P(); w, d, n = 22, 14, 3; h = 3.8 + n * 2.9; plain_walls(m, w, d, h); m.b(0, 0, 0, w + .2, d + .2, .8, BD); flat_roof(m, w, d, h, "white", "walk_d", .6)
    for f in range(n + 1):
        z = (1.1 if f == 0 else 3.9 + (f - 1) * 2.9 + .5)
        for x in (-8.4, -5.2, 5.2, 8.4): window(m, x, d / 2, z, 2.1, 1.4, sill=False)
        [m.b(s * 6.9, -d / 2 - .4, z + 1.65, 8.2, .8, .2, "white") for s in (-1, 1)]; m.b(0, 0, z - .35, w + .1, d + .1, .14, BL)
        for s in (1, 3): W, y = on(m, s, w, d); [window(m, x, y, z, 1.9, 1.4, sill=False) for x in spread(3, 4.)]; m.b(0, -y - .35, z + 1.65, d, .7, .2, "white"); on(m, 0, w, d)
    floors(m, w, d, 1.3, n + 1, 2.9, spread(6, 3.3), 2, 1.3, 1.2); q = [(-3., -d / 2 + .2), *[(3. * math.sin(a), -d / 2 - .3 - 1.7 * math.cos(a)) for a in np_lin(-1.45, 1.45, 9)], (3., -d / 2 + .2)]; m.solid([(x, y, 3.4) for x, y in q], [(x, y, h + 1.2) for x, y in q], "white", "tar"); [m.solid([(x * 1.02, y - .06, z) for x, y in q], [(x * 1.02, y - .06, z + 1.3) for x, y in q], "win") for z in (4.6, 7.5, 10.4)]
    m.b(0, -d / 2 - 1.9, 3., 8., 3.8, .4, "white", "teal"); m.b(0, -d / 2 - 3.75, 3.05, 8., .1, .3, "neon_p"); [m.disc(s * 3.4, -d / 2 - 3.3, 0, .22, 3., "white", n=8) for s in (-1, 1)]; glass_doors(m, 0, d / 2, 3.2, 2.6, "teal"); m.b(0, -d / 2 - 1.8, 0, 8.4, 4., .12, "walk", "red_d")
    m.b(0, -d / 2 - 2.05, h - 1.2, 1.5, .5, 5.2, "teal_d"); [m.letters(c, 0, h + 2.9 - k * 1.0, -d / 2 - 2.32, "neon_w", .15, .1) for k, c in enumerate("HOTEL"[:4 + 1])]; m.b(0, -d / 2 - 2.05, h + 4., 1.9, .7, .2, "neon_p"); conditioner(m, 6, 2, h + .1, 1.4); conditioner(m, -6, 3, h + .1, 1.2); m.b(6.5, -2.5, h, 3., 2.6, 2.1, B, "tar"); return m
def np_lin(a, b, n): return [a + (b - a) * k / (n - 1) for k in range(n)]
def townhouse():
    m = P(); w, d, h = 11, 9, 6.; walls(m, w, d, h, B, BD, .5); m.b(0, 0, 3., w + .1, d + .1, .2, "white"); door(m, -2.2, d / 2, "navy", 1.1, 2.2); m.b(-2.2, -d / 2 - .8, 2.5, 2.4, 1.6, .16, "white", "roof_nd"); window(m, 2., d / 2, .9, 3., 1.5, bars=2); [window(m, x, d / 2, 3.8, 1.5, 1.4) for x in (-3.4, 0, 3.4)]; [m.b(x + s * 1.05, -d / 2 - .06, 3.7, .32, .1, 1.6, "teal_d") for x in (-3.4, 0, 3.4) for s in (-1, 1)]
    for s, xs in ((1, (-2., 1.8)), (2, (-3.4, .4, 3.4)), (3, (-2., 1.8))): floors(m, w, d, 1., 2, 2.8, xs, s)
    gable(m, w, d, h, 2.3, .5, "roof_n", "roof_nd"); m.b(3., 1.8, h + .8, .9, .9, 1.9, "brick", "ink"); conditioner(m, w / 2 + .75, 1.6, 0, .8); return m
def fountain(): m = P(); m.disc(0, 0, 0, 4.3, .55, "walk_d", "walk", 18); m.disc(0, 0, .3, 3.8, .3, "white", "pool", 18); m.disc(0, 0, .5, .5, 1.2, "white", n=10); m.disc(0, 0, 1.6, 1.6, .3, "white", "pool", 14, 1.8); m.disc(0, 0, 1.9, .3, .9, "white", n=8); m.disc(0, 0, 2.7, .7, .2, "white", "pool_l", 10, .85); [m.rod((r * math.cos(a), r * math.sin(a), z), (r * 1.35 * math.cos(a), r * 1.35 * math.sin(a), z - h), .06, "pool_l", 5) for r, z, h, n in ((.8, 2.85, 1., 6), (1.75, 1.85, 1.25, 10)) for a in [TAU * k / n for k in range(n)]]; return m
def gas_canopy():
    m = P(); m.b(0, 0, 4.3, 14, 8, .9, "white", "tar"); m.b(0, 0, 4.5, 14.14, 8.14, .4, B); m.b(0, 0, 4.24, 12, 6, .08, "bulb"); [m.b(x, 0, 0, .5, .5, 4.3, "white") for x in (-4, 4)]; [m.b(x, 0, 0, 1.3, 4.4, .16, "concrete") for x in (-4, 4)]
    for x in (-4, 4):
        for y in (-1.3, 1.3): m.b(x, y, .16, .7, .95, 1.75, "white", B); [m.b(x + s * .37, y, 1.05, .06, .6, .5, "win_shop") for s in (-1, 1)]; [m.b(x + s * .4, y + .3, .6, .1, .12, .4, "ink") for s in (-1, 1)]
    m.letters("CORAL GAS", 0, 4.52, -4.08, "white", .075, .06); return m
def car_dealer():
    m = P(); w, d, h = 26, 14, 5.4; plain_walls(m, w, d, h); flat_roof(m, w, d, h, "white", "tin_d", .5); shopfront(m, -4, d / 2, 16.4, 3.4, .35, "chrome", 6); shopfront(m, 9.8, d / 2, 4.6, 2.4, .8, "chrome", 2); door(m, 5.4, d / 2, "red", 1.6, 2.7, False, "chrome"); W, y = on(m, 3, w, d); shopfront(m, 2.4, y, 8.6, 3.4, .35, "chrome", 3); W, y = on(m, 1, w, d); [m.b(x, -y - .05, 0, 4., .16, 3.4, "grey1") for x in (-2.6, 2.6)]; on(m, 0, w, d)
    for x, c in ((-9.6, "red"), (-4, "gold"), (1.4, "blue")): m.b(x, -d / 2 - .13, .55, 3.4, .05, .7, c); m.b(x - .2, -d / 2 - .13, 1.25, 1.9, .05, .5, "glass_l"); [m.b(x + s * 1.1, -d / 2 - .15, .4, .6, .05, .5, "ink") for s in (-1, 1)]
    m.b(0, -d / 2 + .3, h, 18.6, .8, 2.7, "white"); m.b(0, -d / 2 - .14, h + .2, 18.2, .12, 2.3, "red_d"); m.letters("GATOR MOTORS", 0, h + .75, -d / 2 - .22, "neon_y", .23, .12); [(m.rod((s * 11.6, -d / 2 + .5, h), (s * 11.6, -d / 2 + .5, h + 4.6), .08, "white"), m.b(s * 11.6 + .8, -d / 2 + .5, h + 3.6, 1.5, .06, .9, B)) for s in (-1, 1)]; conditioner(m, 5, 3, h + .1, 1.5); conditioner(m, -5, 3, h + .1, 1.5); return m
def burger():
    m = P(); w, d, h = 14, 11, 3.8; plain_walls(m, w, d, h, mat="white"); m.b(0, 0, .35, w + .08, d + .08, .7, "red"); hip(m, w - .6, d - .6, h, 1.8, .9, "red", "red_d"); m.b(0, 0, h - .35, w + 1., d + 1., .4, B); shopfront(m, -2.4, d / 2, 7.2, 2., 1.15, "white", 3); door(m, 3., d / 2, "red", 1.4, 2.4, False, "chrome")
    for s in (1, 3): W, y = on(m, s, w, d); shopfront(m, -1, y, 5.4, 1.6, 1.3, "white", 2); on(m, 0, w, d)
    W, y = on(m, 1, w, d); m.b(3.6, -y - .5, 1., 1.6, .9, 1.9, B); m.b(3.6, -y - .96, 1.4, 1.2, .06, 1., "win_shop"); W, y = on(m, 2, w, d); door(m, 3, y, "grey4"); on(m, 0, w, d)
    z = h + 1.6; m.disc(0, 0, z - .2, .5, 1.4, "white", n=8); [m.disc(0, 0, z + 1. + a, r, b, c, n=16, r2=q) for a, r, b, c, q in ((0, 2., .55, "wood_l", 2.2), (.55, 2.35, .3, "green", 2.35), (.8, 2.2, .45, "wood_d", 2.2), (1.2, 2.3, .2, "gold", 2.3), (1.4, 2.25, .6, "orange", 1.9), (2., 1.9, .5, "orange", 1.1))]; [m.b(1.4 * math.cos(k * 2.4) * (.4 + .1 * (k % 5)), 1.4 * math.sin(k * 2.4) * (.4 + .1 * (k % 5)), z + 3.2 - (k % 5) * .06, .2, .2, .14, "cream") for k in range(12)]
    m.b(0, -d / 2 - 1.1, h - .3, 7.4, .5, 1.6, "white"); m.b(0, -d / 2 - 1.4, h - .15, 7.1, .1, 1.3, "red_d"); m.letters("HOT BUN", 0, h + .14, -d / 2 - 1.46, "neon_y", .14, .1); return m
def hall(text, back, ink, topper):
    """A big windowless hall with a colourful front: games, bowling, skating."""
    def make():
        m = P(); w, d, h = 26, 18, 6.2; plain_walls(m, w, d, h); flat_roof(m, w, d, h, "white", "grey4", .6); m.b(0, -d / 2 - .4, 0, 13., 1., h + 2., back); [m.b(0, -d / 2 - .94, .3 + k * 1.3, 13. - k * 1.4, .1, .22, c) for k, c in enumerate(("neon_p", "neon_b", "neon_y"))]; m.b(0, -d / 2 - .95, h - 2.4, 12.4, .1, 3.8, "ink"); m.letters(text, 0, h - 1.3, -d / 2 - 1.02, ink, min(.27, 11.6 / sum(len(FONT[c][0]) + 1 for c in text)), .12); [m.b((k - 14) * .43, -d / 2 - .98, z, .16, .1, .16, "bulb") for k in range(29) for z in (h - 2.3, h + 1.15)]
        m.b(0, -d / 2 - 2., 3., 8., 2.8, .4, back, "tar"); m.b(0, -d / 2 - 3.42, 3.08, 8., .06, .2, "neon_y"); glass_doors(m, 0, d / 2 + .9, 4.4, 2.7, "grey4"); [m.b(s * 9.6, -d / 2 - .1, 1., 4., .2, 3.4, c) for s, c in ((-1, "lilac"), (1, "teal"))]; [m.b(s * 9.6 + u, -d / 2 - .22, 1.3 + v, .5, .08, .5, "neon_p" if (u > 0) == (v > 1) else "neon_b") for s in (-1, 1) for u in (-1, 1) for v in (.2, 1.9)]
        [m.b(sx * (w / 2 + .02), x, 0, .3, .5, h, "white") for sx in (-1, 1) for x in spread(4, 5.)]; W, y = on(m, 2, w, d); [door(m, x, y, "grey4", 1.2, 2.2) for x in (-7, 7)]; on(m, 0, w, d); [conditioner(m, x, y, h + .1, 1.7) for x, y in ((-7, 3), (-7, -1), (7, 3))]; topper(m, h); return m
    return make
def top_pad(m, h): m.b(0, 2, h, 3.4, 3.4, 2., "ink", "grey5"); m.b(0, .25, h + .4, 2.4, .1, 1.3, "neon_g"); m.b(0, 2, h + 2., 2.8, 2.8, .4, "red"); m.rod((0, 2, h + 2.3), (.6, 2, h + 4.4), .14, "steel"); m.ball((.65, 2, h + 4.7), .55, "red", 10, 7)
def top_pin(m, h): [m.lathe([(.01, 0), (.62, 0), (.85, 1.), (.7, 2.), (.34, 2.9), (.42, 3.5), (.3, 4.), (.01, 4.15)], ["white", "white", "white", "white", "red", "white", "white"], "z", (x, y, h + .2), 10) for x, y in ((-1.4, 2.4), (1.4, 2.4), (0, 1.2))]; m.ball((3.4, .6, h + 1.2), 1.1, "navy", 12, 9)
def top_skate(m, h): m.solid([(-2, .6, h + 1.2), (2.2, .6, h + 1.2), (2.2, 1.9, h + 1.2), (-2, 1.9, h + 1.2)], [(-2, .7, h + 2.2), (1.4, .7, h + 2.2), (1.4, 1.8, h + 2.2), (-2, 1.8, h + 2.2)], "white"); m.b(-1., 1.25, h + 2.2, 2., 1.1, 1.9, "white"); m.b(-1., 1.25, h + 3.4, 2.1, 1.2, .3, "pink"); m.b(.1, 1.25, h + 1., 4.4, 1.3, .24, "gold"); [m.lathe([(.01, -.2), (.55, -.2), (.55, .2), (.01, .2)], ["orange"] * 3, "x", (0, 0, 0), 10) if False else m.disc(x, y, h + .1, .5, .9, "orange", "red", 10) for x in (-1.5, 1.7) for y in (.8, 1.7)]
def screen():
    """The drive-in cinema's screen; the picture is on the front."""
    m = P(); [m.b(x, .5, 0, .5, .5, 11, "white") for x in (-9, -3, 3, 9)]; [m.rod((x, .6, 7), (x, 3.4, 0), .16, "white") for x in (-9, -3, 3, 9)]; m.b(0, 0, 3., 22, .5, 9.4, "white"); m.b(0, -.22, 3.4, 21.2, .14, 8.6, "ink"); m.b(0, -.27, 3.7, 20.6, .12, 8., "neon_p"); m.b(0, -.3, 3.7, 20.6, .12, 3.4, "navy"); o = [(-4 + 2. * math.cos(a), 7.1 + 2. * math.sin(a)) for a in np_lin(0, math.pi, 12)]; m.solid([(x, -.34, z) for x, z in o], [(x, -.4, z) for x, z in o], "neon_y", "neon_y"); [m.b(-4, -.36, 6.4 - k * .6, 3.4 - k * .5, .08, .2, "neon_y") for k in range(4)]
    m.b(6., -.36, 3.7, .5, .1, 4.6, "black"); [m.solid([(6., -.36, 8.2), (6.2, -.36, 8.2), (6.2, -.42, 8.2), (6., -.42, 8.2)], [(6. + 2.4 * math.cos(a), -.36, 8. + 1.6 * math.sin(a)), (6.3 + 2.4 * math.cos(a), -.36, 7.9 + 1.6 * math.sin(a)), (6.3 + 2.4 * math.cos(a), -.42, 7.9 + 1.6 * math.sin(a)), (6. + 2.4 * math.cos(a), -.42, 8. + 1.6 * math.sin(a))], "black") for a in (0., .7, 1.6, 2.4, 3.2, -.4, 3.6)]; m.b(0, -.3, 11.75, 22.4, 1., .3, "white"); return m
def water_tower():
    m = P(); [m.rod((2.9 * math.cos(a), 2.9 * math.sin(a), 0), (2.2 * math.cos(a), 2.2 * math.sin(a), 9), .2, "white") for a in [TAU * (k + .5) / 6 for k in range(6)]]; [m.rod((2.7 * math.cos(TAU * (k + .5) / 6), 2.7 * math.sin(TAU * (k + .5) / 6), 3 + 3 * (k % 2)), (2.7 * math.cos(TAU * (k + 1.5) / 6), 2.7 * math.sin(TAU * (k + 1.5) / 6), 6 - 3 * (k % 2)), .08, "grey1") for k in range(6)]; m.disc(0, 0, 0, .5, 9, "white", n=8)
    m.lathe([(.5, 8.6), (2.6, 9.2), (3.5, 10.6), (3.5, 12.6), (2.6, 14.), (.01, 14.7)], [B, B, "white", B, BD], "z", (0, 0, 0), 16); m.disc(0, 0, 14.6, .25, .8, "red", n=6); m.b(0, -3.56, 10.9, 5.2, .3, 1.4, "white"); m.letters("KEYS", 0, 11.1, -3.74, "red", .18, .1); return m
MODELS = dict(Police=police, PoliceBox=police_box, Bank=bank, OfficeGlass=office_glass, OfficeStone=office_stone, Clinic=clinic, Apartments=apartments, ShopRow=shop_row(("BOOKS", "PIZZA", "LAUNDRY"), ("teal", "red", "blue")), ShopRowB=shop_row(("RECORDS", "TACOS", "TOYS"), ("lilac", "orange", "green")), ShopRowC=shop_row(("SALON", "DONUTS", "SURF"), ("pink", "wood_l", "teal")), GunShop=gun_shop, Boutique=boutique, MiniMart=mini_mart, Market=market, Hotel=hotel, Townhouse=townhouse, Fountain=fountain,
    GasCanopy=gas_canopy, CarDealer=car_dealer, Burger=burger, Arcade=hall("ARCADE", "navy", "neon_g", top_pad), Bowling=hall("BOWLING", "red_d", "neon_y", top_pin), Rink=hall("ROLLER RINK", "teal_d", "neon_p", top_skate), Screen=screen, WaterTower=water_tower)
if __name__ == "__main__":
    shown = [done(f(), f"Town/{n}") for n, f in MODELS.items()]; store("city"); sheet("ArtSource/sheet_city.png", shown, 2100, 1700)
