"""What one sees inside a house when its roof is away: floor, furniture and walls cut at 1.1 m (Inside), the rest of each wall (Up0 to Up3, the game shows those behind the room), and what one bumps into (Solid).
-Y is the front. blender --background --python Tools/blender_rooms.py"""
import sys; sys.path.insert(0, str(__import__("pathlib").Path(__file__).resolve().parent))
from blender_city import *
from rooms import ROOMS, CUT
T = .26; DARK = "grey5"
class R(P):
    """A room: modelling as usual; put() also makes the thing solid."""
    def __init__(self, n): super().__init__(); self.n = n; self.r = ROOMS[n]; self.w, self.d, self.h = (self.r[k] for k in "wdh"); self.hard = []; self.up = [P() for _ in range(4)]
    def put(self, x, y, z, w, d, h, mat, top=None): self.b(x, y, z, w, d, h, mat, top); self.block(x, y, w, d, z + h)
    def block(self, x, y, w, d, h=1.2): self.hard.append((x, y, w, d, h))
    def floor(self, a, line=None, kind="boards", step=.6):
        w, d = self.w - .1, self.d - .1; self.b(0, 0, 0, w, d, .03, a)
        if kind == "boards": [self.b(0, -d / 2 + k * step, .005, w, .08, .03, line) for k in range(1, int(d / step) + 1)]
        elif kind == "checker": n, q = int(w / step), int(d / step); [self.b((i - (n - 1) / 2) * w / n, (j - (q - 1) / 2) * d / q, .005, w / n, d / q, .03, line) for i in range(n) for j in range(q) if (i + j) % 2]
        else: [self.b(x, 0, .005, .08, d, .03, line) for x in spread(int(w / step), step)]; [self.b(0, y, .005, w, .08, .03, line) for y in spread(int(d / step), step)]
    def zone(self, x, y, w, d, mat, edge=None): (self.b(x, y, .012, w + .3, d + .3, .03, edge) if edge else None); self.b(x, y, .02, w, d, .03, mat)
    def outer(self, wall, low=None, windows=()):
        """The four walls. windows: (side, x, width, sill, height)."""
        low = low or wall
        for s in range(4):
            W, y = on(self, s, self.w, self.d); u = self.up[s]; u.at = self.at; cuts = sorted(self.r["gaps"].get(s, [])); a = -W / 2; parts = []
            for x, g in cuts: parts.append((a, x - g / 2)); a = x + g / 2; u.b(x, -y + T / 2, 2.6, g, T, self.h - .3 - 2.6, wall)
            parts.append((a, W / 2))
            for p, q in parts:
                self.b((p + q) / 2, -y + T / 2, 0, q - p, T, CUT, low, DARK); self.b((p + q) / 2, -y + T, .03, q - p, .08, .22, "white"); u.b((p + q) / 2, -y + T / 2, CUT, q - p, T, self.h - .3 - CUT, wall, DARK); M = self.at @ V(((p + q) / 2, -y + T / 2, 0)); turned = s % 2; self.hard.append((M.x, M.y, T if turned else q - p, q - p if turned else T, self.h))
            for x, w, z, h in [w[1:] for w in windows if w[0] == s]: u.b(x, -y + T + .02, z - .1, w + .24, .1, h + .22, "white"); u.b(x, -y + T + .05, z, w, .1, h, "glass_l"); u.b(x, -y + T + .08, z, .09, .1, h, "white")
        on(self, 0, 1, 1)
    def inner(self, x0, y0, x1, y1, wall, gaps=(), h=None, top=DARK):
        """A wall between two rooms, always cut. gaps: (from its first end, width)."""
        L = math.dist((x0, y0), (x1, y1)); ux, uy = (x1 - x0) / L, (y1 - y0) / L; a = 0
        for g, w in sorted(gaps) + [(L, 0)]:
            b = g - w / 2 if w else L; mid = (a + b) / 2; l = b - a; c = (x0 + ux * mid, y0 + uy * mid); s = (l, .2) if abs(ux) > .5 else (.2, l)
            if l > .05: self.b(*c, 0, *s, h or CUT, wall, top); self.block(*c, *s, self.h)
            a = g + w / 2
    def hang(self, side):
        """For things on the upper part of a wall: the model of that part, turned so that x runs along it and the wall is at -y."""
        u = self.up[side]; W, y = on(self, side, self.w, self.d); u.at = self.at; on(self, 0, 1, 1); return u, -y + T
    def sign(self, side, text, x, z, mat, size):
        """Letters on the inside of a wall. x as in hang()."""
        u, y = self.hang(side); keep = u.at; u.at = keep @ Matrix.Rotation(math.pi, 4, "Z"); u.letters(text, -x, z, -y - .1, mat, size, .1); u.at = keep
    def save(self):
        n = self.n; out = [done(self, f"Rooms/{n}Inside")]; [done(u, f"Rooms/{n}Up{k}") for k, u in enumerate(self.up)]; s = P(); [s.b(x, y, -.2, w, d, h + .2, "ink") for x, y, w, d, h in self.hard]; done(s, f"Rooms/{n}Solid"); whole = P()
        for q in (self, self.up[2], self.up[3]): k = len(whole.v); whole.v += q.v; whole.f += [tuple(i + k for i in f) for f in q.f]; whole.m += q.m
        return whole.object(n + "Open")

