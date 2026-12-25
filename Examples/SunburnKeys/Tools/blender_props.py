"""Plants and street things. blender --background --python Tools/blender_props.py"""
import sys; sys.path.insert(0, str(__import__("pathlib").Path(__file__).resolve().parent))
from pix import *
def trunk(m, pts, r0, r1, mat="bark"): m.tube(pts, [r0 + (r1 - r0) * k / (len(pts) - 1) for k in range(len(pts))], mat, 7, 3)
def tree(seed, spread, high, clumps, ramp="leaf", rad=1.7):
    m = P(); g = random.Random(seed); trunk(m, [(0, 0, -.1), (.1, .05, high * .22), (0, 0, high * .42)], .34, .24)
    for k in range(4): a = TAU * k / 4 + g.uniform(-.4, .4); trunk(m, [(0, 0, high * .36), (math.cos(a) * spread * .3, math.sin(a) * spread * .3, high * .52), (math.cos(a) * spread * .58, math.sin(a) * spread * .58, high * .7)], .2, .1)
    for k in range(clumps):
        a = TAU * k / clumps + g.uniform(-.25, .25); d = spread * (.62 if k % 3 else .36) * g.uniform(.85, 1.1); m.clump((math.cos(a) * d, math.sin(a) * d, high * (.66 if k % 3 else .8) + g.uniform(-.3, .3)), rad * g.uniform(.85, 1.15), ramp, seed * 31 + k, .74)
    m.clump((0, 0, high * .84), rad * 1.25, ramp, seed * 31 + 99, .72); return m
def palm(seed, high, lean, fronds=10, long=2.7):
    m = P(); g = random.Random(seed); top = V((lean, lean * .3, high)); n = 11; pts = [V((lean * (k / n) ** 1.8, lean * .3 * (k / n) ** 1.8, high * k / n)) for k in range(n + 1)]
    for k in range(n): m.tube([pts[k], pts[k + 1]], [.2 - .07 * k / n + .05, .2 - .07 * k / n - .01], "bark_l" if k % 2 else "bark", 7)
    for k in range(5): a = TAU * k / 5; m.ball((top.x + math.cos(a) * .2, top.y + math.sin(a) * .2, top.z - .2), .15, "wood_d", 6, 4)
    for k in range(fronds + 4):
        up = k >= fronds; a = TAU * k / (4 if up else fronds) + g.uniform(-.16, .16); L = long * (g.uniform(.6, .7) if up else g.uniform(.88, 1.1)); droop = .55 if up else g.uniform(1.15, 1.5); rows = []; steps = 11
        for q in range(steps + 1):
            t = q / steps; d = L * (t - .16 * t * t); z = (.75 if up else .5) * math.sin(t * 1.7) * L * .4 - droop * t * t * L * .52; w = (.05 if q == 0 else (.40 if q % 2 else .17) * math.sin(min(1., t * 1.18 + .16) * math.pi) ** .6 + .02) * (L / 2.7)
            c = top + V((math.cos(a) * d, math.sin(a) * d, z + .06)); s = V((-math.sin(a), math.cos(a), 0)); rows.append([c + s * w - V((0, 0, w * .62)), c + V((0, 0, .04)), c - s * w - V((0, 0, w * .62)), c - V((0, 0, .06))])
        m.grid(rows, "palm", True); m.face(rows[0][::-1], "palm"); m.face(rows[-1], "palm")
    return m
def bush(seed, ramp, r=.75, n=4):
    m = P(); g = random.Random(seed); [m.clump((g.uniform(-.5, .5), g.uniform(-.4, .4), r * .55), r * g.uniform(.75, 1.05), ramp, seed * 7 + k, .8, 9, 6) for k in range(n)]; return m
def hedge(): m = P(); g = random.Random(3); [m.clump((-.8 + k * .54, g.uniform(-.06, .06), .5), .62, "hedge", 40 + k, .95, 9, 6, .09) for k in range(4)]; return m
def lamp(double):
    m = P(); m.b(0, 0, 0, .5, .5, .5, "concrete"); m.tube([(0, 0, .4), (0, 0, 6.6)], [.13, .09], "lamp", 6)
    for s in ((-1, 1) if double else (-1,)): m.tube([(0, 0, 6.3), (0, s * .5, 7.0), (0, s * 1.5, 7.25)], .07, "lamp", 5, 3); m.b(0, s * 1.95, 7.1, .42, 1.0, .2, "lamp", "lamp_d"); m.b(0, s * 1.95, 7.04, .3, .8, .08, "bulb")
    return m
