"""Cars and their wheel; the nose looks to +Y. Writes Tools/cars.json. blender --background --python Tools/blender_cars.py"""
import sys; sys.path.insert(0, str(__import__("pathlib").Path(__file__).resolve().parent))
from pix import *
B, BD, BL, BX = "paint", "paint_d", "paint_l", "paint_x"; R = .36
def shell(m, W, rows, top=None, ch=.12):
    """Body from cross sections (y, how much narrower at the top, bottom, top) with a sill, a shoulder and a rounded upper edge."""
    ring = lambda y, t, z0, z1: [(W / 2 - .12, y, z0), (W / 2 - .02, y, z0 + .14), (W / 2, y, z0 + (z1 - z0) * .6), (W / 2 - t * .5 - .03, y, z1 - ch), (W / 2 - t - ch, y, z1), (-W / 2 + t + ch, y, z1), (-W / 2 + t * .5 + .03, y, z1 - ch), (-W / 2, y, z0 + (z1 - z0) * .6), (-W / 2 + .02, y, z0 + .14), (-W / 2 + .12, y, z0)]
    rr = [ring(*r) for r in rows]; m.grid(rr, lambda r, c: "ink" if c in (0, 8, 9) else BD if c in (1, 7) else BL if c in (3, 5) else (top[r] if top and c == 4 else B), True); m.face(rr[0][::-1], BD); m.face(rr[-1], B)
def cabin(m, W, y0, y1, z0, z1, back, front, tight=.2, roof=B, posts=(), roof_top=None):
    """Glass from y0 (rear) to y1 at the belt line, leaning in by back and front; roof plate and posts in the colour of the car."""
    a, b = W / 2 - .1, W / 2 - .1 - tight; Y0, Y1 = y0 + back, y1 - front; m.frustum(-a, a, y0, y1, z0, -b, b, Y0, Y1, z1, ["glass_d", "glass", "glass", "glass"], "ink")
    m.frustum(-b - .05, b + .05, Y0 - .06, Y1 + .06, z1 - .03, -b + .06, b - .06, Y0 + .04, Y1 - .04, z1 + .07, roof, roof_top or roof)
    bar = lambda p, q, t=.05: m.solid([(p[0] - t, p[1] - t, p[2]), (p[0] + t, p[1] - t, p[2]), (p[0] + t, p[1] + t, p[2]), (p[0] - t, p[1] + t, p[2])], [(q[0] - t, q[1] - t, q[2]), (q[0] + t, q[1] - t, q[2]), (q[0] + t, q[1] + t, q[2]), (q[0] - t, q[1] + t, q[2])], roof)
    for s in (-1, 1):
        bar((s * a, y0, z0), (s * b, Y0, z1), .07); bar((s * a, y1, z0), (s * b, Y1, z1), .06)
        for p in posts: u = (p - y0) / (y1 - y0); bar((s * a, p, z0), (s * b, Y0 + (Y1 - Y0) * u, z1), .055)
    m.solid([(-a * .7, y1 - .06, z0 + .06), (-a * .45, y1 - .06, z0 + .06), (-a * .45, y1 - .02, z0 + .06), (-a * .7, y1 - .02, z0 + .06)], [(-b * .2, Y1 + .02, z1 - .08), (b * .05, Y1 + .02, z1 - .08), (b * .05, Y1 + .07, z1 - .08), (-b * .2, Y1 + .07, z1 - .08)], "glass_l")
    for s in (-1, 1): m.solid([(s * (a + .005), y0 + (y1 - y0) * .62, z0 + .06), (s * (a + .02), y0 + (y1 - y0) * .62, z0 + .06), (s * (a + .02), y0 + (y1 - y0) * .68, z0 + .06), (s * (a + .005), y0 + (y1 - y0) * .68, z0 + .06)], [(s * (b + .005), y0 + (y1 - y0) * .54, z1 - .08), (s * (b + .02), y0 + (y1 - y0) * .54, z1 - .08), (s * (b + .02), y0 + (y1 - y0) * .6, z1 - .08), (s * (b + .005), y0 + (y1 - y0) * .6, z1 - .08)], "glass_l")