# ---- furniture. x, y is the middle; rot turns by quarter turns
def turned(f):
    def g(m, x, y, *a, rot=0, **k):
        M = m.at; m.at = M @ Matrix.Translation((x, y, 0)) @ Matrix.Rotation(rot * math.pi / 2, 4, "Z"); keep = m.block; m.block = (lambda bx, by, w, d, h=1.2: keep(*(M @ Matrix.Translation((x, y, 0)) @ Matrix.Rotation(rot * math.pi / 2, 4, "Z") @ V((bx, by, 0))).xy, *((d, w) if rot % 2 else (w, d)), h)); f(m, *a, **k); m.block = keep; m.at = M
    return g
@turned
def counter(m, w, d=.8, a="wood", top="wood_l", h=1.05): m.put(0, 0, 0, w, d, h - .1, a); m.b(0, 0, h - .1, w + .14, d + .14, .1, top); [m.b(x, -d / 2 - .02, .15, w / max(1, int(w / 1.2)) - .2, .05, .6, "wood_d" if a == "wood" else top) for x in spread(max(1, int(w / 1.2)), w / max(1, int(w / 1.2)))]
@turned
def till(m, z=1.05): m.b(0, 0, z, .5, .45, .22, "grey4"); m.solid([(-.22, -.05, z + .22), (.22, -.05, z + .22), (.22, .2, z + .22), (-.22, .2, z + .22)], [(-.2, .1, z + .5), (.2, .1, z + .5), (.2, .2, z + .5), (-.2, .2, z + .5)], "grey2", "pool")
@turned
def shelf(m, w, goods, h=1.35, d=.7, back="white"):
    m.put(0, 0, 0, w, d, .16, back); m.b(0, .0, 0, w, .1, h, back); m.block(0, 0, w, d, h); g = random.Random(int(w * 10) + len(goods))
    for z in [.16 + k * .42 for k in range(int((h - .1) / .42))]:
        m.b(0, 0, z + .3, w, d, .06, back) if z + .4 < h else None
        for s in (-1, 1):
            x = -w / 2 + .08
            while x < w / 2 - .25: q = g.uniform(.16, .34); m.b(x + q / 2, s * d * .28, z, q - .05, d * .32, g.uniform(.16, .28), g.choice(goods)); x += q
@turned
def fridge(m, w, goods=("red", "blue", "green", "gold", "teal")): m.put(0, 0, 0, w, .8, 2., "white"); m.b(0, -.41, .2, w - .16, .06, 1.65, "ink"); g = random.Random(int(w * 7)); [m.b(x, -.44, .3 + k * .4, .15, .06, .24, g.choice(goods)) for k in range(4) for x in spread(int((w - .3) / .22), .22)]; [m.b(x, -.46, .2, .07, .06, 1.65, "chrome") for x in spread(max(2, int(w)), 1.)]; m.b(0, -.41, 1.84, w, .06, .12, "neon_b")
@turned
def table(m, w=1., d=1., mat="wood_l", chairs=0, seat="red"):
    m.b(0, 0, .72, w, d, .08, mat); m.b(0, 0, 0, .14, .14, .72, "grey3"); m.block(0, 0, w - .1, d - .1, .8)
    for k in range(chairs): s = -1 if k % 2 else 1; m.b(0, s * (d / 2 + .34), .4, .5, .5, .08, seat); m.b(0, s * (d / 2 + .56), .4, .5, .08, .55, seat); [m.b(u * .2, s * (d / 2 + .34), 0, .08, .4, .4, "grey3") for u in (-1, 1)]