def pole():
    m = P(); m.tube([(0, 0, -.1), (0, 0, 8.2)], [.17, .12], "pole", 7); m.b(0, 0, 7.4, 2.2, .16, .18, "pole_d"); [m.disc(s * .85, 0, 7.56, .07, .22, "grey1", n=6) for s in (-1, 1)]; m.disc(0, 0, 8.18, .08, .2, "grey1", n=6); [m.rod((s * .7, 0, 7.42), (0, 0, 6.8), .05, "pole_d") for s in (-1, 1)]; m.b(.28, 0, 5.6, .4, .4, .85, "grey3"); return m
def stop_sign():
    m = P(); m.rod((0, 0, 0), (0, 0, 2.6), .05, "grey2"); r = .5; o = [(r * math.cos(TAU * (k + .5) / 8), r * math.sin(TAU * (k + .5) / 8)) for k in range(8)]; m.solid([(x, -.05, 2.75 + y) for x, y in o], [(x, -.12, 2.75 + y) for x, y in o], "red", "red"); m.solid([(x * 1.12, .0, 2.75 + y * 1.12) for x, y in o], [(x * 1.12, -.06, 2.75 + y * 1.12) for x, y in o], "white", "white"); m.b(0, -.12, 2.68, .66, .06, .15, "white"); return m
ARROW = ("..#..", ".##..", "#####", ".##..", "..#..")
def signal(high, left=False):
    """Traffic light whose lamps are seen from all sides, because the camera sees only two of them. left: arrows for turning."""
    m = P(); m.b(0, 0, 0, .34, .34, .3, "concrete"); m.rod((0, 0, .2), (0, 0, high), .07, "lamp", 6); m.b(0, 0, high, .52, .52, 1.5, "ink", "grey5"); m.b(0, 0, high + 1.5, .62, .62, .08, "gold")
    for k, c in enumerate(("sig_g", "sig_y", "sig_r")):
        z = high + .08 + k * .47
        for q in range(4):
            m.at = Matrix.Rotation(q * math.pi / 2, 4, "Z")
            if left: [m.b((x - 2) * .075, -.27, z + (4 - y) * .075, .075, .05, .075, c) for y, r in enumerate(ARROW) for x, ch in enumerate(r) if ch == "#"]
            else: m.b(0, -.27, z, .38, .06, .38, c)
        m.at = Matrix.Identity(4)
    return m
