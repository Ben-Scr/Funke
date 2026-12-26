"""Toy-like building blocks. Characters, monsters and gear are assembled from them in Assets/Scripts."""
import math, random
import numpy as np
from kit import *


def arc(cx, cy, r, a0, a1, n):
    return [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * i / n)), cy + r * math.sin(math.radians(a0 + (a1 - a0) * i / n))) for i in range(n + 1)]


def lumpy(seed, amp, sy=1.0):
    rnd = random.Random(seed)
    waves = [(np.array([rnd.gauss(0, 1) for _ in range(3)]) * 3.2, rnd.random() * 6.28) for _ in range(7)]
    prof = [(math.cos(a) * .5, math.sin(a) * .5) for a in np.linspace(-math.pi / 2, math.pi / 2, 17)]
    m = lathe([(max(r, 0), y) for r, y in prof], 26)
    out = []
    for p in m.v:
        q = np.array(p)
        k = 1 + amp * sum(math.sin(w @ q + ph) for w, ph in waves) / 3
        out.append((q[0] * k, q[1] * k * sy, q[2] * k))
    m.v = out
    return m


W, H, OW, OH = 4.4, 5.0, 2.0, 3.0      # wall module and its arched opening


def arch_y(x):
    r = OW / 2
    return OH - r + math.sqrt(max(r * r - x * x, 0))


def arch_wall():
    m = Mesh(); n = 18; uv = lambda p: (p[0] / 2.2, p[1] / 2.2)
    def quad(a, b, c, d): m.add([a, b, c, d], [(0, 1, 2, 3)], [uv(a), uv(b), uv(c), uv(d)])
    r = OW / 2
    for a, b in ((-W / 2, -r), (r, W / 2)): quad((a, 0, 0), (b, 0, 0), (b, H, 0), (a, H, 0))
    xs = [-r * math.cos(math.pi * i / n) for i in range(n + 1)]
    for a, b in zip(xs, xs[1:]):
        quad((a, arch_y(a), 0), (b, arch_y(b), 0), (b, H, 0), (a, H, 0))
        m.add([(a, arch_y(a), -.8), (b, arch_y(b), -.8), (b, arch_y(b), 0), (a, arch_y(a), 0)], [(0, 1, 2, 3)])
    s = OH - r
    m.add([(-r, 0, 0), (-r, 0, -.8), (-r, s, -.8), (-r, s, 0)], [(0, 1, 2, 3)], [(0, 0), (.4, 0), (.4, 1), (0, 1)])
    m.add([(r, 0, -.8), (r, 0, 0), (r, s, 0), (r, s, -.8)], [(0, 1, 2, 3)], [(0, 0), (.4, 0), (.4, 1), (0, 1)])
    return m


def arch_stones():
    """Voussoirs and jambs around the opening."""
    m = Mesh(); r = OW / 2; s = OH - r; rnd = random.Random(3)
    def block(cx, cy, w, h, rot):
        b = superbox(9, 4); c, si = math.cos(rot), math.sin(rot); d = .34 + rnd.random() * .1
        b.v = [(cx + (x * w) * c - (y * h) * si, cy + (x * w) * si + (y * h) * c, z * d + .05) for x, y, z in b.v]
        m.add(b.v, b.f, b.t)
    for side in (-1, 1):
        for i in range(4): block(side * (r + .17), s * (i + .5) / 4, .4 + rnd.random() * .1, s / 4 - .03, rnd.uniform(-.03, .03))
    for i in range(9):
        a = math.pi * (i + .5) / 9
        block((r + .17) * math.cos(a), s + (r + .17) * math.sin(a), .42 if i != 4 else .62, .36, a)
    return m


def door_leaf():
    """Five planks, hinge at x = 0, opening to +x."""
    m = Mesh(); n = 5; w = OW / n
    for i in range(n):
        a, b = i * w + .012, (i + 1) * w - .012
        pts = [(a, .03), (b, .03)] + [(b + (a - b) * k / 4, arch_y(b + (a - b) * k / 4 - OW / 2) - .03) for k in range(5)]
        cx, cy = (a + b) / 2, 1.2
        e = extrude([(x - cx, y - cy) for x, y in pts], .13)
        m.add([(x + cx, y + cy, z) for x, y, z in e.v], e.f, [((x + cx) / 1.2, (y + cy) / 1.2) for x, y, z in e.v])
    return m


def rounded_star():
    return extrude([(.5 * k * math.sin(-math.pi * i / 5), .5 * k * math.cos(math.pi * i / 5)) for i in range(10) for k in [1 if i % 2 == 0 else .52]], .2)