@turned
def booth(m, seat="red", w=1.5): m.b(0, 0, .74, w - .1, .8, .08, "white"); m.b(0, 0, 0, .16, .16, .74, "chrome"); [(m.b(0, s * .85, 0, w, .6, .45, seat), m.b(0, s * 1.15, .45, w, .16, .6, seat), m.b(0, s * 1.15, 1.02, w, .2, .07, "white")) for s in (-1, 1)]; m.b(.3, .1, .82, .1, .1, .16, "red"); m.b(.42, .1, .82, .1, .1, .16, "gold"); m.block(0, 0, w, 2.5, 1.)
def stool(m, x, y, seat="red"): m.b(x, y, 0, .1, .1, .6, "chrome"); m.disc(x, y, .6, .24, .1, seat, n=8); m.disc(x, y, 0, .2, .05, "chrome", n=8); m.block(x, y, .3, .3, .7)
@turned
def bed(m, w=1.5, cover="teal", frame="wood"): m.put(0, 0, 0, w, 2.1, .32, frame); m.b(0, 1.06, 0, w + .1, .12, 1.0, frame); m.b(0, 0, .32, w - .1, 2., .18, "white"); m.b(0, -.3, .34, w, 1.45, .2, cover); m.b(0, .42, .36, w, .2, .2, "white"); [m.b(x, .74, .5, .5, .36, .12, "paper") for x in ((-.36, .36) if w > 1.2 else (0,))]
@turned
def sofa(m, w=2., mat="navy", back="blue_d"): m.put(0, 0, 0, w, .85, .42, mat); m.b(0, .34, .42, w, .24, .42, back); [m.b(s * (w / 2 - .1), 0, .3, .22, .85, .34, back) for s in (-1, 1)]; [m.b(x, -.08, .42, w / 2 - .2, .6, .08, back) for x in (-w / 4 + .06, w / 4 - .06)]
@turned
def tv(m): m.put(0, 0, 0, 1.3, .5, .5, "wood_d", "wood"); m.b(0, .05, .5, 1., .3, .65, "ink"); m.b(0, -.12, .58, .8, .06, .48, "neon_b"); m.b(.1, -.14, .66, .3, .06, .2, "neon_w")
@turned
def kitchen(m, w=2.6, mat="white", top="walk_d"): m.put(0, 0, 0, w, .7, .85, mat); m.b(0, 0, .85, w + .06, .74, .08, top); m.b(-w / 4, 0, .9, .6, .45, .05, "grey3"); m.b(w / 4, 0, .9, .62, .55, .05, "ink"); [m.b(w / 4 + u * .15, v * .13, .94, .16, .16, .04, "red") for u in (-1, 1) for v in (-1, 1)]; [m.b(x, -.36, .1, .5, .05, .66, "walk") for x in spread(int(w / .62), .62)]; m.b(-w / 4, .2, .9, .08, .1, .3, "chrome")
def plant(m, x, y, s=1.): m.disc(x, y, 0, .22 * s, .4 * s, "brick", n=8, r2=.28 * s); m.clump((x, y, .85 * s), .48 * s, "bush", int(x * 7 + y), .9, 8, 5); m.block(x, y, .4, .4, 1.2)
@turned
def desk(m, mat="wood"): m.put(0, 0, 0, 1.7, .8, .74, mat); m.b(0, 0, .74, 1.8, .88, .07, "wood_l"); m.b(-.35, .1, .81, .5, .3, .4, "grey1"); m.b(-.35, -.07, .88, .4, .05, .26, "pool"); m.b(-.35, -.28, .81, .5, .16, .05, "grey2"); m.b(.45, 0, .81, .32, .42, .06, "paper"); m.b(.2, .25, .81, .12, .12, .16, "red"); m.b(0, -.85, .4, .5, .5, .1, "ink"); m.b(0, -1.08, .45, .5, .1, .5, "ink"); m.b(0, -.85, 0, .1, .1, .4, "grey3")
@turned
def rack(m, w, cloths):
    m.b(0, 0, 1.25, w, .06, .07, "chrome"); [(m.b(s * w / 2, 0, 0, .07, .07, 1.3, "chrome"), m.b(s * w / 2, 0, 0, .08, .6, .07, "chrome")) for s in (-1, 1)]; g = random.Random(int(w * 9)); [m.b(x, 0, .5 + g.uniform(-.06, .06), .12, .46, .75, cloths[k % len(cloths)]) for k, x in enumerate(spread(int(w / .2), .2))]; m.block(0, 0, w, .5, 1.2)
def doll(m, x, y, top, legs): m.disc(x, y, 0, .32, .08, "white", n=10); m.b(x, y, .08, .3, .2, .7, legs); m.b(x, y, .78, .42, .26, .62, top); [m.b(x + s * .27, y, .86, .11, .16, .52, top) for s in (-1, 1)]; m.b(x, y, 1.42, .24, .24, .28, "cream"); m.block(x, y, .5, .5, 1.7)
def crate(m, x, y, s=1., z=0., mat="wood_l"): m.b(x, y, z, s, s, s, mat, "wood"); [m.b(x, y, z + q, s + .06, s + .06, .1, "wood_d") for q in (0, s - .1)]; [m.b(x + u * s / 2, y + v * s / 2, z, .12, .12, s, "wood_d") for u in (-1, 1) for v in (-1, 1)]; (m.block(x, y, s, s, s) if z == 0 else None)
@turned
def store(m, w, goods, levels=3): m.block(0, 0, w, 1.1, 3.); [m.b(sx * w / 2, sy * .5, 0, .1, .1, .4 + levels * 1.1, "blue_d") for sx in (-1, 1) for sy in (-1, 1)]; g = random.Random(int(w * 5)); [(m.b(0, 0, .16 + k * 1.1, w, 1.1, .1, "orange"), [m.b(x, 0, .26 + k * 1.1, .9, .85, g.uniform(.5, .8), g.choice(goods)) for x in spread(int(w / 1.05), 1.05) if g.random() < .85]) for k in range(levels)]
def bars(m, x0, x1, y, gap=None):
    [m.b(x, y, 0, .07, .07, 2.2, "steel") for x in spread_between(x0, x1, .3) if not gap or abs(x - gap) > .62]; [m.b((a + b) / 2, y, z, b - a, .1, .1, "steel_d") for a, b in (((x0, gap - .62), (gap + .62, x1)) if gap else ((x0, x1),)) for z in (0, 1.1, 2.15)]
    for a, b in (((x0, gap - .62), (gap + .62, x1)) if gap else ((x0, x1),)): m.block((a + b) / 2, y, b - a, .16, 2.4)
def spread_between(a, b, gap): n = int(abs(b - a) / gap); return [a + (b - a) * k / n for k in range(n + 1)]
def rifle_on(u, x, y, z, k): s = 1 if k % 2 else -1; u.b(x, y + .06, z, .62, .07, .09, "wood_d" if k % 3 else "ink"); u.b(x + s * .5, y + .06, z + .02, .5, .06, .08, "grey4"); u.b(x - s * .28, y + .06, z - .14, .16, .06, .16, "wood_d")

