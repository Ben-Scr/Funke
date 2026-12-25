"""The shape of the town: coast, ponds, quay, pier and the two islands. Everything is one polygon after another; the coast is a smooth line through COAST."""
import math
import numpy as np
from roads import *
PIECE, NX, NZ = 130., 10, 6                      # size of one piece of the town in metres, and how many there are
X0, Z0 = -650., -455.                            # its north-west corner
SEA, FLOOR = -.35, -1.5                          # height of the water, and of the ground where nobody gets further


def loop(rx, rz, wobble, n=220):
    a = np.linspace(0, math.tau, n, endpoint=False); r = 1 + sum(k * np.sin(m * a + p) for m, k, p in wobble); c, s = np.cos(a), np.sin(a); q = (np.abs(c) ** 2.7 + np.abs(s) ** 2.7) ** (-1 / 2.7); return Polygon(np.c_[c * q * r * rx, s * q * r * rz + 1.5]).buffer(0)
def blob(x, z, rx, rz, seed=0., turn=0., n=60):
    a = np.linspace(0, math.tau, n, endpoint=False); r = 1 + .1 * np.sin(2 * a + seed) + .07 * np.sin(3 * a + seed * 2.3); c, s = math.cos(turn), math.sin(turn); u, v = np.cos(a) * r * rx, np.sin(a) * r * rz; return Polygon(np.c_[x + u * c - v * s, z + u * s + v * c]).buffer(0)
def smooth(points):
    p = np.array(points + points[:1], float); d = np.r_[0, np.cumsum(np.hypot(*np.diff(p, axis=0).T))]; f = CubicSpline(d, p, bc_type="periodic"); s = np.linspace(0, d[-1], 900, endpoint=False); q = f(s); n = 1.6 * np.sin(s * .09) + 1.1 * np.sin(s * .041 + 2); t = f(s, 1); t /= np.hypot(*t.T)[:, None]; return Polygon(q + n[:, None] * np.c_[-t[:, 1], t[:, 0]]).buffer(0)

# clockwise from the west end of the highway: base, airfield, Palm Rows, the northern bay, downtown, the hotels in the east, docks, the southern bay, Old Beach, the creek, Mangrove Flats
COAST = [(-612, -20), (-616, -120), (-626, -230), (-606, -330), (-555, -390), (-460, -404), (-350, -400), (-250, -394), (-190, -374), (-130, -366), (-50, -364), (40, -358), (100, -334), (124, -298), (146, -270), (172, -272), (188, -308), (222, -334), (310, -342), (400, -334), (470, -300), (530, -232), (552, -150), (552, -74), (566, -30), (592, 20), (598, 90), (560, 120), (400, 110),
    (336, 84), (290, 72), (236, 76), (206, 92), (120, 100), (0, 90), (-120, 80), (-200, 60), (-238, 64), (-262, 104), (-268, 160), (-300, 204), (-370, 226), (-450, 230), (-530, 212), (-584, 166), (-606, 90)]
ROUGH = [(3, .018, .4), (5, .014, 2.1), (8, .008, 1.)]
QUAY = (352., 43., 588., 236.)                                   # the docks end in straight walls
PIER = (-101., 150., -93., 262.); PIER_HEAD = (-113., 236., -81., 262.)      # wood on posts, above the water
JETTIES = [(248.5, 78., 251.5, 116.), (278.5, 78., 281.5, 116.), (308.5, 82., 311.5, 120.)]
PONDS = [blob(-382, 122, 26, 17, 1), blob(-520, 52, 24, 16, 2, .5), blob(-516, 172, 18, 24, 3), blob(-336, 40, 16, 12, 4), blob(-420, 200, 20, 10, 5)]
LANDINGS = [(316., 178.5, 354., 181.5), (116.5, 205., 119.5, 243.), (-253.5, 225., -250.5, 263.)]    # jetties for seaplanes and boats: west of the docks, at the lighthouse, at the smugglers' island
KEYS = [blob(118, 262, 30, 22, 1.5), blob(-252, 282, 24, 17, 3.1)]             # two islands for boats and planes
bank = H.strip(0, H.length, -WALK0, WALK0)                        # the highway runs on a dam through the sea
quay = box(*QUAY); pier = unary_union([box(*PIER), box(*PIER_HEAD), *[box(*j) for j in JETTIES]]); decks = unary_union([pier, *[box(*j) for j in LANDINGS]])
old = loop(208, 163, ROUGH).difference(box(-300, 128, 300, 300).buffer(-.1)).union(loop(200, 142, ROUGH))
ponds = unary_union(PONDS); mainland = unary_union([smooth(COAST), old, quay]).buffer(6).buffer(-6).difference(ponds)
island = unary_union([mainland, *KEYS])
grass = unary_union([island, bank]).buffer(-3).buffer(3)
soft = unary_union([smooth(COAST).buffer(10.5), loop(219, 176, ROUGH), *[k.buffer(9) for k in KEYS]]).difference(unary_union([p.buffer(-3) for p in PONDS]))
hard = unary_union([quay.buffer(2.5, join_style=2), bank.buffer(3)])  # stones instead of a beach
shore = unary_union([soft.difference(box(QUAY[0] - 1, 130, QUAY[2] + 30, 300)), hard, grass.buffer(2)]).buffer(4).buffer(-4)
floor = shore.buffer(8)
prepare([grass, shore, floor, island, quay, pier, decks])
def height(x, z):
    p = Point(x, z)
    if grass.covers(p) or grass.distance(p) < .01: return 0.
    if shore.covers(p): a, b = grass.distance(p), shore.boundary.distance(p); return SEA * a / max(a + b, 1e-6)
    return SEA + (FLOOR - SEA) * min(1., shore.distance(p) / 8)
def largest(g): return max(g.geoms, key=lambda p: p.area) if hasattr(g, "geoms") else g
beyond = box(-END - 1, -900, END + 1, 900)
arena = beyond; ends = arena.boundary.intersection(bank.buffer(4))      # walls stand only where the highway leaves the map; everywhere else there is the sea, see Sea.cs