def crown():
    m = Mesh(); n = 7; seg = n * 2
    pts = [(math.sin(2 * math.pi * i / seg), math.cos(2 * math.pi * i / seg), .55 if i % 2 == 0 else .24) for i in range(seg)]
    for i in range(seg):
        (ax, az, ah), (bx, bz, bh) = pts[i], pts[(i + 1) % seg]
        o, k = .5, .44
        m.add([(ax * o, 0, az * o), (bx * o, 0, bz * o), (bx * o * 1.1, bh, bz * o * 1.1), (ax * o * 1.1, ah, az * o * 1.1)], [(0, 1, 2, 3)])
        m.add([(ax * k, 0, az * k), (bx * k, 0, bz * k), (bx * k * 1.1, bh, bz * k * 1.1), (ax * k * 1.1, ah, az * k * 1.1)], [(3, 2, 1, 0)])
        m.add([(ax * o * 1.1, ah, az * o * 1.1), (bx * o * 1.1, bh, bz * o * 1.1), (bx * k * 1.1, bh, bz * k * 1.1), (ax * k * 1.1, ah, az * k * 1.1)], [(0, 1, 2, 3)])
    return m


def fuzz():
    """A dust ball: a core with soft tufts."""
    m = lumpy(5, .05); rnd = random.Random(8)
    for i in range(90):
        y = 1 - 2 * (i + .5) / 90; r = math.sqrt(1 - y * y); a = i * 2.39996
        d = np.array([r * math.cos(a), y, r * math.sin(a)])
        u = np.cross(d, [0, 1, .01]); u /= np.linalg.norm(u); w = np.cross(d, u)
        tip = d * (.60 + rnd.random() * .12) + np.array([rnd.uniform(-.06, .06), rnd.uniform(-.08, .02), rnd.uniform(-.06, .06)])
        ring = [d * .44 + (u * math.cos(k * 1.2566) + w * math.sin(k * 1.2566)) * .1 for k in range(5)]
        m.add(ring + [tip], [(k, (k + 1) % 5, 5) for k in range(5)])
    return m


def die_pips():
    m = Mesh(); k = .25
    faces = {1: ((0, 1, 0), (1, 0, 0), [(0, 0)]), 6: ((0, -1, 0), (1, 0, 0), [(x, y) for x in (-k, k) for y in (-k, 0, k)]),
             2: ((0, 0, 1), (1, 0, 0), [(-k, -k), (k, k)]), 5: ((0, 0, -1), (1, 0, 0), [(0, 0)] + [(x, y) for x in (-k, k) for y in (-k, k)]),
             3: ((1, 0, 0), (0, 0, 1), [(-k, -k), (0, 0), (k, k)]), 4: ((-1, 0, 0), (0, 0, 1), [(x, y) for x in (-k, k) for y in (-k, k)])}
    for n, (nrm, u, spots) in faces.items():
        nrm, u = np.array(nrm, float), np.array(u, float); w = np.cross(nrm, u)
        for a, b in spots:
            c = nrm * .492 + u * a + w * b
            R = .15 if n == 1 else .1
            ring = [c + (u * math.cos(i * math.pi / 6) + w * math.sin(i * math.pi / 6)) * R for i in range(12)]
            m.add([c + nrm * .025] + ring, [(0, i + 1, (i + 1) % 12 + 1) for i in range(12)])
    return m


def room_floor():
    s = 11
    return Mesh().add([(-s, 0, s), (s, 0, s), (s, 0, -s), (-s, 0, -s)], [(0, 1, 2, 3)], [(0, 0), (9, 0), (9, 9), (0, 9)])


def side_wall():
    return Mesh().add([(-5, 0, 0), (5, 0, 0), (5, 5, 0), (-5, 5, 0)], [(0, 1, 2, 3)], [(0, 0), (10 / 2.2, 0), (10 / 2.2, 5 / 2.2), (0, 5 / 2.2)])


def quad():
    """Flat on the floor, UV 0 to 1. The decal and beam shaders draw their shapes on it."""
    return Mesh().add([(-.5, 0, .5), (.5, 0, .5), (.5, 0, -.5), (-.5, 0, -.5)], [(0, 1, 2, 3)], [(0, 1), (1, 1), (1, 0), (0, 0)])