# ---- the rooms
def gun_shop():
    m = R("GunShop"); m.floor("wood", "wood_d"); m.outer("wood_l", "wood_d", [(1, x, 1.3, 1.9, .8) for x in (-2.4, 2.4)] + [(3, x, 1.3, 1.9, .8) for x in (-2.4, 2.4)]); m.zone(-2.6, -2.8, 2.2, 3., "green_d", "gold"); counter(m, .4, 2.2, 7.6, .9); counter(m, 4.6, 3.4, 2.4, .8, rot=1); till(m, 2.8, 2.3)
    [m.b(x, 2.1, 1.06, .7, .5, .05, "glass_l") for x in (-2.2, -.6, 1.2)]; [m.b(x, 2.1, 1.1, .34, .12, .07, "ink") for x in (-2.2, -.6, 1.2)]; u, y = m.hang(2); u.b(0, y + .03, 1.5, 8.4, .06, 2., "wood_d"); [rifle_on(u, x, y, 1.7 + k * .45, k + int(x)) for k in range(4) for x in spread(5, 1.6)]; [m.put(x, 4.5, 0, 2.2, .5, 1., "wood", "wood_l") for x in (-2.8, 0, 2.8)]
    shelf(m, 1.6, -1.6, 3., ("green_d", "gold", "ink", "red_d"), 1.2, back="wood_l"); shelf(m, 4.9, -2.2, 3., ("green", "wood_l", "grey4", "gold"), 1.2, back="wood_l", rot=1); [(m.b(-5.2, y, 0, .5, .5, 1.5, "white"), m.disc(-5.2, y, 1.2, .01, .01, "ink"), m.b(-4.93, y, .8, .05, .3, .5, "ink"), m.b(-4.9, y, .95, .05, .1, .16, "red"), m.block(-5.2, y, .5, .5, 1.5)) for y in (.6, 1.8)]; crate(m, -5.1, -4.2, .8); crate(m, -5.1, 3.9, .8, mat="green_d"); plant(m, 5.2, -4.3); return m
def boutique():
    m = R("Boutique"); m.floor("walk", "walk_d", "boards", .9); m.outer("pink", "white", [(1, x, 1.5, 1.2, 1.6) for x in (-2.4, 2.4)] + [(3, x, 1.5, 1.2, 1.6) for x in (-2.4, 2.4)]); m.zone(-1.2, .6, 3., 2.4, "lilac", "white"); counter(m, 4., 1.7, 2.6, .8, "white", "pink_d"); till(m, 3.4, 1.7)
    hues = ("teal", "red", "butter", "navy", "white", "orange", "mint", "pink_d"); rack(m, -4.9, -1.2, 3., hues, rot=1); rack(m, -1.6, -2.7, 3.2, hues[::-1]); rack(m, 1.2, 4.3, 3., hues[2:]); rack(m, .5, -1.1, 2., hues[1:]) if False else None; doll(m, -5.1, -4.2, "teal", "navy"); doll(m, -3.9, -4.3, "gold", "white"); doll(m, .3, -4.3, "lilac", "ink"); shelf(m, 4.9, -2.6, 3., hues, 1.2, rot=1)
    for x, c in ((-4.9, "teal"), (-3.2, "red")): m.b(x - .8, 4., 0, .12, 1.7, 2., "white"); m.b(x + .8, 4., 0, .12, 1.7, 2., "white"); m.b(x, 3.2, .3, 1.5, .1, 1.6, c); [m.b(x + k * .24, 3.14, .3, .08, .05, 1.6, "white") for k in (-2, 0, 2)]; m.block(x, 4., 1.7, 1.7, 2.)
    m.put(-1.5, 4.6, 0, 1.2, .16, 1.9, "gold"); m.b(-1.5, 4.5, .12, 1., .06, 1.68, "glass_l"); m.put(-1.2, .6, 0, .9, .9, .42, "pink_d", "pink"); m.sign(2, "THREADS", 0, 2.5, "white", .2); return m
def mini_mart():
    m = R("MiniMart"); m.floor("white", "grey1", "checker", .9); m.outer("cream", "green", [(1, x, 1.8, 1.6, .9) for x in (-2.6, 2.6)] + [(3, x, 1.8, 1.6, .9) for x in (-2.6, 2.6)]); goods = ("red", "gold", "blue", "green", "orange", "white", "pink", "teal"); [shelf(m, x, -.4, 4.6, goods[k:] + goods[:k], 1.35, rot=1) for k, x in enumerate((-4.6, -2.2, .2))]; fridge(m, -4.2, 4.8, 4.6); fridge(m, .6, 4.8, 4.2)
    counter(m, 4.5, .2, 3.2, .8, "green", "white", rot=1); till(m, 4.5, .4, rot=1); [m.b(4.5, y, 1.05, .4, .5, .3, c) for y, c in ((-1.0, "red"), (1.4, "gold"))]; m.put(6.5, .2, 0, .5, 4., 1.3, "white"); [m.b(6.2, -1.6 + k * .32, .3 + (k % 3) * .32, .06, .2, .24, goods[k % 8]) for k in range(12)]; m.put(4.6, 4.6, 0, 1.6, .8, 1., "white", "chrome"); m.b(4.3, 4.6, 1., .4, .4, .6, "ink"); m.b(5., 4.6, 1., .3, .3, .4, "red"); m.put(-6.2, -4.5, 0, .9, .9, 1.1, "white", "sky"); m.zone(3.2, -4.2, 2.2, 1.4, "green_d"); plant(m, 6.3, -4.7, .9); return m