def arches(m, W, ys, z=R, r=R + .08):
    for y in ys:
        for s in (-1, 1): o = [(y + r * math.cos(TAU * k / 14), max(.2, z + r * math.sin(TAU * k / 14))) for k in range(14)]; m.solid([(s * (W / 2 - .3), a, b) for a, b in o], [(s * (W / 2 + .012), a, b) for a, b in o], "ink", "ink")
def seams(m, W, z0, z1, ys):
    for y in ys: [m.b(s * (W / 2 + .004), y, z0, .02, .05, z1 - z0, BX) for s in (-1, 1)]
    for y in ys[:-1]: [m.b(s * (W / 2 + .01), y + .2, z1 - .12, .03, .2, .06, "chrome") for s in (-1, 1)]
def mirrors(m, W, y, z, mat=B): [m.b(s * (W / 2 + .06), y, z, .22, .15, .14, mat) for s in (-1, 1)]
def blinkers(m, front, rear):
    """Indicators at the corners: (x, y, z) of the front and the rear pair. The shader blinks them."""
    for s in (-1, 1): n = "blink_l" if s < 0 else "blink_r"; m.b(s * front[0], front[1], front[2], .2, .24, .14, n); m.b(s * rear[0], rear[1], rear[2], .2, .2, .14, n)
def plate(m, y, z, s): m.b(0, y, z, .42, .05, .16, "paper"); m.b(0, y + s * .02, z + .05, .3, .05, .06, "navy")

def coupe():
    m = P(); W = 1.96; shell(m, W, [(-2.28, .14, .3, .8), (-2.18, .06, .22, .9), (-1.3, .02, .2, .93), (.1, .02, .2, .88), (.9, .05, .2, .82), (1.9, .12, .2, .66), (2.22, .2, .24, .56), (2.32, .3, .3, .46)]); cabin(m, W, -1.62, .72, .86, 1.24, .82, .78, .24, B, (-.45,)); arches(m, W, (1.42, -1.42))
    m.b(0, 1.2, .775, .9, .5, .05, BD); [m.b(s * .3, 1.2, .8, .16, .4, .05, "ink") for s in (-1, 1)]; [m.b(s * .32, 1.75, .70, .07, .7, .05, BX, rot=s * .1) for s in (-1, 1)]; seams(m, W, .3, .84, (.55, -.62)); mirrors(m, W, .5, .84)
    for s in (-1, 1): m.b(s * .7, 2.13, .5, .42, .26, .12, "head"); m.b(s * .66, -2.25, .62, .5, .1, .14, "brake"); m.b(s * .84, -2.0, .9, .08, .2, .26, "ink"); m.b(s * .5, -2.3, .26, .18, .1, .1, "chrome")
    blinkers(m, (.86, 2.0, .56), (.86, -2.17, .76)); m.b(0, -2.08, 1.14, 1.9, .34, .07, "ink", B); m.b(0, 2.3, .26, 1.2, .1, .14, "ink"); m.b(0, -2.27, .3, 1.5, .08, .16, "ink"); plate(m, -2.31, .46, -1); m.b(0, -1.95, .885, 1.3, .06, .05, BX); return m, W, 1.42, -1.42