def bin_(): m = P(); m.disc(0, 0, 0, .34, .95, "green_d", "ink", 9, .4); m.disc(0, 0, .9, .45, .1, "grey5", "ink", 9); [m.disc(0, 0, .25 + k * .3, .39, .06, "green", n=9) for k in range(2)]; return m
def bench(): m = P(); [m.b(s * .8, 0, 0, .12, .6, .45, "grey5") for s in (-1, 1)]; [m.b(0, -.2 + k * .2, .45, 2.0, .16, .08, "gold") for k in range(3)]; [m.b(0, .3 + k * .03, .62 + k * .2, 2.0, .08, .16, "gold") for k in range(2)]; return m
def hydrant(): m = P(); m.disc(0, 0, 0, .24, .1, "red_d", n=8); m.disc(0, 0, .1, .17, .55, "red", n=8); m.disc(0, 0, .65, .2, .1, "gold", n=8, r2=.1); m.b(0, 0, .4, .56, .16, .16, "gold"); return m
def mailbox(): m = P(); m.b(0, 0, 0, .13, .13, 1.0, "white"); m.b(0, 0, 1.0, .34, .62, .3, "blue", "sky"); m.b(.2, .1, 1.2, .06, .1, .3, "red"); return m
def dumpster(): m = P(); m.frustum(-1.1, 1.1, -.6, .6, .15, -1.25, 1.25, -.75, .7, 1.25, "green_d"); m.b(0, 0, 1.2, 2.6, 1.55, .12, "ink", "grey5"); m.b(0, 0, 1.3, .1, 1.5, .05, "ink"); [m.b(s * .9, -.5, 0, .2, .2, .2, "ink") for s in (-1, 1)]; [m.b(k * .55, -.7, .35, .1, .12, .8, "green") for k in (-1.6, -.5, .5, 1.6)]; return m
def evidence(): m = P(); m.b(0, 0, 0, 1.3, .8, .75, "grey4", "grey5"); m.b(0, 0, .75, 1.36, .86, .08, "grey3", "grey2"); [m.b(s * .42, 0, 0, .12, .84, .84, "gold") for s in (-1, 1)]; m.b(0, -.41, .4, .34, .04, .2, "paper"); m.b(0, -.42, .46, .22, .04, .05, "red"); return m
def ladder(high): m = P(); [m.b(s * .3, .62, 0, .07, .07, high + 1.1, "steel") for s in (-1, 1)]; [m.b(0, .62, .3 + k * .32, .56, .06, .06, "grey5") for k in range(int((high + .6) / .32))]; [m.b(s * .3, .76, z, .06, .26, .06, "grey4") for s in (-1, 1) for z in (.8, high * .5, high - .3)]; return m
def cone(): m = P(); m.b(0, 0, 0, .52, .52, .08, "ink"); [m.disc(0, 0, z, r, .16, c, n=8, r2=r2) for z, r, r2, c in ((.08, .2, .165, "orange"), (.24, .165, .125, "white"), (.40, .125, .09, "orange"), (.56, .09, .05, "orange"))]; return m
def barrier(): m = P(); [m.b(s * 1.0, 0, 0, .16, .7, .1, "grey5") for s in (-1, 1)]; [m.b(s * 1.0, 0, .1, .1, .1, 1.1, "grey2") for s in (-1, 1)]; [m.b((k - 3.5) * .3, -.08, z, .3, .1, .26, "red" if (k + q) % 2 else "white") for q, z in enumerate((.45, .85)) for k in range(8)]; m.b(-1.0, 0, 1.2, .2, .16, .2, "neon_y"); return m
def closed(): m = P(); [m.b(s * 1.3, 0, 0, .14, .14, 2.2, "grey3") for s in (-1, 1)]; m.b(0, -.08, 1.1, 3.3, .1, 1.4, "ink"); m.b(0, -.12, 1.17, 3.15, .1, 1.26, "orange"); m.letters("BRIDGE", 0, 1.8, -.16, "ink", .06, .06); m.letters("CLOSED", 0, 1.28, -.16, "ink", .06, .06); return m
def fence_white(): m = P(); [m.b(0, 0, z, 3.0, .08, .1, "white") for z in (.3, .72)]; [m.b(-1.35 + k * .3, -.05, 0, .15, .06, 1.0, "white") for k in range(10)]; return m
def fence_chain():
    m = P(); [m.rod((s * 1.5, 0, 0), (s * 1.5, 0, 2.1), .06, "steel_d", 5) for s in (-1, 1)]; [m.b(0, 0, z, 3.0, .07, .07, "steel") for z in (.1, 2.0)]
    for k in range(7): x = -1.5 + (k + .5) * 3 / 7; m.b(x, 0, .1, .045, .045, 1.95, "steel")
    for k in range(4): m.b(0, 0, .48 + k * .38, 3.0, .04, .045, "steel")
    return m
def billboard():
    m = P(); [m.b(s * 2.6, .2, 0, .34, .34, 5.2, "pole") for s in (-1, 1)]; m.b(0, 0, 3.2, 8.6, .3, 4.0, "white"); m.b(0, -.12, 3.4, 8.2, .16, 3.6, "sky"); m.b(0, -.16, 3.4, 8.2, .16, 1.1, "teal"); m.b(0, -.18, 4.3, 8.2, .16, .3, "sand"); m.disc(2.5, 0, 0, .01, .01, "gold") ; o = [(2.6 + .95 * math.cos(TAU * k / 14), 5.7 + .95 * math.sin(TAU * k / 14)) for k in range(14)]; m.solid([(x, -.2, z) for x, z in o], [(x, -.27, z) for x, z in o], "gold", "gold")
    m.letters("SUNBURN", -1.1, 5.75, -.24, "red", .1, .1); m.letters("LOTION", -1.1, 4.8, -.24, "navy", .1, .1); m.b(0, -.7, 2.9, 8.6, 1.0, .12, "grey3"); [m.b(x, -1.1, 2.95, .4, .4, .2, "grey5") for x in (-3, 0, 3)]; return m