def market():
    m = R("Market"); m.floor("white", "grey1", "grid", 2.); m.outer("white", "teal", [(1, x, 2.2, 2.2, 1.) for x in spread(3, 4.4)] + [(3, x, 2.2, 2.2, 1.) for x in spread(3, 4.4)]); goods = ("red", "gold", "blue", "green", "orange", "white", "pink", "teal", "butter"); [shelf(m, x, 2.2, 6., goods[k:] + goods[:k], 1.4, rot=1) for k, x in enumerate((-7.4, -4.4, -.8, 2.2, 5.2))]; [fridge(m, x, 7.4, 4.4) for x in (-9., -4.4, .2, 4.8)]; store(m, 9.6, 7.2, 3.6, ("wood_l", "white", "gold"), 1)
    for y in (-4.4, -1.8): counter(m, 4.3, y, 2.0 if y > -3 else 2.2, .8, "teal", "grey4", rot=1) if False else None
    for x in (4.2, 8.): m.put(x, -4.4, 0, .9, 2.8, .95, "teal", "grey4"); till(m, x, -4., .95, rot=1); m.b(x - .1, -5.3, .95, .4, .4, .2, "paper"); m.b(x + .42, -5.7, .95, .1, .1, 1.1, "white"); m.b(x + .42, -5.7, 1.9, .4, .2, .4, "neon_g")
    for x, c in ((-9.6, "red"), (-7.6, "orange"), (-5.6, "green"), (-9.6, "gold"), (-7.6, "red_d"), (-5.6, "mint_d")): y = -4.2 if c in ("red", "orange", "green") else -2.6; m.put(x, y, 0, 1.6, 1.1, .7, "wood_l", "wood_d"); g = random.Random(int(x * y)); [m.ball((x + g.uniform(-.6, .6), y + g.uniform(-.4, .4), .74), .15, c, 6, 4) for _ in range(14)]
    [m.b(-3.2 + k * .5, -6.6, .1, .4, .8, .7, "steel") for k in range(3)]; m.zone(0, -6.9, 4., 1.8, "teal_d"); plant(m, 11.2, -7.2); u, y = m.hang(2); [u.b(x, y + .05, 3.2, 4., .08, .9, c) for x, c in ((-7, "blue"), (0, "red"), (7, "green"))]; [m.sign(2, t, x, 3.4, "white", .1) for x, t in ((-7, "MEAT"), (0, "MILK"), (7, "FISH"))]; return m
def diner():
    m = R("Diner"); m.floor("white", "red", "checker", .8); m.outer("mint", "teal", [(s, x, 2.1, 1.05, 1.9) for s in (1, 3) for x in (-3.2, 0, 3.2)] + [(0, x, 2.3, 1.05, 1.9) for x in (-6.6, -3.9, 3.9, 6.6)] + [(2, 2, 1.4, 1.6, .8)]); counter(m, 0, 2.3, 10., .8, "red", "chrome"); [stool(m, x, 1.5) for x in spread(8, 1.2) if abs(x) > .7]; till(m, 3.6, 2.3); [m.b(x, 2.3, 1.05, .3, .3, .3, c) for x, c in ((-3.6, "gold"), (-2.2, "pink"), (1.8, "white"))]
    kitchen(m, -2.6, 4.9, 4.4, "grey1", "chrome"); m.put(1.4, 4.9, 0, 2.4, .7, .9, "grey1", "ink"); [m.b(1. + k * .4, 4.9, .9, .24, .24, .08, "wood_d") for k in range(3)]; fridge(m, 4.4, 4.9, 1.8); [booth(m, x, y) for x in (-7.2,) for y in (-3.6, -.8, 2.)]; [booth(m, 7.2, y, "teal") for y in (-3.6, -.8, 2.)]; [booth(m, x, -4.3, rot=1) for x in (-4., 4.)] ; m.put(-7.4, 4.7, 0, 1., .8, 1.4, "orange"); m.b(-7.4, 4.28, .6, .8, .06, .6, "neon_y"); m.b(-7.4, 4.7, 1.4, .8, .6, .3, "neon_p"); m.zone(0, -4.6, 2.4, 1.4, "ink"); plant(m, 2.2, -4.9, .8); m.sign(2, "PELICAN", -4.6, 2.5, "neon_p", .15); u, y = m.hang(2); [u.b(x, y + .05, 2.2, 1.2, .07, .9, "ink") for x in (4.4, 5.9)]; return m