def sedan():
    m = P(); W = 1.92; shell(m, W, [(-2.42, .12, .34, .86), (-2.32, .05, .26, .98), (-1.4, .02, .24, 1.0), (.8, .02, .24, .97), (2.0, .07, .24, .86), (2.36, .14, .28, .74), (2.44, .2, .34, .62)]); cabin(m, W, -1.62, 1.02, .97, 1.42, .6, .68, .2, B, (-.72, .16)); arches(m, W, (1.5, -1.46))
    m.b(0, 1.62, .895, 1.3, .06, .05, BX); m.b(0, 1.2, .93, 1.3, .06, .04, BX); seams(m, W, .34, .92, (.92, -.06, -.98)); mirrors(m, W, .82, .94); m.b(0, -1.78, .99, 1.5, .06, .04, BX)
    for s in (-1, 1): m.b(s * .68, 2.36, .56, .4, .14, .16, "head"); m.b(s * .7, -2.39, .66, .38, .1, .2, "brake"); m.b(s * (W / 2), 0, .42, .05, 3.0, .07, "chrome")
    blinkers(m, (.86, 2.27, .7), (.86, -2.31, .87)); m.b(0, 2.41, .5, .8, .1, .2, "ink"); [m.b((k - 2) * .15, 2.44, .5, .05, .08, .2, "chrome") for k in range(5)]; m.b(0, 2.44, .28, 1.8, .16, .16, "chrome"); m.b(0, -2.44, .3, 1.8, .14, .16, "chrome"); plate(m, -2.44, .62, -1); return m, W, 1.5, -1.46
def pickup():
    m = P(); W = 2.04; shell(m, W, [(-2.7, .04, .42, 1.08), (-2.62, .02, .34, 1.12), (-.7, .02, .32, 1.12), (1.0, .02, .32, 1.1), (2.35, .06, .32, 1.02), (2.62, .12, .36, .9), (2.7, .18, .42, .78)]); cabin(m, W, -.72, 1.16, 1.09, 1.68, .16, .62, .16, B, (.1,)); arches(m, W, (1.64, -1.66), .42, .52)
    m.b(0, -1.68, 1.09, 1.68, 1.78, .05, "ink", "road_d"); [m.b(k * .32, -1.68, 1.12, .07, 1.7, .04, "road") for k in range(-2, 3)]; [m.b(s * .93, -1.68, 1.09, .17, 1.98, .16, B, BL) for s in (-1, 1)]; m.b(0, -2.61, 1.09, 1.9, .15, .16, B, BL)
    m.b(.42, -1.4, 1.14, .55, .55, .42, "wood_l", "wood"); m.b(-.36, -2.1, 1.14, .7, .5, .3, "red", "red_d"); seams(m, W, .42, 1.04, (.98, -.02)); mirrors(m, W, 1.0, 1.1, "ink"); m.b(0, 1.55, 1.07, 1.5, .06, .04, BX)
    for s in (-1, 1): m.b(s * .76, 2.62, .66, .34, .14, .2, "head"); m.b(s * .88, -2.69, .72, .2, .1, .3, "brake")
    blinkers(m, (.94, 2.5, .86), (.93, -2.63, 1.02)); m.b(0, 2.68, .62, 1.1, .1, .28, "ink"); m.b(0, 2.72, .72, 1.1, .06, .06, "chrome"); m.b(0, 2.74, .34, 2.0, .18, .2, "chrome"); m.b(0, -2.76, .36, 2.0, .2, .18, "chrome"); m.letters("KEYS", 0, .84, 2.6, "paper", .05, .05) if False else None; plate(m, -2.72, .62, -1); return m, W, 1.64, -1.66
def patrol():
    """The sedan of the police: white doors and roof, a light bar that the lamp bits 4 and 8 switch on."""
    m, W, front, rear = sedan(); [m.b(s * (W / 2 + .006), -.02, .36, .03, 1.86, .6, "white") for s in (-1, 1)]; [m.b(s * (W / 2 + .02), .3, .56, .03, .34, .26, "gold") for s in (-1, 1)]; [m.b(s * (W / 2 + .012), y, .62, .03, .8, .1, "gold") for s in (-1, 1) for y in (1.55, -1.75)]
    m.b(0, -.22, 1.46, 1.3, .98, .05, "white"); m.b(0, -.16, 1.5, 1.24, .3, .08, "ink"); m.b(-.36, -.16, 1.56, .5, .26, .13, "siren_r"); m.b(.36, -.16, 1.56, .5, .26, .13, "siren_b"); m.b(0, -.16, 1.56, .16, .26, .1, "white"); m.b(0, 2.52, .34, 1.1, .08, .42, "ink"); [m.b(s * .5, 2.56, .34, .1, .08, .5, "grey4") for s in (-1, 1)]; m.rod((.5, -1.9, 1.), (.5, -2.05, 1.85), .02, "ink"); return m, W, front, rear