def sweep(path, radii, ring=12, flat=1.0):
    """A tube along a path in the XY plane, for moustaches, smiles, horns and handles."""
    m = Mesh(); P = [np.array([*p, 0.0]) for p in path]; verts, faces = [], []
    for i, p in enumerate(P):
        d = P[min(i + 1, len(P) - 1)] - P[max(i - 1, 0)]; d /= np.linalg.norm(d); u = np.array([-d[1], d[0], 0])
        verts += [p + (u * math.cos(a) + np.array([0, 0, 1]) * math.sin(a) * flat) * radii[i] for a in (2 * math.pi * k / ring for k in range(ring))]
    for i in range(len(P) - 1):
        for k in range(ring): a, b = i * ring + k, i * ring + (k + 1) % ring; faces.append((a, a + ring, b + ring, b))
    n = len(verts); verts += [P[0], P[-1]]
    faces += [(n, k, (k + 1) % ring) for k in range(ring)] + [(n + 1, n - ring + (k + 1) % ring, n - ring + k) for k in range(ring)]
    return m.add(verts, faces)


def smile():
    a = np.linspace(-150, -30, 13); r = [.075 * math.sin(math.pi * (i + 1.2) / 14.4) + .02 for i in range(13)]
    return sweep([(.5 * math.cos(math.radians(x)), .5 * math.sin(math.radians(x)) + .36) for x in a], r)


def grin():
    """An open laugh: flat on top, round below."""
    return extrude([(.5 * math.cos(t), .5 * math.sin(t) * 1.15 + .12) for t in np.linspace(math.pi, 2 * math.pi, 17)] + [(.42, .2), (-.42, .2)], .3)


def horn():
    t = np.linspace(0, 1, 12)
    return sweep([(.28 * x * x * 1.6, x) for x in t], [.17 * (1 - x) ** .8 + .012 for x in t], 14)


def leaf():
    t = np.linspace(0, 1, 13); w = [.27 * math.sin(math.pi * x ** .8) for x in t]
    m = Mesh(); V, F = [], []
    for i, x in enumerate(t): V += [(-w[i], x, .10 * math.sin(x * 3) - .12 * w[i]), (0, x, .10 * math.sin(x * 3) + .04), (w[i], x, .10 * math.sin(x * 3) - .12 * w[i])]
    for i in range(12):
        for k in (0, 1): a = i * 3 + k; F += [(a, a + 1, a + 4, a + 3), (a + 39, a + 42, a + 43, a + 40)]
    return m.add(V + [(x, y, z - .02) for x, y, z in V], F)


def web():
    """Threads of a cobweb in a corner: spokes from the origin to +x/+y and sagging rungs."""
    m = Mesh(); A = [math.radians(a) for a in (2, 24, 47, 68, 88)]; pt = lambda a, r: (r * math.cos(a), r * math.sin(a))
    L = [1.0, .86, 1.05, .9, 1.0]
    for a, l in zip(A, L): sweep([(0, 0), pt(a, l)], [.006, .004], 4).v and m.add(*(lambda s: (s.v, s.f, s.t))(sweep([(0, 0), pt(a, l)], [.007, .004], 4)))
    for r in (.25, .42, .6, .8):
        for i in range(4):
            a, b = pt(A[i], r * L[i]), pt(A[i + 1], r * L[i + 1]); mid = ((a[0] + b[0]) * .46, (a[1] + b[1]) * .46)
            s = sweep([a, mid, b], [.005] * 3, 4); m.add(s.v, s.f, s.t)
    return m


def cloth():
    """A hanging banner with a swallowtail, folds along Y, origin at the rod."""
    m = Mesh(); nx, ny = 12, 10; V, T, F = [], [], []
    for j in range(ny + 1):
        for i in range(nx + 1):
            u, v = i / nx, j / ny; x = u - .5; tail = .2 * (1 - abs(x) * 2) * v
            V.append((x, -v + tail, .045 * math.sin(u * 15) * (.3 + v))); T.append((u, v))
    for j in range(ny):
        for i in range(nx): a = j * (nx + 1) + i; F.append((a, a + nx + 1, a + nx + 2, a + 1))
    m.add(V, F, T); return m.add([(x, y, z - .012) for x, y, z in V], [f[::-1] for f in F], T)


def shard():
    rnd = random.Random(4); p = [(-.12, -.5), (.13, -.44), (.17, .1), (.05, .5), (-.09, .24), (-.17, -.1)]
    return extrude([(x + rnd.uniform(-.02, .02), y) for x, y in p], .12)


def gear():
    P = [(r * math.cos(a), r * math.sin(a)) for i in range(10) for a, r in ((2 * math.pi * (i + k) / 10, q) for k, q in ((.0, .38), (.2, .5), (.5, .5), (.7, .38)))]
    return extrude(P, .2)


