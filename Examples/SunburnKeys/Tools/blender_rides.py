"""Everything one can drive that is not in blender_cars.py: more cars, motorbikes, boats and aircraft. The nose looks to +Y.
For cars and bikes 0 is the road, for boats and the seaplane it is the water line. Writes Tools/rides.json. blender --background --python Tools/blender_rides.py"""
import sys; sys.path.insert(0, str(__import__("pathlib").Path(__file__).resolve().parent))
from blender_cars import *
import blender_cars as cars

# ---- cars
def taxi():
    m, W, front, rear = sedan(); m.b(0, -.2, 1.46, .74, .3, .06, "ink"); m.b(0, -.2, 1.52, .7, .26, .2, "neon_w", "gold")
    for s in (-1, 1): [m.b(s * (W / 2 + .012), -1.2 + k * .2, .6 + (k % 2) * .1, .03, .2, .1, "ink") for k in range(13)]
    return m, W, front, rear
def ambulance():
    m = P(); W = 2.2; r = .42; shell(m, W, [(-2.86, .04, .44, 2.34), (-2.78, .03, .38, 2.44), (.86, .03, .36, 2.44), (.96, .05, .36, 2.3), (1.62, .1, .36, 1.42), (2.56, .14, .36, 1.28), (2.72, .2, .42, 1.08)]); arches(m, W, (1.74, -1.7), r, .54)
    m.solid([(-.94, 1.04, 1.5), (.94, 1.04, 1.5), (.94, 1.68, 1.46), (-.94, 1.68, 1.46)], [(-.86, .9, 2.26), (.86, .9, 2.26), (.86, 1.1, 2.26), (-.86, 1.1, 2.26)], "glass", "ink"); m.solid([(-.5, 1.6, 1.52), (-.2, 1.6, 1.52), (-.2, 1.68, 1.52), (-.5, 1.68, 1.52)], [(-.3, 1.08, 2.2), (0, 1.08, 2.2), (0, 1.16, 2.2), (-.3, 1.16, 2.2)], "glass_l")
    for s in (-1, 1):
        m.b(s * (W / 2 - .01), .52, 1.44, .06, .66, .6, "glass"); m.b(s * (W / 2 + .012), -.85, .92, .03, 3.7, .26, "red"); m.b(s * (W / 2 + .012), 1.7, .84, .03, 1.5, .18, "red"); m.b(s * (W / 2 + .02), -1.2, 1.34, .04, .24, .74, "red"); m.b(s * (W / 2 + .02), -1.2, 1.59, .04, .74, .24, "red")
        m.b(s * .8, 2.68, .8, .34, .12, .2, "head"); m.b(s * .96, -2.86, 1.0, .16, .08, .44, "brake"); m.b(s * .46, -2.87, 1.5, .5, .05, .5, "glass_d")
    m.b(0, -1.0, 2.44, .3, 1.1, .05, "red", "red"); m.b(0, -1.0, 2.44, 1.1, .3, .05, "red", "red"); lightbar(m, .5, 2.44, 1.5); m.b(0, -2.4, 2.44, .5, .2, .14, "siren_r"); seams(m, W, .5, 1.4, (.9, .16)); mirrors(m, W, 1.2, 1.44, "ink")
    m.b(0, 2.76, .46, 1.9, .16, .2, "ink"); m.b(0, 2.74, .86, 1.0, .08, .14, "ink"); m.b(0, -2.96, .44, 2.0, .26, .14, "ink", "grey4"); m.b(0, -2.87, .7, .06, .06, 1.5, BX); blinkers(m, (.96, 2.58, 1.06), (.98, -2.82, 1.56)); return m, W, 1.74, -1.7