def lightbar(m, y, z, wide=1.24):
    """Lamp bits 4 and 8 switch its two halves."""
    q = wide / 4 - .05; m.b(0, y, z, wide, .32, .08, "ink"); m.b(-q - .06, y, z + .07, q * 2, .28, .14, "siren_r"); m.b(q + .06, y, z + .07, q * 2, .28, .14, "siren_b"); m.b(0, y, z + .07, .14, .28, .1, "white")
def swat():
    """An armoured van: a high box, small windows, a step at the back and a ram at the front."""
    m = P(); W = 2.34; r = .42; shell(m, W, [(-3.02, .04, .46, 2.42), (-2.94, .03, .4, 2.5), (1.02, .03, .38, 2.5), (1.12, .05, .38, 2.42), (1.72, .09, .38, 1.5), (2.72, .13, .38, 1.36), (2.9, .2, .44, 1.16)]); arches(m, W, (1.86, -1.9), r, .54)
    m.solid([(-.96, 1.16, 2.34), (.96, 1.16, 2.34), (.96, 1.2, 2.34), (-.96, 1.2, 2.34)][::-1], [(-1.02, 1.68, 1.58), (1.02, 1.68, 1.58), (1.02, 1.74, 1.58), (-1.02, 1.74, 1.58)][::-1], "glass_d"); m.solid([(-1.0, 1.2, 1.55), (1.0, 1.2, 1.55), (1.0, 1.76, 1.55), (-1.0, 1.76, 1.55)], [(-.92, 1.06, 2.36), (.92, 1.06, 2.36), (.92, 1.24, 2.36), (-.92, 1.24, 2.36)], "glass", "ink"); m.solid([(-.06, 1.3, 1.56), (.06, 1.3, 1.56), (.06, 1.8, 1.56), (-.06, 1.8, 1.56)], [(-.05, 1.1, 2.38), (.05, 1.1, 2.38), (.05, 1.28, 2.38), (-.05, 1.28, 2.38)], B)
    for s in (-1, 1): m.b(s * (W / 2 - .01), .62, 1.52, .06, .7, .62, "glass"); [m.b(s * (W / 2 - .01), y, 1.72, .06, .42, .3, "glass_d") for y in (-.45, -1.25, -2.05)]; m.b(s * (W / 2 + .02), -.95, 1.12, .05, 3.7, .16, "white"); m.b(s * (W / 2 + .1), -.02, .4, .24, 2.3, .1, "ink", "grey4")
    m.b(0, -1.0, 2.5, 1.5, .1, .07, BX); m.disc(.0, -1.75, 2.5, .42, .1, BD, BX, 10); m.b(0, -.55, 2.5, 1.5, .1, .07, BX); [m.b(x, -1.0, 2.5, .09, 3.6, .07, BX) for x in (-.8, .8)]
    lightbar(m, .72, 2.5, 1.5); seams(m, W, .5, 1.5, (.98, .22)); mirrors(m, W, 1.3, 1.5, "ink"); m.b(0, 2.06, 1.44, 1.2, .5, .05, BX)
    for s in (-1, 1): m.b(s * .84, 2.86, .86, .36, .12, .22, "head"); m.b(s * .98, -3.03, 1.1, .16, .08, .5, "brake"); m.b(s * .56, 3.06, .42, .14, .12, .8, "ink")
    m.b(0, 3.08, .5, 1.9, .16, .18, "ink"); m.b(0, 3.08, .92, 1.5, .12, .14, "ink"); m.b(0, -3.12, .44, 2.1, .3, .12, "ink", "grey4"); m.b(0, -3.04, .8, .08, .06, 1.5, BX); [m.b(s * .5, -3.04, 1.72, .5, .06, .36, "glass_d") for s in (-1, 1)]
    blinkers(m, (1.0, 2.76, 1.16), (1.02, -2.99, 1.66)); return m, W, 1.86, -1.9