def burger():
    m = R("Burger"); m.floor("butter", "white", "checker", .9); m.outer("white", "red", [(1, -1, 5.4, 1.3, 1.6), (3, -1, 5.4, 1.3, 1.6)]); counter(m, -1., 1.7, 8., .8, "red", "butter"); [till(m, x, 1.7) for x in (-2.6, .6)]; kitchen(m, -4., 4.8, 3.2, "grey1", "chrome"); m.put(-.6, 4.8, 0, 2.6, .8, .95, "grey1", "ink"); [m.b(-1.4 + k * .4, 4.8, .95, .26, .26, .09, "wood_d") for k in range(5)]; fridge(m, 2.6, 4.7, 2.); [booth(m, x, -3.6, "orange", rot=0) for x in (-6., -3.6, -1.2)]; booth(m, 6., -.6, "orange"); booth(m, 6., 2.2, "orange"); [table(m, x, -.8, .9, .9, "white", 2, "red") for x in (-5.4, -3.2)]; plant(m, 6.3, -4.8); m.zone(3., -4.4, 2., 1.4, "red_d"); u, y = m.hang(2); [u.b(x, y + .05, 2., 1.8, .08, 1.1, "ink") for x in (-3, -1, 1)]; [u.b(x + e, y + .1, 2.2 + k * .25, .9, .05, .1, "neon_y") for x in (-3, -1, 1) for e in (0,) for k in range(3)]; return m
def motel():
    m = R("Motel"); m.floor("wood_l", "wood"); m.outer("cream", "teal", [(2, -(-12.5 + k * 5), 1., 1.5, .8) for k in range(6)] + [(0, -12.5 + k * 5 + .85, 1.7, .95, 1.2) for k in range(6)]); covers = ("teal", "red", "gold", "navy", "pink_d", "green")
    for k in range(6):
        x = -12.5 + k * 5; m.zone(x + .9, -.1, 2., 2.4, covers[k], "white"); bed(m, x + 1.45, 1.4 + 1.3, 1.6, covers[k], rot=0); m.put(x + .3, 3.6, 0, .5, .5, .5, "wood"); m.b(x + .3, 3.6, .5, .16, .16, .2, "white"); m.b(x + .3, 3.6, .68, .3, .3, .24, "bulb"); tv(m, x + 1.6, -3.4, rot=2); m.inner(x - 2.3, 1.3, x - .5, 1.3, "white", [(1.2, .9)]); m.inner(x - .5, 1.3, x - .5, 4., "white"); m.zone(x - 1.5, 2.7, 1.8, 2.5, "sky"); m.put(x - 1.9, 3.7, 0, .5, .6, .45, "white"); m.b(x - 1.9, 3.95, .3, .5, .2, .6, "white"); m.put(x - 1., 3.4, 0, .8, 1.2, .4, "white", "pool_l")
        if k: m.inner(x - 2.5, -4.1, x - 2.5, 4.1, "cream")
        table(m, x - 1.9, -.6, .7, .7, "wood", 1, covers[k]); m.b(x + 1.4, 1.62, .55, 1.1, .5, .05, "white") if k == 0 else None
    return m
def townhouse():
    m = R("Townhouse"); m.h = 3.2; m.floor("wood_l", "wood"); m.outer("sky", "white", [(s, x, 1.3, 1., 1.2) for s in (1, 3) for x in (-2., 1.8)] + [(2, x, 1.3, 1., 1.2) for x in (-3.4, .4, 3.4)]); m.inner(.6, .3, 5.3, .3, "white", [(1., 1.2)]); m.inner(.6, .3, .6, 4.3, "white", []); m.zone(2.9, 2.2, 3.8, 3.2, "blue", "navy"); bed(m, 3.6, 2.9, 1.7, "orange"); m.put(5., 3.9, 0, .5, .5, .55, "wood"); m.b(5., 3.9, .55, .3, .3, .4, "bulb"); m.put(1.05, 3.6, 0, .6, 1.3, 1.6, "wood", "wood_l"); kitchen(m, -3.6, 3.8, 3.2, "white", "wood_l"); fridge(m, -1.2, 3.8, 1., ("white", "sky")); table(m, -2.8, 1.5, 1.3, 1., "wood_l", 2, "teal"); m.zone(2.8, -2.2, 3.4, 2.4, "red_d", "gold"); sofa(m, 2.8, -.7, 2.2); tv(m, 2.8, -3.9, rot=2); m.b(2.8, -2.3, .3, 1., .6, .08, "wood"); m.b(2.8, -2.3, 0, .7, .4, .3, "wood_d"); plant(m, -4.9, -3.8); plant(m, 5., -3.8); shelf(m, -5., -1.2, 2., ("red", "navy", "gold", "teal", "cream"), 1.3, .5, "wood", rot=1); return m
def trailer():
    m = R("Trailer"); m.floor("lot", "lot_d"); m.outer("cream", "white", [(2, x, 1.3, 1.3, .8) for x in (-3.6, 0, 3.6)] + [(1, 0, 2., 1.1, 1.2)]); m.inner(-1.6, -1.9, -1.6, 1.9, "white", [(1.0, 1.1)]); bed(m, -4.4, .2, 1.6, "green_d", rot=1); m.put(-2.1, 1.5, 0, .7, .6, 1.5, "wood"); kitchen(m, 1.8, 1.6, 2.6, "mint", "walk_d"); fridge(m, 3.8, 1.5, .9, ("white", "sky")); sofa(m, 5., .0, 1.8, "wood", "wood_d", rot=3); table(m, 3.4, -.9, .8, .7, "wood", 1, "orange"); m.zone(-.2, -.4, 1.6, 1.4, "orange", "red_d"); plant(m, -1., 1.5, .7); return m