def bus():
    """A short town bus with a line sign over the windscreen."""
    m = P(); W = 2.5; r = .46; shell(m, W, [(-3.86, .05, .46, 2.72), (-3.76, .03, .38, 2.86), (3.5, .03, .36, 2.86), (3.72, .06, .38, 2.74), (3.8, .1, .46, 2.5)]); arches(m, W, (2.3, -2.2), r, .58)
    for s in (-1, 1):
        [m.b(s * (W / 2 - .01), -3.1 + k * 1.02, 1.36, .06, .84, .84, "win" if k % 3 else "win_l") for k in range(6)]; m.b(s * (W / 2 + .012), -.2, 1.02, .03, 7.0, .14, "white"); m.b(s * .92, 3.8, .84, .34, .1, .24, "head"); m.b(s * 1.06, -3.86, 1.0, .18, .08, .4, "brake"); m.b(s * (W / 2 - .01), 3.1, 1.3, .06, .66, .9, "glass")
    [m.b(W / 2 + .004, y, .5, .03, .56, 1.8, "glass_d") for y in (2.96, -.62)]; [m.b(W / 2 + .012, y, .5, .03, .06, 1.8, "ink") for y in (2.96, -.62)]
    m.b(0, 3.76, 1.24, 2.0, .1, 1.0, "glass", "ink"); m.b(-.5, 3.82, 1.4, .16, .02, .7, "glass_l"); m.b(0, 3.8, 2.34, 1.7, .08, .3, "ink"); m.letters("27", .0, 2.42, 3.92, "neon_y", .06, .05); m.b(0, -3.84, 1.6, 1.8, .08, .7, "glass_d")
    m.b(0, 1.4, 2.86, 1.4, 1.2, .16, "grey1", "white"); m.b(0, -1.8, 2.86, 1.4, 1.6, .16, "grey1", "white"); [m.b(0, y, 2.86, 2.1, .06, .04, BX) for y in (3.0, 0, -3.1)]
    m.b(0, 3.86, .42, 2.3, .16, .22, "ink"); m.b(0, -3.92, .42, 2.3, .16, .22, "ink"); mirrors(m, W, 3.66, 1.9, "ink"); blinkers(m, (1.1, 3.7, 1.06), (1.12, -3.78, 1.5)); return m, W, 2.3, -2.2
def lorry():
    """Its box is white, the cab has the colour."""
    m = P(); W = 2.44; r = .46; m.b(0, -.3, .62, 1.7, 7.3, .26, "ink"); shell(m, W, [(1.84, .04, .56, 2.3), (1.92, .02, .5, 2.4), (3.2, .03, .5, 2.4), (3.5, .08, .52, 1.5), (3.62, .14, .6, 1.3)]); arches(m, W, (2.72, -2.3), r, .56)
    m.solid([(-1.02, 3.1, 1.5), (1.02, 3.1, 1.5), (1.02, 3.56, 1.46), (-1.02, 3.56, 1.46)], [(-.98, 3.0, 2.3), (.98, 3.0, 2.3), (.98, 3.24, 2.3), (-.98, 3.24, 2.3)], "glass", "ink"); m.solid([(-.6, 3.5, 1.52), (-.3, 3.5, 1.52), (-.3, 3.57, 1.52), (-.6, 3.57, 1.52)], [(-.4, 3.2, 2.24), (-.1, 3.2, 2.24), (-.1, 3.29, 2.24), (-.4, 3.29, 2.24)], "glass_l")
    m.b(0, -1.02, .92, W + .02, 5.6, 2.0, "white", "white"); [m.b(0, y, 2.92, W - .1, .06, .03, "grey1") for y in (-3.2, -2.1, -1., .1, 1.2)]
    for s in (-1, 1): m.b(s * (W / 2 + .02), -1.02, 1.3, .03, 5.6, .3, B); m.b(s * (W / 2 + .02), -.4, 1.9, .03, 1.5, .5, "gold"); m.b(s * (W / 2 - .01), 2.5, 1.5, .06, .8, .62, "glass"); m.b(s * .92, 3.62, .82, .34, .1, .24, "head"); m.b(s * 1.04, -3.84, .72, .2, .08, .18, "brake"); m.b(s * .3, -3.84, 1.1, .05, .05, 1.7, "grey3"); m.b(s * 1.0, .3, .36, .3, 1.7, .4, "steel_d")
    m.b(0, 3.68, .46, 2.3, .16, .26, "ink"); m.b(0, 3.64, .98, 1.3, .06, .26, "ink"); m.b(0, -3.86, .44, 2.2, .1, .14, "ink"); mirrors(m, W, 3.24, 1.8, "ink"); blinkers(m, (1.08, 3.5, 1.16), (1.1, -3.78, .5)); return m, W, 2.72, -2.3