def army():
    """A truck with a canvas roof. Its middle axle stands still, which nobody sees."""
    m = P(); W = 2.44; r = .52; m.b(0, -.2, .74, 1.9, 7.0, .3, "ink")
    shell(m, W, [(1.38, .04, .7, 2.1), (1.46, .02, .66, 2.2), (2.2, .02, .66, 2.2), (2.3, .06, .66, 1.72), (3.3, .12, .66, 1.6), (3.46, .18, .72, 1.42)]); cabin(m, W - .04, 1.42, 2.42, 2.02, 2.66, .06, .24, .14, BD); m.b(0, -1.34, 1.04, W, 5.1, .8, B, BD); m.b(0, -1.34, 1.78, W + .06, 5.16, .08, BX)
    ring = [(-1.16, 1.86), (-1.12, 2.66), (-.7, 3.02), (.7, 3.02), (1.12, 2.66), (1.16, 1.86)]; m.solid([(x, -3.84, z) for x, z in ring][::-1], [(x, 1.12, z) for x, z in ring][::-1], BL, BD, "ink"); [m.solid([(x * 1.03, y, z + .03) for x, z in ring][::-1], [(x * 1.03, y + .12, z + .03) for x, z in ring][::-1], BD) for y in (-3.7, -2.5, -1.3, -.1, .96)]
    for y in (2.44, -1.5, -2.72): [m.b(s * (W / 2 - .06), y, .98, .5, 1.24, .1, BX) for s in (-1, 1)]
    for s in (-1, 1): m.lathe([(r * .62, s * (W / 2 - .1) - .16), (r * .94, s * (W / 2 - .1) - .16), (r, s * (W / 2 - .1) - .1), (r, s * (W / 2 - .1) + .1), (r * .94, s * (W / 2 - .1) + .16), (r * .62, s * (W / 2 - .1) + .16)], ["tyre"] * 5, "x", at=(0, -2.72, r), n=14, caps=False); m.lathe([(r * .64, s * (W / 2 - .1) - .14), (r * .64, s * (W / 2 - .1) + .14)], "rim_d", "x", at=(0, -2.72, r), n=12)
    for s in (-1, 1): m.b(s * .86, 3.44, 1.1, .32, .1, .26, "head"); m.b(s * 1.04, -3.92, 1.1, .2, .1, .3, "brake"); m.b(s * (W / 2 + .02), 1.9, 1.24, .04, .34, .34, "white")
    m.b(0, 3.56, .78, 2.3, .2, .26, "ink"); m.b(0, 3.5, 1.1, .9, .06, .34, "ink"); mirrors(m, W, 2.26, 2.1, "ink"); blinkers(m, (1.08, 3.32, 1.42), (1.1, -3.92, 1.5)); return m, W, 2.44, -1.5