def umbrella(): m = P(); m.rod((0, 0, 0), (0, 0, 2.2), .05, "white"); r = 1.35; [m.solid([(0, 0, 2.05), (r * math.cos(TAU * k / 8), r * math.sin(TAU * k / 8), 1.72), (r * math.cos(TAU * (k + 1) / 8), r * math.sin(TAU * (k + 1) / 8), 1.72)], [(0, 0, 2.35), (r * math.cos(TAU * k / 8), r * math.sin(TAU * k / 8), 1.8), (r * math.cos(TAU * (k + 1) / 8), r * math.sin(TAU * (k + 1) / 8), 1.8)], "paint_l" if k % 2 else "white", "paint_l" if k % 2 else "white") for k in range(8)]; m.b(1.5, -.4, .01, .9, 1.9, .05, "paint", "paint"); m.b(1.5, .25, .05, .9, .2, .02, "white"); m.b(-1.2, -.6, 0, .6, .4, .4, "blue", "white"); return m
def tyres(): m = P(); [m.disc(x, y, z * .24, .42, .22, "tyre", "ink", 10) for x, y, n in ((0, 0, 4), (.9, .1, 3), (.4, .8, 2)) for z in range(n)]; [m.disc(x, y, n * .24, .24, .03, "road_l", "ink", 8) for x, y, n in ((0, 0, 4), (.9, .1, 3), (.4, .8, 2))]; return m
def boat():
    m = P(); ring = lambda y, w, z0, z1: [(0, y, z0), (w, y, z0 + .3), (w * 1.05, y, z1), (-w * 1.05, y, z1), (-w, y, z0 + .3)]; rr = [ring(-2.7, .95, .55, 1.5), ring(-.5, 1.05, .55, 1.5), ring(1.4, .85, .62, 1.55), ring(2.8, .3, .9, 1.62), ring(3.2, .04, 1.2, 1.65)]; m.grid(rr, lambda r, c: "white" if c != 2 else "cream", True); m.face(rr[0][::-1], "white"); m.b(0, -.6, 1.5, 1.5, 3.6, .04, "wood_l", "wood_l"); m.b(0, .5, 1.5, 1.4, .7, .55, "white", "sky"); m.solid([(-.65, .95, 2.0), (.65, .95, 2.0), (.65, .85, 2.0), (-.65, .85, 2.0)], [(-.55, .7, 2.5), (.55, .7, 2.5), (.55, .6, 2.5), (-.55, .6, 2.5)], "glass_l"); [m.b(0, y, 1.5, 1.3, .5, .3, "blue") for y in (-.9, -1.9)]; m.b(0, -2.95, 1.1, .5, .5, .95, "ink", "red"); [m.b(s * 1.06, .1, 1.2, .05, 4.0, .16, "blue") for s in (-1, 1)]
    [m.b(s * .5, -.2, .4, .12, 5.4, .14, "grey5") for s in (-1, 1)]; m.b(0, 3.3, .4, .12, 2.0, .14, "grey5"); [m.lathe([(.18, -.1), (.32, -.1), (.32, .1), (.18, .1)], ["tyre"] * 3, "x", (s * 1.0, -.6, .32), 10) for s in (-1, 1)]; m.b(0, 4.2, 0, .1, .1, .5, "grey3"); return m
MODELS = dict(Evidence=evidence, Ladder=lambda: ladder(8.9), LadderLow=lambda: ladder(7.1), TreeBig=lambda: tree(1, 3.3, 6.6, 8), TreeRound=lambda: tree(2, 2.4, 5.6, 6, rad=1.55), TreeFlame=lambda: tree(3, 3.0, 5.4, 7, "flame", 1.45), TreeSmall=lambda: tree(4, 1.35, 3.9, 4, rad=1.05), PalmTall=lambda: palm(1, 7.2, 1.3), PalmLow=lambda: palm(2, 4.4, -.6, 9, 2.4), Bush=lambda: bush(1, "bush"), BushFlower=lambda: bush(2, "rose", .62, 4), Hedge=hedge,
    Lamp=lambda: lamp(False), LampDouble=lambda: lamp(True), Pole=pole, StopSign=stop_sign, Light=lambda: signal(2.5), LightLeft=lambda: signal(1.7, True), Bin=bin_, Bench=bench, Hydrant=hydrant, Mailbox=mailbox, Dumpster=dumpster, Cone=cone, Barrier=barrier, RoadClosed=closed, FenceWhite=fence_white, FenceChain=fence_chain, Billboard=billboard, Umbrella=umbrella, Tyres=tyres, BoatTrailer=boat)
if __name__ == "__main__":
    shown = [done(f(), f"Props/{n}") for n, f in MODELS.items()]; store("props"); sheet("ArtSource/sheet_props.png", shown, 1100, 640)