def buggy():
    """Open, on fat tyres, for the beach. Whoever drives it can be seen."""
    m = P(); W = 1.96; r = .42; shell(m, W - .5, [(-1.7, .1, .5, .9), (-1.6, .04, .42, .98), (-.2, .02, .4, .8), (.7, .02, .4, .82), (1.5, .14, .42, .74), (1.86, .24, .46, .64)], ch=.08); m.b(0, -.32, .8, 1.16, .98, .05, "ink", "ink"); [m.b(s * .3, -.5, .8, .44, .44, .18, "ink", "grey5") for s in (-1, 1)]; [m.b(s * .3, -.76, .8, .44, .12, .62, "ink", "grey5") for s in (-1, 1)]
    bar = lambda a, b: m.rod(a, b, .05, "white")
    for s in (-1, 1): bar((s * .66, -1.0, .9), (s * .56, -.86, 1.86)); bar((s * .56, -.86, 1.86), (s * .56, .12, 1.8)); bar((s * .56, .12, 1.8), (s * .66, .62, .84)); m.rod((s * .5, 1.36, .5), (s * .9, 1.36, .46), .06, "grey4"); m.rod((s * .5, -1.2, .5), (s * .9, -1.2, .46), .06, "grey4"); m.b(s * .4, 1.78, .66, .3, .12, .2, "head"); m.b(s * .5, -1.72, .78, .26, .08, .14, "brake"); m.b(s * .9, 1.36, .88, .34, .78, .05, B, BL); m.b(s * .9, -1.2, .88, .36, .82, .05, B, BL)
    bar((-.56, -.86, 1.86), (.56, -.86, 1.86)); bar((-.56, .12, 1.8), (.56, .12, 1.8)); m.b(0, .16, 1.84, .96, .1, .12, "head"); m.rod((-.3, .28, .96), (-.3, .1, 1.08), .16, "ink", 8); m.b(0, -1.3, .94, .66, .6, .3, "steel_d", "grey3"); [m.b(s * .2, -1.72, 1.0, .1, .3, .1, "chrome") for s in (-1, 1)]; m.b(0, 1.2, .83, .5, .3, .04, BX)
    blinkers(m, (.68, 1.66, .74), (.66, -1.62, .94)); return m, W, 1.36, -1.2

# ---- motorbikes. Whoever rides sits with the hips .82 above the road and has the hands at (.3, .55, 1.02)
def bike_wheel(r=.33, w=.15):
    m = P(); m.lathe([(r * .7, -w / 2), (r * .95, -w / 2), (r, -w / 2 + .04), (r, w / 2 - .04), (r * .95, w / 2), (r * .7, w / 2)], ["tyre"] * 5, "x", n=14, caps=False); m.lathe([(r * .24, -w / 2), (r * .24, w / 2)], "steel_d", "x", n=8); [m.b(0, math.cos(TAU * k / 5) * r * .45, math.sin(TAU * k / 5) * r * .45 - .035, w * .6, .07, .07, "rim") for k in range(5)]; m.lathe([(r * .72, -w / 2 + .01), (r * .72, w / 2 - .01)], "rim", "x", n=14, caps=False); return m