def armour():
    """Eight wheels, four of them stand still. The tower is a model of its own, because it turns."""
    m = P(); W = 2.7; r = .52; ring = lambda y, a, b, c, z0, z1: [(a, y, z0), (b, y, z0 + .55), (c, y, z1), (-c, y, z1), (-b, y, z0 + .55), (-a, y, z0)]
    rr = [ring(*q) for q in ((-3.3, .8, 1.12, .92, .62, 1.72), (-3.1, .9, 1.35, 1.0, .5, 1.9), (1.7, .9, 1.35, 1.0, .5, 1.9), (2.6, .86, 1.3, .96, .56, 1.56), (3.36, .66, 1.05, .9, .84, 1.24))]; m.grid(rr, lambda k, c: BD if c in (0, 4) else "ink" if c == 5 else B if c in (1, 3) else BL, True); m.face(rr[0][::-1], BD); m.face(rr[-1], B)
    for y in (2.3, .98, -.9, -2.22): [m.b(s * (W / 2 - .16), y, 1.02, .42, 1.2, .08, BX) for s in (-1, 1)]
    for y in (.98, -2.22):
        for s in (-1, 1): c = s * (W / 2 - .1); m.lathe([(r * .62, c - .16), (r * .94, c - .16), (r, c - .1), (r, c + .1), (r * .94, c + .16), (r * .62, c + .16)], ["tyre"] * 5, "x", at=(0, y, r), n=14, caps=False); m.lathe([(r * .64, c - .14), (r * .64, c + .14)], "rim_d", "x", at=(0, y, r), n=12)
    for s in (-1, 1): m.b(s * .98, 3.0, 1.34, .3, .24, .2, "head"); m.b(s * .96, -3.32, 1.3, .24, .1, .2, "brake"); m.b(s * .5, 2.2, 1.72, .5, .4, .12, BD); m.b(s * .5, 2.36, 1.72, .36, .1, .1, "glass_d"); m.b(s * 1.2, -.4, 1.36, .12, 2.0, .3, BD); m.b(s * 1.26, 1.5, 1.32, .04, .36, .36, "white")
    m.b(0, -2.5, 1.9, 1.5, .9, .07, BX); [m.b(0, -2.8 + k * .3, 1.92, 1.3, .12, .09, BD) for k in range(3)]; m.disc(0, .0, 1.88, .86, .08, BX, n=14); blinkers(m, (1.06, 2.82, 1.5), (1.02, -3.24, 1.58)); m.b(0, 3.3, .82, 1.9, .3, .1, "ink"); return m, W, 2.3, -.9
def tower():
    """Its middle is the axis, 0 the roof of the hull."""
    m = P(); a, b = [(-.8, -.9, 0), (.8, -.9, 0), (.92, .3, 0), (.5, 1., 0), (-.5, 1., 0), (-.92, .3, 0)], [(-.6, -.76, .62), (.6, -.76, .62), (.68, .24, .62), (.36, .72, .56), (-.36, .72, .56), (-.68, .24, .62)]; m.solid(a, b, B, BL); m.rod((0, .8, .32), (0, 2.9, .36), .09, BD, 8); m.b(0, 2.9, .26, .24, .34, .22, BX); m.disc(-.26, -.2, .6, .32, .14, BD, BX, 10); m.rod((.42, -.6, .6), (.42, -.75, 2.), .025, "ink"); m.b(.4, .3, .6, .26, .3, .24, "ink"); m.b(.4, .46, .66, .2, .06, .14, "glass_l"); return m