def warehouse():
    m = R("Warehouse"); m.floor("concrete", "concrete_d", "grid", 3.); m.outer("tin", "tin_d", [(s, x, 2., 4., .9) for s in (1, 3) for x in spread(3, 4.6)]); g = ("wood_l", "wood", "grey2", "red_d", "teal_d", "gold"); store(m, -7., 6.9, 8., g); store(m, 1.8, 6.9, 8., g); store(m, -11.2, 1.6, 6., g, rot=1); [m.b(x + s * 2.7, -4.6, .02, .14, 6., .03, "gold") for x in (-5.5, 1.6) for s in (-1, 1)]
    for x, y, s, z in ((-2., 4.2, 1.1, 0), (-.8, 4.3, 1.1, 0), (-1.4, 4.2, 1., 1.1), (-7.6, 3.6, 1.2, 0), (-9., 3.4, 1., 0), (10.6, -6.6, 1.1, 0), (10.6, -5.3, 1.1, 0), (10.6, -6., .9, 1.1)): crate(m, x, y, s, z)
    m.inner(8.2, .8, 8.2, 7.8, "white", [(1.6, 1.3)]); m.inner(8.2, .8, 11.8, .8, "white"); m.zone(10., 4.3, 3.2, 6.6, "wood"); desk(m, 10.2, 5.6); shelf(m, 11.3, 2.4, 2., ("paper", "red", "blue", "gold"), 1.4, .5, "grey2", rot=1); table(m, 4.6, 2.1, 1.6, 1., "wood", 0); [m.b(4.2 + k * .3, 2.1, .8, .22, .4, .12, "green") for k in range(3)]; m.b(5.1, 2., .8, .3, .3, .16, "paper")
    m.put(-4.2, 1.8, .2, 1.2, 1.9, .8, "orange", "orange"); m.b(-4.2, 1.6, 1., 1., 1., .1, "ink"); [m.b(-4.2 + sx * .5, 1.8 + sy * .7, 0, .22, .5, .5, "tyre") for sx in (-1, 1) for sy in (-1, 1)]; [m.b(-4.2 + s * .45, 2.2 - 1.4, 1., .08, .08, 1.3, "ink") for s in (-1, 1)]; m.b(-4.2, 1.6, 2.2, 1.1, 1.5, .1, "orange"); [m.b(-4.2 + s * .3, .3, .1, .16, 1.2, .1, "steel_d") for s in (-1, 1)]; m.b(-4.2, .85, .1, .9, .12, 1.7, "steel_d"); return m
def garage():
    m = R("Garage"); m.floor("concrete_d", "concrete", "grid", 2.5); m.outer("cream", "red", [(s, x, 1.8, 1.6, 1.) for s in (1, 3) for x in (-2., 2.)] + [(2, x, 1.6, 1.8, .9) for x in (-4.2, 0, 4.2)]); m.zone(-5, .3, 3.6, 6.4, "white", "gold"); [m.b(-5 + s * 2.35, .3 + k * 1.6, 0, .12, .12, 2.4, "grey1") for s in (-1, 1) for k in (-2, 2)]; [m.b(-5 + s * 2.35, .3, 2.3, .16, 6.6, .16, "neon_w") for s in (-1, 1)]; [m.block(-5 + s * 2.35, .3, .14, 6.6, 2.4) for s in (1,)]; [m.b(-2.65, .3 + k * .8, 0, .06, .7, .9, ("sky", "white")[k % 2]) for k in range(-4, 5)]
    m.put(-5, 4.3, 0, 3., .5, 1.3, "grey2"); [m.disc(-6 + k * .5, 4.2, 1.3, .18, .34, c, n=8) for k, c in enumerate(("red", "blue", "gold", "green", "pink"))]; m.zone(0, .3, 3., 5.6, "grey4", "gold"); [m.b(s * 1.1, .4, .03, .5, 4., .16, "blue") for s in (-1, 1)]; [m.put(x, 4.4, 0, 1.4, .7, .9, "red", "steel") for x in (-1.4, .2, 1.8)]; u, y = m.hang(2); u.b(0, y + .03, 1.4, 5., .06, 1.5, "wood_l") ; [u.b(-2.1 + k * .5, y + .08, 1.6 + (k % 3) * .3, .1, .06, .4, ("steel", "grey4", "red")[k % 3]) for k in range(9)]
    m.inner(2.6, -4.8, 2.6, -1., "white", [(2.2, 1.3)]) ; counter(m, 5.4, .2, 2.6, .8, "wood", "wood_l"); till(m, 6., .2); desk(m, 6.1, 3.2, rot=3); [(m.disc(3.4, 3.9, k * .26, .44, .24, "tyre", "ink", 10), m.disc(4.4, 4.2, k * .26, .44, .24, "tyre", "ink", 10) if k < 3 else None) for k in range(4)]; m.block(3.9, 4.1, 1.9, 1., 1.1); m.put(6.9, -3.6, 0, .7, .7, 1.6, "white", "sky"); [m.b(4.6 + k * .7, -4.3, 0, .55, .5, .4, "orange") for k in range(2)]; m.b(3., 1.6, 0, .6, .4, .8, "red"); m.block(3., 1.6, .6, .4, .8); return m