def motorbike():
    """Fast: a long tank, a low seat and a loud pipe."""
    m = P(); r = .33; f, b = .74, -.7; m.solid([(-.1, -.3, .32), (.1, -.3, .32), (.1, .32, .36), (-.1, .32, .36)], [(-.15, -.28, .66), (.15, -.28, .66), (.15, .3, .7), (-.15, .3, .7)], "steel_d", "grey3"); [m.b(0, .02, .38 + k * .09, .4, .34, .045, "steel") for k in range(3)]
    m.solid([(-.12, -.12, .68), (.12, -.12, .68), (.15, .44, .72), (-.15, .44, .72)], [(-.1, -.1, .92), (.1, -.1, .92), (.17, .4, 1.0), (-.17, .4, 1.0)], B, BL); m.solid([(-.14, -.62, .68), (.14, -.62, .68), (.13, -.08, .66), (-.13, -.08, .66)], [(-.15, -.6, .8), (.15, -.6, .8), (.12, -.06, .8), (-.12, -.06, .8)], "ink", "black")
    m.solid([(-.1, -1.0, .82), (.1, -1.0, .82), (.15, -.56, .7), (-.15, -.56, .7)], [(-.08, -1.02, .96), (.08, -1.02, .96), (.15, -.58, .86), (-.15, -.58, .86)], B, BL); m.b(0, -1.03, .84, .16, .05, .09, "brake"); m.b(0, b, .67, .16, .5, .05, BD)
    for s in (-1, 1): m.rod((s * .1, f, r), (s * .1, .46, 1.0), .035, "chrome"); m.rod((s * .1, b, r), (s * .1, -.26, .46), .035, "ink"); m.rod((s * .14, .48, 1.02), (s * .36, .42, 1.06), .03, "ink"); m.b(s * .34, .42, 1.03, .16, .07, .07, "ink"); m.b(s * .3, .54, 1.12, .12, .04, .09, "ink", "chrome"); m.b(s * .16, .56, .84, .08, .08, .07, "blink_l" if s < 0 else "blink_r"); m.b(s * .14, -.92, .78, .08, .08, .07, "blink_l" if s < 0 else "blink_r"); m.b(s * .2, .14, .26, .16, .08, .05, "ink")
    m.solid([(-.15, .5, .82), (.15, .5, .82), (.1, .74, .84), (-.1, .74, .84)], [(-.13, .44, 1.08), (.13, .44, 1.08), (.08, .6, 1.02), (-.08, .6, 1.02)], B, "glass_l"); m.b(0, .74, .86, .15, .05, .13, "head"); m.b(0, f, .67, .15, .42, .04, B, BL); m.rod((.17, .16, .32), (.19, -.5, .36), .05, "chrome", 8); m.rod((.19, -.5, .36), (.21, -.96, .48), .065, "ink", 8); m.b(0, -1.06, .56, .22, .03, .14, "paper"); return m, .72, f, b, r
def scooter():
    """Small, round and slow."""
    m = P(); r = .26; f, b = .62, -.56; m.solid([(-.2, -.02, .24), (.2, -.02, .24), (.2, .44, .24), (-.2, .44, .24)], [(-.2, -.02, .32), (.2, -.02, .32), (.18, .44, .32), (-.18, .44, .32)], "ink", "grey4"); m.solid([(-.2, .42, .28), (.2, .42, .28), (.17, .54, .3), (-.17, .54, .3)], [(-.16, .34, .96), (.16, .34, .96), (.12, .44, .96), (-.12, .44, .96)], B, BL)
    m.solid([(-.17, -.84, .4), (.17, -.84, .4), (.2, -.02, .28), (-.2, -.02, .28)], [(-.12, -.8, .74), (.12, -.8, .74), (.15, -.06, .72), (-.15, -.06, .72)], B, BL); m.b(0, -.4, .73, .28, .68, .1, "wood_d", "wood"); m.b(0, -.86, .54, .16, .05, .1, "brake"); m.b(0, f, .48, .17, .44, .06, B, BL); m.rod((0, f, r), (0, .42, .9), .05, "chrome"); m.b(0, .5, .92, .16, .1, .14, "head", B); m.b(0, -.86, .74, .3, .24, .04, "chrome"); m.b(0, -.86, .78, .32, .28, .24, "white", BL)
    for s in (-1, 1): m.rod((s * .08, .42, 1.0), (s * .32, .34, 1.02), .03, "ink"); m.b(s * .3, .44, 1.08, .1, .04, .08, "chrome"); m.b(s * .15, .53, .74, .07, .06, .06, "blink_l" if s < 0 else "blink_r"); m.b(s * .15, -.84, .5, .06, .06, .06, "blink_l" if s < 0 else "blink_r")
    m.rod((.18, -.3, .22), (.2, -.8, .28), .05, "chrome", 8); return m, .66, f, b, r

# ---- boats. 0 is the water line
def hull(m, rows, side, rim="white", low="ink", inside=None):
    """rows: y, half width at the edge, half width at the water, bottom, edge. From the stern to the bow."""
    ring = lambda y, a, w, z0, z1: [(0, y, z0), (w * .8, y, z0 + .12), (w, y, .1), (a, y, z1 - .12), (a, y, z1), (-a, y, z1), (-a, y, z1 - .12), (-w, y, .1), (-w * .8, y, z0 + .12)]
    rr = [ring(*r) for r in rows]; m.grid(rr, lambda r, c: low if c in (0, 1, 7, 8) else rim if c in (3, 5) else (inside or rim) if c == 4 else side, True); m.face(rr[0][::-1], side)