def helicopter():
    """0 is where its skids stand. The rotors are models of their own."""
    m = P(); rr = []
    for y, w, z0, z1 in ((3.0, .3, .95, 1.35), (2.6, .66, .7, 1.75), (1.8, .92, .56, 2.3), (.6, 1.0, .5, 2.55), (-.8, .98, .52, 2.5), (-1.7, .7, .8, 2.36), (-2.2, .34, 1.4, 2.2)): c = (z0 + z1) / 2; rr.append([(w * .6, y, z0), (w, y, z0 + (c - z0) * .55), (w, y, z1 - (z1 - c) * .55), (w * .6, y, z1), (-w * .6, y, z1), (-w, y, z1 - (z1 - c) * .55), (-w, y, z0 + (c - z0) * .55), (-w * .6, y, z0)])
    m.grid(rr, lambda k, c: "glass_d" if k == 0 and c in (1, 2, 3, 4, 5) else "glass" if k < 2 and c in (1, 2, 3, 4, 5) else "white" if c in (0, 6, 7) or c == 1 else "navy" if c in (2, 4) else "blue", True); m.face(rr[0], "glass_d"); m.face(rr[-1][::-1], "navy")
    m.solid([(-.3, -1.9, 1.45), (.3, -1.9, 1.45), (.3, -1.9, 2.1), (-.3, -1.9, 2.1)][::-1], [(-.11, -6.3, 1.95), (.11, -6.3, 1.95), (.11, -6.3, 2.2), (-.11, -6.3, 2.2)][::-1], ["white", "navy", "blue", "navy"], "navy"); m.solid([(-.06, -5.9, 2.0), (.06, -5.9, 2.0), (.06, -6.6, 2.0), (-.06, -6.6, 2.0)], [(-.05, -6.5, 3.2), (.05, -6.5, 3.2), (.05, -6.95, 3.2), (-.05, -6.95, 3.2)], "white", "gold"); m.b(0, -5.2, 2.0, 1.9, .42, .08, "white", "gold")
    m.b(0, -.3, 2.5, .8, 1.5, .34, "navy", "blue"); m.rod((0, -.1, 2.7), (0, -.1, 3.12), .09, "grey4", 8); m.b(0, 1.9, .44, .5, .4, .26, "ink"); m.disc(0, 2.0, .3, .2, .16, "head", "ink", 10)
    for s in (-1, 1): m.b(s * .985, -.1, 1.42, .06, 1.1, .62, "glass"); m.b(s * 1.0, -.62, .92, .05, 1.9, .12, "gold"); m.rod((s * 1.02, 2.1, .1), (s * 1.02, -1.9, .1), .06, "ink"); m.rod((s * 1.02, 2.1, .1), (s * 1.02, 2.5, .34), .06, "ink"); [m.rod((s * .6, y, .6), (s * 1.02, y, .1), .05, "ink") for y in (1.2, -1.1)]
    m.b(-.5, .9, 2.44, .16, .16, .14, "siren_r"); m.b(.5, .9, 2.44, .16, .16, .14, "siren_b"); return m
def rotor():
    m = P(); m.disc(0, 0, -.08, .26, .18, "ink", "grey3", 10)
    for k in range(4): m.at = Matrix.Rotation(k * math.pi / 2, 4, "Z"); m.b(2.45, 0, -.02, 4.3, .24, .05, "ink", "grey4"); m.b(4.42, 0, -.02, .36, .25, .055, "white", "gold")
    m.at = Matrix.Identity(4); return m
def tail():
    m = P(); m.b(0, 0, -.09, .14, .18, .18, "ink"); [m.b(.05, 0, z, .05, .13, .82, "grey2", "gold") for z in (0, -.82)]; m.b(.05, .41, -.065, .05, .82, .13, "grey2", "gold"); m.b(.05, -.41, -.065, .05, .82, .13, "grey2", "gold"); return m
def spikes():
    m = P(); m.b(0, 0, 0, 6.6, .34, .05, "ink", "grey5"); [m.solid([(x - .06, y - .06, .05), (x + .06, y - .06, .05), (x + .06, y + .06, .05), (x - .06, y + .06, .05)], [(x - .012, y - .012, .22), (x + .012, y - .012, .22), (x + .012, y + .012, .22), (x - .012, y + .012, .22)], "chrome") for k in range(22) for x, y in ((-3.15 + k * .3, .07 if k % 2 else -.07),)]; [m.b(s * 3.36, 0, 0, .22, .5, .2, "red", "red") for s in (-1, 1)]; return m
def beam():
    """The circle of the search lamp: a thin ring and four marks."""
    m = P(); n = 40; [m.b(math.cos(TAU * k / n) * 3.05, math.sin(TAU * k / n) * 3.05, 0, .5, .17, .05, "neon_w", rot=TAU * k / n + math.pi / 2) for k in range(n)]; [m.b(math.cos(TAU * k / 4) * 3.4, math.sin(TAU * k / 4) * 3.4, 0, .6, .17, .05, "neon_w", rot=TAU * k / 4) for k in range(4)]; return m