MESHES = {
    "RBox": lambda: superbox(5),
    "Block": lambda: superbox(14, 7),
    "Ball": lambda: lathe([(math.cos(a) * .5, math.sin(a) * .5) for a in np.linspace(-math.pi / 2, math.pi / 2, 19)], 30),
    "Cyl": lambda: lathe([(0, -.5), (.44, -.5), (.5, -.46), (.5, .46), (.44, .5), (0, .5)], 26),
    "Cone": lambda: lathe([(0, -.5), (.46, -.5), (.5, -.45), (.06, .47), (0, .5)], 22),
    # Limbs hang down from their joint: origin at the top, length 1.
    "Limb": lambda: lathe([(0, -1.0)] + [(x, y - .86) for x, y in arc(0, 0, .5, -80, 0, 6)][0:0] + [(.3, -.98), (.45, -.9), (.5, -.78), (.46, -.4), (.42, -.12), (.3, -.02), (0, 0.02)], 18),
    "Bean": lambda: lathe([(0, -.5), (.3, -.49), (.44, -.42), (.5, -.27), (.49, -.1), (.44, .1), (.36, .28), (.26, .42), (.12, .49), (0, .5)], 28),
    "Dumpling": lambda: lumpy(2, .05, .86),
    "Potato": lambda: lumpy(11, .11, 1.25),
    "Fuzz": fuzz,
    "Ring": lambda: torus(.5, .06, 30, 10),
    "Hoop": lambda: lathe([(.5, -.5), (.54, -.45), (.54, .45), (.5, .5), (.46, .45), (.46, -.45), (.5, -.5)], 30),
    "Barrel": lambda: lathe([(0, -.5), (.38, -.5), (.40, -.49), (.47, -.25), (.5, 0), (.47, .25), (.40, .49), (.37, .5), (.36, .46), (0, .46)], 28),
    "Jar": lambda: lathe([(0, -.5), (.38, -.5), (.46, -.45), (.48, -.35), (.48, .2), (.44, .32), (.34, .4), (.34, .5), (.0, .5)], 28),
    "Dome": lambda: lathe([(.55, 0), (.55, .05), (.5, .07)] + [(math.cos(a) * .5, .07 + math.sin(a) * .45) for a in np.linspace(.1, math.pi / 2, 10)], 28),
    "Bucket": lambda: lathe([(.56, 0), (.58, .03), (.56, .07), (.53, .07), (.42, .92), (.40, .97), (0, .98)], 28),
    "Pot": lambda: lathe([(0, 0), (.36, 0), (.38, .03), (.46, .62), (.54, .63), (.55, .85), (.47, .86), (.44, .7), (0, .7)], 26),
    "Pan": lambda: lathe([(0, -.05), (.42, -.05), (.5, .08), (.47, .09), (.40, -.01), (0, -.01)], 28),
    "Lid": lambda: lathe([(0, -.03), (.48, -.03), (.5, 0), (.47, .04), (.3, .12), (.1, .16), (.06, .17), (.06, .22), (.11, .25), (.11, .3), (0, .33)], 28),
    "Shroom": lambda: lathe([(0, .02), (.3, 0), (.46, .02), (.5, .1), (.46, .24), (.34, .38), (.18, .46), (0, .49)], 28),
    "Plunger": lambda: lathe([(.02, .02), (.5, 0), (.5, .06), (.42, .2), (.26, .33), (.12, .38), (0, .38)], 24),
    "Quad": quad, "Smile": smile, "Grin": grin, "Horn": horn, "Leaf": leaf, "Web": web, "Cloth": cloth, "Shard": shard, "Gear": gear,
    # A soft shell over an eye; its open side faces down.
    "Lid2": lambda: lathe([(math.cos(a) * .5, math.sin(a) * .5) for a in np.linspace(-.05, math.pi / 2, 10)] , 24),
    "Tube": lambda: lathe([(.5, -.5), (.5, .5)], 26),
    "Bottle": lambda: lathe([(0, -.5), (.27, -.5), (.3, -.46), (.3, .05), (.24, .17), (.1, .26), (.09, .44), (.12, .45), (.12, .5), (0, .5)], 22),
    "Boot": lambda: superbox(3.2, 9),
    "Star": rounded_star, "Crown": crown, "Pips": die_pips,
    "ArchWall": arch_wall, "ArchStones": arch_stones, "DoorLeaf": door_leaf, "Floor": room_floor, "SideWall": side_wall,
}

if __name__ == "__main__":
    for name, make in MESHES.items():
        asset(f"Meshes/{name}.obj", make().obj(62 if name in ("Fuzz", "RBox", "Dumpling", "Potato", "Bean", "Limb", "Shroom", "Boot", "Smile", "Horn", "Cloth", "Lid2") else 42))
    print("meshes", len(MESHES))