def motor_boat():
    m = P(); hull(m, [(-3.1, 1.06, .9, -.35, .62), (-1.0, 1.16, 1.0, -.4, .64), (1.2, 1.08, .8, -.34, .72), (2.6, .62, .36, -.16, .86), (3.4, .06, .03, .2, .98)], B, "white"); m.b(0, -1.2, .6, 1.86, 3.5, .07, "wood_l", "wood_l"); m.solid([(-.96, .56, .64), (.96, .56, .64), (.86, 1.5, .72), (-.86, 1.5, .72)], [(-.86, .62, .92), (.86, .62, .92), (.7, 1.44, .84), (-.7, 1.44, .84)], "white", "white")
    m.solid([(-.84, .66, .9), (.84, .66, .9), (.8, .78, .9), (-.8, .78, .9)], [(-.7, .36, 1.42), (.7, .36, 1.42), (.66, .44, 1.42), (-.66, .44, 1.42)], "glass_l"); [m.b(s * .45, -.45, .66, .6, .5, .24, "white", "cream") for s in (-1, 1)]; [m.b(s * .45, -.7, .66, .6, .13, .66, "white", "cream") for s in (-1, 1)]; m.b(0, -2.2, .66, 1.7, .56, .3, "white", "cream"); m.rod((-.45, .34, 1.0), (-.45, .2, 1.1), .16, "ink", 8)
    for s in (-1, 1): m.b(s * 1.12, -.9, .3, .05, 4.0, .12, "white"); m.b(s * .5, 2.2, .86, .1, .5, .05, "chrome")
    m.b(0, -3.24, .1, .44, .4, .74, "ink"); m.b(0, -3.3, .84, .5, .6, .3, "white", B); m.b(0, 3.1, .94, .14, .14, .1, "chrome"); m.b(-.9, -2.95, .64, .06, .06, .7, "chrome"); m.b(-.9, -2.95, 1.34, .12, .12, .1, "bulb"); return m
def fishing_boat():
    m = P(); hull(m, [(-4.0, 1.3, 1.1, -.45, .92), (-2.0, 1.5, 1.3, -.55, .9), (1.4, 1.42, 1.14, -.5, 1.06), (3.2, .86, .5, -.26, 1.36), (4.3, .08, .04, .2, 1.62)], B, "white"); m.b(0, -1.7, .84, 2.5, 4.3, .1, "wood", "wood_l"); [m.b(s * 1.36, -1.6, .94, .1, 4.5, .3, "white", B) for s in (-1, 1)]; m.b(0, -3.9, .94, 2.5, .12, .3, "white", B)
    m.b(0, 1.0, 1.0, 1.7, 1.9, 1.5, "white"); m.b(0, 1.0, 1.72, 1.74, 1.5, .5, "glass"); m.b(0, 1.0, 1.72, 1.2, 1.94, .5, "glass"); m.b(-.3, 1.975, 1.76, .14, .02, .42, "glass_l"); m.b(0, 1.0, 2.5, 2.0, 2.3, .12, B, BL); m.b(.4, .7, 2.62, .3, .3, .3, "orange", "red"); m.b(-.5, 1.6, 2.62, .24, .24, .18, "head"); m.rod((0, .1, 1.0), (0, -.1, 4.5), .07, "wood_d"); m.rod((0, -.06, 3.4), (0, -2.9, 3.0), .05, "wood_d"); [m.rod((0, -.1, 4.4), (s * 1.3, -2.6, 1.2), .02, "ink") for s in (-1, 1)]; m.rod((0, -2.8, 3.0), (0, -2.9, 1.3), .02, "ink"); m.b(0, -.1, 4.5, .12, .12, .12, "bulb")
    m.b(-.7, -2.6, .94, .7, .5, .4, "sky", "grey1"); m.b(-.7, -2.0, .94, .7, .5, .4, "gold", "butter"); m.clump((.6, -2.9, 1.1), .5, "teal_d", 3, .5, 8, 5); m.b(.7, -1.6, .94, .5, .5, .3, "red", "red_d"); [m.lathe([(.12, -.07), (.26, -.07), (.26, .07), (.12, .07)], ["orange"] * 3, "x", (s * 1.47, y, .82), 10) for s in (-1, 1) for y in (-2.8, -1.0)]; m.b(0, 3.7, 1.5, .5, .1, .1, "chrome"); m.b(0, 3.2, 1.3, .3, .5, .2, "grey4"); return m