def wheel(r=R, w=.26):
    m = P(); m.lathe([(r * .62, -w / 2), (r * .94, -w / 2), (r, -w / 2 + .05), (r, w / 2 - .05), (r * .94, w / 2), (r * .62, w / 2)], ["tyre"] * 5, "x", n=14, caps=False); m.lathe([(r * .64, -w / 2 + .02), (r * .64, w / 2 - .02)], "rim", "x", n=14)
    for s in (-1, 1): m.lathe([(r * .2, s * (w / 2 - .02)), (r * .2, s * (w / 2 + .01))][::s], "ink", "x", n=8); [m.b(s * (w / 2 - .02), math.cos(TAU * k / 5) * r * .42, math.sin(TAU * k / 5) * r * .42 - .04, .02, .08, .08, "ink") for k in range(5)]
    return m
if __name__ == "__main__":
    shown = []; info = {}; wh = done(wheel(), "Cars/Wheel"); big = done(wheel(.42, .3), "Cars/WheelBig"); huge = done(wheel(.52, .32), "Cars/WheelHuge"); turret = done(tower(), "Cars/ArmourTower"); air = [done(helicopter(), "Police/Helicopter"), done(rotor(), "Police/Rotor"), done(tail(), "Police/TailRotor")]; strip = done(spikes(), "Police/Spikes"); done(beam(), "Police/Beam"); KIND = dict(Pickup=("WheelBig", .42, big), Swat=("WheelBig", .42, big), Army=("WheelHuge", .52, huge), Armour=("WheelHuge", .52, huge))
    for n, f in dict(Coupe=coupe, Sedan=sedan, Pickup=pickup, Patrol=patrol, Swat=swat, Army=army, Armour=armour).items():
        m, W, front, rear = f(); o = done(m, f"Cars/{n}"); tyre, r, w_ = KIND.get(n, ("Wheel", R, wh)); box = [[g(v[i] for v in o.bound_box) for g in (min, max)] for i in range(3)]; info[n] = dict(width=W, length=round(box[1][1] - box[1][0], 3), height=round(box[2][1], 3), middle=round((box[1][1] + box[1][0]) / 2, 3), track=round(W / 2 - .1, 3), front=front, rear=rear, wheel=r, tyre=tyre)
        parts = [o.copy()]; parts[0].data = o.data.copy(); bpy.context.collection.objects.link(parts[0])       # with wheels, for the sheet
        for s in (-1, 1):
            for y in (front, rear): c = w_.copy(); c.data = c.data.copy(); bpy.context.collection.objects.link(c); c.location = (s * (W / 2 - .1), y, r); parts.append(c)
        if n == "Armour": c = turret.copy(); c.data = c.data.copy(); bpy.context.collection.objects.link(c); c.data.transform(Matrix.Rotation(.5, 4, "Z")); c.location = (0, 0, 1.94); parts.append(c)
        bpy.context.view_layer.update(); j = join(parts, f"{n}Whole")
        for t in (0, 60, 130, 200, 290): c = j.copy(); c.data = j.data.copy(); bpy.context.collection.objects.link(c); c.data.transform(Matrix.Rotation(math.radians(t), 4, "Z")); shown.append(c)
    (ROOT / "Tools/cars.json").write_text(json.dumps(info, indent=1)); bpy.context.view_layer.update(); parts = []
    for o, at in zip(air, ((0, 0, 0), (0, -.1, 3.14), (.1, -6.4, 2.5))): c = o.copy(); c.data = o.data.copy(); bpy.context.collection.objects.link(c); c.location = at; parts.append(c)
    bpy.context.view_layer.update(); j = join(parts, "HelicopterWhole")
    for t in (0, 60, 200): c = j.copy(); c.data = j.data.copy(); bpy.context.collection.objects.link(c); c.data.transform(Matrix.Rotation(math.radians(t), 4, "Z")); shown.append(c)
    c = strip.copy(); c.data = strip.data.copy(); bpy.context.collection.objects.link(c); shown.append(c); bpy.context.view_layer.update(); sheet("ArtSource/sheet_cars.png", shown, 620, 620)
    for c in shown: bpy.data.objects.remove(c)
    for o in bpy.data.objects: o.hide_render = False
    store("cars")