def police():
    m = R("Police"); m.h = 3.9; m.floor("walk", "walk_d", "grid", 2.); m.outer("sky", "blue_d", [(s, x, 1.8, 1.2, 1.5) for s in (1, 3) for x in spread(4, 4.2)] + [(0, x, 2., 1.1, 1.7) for x in spread(8, 4.) if abs(x) > 5.5] + [(2, x, 1.8, 1.3, 1.3) for x in (-11, -7, 9)]); w = "white"
    # the hall with the front desk
    m.inner(-7, -9.7, -7, 9.7, w, [(6., 1.4)]); m.inner(7, -9.7, 7, 9.7, w, [(14.4, 1.4)]); m.zone(0, -6.4, 6., 5.4, "navy", "gold"); counter(m, 0, .2, 7., 1., "wood", "white"); till(m, 1.6, .2) if False else m.b(1.6, .2, 1.05, .5, .3, .4, "grey1"); m.b(-1.6, .2, 1.05, .4, .4, .08, "paper"); m.inner(-7, 2.8, -3.6, 2.8, w); m.inner(-3.5, .2, -7, .2, w, [(2.6, 1.3)], .95); m.inner(3.5, .2, 7, .2, w, (), .95); m.inner(-3.6, 2.8, 7, 2.8, w, [(3.6, 1.6)])
    [(m.put(s * 5.9, y, 0, .7, 2.2, .45, "wood_l"), m.b(s * 6.2, y, .45, .12, 2.2, .5, "wood")) for s in (-1, 1) for y in (-7.4, -4.6)]; plant(m, -6.2, -2.6); plant(m, 6.2, -2.6); m.b(0, -6.4, .055, 1.8, 1.8, .03, "gold"); m.b(0, -6.4, .06, 1.3, 1.3, .035, "navy")
    # offices behind it, and the way to the yard
    [desk(m, x, y, rot=r) for x, y, r in ((-4.6, 5.4, 1), (-4.6, 8., 1), (4.8, 5.2, 3), (4.8, 7.8, 3))]; m.put(6.5, 3.6, 0, .6, 1., 1.4, "grey3"); shelf(m, -.6, 9.2, 3., ("paper", "red", "blue", "gold"), 1.4, .5, "grey2")
    # left: the weapon store and the lockers
    m.inner(-16.7, 3.4, -7, 3.4, w, [(7.4, 1.4)]); m.zone(-11.8, 6.5, 8.8, 5.6, "grey4", "gold"); [store(m, x, 9.1, 3., ("green_d", "wood", "ink"), 2) for x in (-15., -11.6, -8.6)]; [m.put(x, -8.8, 0, .8, .7, 1.9, "blue_d", "blue") for x in spread_between(-15.8, -8.6, .84)]; [m.b(x, -8.43, 1.4, .4, .05, .06, "grey1") for x in spread_between(-15.8, -8.6, .84)]; [m.put(x, -5.8, 0, 2.8, .5, .45, "wood_l") for x in (-14., -10.4)]; table(m, -13., .4, 2., 1.2, "wood", 2, "ink"); kitchen(m, -15.9, 1.2, 2.4, "white", "wood_l", rot=1)
    # right: four cells with bars
    m.inner(11.2, 2.6, 11.2, 9.7, w); [m.inner(12, y, 16.7, y, "grey2") for y in (-6.3, -2.9, .5, 3.2)] if False else None
    bars(m, 7.1, 11.1, 3.6, 9.2); bars(m, 11.3, 16.7, 3.6, 14.); [m.zone(x, 6.6, wd, 5.6, "grey3") for x, wd in ((9.1, 3.8), (14., 5.2))]; bed(m, 10.3, 8., 1., "grey1", "steel_d"); bed(m, 15.9, 8., 1., "grey1", "steel_d"); [m.put(x, 9.2, 0, .5, .6, .45, "white") for x in (7.8, 12.2)]; m.inner(7, -2.2, 16.7, -2.2, w, [(2.4, 1.4)]); m.zone(12., -6., 8.6, 6.4, "wood_l", "wood"); table(m, 12.4, -6., 2.6, 1.4, "wood", 0); [(m.b(12.4 + u * .8, -6. + s * 1.1, .4, .5, .5, .1, "ink"), m.b(12.4 + u * .8, -6. + s * 1.35, .5, .5, .1, .5, "ink")) for u in (-1, 1) for s in (-1, 1)]; m.put(16., -9., 0, 1., .8, 1.9, "red", "red_d"); m.b(16., -8.58, .7, .7, .05, .9, "neon_w"); plant(m, 8., -9.2); m.sign(2, "POLICE", 0, 2.7, "blue_d", .16); return m
MODELS = dict(GunShop=gun_shop, Boutique=boutique, MiniMart=mini_mart, Market=market, Diner=diner, Burger=burger, Motel=motel, Townhouse=townhouse, Trailer=trailer, Warehouse=warehouse, Garage=garage, Police=police)
if __name__ == "__main__":
    shown = [f().save() for f in MODELS.values()]; [setattr(o, "hide_render", False) for o in shown]; store_file = sys.modules["pix"].store; store_file("rooms"); sheet("ArtSource/sheet_rooms.png", shown, 1900, 1500)