def police_boat():
    m = P(); hull(m, [(-3.7, 1.24, 1.06, -.42, .8), (-1.4, 1.36, 1.16, -.48, .8), (1.4, 1.24, .92, -.4, .9), (3.0, .7, .4, -.18, 1.1), (4.0, .06, .03, .2, 1.24)], "navy", "white"); m.b(0, -2.2, .76, 2.3, 2.7, .08, "grey1", "grey1"); m.b(0, .5, .86, 1.9, 2.5, .34, "white"); m.frustum(-.9, .9, -.7, 1.7, 1.2, -.78, .78, -.6, 1.1, 1.86, ["glass_d", "glass", "glass", "glass"], "ink"); m.b(0, .2, 1.86, 1.9, 2.0, .1, "white", "blue"); [m.b(s * .84, y, 1.2, .08, .1, .68, "white") for s in (-1, 1) for y in (-.64, .4)]; m.b(-.3, 1.52, 1.4, .2, .04, .2, "glass_l")
    for s in (-1, 1): m.b(s * 1.32, -1.2, .46, .05, 4.4, .12, "gold"); m.rod((s * 1.16, -3.6, .86), (s * 1.24, -.9, .86), .001, "ink"); [m.b(s * 1.2, y, .84, .06, .06, .5, "chrome") for y in (-3.5, -2.5, -1.5)]; m.b(s * 1.2, -2.5, 1.3, .06, 2.1, .06, "chrome"); m.b(s * .5, -3.9, .1, .4, .4, .7, "ink"); m.b(s * .5, -3.96, .8, .46, .56, .3, "white", "navy")
    m.at = Matrix.Translation((0, .1, 1.96)); lightbar(m, 0, 0, 1.3); m.at = Matrix(); m.rod((0, -.66, 1.96), (0, -.7, 3.1), .04, "grey4"); m.b(0, -.7, 2.6, .7, .1, .14, "white"); m.b(.5, 1.0, 1.96, .28, .28, .24, "ink"); m.b(.5, 1.16, 2.0, .2, .06, .16, "head"); m.b(0, 2.2, .98, .7, .8, .06, "grey4"); m.b(0, -2.6, .84, 1.4, .5, .3, "white", "navy"); return m

# ---- aircraft
def civil_helicopter():
    """The same machine with the colours swapped for those of the renderer."""
    m = helicopter(); swap = dict(navy="paint_d", blue="paint", gold="paint_x"); lamps = ("siren_r", "siren_b"); m.m = [swap.get(c, "white" if c in lamps else c) for c in m.m]; return m
def army_helicopter(): m = helicopter(); swap = dict(navy="paint_d", blue="paint", gold="paint_x", white="paint_l", siren_r="paint_x", siren_b="paint_x"); m.m = [swap.get(c, c) for c in m.m]; return m
def seaplane():
    """A high cream wing with coloured tips, a red body and two floats. The propeller is a model of its own. 0 is the water line."""
    m = P(); ring = lambda y, w, z0, z1: [(-w * .55, y, z0), (w * .55, y, z0), (w, y, z0 + (z1 - z0) * .35), (w, y, z0 + (z1 - z0) * .7), (w * .62, y, z1), (-w * .62, y, z1), (-w, y, z0 + (z1 - z0) * .7), (-w, y, z0 + (z1 - z0) * .35)]
    rr = [ring(-4.5, .12, 1.9, 2.3), ring(-3.0, .34, 1.5, 2.36), ring(-1.1, .62, 1.16, 2.5), ring(.9, .68, 1.06, 2.56), ring(1.7, .66, 1.08, 2.2), ring(2.7, .58, 1.16, 2.1), ring(3.0, .44, 1.3, 2.0)]; m.grid(rr, lambda r, c: "cream" if c in (2, 6) and r in (1, 2, 3) else BD if c in (0, 1, 7) else BL if c in (3, 4, 5) else B, True); m.face(rr[0][::-1], BD); m.face(rr[-1], "ink")
    m.solid([(-.6, .86, 2.1), (.6, .86, 2.1), (.56, 1.72, 2.14), (-.56, 1.72, 2.14)], [(-.54, .8, 2.78), (.54, .8, 2.78), (.46, 1.14, 2.78), (-.46, 1.14, 2.78)], "glass"); [m.b(s * .665, y, 1.86, .06, w, .42, "glass") for s in (-1, 1) for y, w in ((.35, .74), (-.5, .62))]; m.b(-.2, 1.5, 2.36, .12, .05, .26, "glass_l")
    m.b(0, .3, 2.72, 10.6, 1.7, .16, "cream", "cream"); m.b(0, 1.1, 2.72, 10.6, .16, .12, "white", "white"); [m.b(s * 4.75, .3, 2.71, 1.12, 1.74, .18, B, BL) for s in (-1, 1)]; [m.b(s * 4.05, .3, 2.71, .16, 1.73, .18, "ink", "navy") for s in (-1, 1)]; [m.b(s * 2.6, -.46, 2.73, 2.5, .05, .17, "wood_l") for s in (-1, 1)]; m.b(-5.3, .5, 2.76, .06, .2, .1, "siren_r"); m.b(5.3, .5, 2.76, .06, .2, .1, "sig_g"); m.b(0, .3, 2.6, 1.0, 1.4, .16, BD)
    m.b(0, -4.0, 2.2, 3.6, .92, .1, "cream", "cream"); [m.b(s * 1.6, -4.0, 2.19, .42, .94, .12, B, BL) for s in (-1, 1)]; m.solid([(-.06, -3.5, 2.24), (.06, -3.5, 2.24), (.06, -4.6, 2.24), (-.06, -4.6, 2.24)], [(-.05, -4.1, 3.3), (.05, -4.1, 3.3), (.05, -4.66, 3.3), (-.05, -4.66, 3.3)], B, BL); m.solid([(-.075, -3.78, 2.7), (.075, -3.78, 2.7), (.075, -4.62, 2.7), (-.075, -4.62, 2.7)], [(-.07, -3.92, 2.94), (.07, -3.92, 2.94), (.07, -4.63, 2.94), (-.07, -4.63, 2.94)], "cream")
    m.lathe([(.5, -.1), (.56, 0), (.5, .12), (.3, .16)], ["ink", "steel_d", "ink"], "y", at=(0, 3.0, 1.66), n=10); [m.b(s * .5, 2.4, 1.3, .14, .5, .1, "chrome") for s in (-1, 1)]
    for s in (-1, 1):
        x = s * 1.36; f = lambda y, w, z0, z1: [(x, y, z0), (x + w, y, z0 + .18), (x + w, y, z1), (x - w, y, z1), (x - w, y, z0 + .18)]; ff = [f(-3.1, .12, .1, .3), f(-1.4, .34, -.2, .34), f(.4, .38, -.32, .36), f(2.2, .34, -.24, .4), f(3.1, .1, .12, .46)]; m.grid(ff, lambda r, c: "cream" if c == 2 else "ink" if c in (0, 4) else B, True); m.face(ff[0][::-1], BD); m.face(ff[-1], B); m.b(x, -.1, .34, .3, 3.6, .04, "white", "cream")
        [m.rod((x, y, .36), (s * .5, y * .8, 1.2), .06, "cream") for y in (1.5, -1.0)]; m.rod((s * .62, .2, 1.3), (s * 3.0, .3, 2.72), .07, "cream"); m.rod((x, 1.5, .4), (x, -1.0, .4), .03, "ink"); m.b(x, -3.1, -.1, .05, .2, .4, "ink")
    m.rod((-1.36, 1.5, .38), (1.36, 1.5, .38), .05, "cream"); m.rod((-1.36, -1.0, .38), (1.36, -1.0, .38), .05, "cream"); return m
def propeller():
    """Turns around y. Two blades with yellow tips."""
    m = P(); m.lathe([(.0, .3), (.14, .16), (.18, 0), (.18, -.1)], ["red", "red", "ink"], "y", n=8); [m.b(s * .62, 0, -.08, .9, .05, .17, "ink") for s in (-1, 1)]; [m.b(s * 1.14, 0, -.075, .18, .055, .16, "neon_y") for s in (-1, 1)]; return m
def wake():
    """Foam behind a boat: a flat tongue of short strips. Its scale follows the speed."""
    m = P(); g = random.Random(5); [m.b(s * (.25 + k * .16) + g.uniform(-.1, .1), -k * .5, 0, .5 + g.uniform(0, .4), .2, .02, "white", rot=s * .5) for k in range(12) for s in (-1, 1)]; [m.b(g.uniform(-.5, .5), -k * .42, 0, .5, .16, .02, "sky") for k in range(10)]; return m

CARS = dict(Taxi=taxi, Ambulance=ambulance, Bus=bus, Lorry=lorry, Buggy=buggy); BIKES = dict(Motorbike=motorbike, Scooter=scooter); BOATS = dict(MotorBoat=motor_boat, FishingBoat=fishing_boat, PoliceBoat=police_boat)
if __name__ == "__main__":
    shown = []; info = {}; fits = lambda o: [[g(v[i] for v in o.bound_box) for g in (min, max)] for i in range(3)]; size = lambda b: dict(length=round(b[1][1] - b[1][0], 3), height=round(b[2][1], 3), middle=round((b[1][1] + b[1][0]) / 2, 3))
    def turned(o, angles):
        for t in angles: c = o.copy(); c.data = o.data.copy(); bpy.context.collection.objects.link(c); c.data.transform(Matrix.Rotation(math.radians(t), 4, "Z")); shown.append(c)
    def whole(name, *at):
        parts = []
        for o, p in at: c = o.copy(); c.data = o.data.copy(); bpy.context.collection.objects.link(c); c.location = p; parts.append(c)
        bpy.context.view_layer.update(); return join(parts, name + "Whole")
    tyres = {"Wheel": (cars.wheel(), .36), "WheelBig": (cars.wheel(.42, .3), .42), "WheelBus": (cars.wheel(.46, .3), .46)}; made = {n: (m.object(n), r) for n, (m, r) in tyres.items()}; export(made["WheelBus"][0], "Cars/WheelBus"); KIND = dict(Taxi="Wheel", Ambulance="WheelBig", Bus="WheelBus", Lorry="WheelBus", Buggy="WheelBig")
    for n, f in CARS.items():
        m, W, front, rear = f(); o = done(m, f"Cars/{n}"); w_, r = made[KIND[n]]; info[n] = dict(width=W, **size(fits(o)), track=round(W / 2 - .1, 3), front=front, rear=rear, wheel=r, tyre=KIND[n]); turned(whole(n, (o, (0, 0, 0)), *[(w_, (s * (W / 2 - .1), y, r)) for s in (-1, 1) for y in (front, rear)]), (0, 60, 130, 200))
    for n, f in BIKES.items():
        m, W, front, rear, r = f(); o = done(m, f"Cars/{n}"); w_ = done(bike_wheel(r, .15 if r > .3 else .14), f"Cars/{n}Wheel"); info[n] = dict(width=W, **size(fits(o)), track=.16, front=front, rear=rear, wheel=r, tyre=f"{n}Wheel"); turned(whole(n, (o, (0, 0, 0)), (w_, (0, front, r)), (w_, (0, rear, r))), (0, 60, 130, 200))
    for n, f in BOATS.items(): o = done(f(), f"Cars/{n}"); b = fits(o); info[n] = dict(width=round(b[0][1] - b[0][0], 3), low=round(b[2][0], 3), **size(b)); turned(o, (0, 60, 200))
    done(wake(), "Cars/Wake"); spin, tail_, prop = done(rotor(), "Cars/Rotor"), done(tail(), "Cars/TailRotor"), done(propeller(), "Cars/Propeller")
    for n, f in dict(Helicopter=civil_helicopter, ArmyHelicopter=army_helicopter).items(): o = done(f(), f"Cars/{n}"); turned(whole(n, (o, (0, 0, 0)), (spin, (0, -.1, 3.14)), (tail_, (.1, -6.4, 2.5))), (60, 200))
    o = done(seaplane(), "Cars/Seaplane"); info["Seaplane"] = dict(width=10.6, **size(fits(o))); turned(whole("Seaplane", (o, (0, 0, 0)), (prop, (0, 3.2, 1.66))), (0, 60, 130, 200, 290))
    (ROOT / "Tools/rides.json").write_text(json.dumps(info, indent=1)); bpy.context.view_layer.update(); sheet("ArtSource/sheet_rides.png", shown, 760, 900)
    for c in shown: bpy.data.objects.remove(c)
    for o in bpy.data.objects: o.hide_render = False
    store("rides")
