"""Where cars and people go in the town: lanes with a connection for every permitted turn, places to park, crossings, footpaths and places to be. Everything follows from Tools/plan.py: a new road, junction, house or shop there needs nothing here.
python Tools/net.py checks it and draws it into Design/net.png; build_all.py writes it into Assets/Data/Roads.dataasset and Assets/Data/Paths.dataasset.

A lane is a row of points in the direction of driving. o is metres to the right of the middle of a road, like in plan.py. An arm is one road leaving a junction (roads.py): cars arrive on its inn lanes and leave on its out lanes."""
import math
import numpy as np
from collections import defaultdict
from scipy.sparse import csr_matrix
from scipy.sparse.csgraph import connected_components, dijkstra
from shapely.geometry import LineString, Point, Polygon
from shapely.ops import unary_union
from shapely.strtree import STRtree
from shapely import prepare, contains_xy
import plan as P
from plan import H, ROADS, JUNCTIONS
ROOT = P.ROOT; ROAD, TURN, PARK = 0, 1, 2; GO, STOP, LIGHT, YIELD = 0, 1, 2, 3; INNER, OUTER, SIDE, TRAIL = 4.65, 9.15, 2.15, 1.75
lanes = []; spots = []


class Lane:
    def __init__(self, name, pts, limit, kind=ROAD, rule=GO, group=-1, junction=-1, rank=3, reverse=False, lot=-1):
        pts = np.array(pts, float); keep = np.r_[True, np.hypot(*np.diff(pts, axis=0).T) > .02]; self.p = pts[keep]; self.at = np.r_[0, np.cumsum(np.hypot(*np.diff(self.p, axis=0).T))]; self.length = float(self.at[-1]); self.line = LineString(self.p)
        self.name, self.limit, self.kind, self.rule, self.group, self.junction, self.rank, self.reverse, self.lot = name, limit, kind, rule, group, junction, rank, reverse, lot; self.id = len(lanes); self.next = []; self.left = self.right = self.against = self.origin = -1; lanes.append(self)
    def point(self, s): return np.array([np.interp(s, self.at, self.p[:, i]) for i in (0, 1)])
    def dir(self, s): a, b = self.point(max(0, s - .4)), self.point(min(self.length, s + .4)); return (b - a) / max(np.hypot(*(b - a)), 1e-6)
    def near(self, p): return self.line.project(Point(*p))

def along(road, s0, s1, o, step=1.5): return [road.at(s, o)[0] for s in np.linspace(s0, s1, max(2, int(abs(s1 - s0) / step) + 1))]
def rounded(corners, r, step=.6):
    """A way through corners with arcs as wide as they fit, at most r. corners: points."""
    c = [np.array(q, float) for q in corners]; out = [c[0]]
    for a, b, d in zip(c, c[1:], c[2:]):
        u, v = b - a, d - b; lu, lv = np.hypot(*u), np.hypot(*v); u, v = u / lu, v / lv; turn = math.acos(max(-1, min(1, float(u @ v))))
        if turn < .02: out.append(b); continue
        room = min(lu * (1. if a is c[0] else .5), lv * (1. if d is c[-1] else .5)); t = min(r * math.tan(turn / 2), room * .98); k = t / math.tan(turn / 2); p0 = b - u * t; n = max(2, int(k * turn / step) + 1); side = np.sign(u[0] * v[1] - u[1] * v[0]); w = np.array([-u[1], u[0]]) * side; mid = p0 + w * k
        for q in range(n + 1): f = turn * q / n; out.append(mid - w * k * math.cos(f) + u * k * math.sin(f))
    out.append(c[-1]); return dense(out, step)
def dense(pts, step=.8): return [np.array(q) for a, b in zip(pts, pts[1:]) for q in np.linspace(a, b, max(1, math.ceil(np.hypot(*(np.array(b) - a)) / step)), endpoint=False)] + [np.array(pts[-1])]
def turn_way(p0, t0, p1, t1, r):
    """From one lane into another: straight on, one arc, straight on."""
    m = np.array([t0, -np.array(t1)]).T; k = np.linalg.solve(m, np.array(p1) - p0); return rounded([p0, np.array(p0) + np.array(t0) * k[0], p1], r)

# ---- lanes of the roads, from junction to junction. Tags: in and out on the highway, one on every other road
runs = defaultdict(list)
def run(road, a, b, s0, s1):
    """The lanes of one stretch, in both ways. a, b: the arms at its two ends, or nothing where the road ends."""
    assert s1 - s0 > 6, (road.name, s0, s1); rows = (("in", INNER), ("out", OUTER)) if road is H else (("one", SIDE if road.kind == "street" else TRAIL),); up, down = {}, {}
    for tag, o in rows: up[tag] = Lane(f"{road.name} {s0:.0f} {tag} +", along(road, s0, s1, o), road.limit); down[tag] = Lane(f"{road.name} {s0:.0f} {tag} -", along(road, s1, s0, -o), road.limit)
    if road is H:
        for w in (up, down): w["in"].right = w["out"].id; w["out"].left = w["in"].id
    else: up["one"].against = down["one"].id; down["one"].against = up["one"].id
    runs[road.name].append((s0, s1))
    if a: a.out, a.inn = up, down
    if b: b.inn, b.out = up, down
    return up, down
ends = {}
for r in ROADS:
    arms = r.arms if r is not H else [None, *r.arms, None]; assert len(arms) % 2 == 0, r.name
    for a, b in zip(arms[::2], arms[1::2]): ends[r.name, a is None, b is None] = run(r, a, b, a.cut if a else P.TURNS[0][0], b.cut if b else P.TURNS[1][0])
def bent(p0, t0, p1, t1):
    """A soft curve from one lane into another."""
    k = math.dist(p0, p1) * .4; f = np.linspace(0, 1, 26)[:, None]; a, b, c, d = np.array(p0), np.array(p0) + np.array(t0) * k, np.array(p1) - np.array(t1) * k, np.array(p1); return list((1 - f) ** 3 * a + 3 * (1 - f) ** 2 * f * b + 3 * (1 - f) * f * f * c + f ** 3 * d)
def link(a, b, pts, rule=GO, group=-1, junction=-1, rank=3, limit=None):
    c = Lane(f"{a.name} > {b.name}", pts, limit or min(a.limit, b.limit), TURN, rule, group, junction, rank); a.next.append(c.id); c.next.append(b.id); c.origin = a.id; return c
def curve(a, b, r):
    p0, p1, t0, t1 = a.p[-1], b.p[0], a.dir(a.length), b.dir(0); m = np.array([t0, -t1]).T; k = np.linalg.solve(m, p1 - p0) if abs(np.linalg.det(m)) > .3 else (0, 0); return turn_way(p0, t0, p1, t1, r) if k[0] > .8 and k[1] < -.8 else bent(p0, t0, p1, t1)
for j in JUNCTIONS:
    for a in j.arms:
        for b in j.arms:
            if a is b: continue
            t0, t1 = -j.out(a), j.out(b); v = t0[0] * t1[1] - t0[1] * t1[0]; how = "on" if a.road is b.road or t0 @ t1 > .82 else "right" if v > 0 else "left"; main = a.road is j.main
            pairs = [(t, t) for t in a.inn] if how == "on" and len(a.inn) == len(b.out) and set(a.inn) == set(b.out) else [("in" if how == "left" else "out" if "out" in a.inn else "one", "in" if how == "left" else "out")]
            for u, w in pairs:
                l, m = a.inn.get(u) or a.inn["one"], b.out.get(w) or b.out["one"]
                pts = along(a.road, a.cut, b.cut, (INNER if u == "in" else OUTER if u == "out" else SIDE if a.road.kind == "street" else TRAIL) * -a.d, .8) if a.road is b.road else bent(l.p[-1], l.dir(l.length), m.p[0], m.dir(0)) if how == "on" else curve(l, m, 7. if how == "right" else 11.)
                if j.lights: link(l, m, pts, LIGHT, (1 if a.road is H else 0) if main and how == "left" else 0 if main else 2, j.id, 2 if how == "left" else 3)
                else: link(l, m, pts, *((GO if how == "on" else YIELD) if main else STOP,), -1, j.id, (2 if how == "left" else 3) if main else 1)
west, east = ends[H.name, True, False], ends[H.name, False, True]
for (into, back), s, z, j in ((west[::-1], P.TURNS[0][0], 1, len(JUNCTIONS)), (east, P.TURNS[1][0], -1, len(JUNCTIONS) + 1)):       # back over the other half of the highway where it ends
    link(into["in"], back["in"], [H.at(s - z * INNER * math.sin(f), -z * INNER * math.cos(f))[0] for f in np.linspace(0, math.pi, 16)], YIELD, -1, j, 2, 5.)
TURNS = [l for l in lanes if l.kind == TURN]
def side_of(c): a, b = c.dir(0), c.dir(c.length); v = a[0] * b[1] - a[1] * b[0]; return 0 if a @ b > .82 else 1 if v > 0 else -1

# ---- who gets in whose way inside a junction: (lane, other, from, to, other from, other to, how). how: 0 the first one in goes on, 1 this lane waits for the other, 2 both start in the same place
conflicts = []; at_ = defaultdict(list)
for l in TURNS: sa = np.arange(0, l.length + .4, .5); at_[l.junction].append((l, sa, np.array([l.point(s) for s in sa])))
for group in at_.values():
    for a, sa, pa in group:
        for b, sb, pb in group:
            if a is b: continue
            d = np.hypot(pa[:, None, 0] - pb[None, :, 0], pa[:, None, 1] - pb[None, :, 1]) < 2.6
            if not d.any(): continue
            i, j = np.where(d.any(1))[0], np.where(d.any(0))[0]; same = a.origin == b.origin
            if same: cut = np.where(~d.any(1))[0]; i = i[i < cut[0]] if len(cut) else i; cut = np.where(~d.any(0))[0]; j = j[j < cut[0]] if len(cut) else j
            conflicts.append((a.id, b.id, sa[i[0]], sa[i[-1]], sb[j[0]], sb[j[-1]], 2 if same else 1 if a.rank < b.rank else 0))

# ---- places to park. corners are (station, o) on the road beside them
lots = {}; of_road = defaultdict(list); missed = []
for l in lanes:
    if l.kind == ROAD: of_road[next(r for r in ROADS if l.name.startswith(r.name + " "))].append(l)
def corner_way(road_, corners, r): return rounded([road_.at(s, o)[0] for s, o in corners], r)
def on_lane(road_, s, o): p = road_.at(s, o)[0]; best = min(of_road[road_], key=lambda l: l.line.distance(Point(*p))); return best, best.near(p), best.line.distance(Point(*p))
def spot(place, road_, lot, enter, back, out=None, r=(5., 3.9, 3.9)):
    """enter: from the lane to the bay, back: out of it in reverse, out: forward again to the lane. Without out, back ends on the lane."""
    def fit(far, near):                                                  # near a junction the way begins or ends closer to the bay
        s0, s1 = next(((u + 1.5, v - 1.5) for u, v in runs[road_.name] if u <= near[0] <= v), (0, 0)); return min(s1, max(s0, far[0])), far[1]
    enter = [fit(*enter[:2]), *enter[1:]]; last = out or back; last = [*last[:-1], fit(last[-1], last[-2])]; out, back = (last, back) if out else (None, last)
    if abs(enter[0][0] - enter[1][0]) < 5.5 or abs(last[-1][0] - last[-2][0]) < 5.5: missed.append((place, "too close to a junction")); return
    lane, s, far = on_lane(road_, *enter[0]); joins, at, off = on_lane(road_, *(out or back)[-1])
    if far > .4 or off > .4 or s < 1 or at > joins.length - 1: missed.append((place, round(far, 1), round(off, 1))); return
    lot = lots.setdefault(lot, len(lots)); way_ = corner_way(road_, enter, r[0]); i = Lane(f"{place} in", way_, 4., PARK, lot=lot); b = Lane(f"{place} back", corner_way(road_, back, r[1]), 2.6, PARK, reverse=True, lot=lot); o = Lane(f"{place} out", corner_way(road_, out, r[2]), 4.5, PARK, lot=lot) if out else None
    end = way_[-1]; face = i.dir(i.length); spots.append(dict(place=place, lane=lane.id, s=s, enter=i.id, back=b.id, out=o.id if o else -1, joins=joins.id, at=at, lot=lot, x=end[0], z=end[1], yaw=math.degrees(math.atan2(-face[0], -face[1]))))
for q in P.parks: spot(q["name"], q["road"], (q["name"], q["road"].name, round(q["enter"][1][0])), q["enter"], q["back"], q["out"], q["r"])
for n, h in enumerate(P.homes):
    if not h["car"]: z = h["side"]; d = h["d"]; spot(f"Home {n}", h["road"], f"Home {n}", [(d - z * 12, z * SIDE), (d, z * SIDE), (d, z * h["park"])], [(d, z * h["park"]), (d, z * SIDE), (d - z * 9, z * SIDE)])

# ---- zebra crossings on the lanes
zebras = []; crossed = []; tree = STRtree([l.line for l in lanes])
for k, z in enumerate(P.ZEBRAS):
    r, s, h = z["road"], z["s"], z["half"]; band = LineString([r.at(s, -h - .4)[0], r.at(s, h + .4)[0]]); (x0, z0), (x1, z1) = r.at(s, -h - .9)[0], r.at(s, h + .9)[0]; zebras.append(dict(road=r, s=s, half=h, a=(x0, z0), b=(x1, z1), lights=z["lights"], group=z["group"]))
    for i in sorted(tree.query(band, "intersects")):
        if lanes[i].kind != PARK: crossed.append((k, lanes[i].id, float(lanes[i].line.project(lanes[i].line.intersection(band).centroid))))

# ==== people
nodes = []; edges = []                                                   # edge: (a, b, zebra or -1)
def node(p): nodes.append((float(p[0]), float(p[1]))); return len(nodes) - 1
FLAT = {"Pier", "Jetty", "Helipad"}; THIN = ("FenceWhite", "FenceChain", "FenceBarb", "Billboard")
SOLID = {"Pole": .3, "Lamp": .35, "LampDouble": .35, "Hydrant": .4, "Bin": .5, "Bench": 1.05, "NewsBox": .5, "Mailbox": .35, "Dumpster": 1.5, "Tyres": 1.4, "StopSign": .25, "LightHighway": .3, "LightLeft": .3, "LightSide": .3, "Umbrella": 1.2, "BoatTrailer": 2.6, "MotelSign": 1.9, "SignGas": 1.4, "SignArrow": 1.2, "BaseSign": 1.5, "Barrier": 1.2, "RoadClosed": 1.2, "Windsock": .4, "Volley": 4.}
def solid(t):
    k = t["kind"]
    if k in FLAT or t["y"] < 0: return None
    if k == "GasCanopy": return unary_union([Point(P.at(t, x, 0)).buffer(1.3) for x in (-4, 4)])
    if k in ("Crane",): return unary_union([Point(P.at(t, x, z)).buffer(1.2) for x in (-5.5, 5.5) for z in (-7, 7)])
    if k in P.SIZE: return P.footprint(t, .25)
    if k.startswith(("Tree", "Palm", "Mangrove")): return Point(t["x"], t["z"]).buffer(.45)
    if k in THIN: a = math.radians(t["yaw"]); w = 2.9 if k in ("Billboard", "FenceBarb") else 1.6; u = np.array([math.cos(a), -math.sin(a)]) * w; c = np.array([t["x"], t["z"]]); return LineString([c - u, c + u]).buffer(.2)
    return Point(t["x"], t["z"]).buffer(SOLID[k]) if k in SOLID else None
def body(c): a = math.radians(c["yaw"]); f = np.array([-math.sin(a), -math.cos(a)]); p = np.array([c["x"], c["z"]]); return LineString([p - f * 1.7, p + f * 1.7]).buffer(1.05)
solids = [(t["kind"], g) for t in P.things if (g := solid(t))] + [("car", body(c)) for c in P.cars]; hard = STRtree([g for _, g in solids])
drives = [body(s) for s in spots if s["place"].startswith("Home")]; blocked = unary_union([*[g for _, g in solids], *drives]).buffer(.38); costly = unary_union([body(s) for s in spots]).buffer(.3); prepare(blocked); STEP = .5; SHAPE = (int(P.NX * P.PIECE / STEP), int(P.NZ * P.PIECE / STEP))
def on(g):
    """Which cells of the town lie on an area."""
    from PIL import Image, ImageDraw
    im = Image.new("1", SHAPE); d = ImageDraw.Draw(im); q = lambda r: [((x - P.X0) / STEP, (z - P.Z0) / STEP) for x, z in r.coords]; small = []
    for p in (g.geoms if hasattr(g, "geoms") else [g]):
        x0, z0, x1, z1 = p.bounds
        if (x1 - x0) * (z1 - z0) < 2500: small.append(p); continue
        d.polygon(q(p.exterior), 1); [d.polygon(q(r), 0) for r in p.interiors]
    out = np.array(im).T.copy()
    for p in small:
        x0, z0, x1, z1 = p.bounds; i0, j0 = max(0, math.floor((x0 - P.X0) / STEP)), max(0, math.floor((z0 - P.Z0) / STEP)); i1, j1 = min(SHAPE[0], math.ceil((x1 - P.X0) / STEP) + 1), min(SHAPE[1], math.ceil((z1 - P.Z0) / STEP) + 1)
        if i1 > i0 and j1 > j0: gx, gz = np.meshgrid(P.X0 + np.arange(i0, i1) * STEP, P.Z0 + np.arange(j0, j1) * STEP, indexing="ij"); out[i0:i1, j0:j1] |= contains_xy(p, gx, gz)
    return out
COST = np.where(on(P.roads), 5., np.where(on(P.lots_u) | on(P.drives_u) | on(P.walk) | on(P.plaza) | on(P.decks), 1., np.where(on(P.tracks), 2., 1.25))); COST = np.where(on(costly), 6., COST); COST[on(blocked) | ~(on(P.shore.buffer(-1.5)) | on(P.pier.buffer(-.5)))] = np.inf
def way(a, b, room=14.):
    """The shortest free way on foot between two points; asphalt costs more than grass, and pavement least."""
    a, b = np.array(a, float), np.array(b, float); cell = lambda p: np.round((np.array(p) - (P.X0, P.Z0)) / STEP).astype(int); lo, hi = np.maximum(cell(np.minimum(a, b) - room), 0), np.minimum(cell(np.maximum(a, b) + room) + 1, COST.shape); cost = COST[lo[0]:hi[0], lo[1]:hi[1]].copy(); n = cost.shape; s, g = cell(a) - lo, cell(b) - lo
    for q in (s, g): w = cost[max(0, q[0] - 1):q[0] + 2, max(0, q[1] - 1):q[1] + 2]; w[:] = np.minimum(w, 3.)
    ids = np.arange(cost.size).reshape(n); rows, cols, vals = [], [], []
    for dx, dz in ((1, 0), (0, 1), (1, 1), (1, -1)):
        u = ids[:n[0] - dx, max(0, -dz):n[1] - max(0, dz)].ravel(); v = ids[dx:, max(0, dz):n[1] - max(0, -dz)].ravel(); k = (cost.flat[u] + cost.flat[v]) / 2 * math.hypot(dx, dz); ok = np.isfinite(k); rows.append(u[ok]); cols.append(v[ok]); vals.append(k[ok])
    m = csr_matrix((np.concatenate(vals), (np.concatenate(rows), np.concatenate(cols))), (cost.size, cost.size)); i, j = ids[tuple(s)], ids[tuple(g)]; far, came = dijkstra(m, False, i, return_predecessors=True)
    if not np.isfinite(far[j]): raise SystemExit(f"no way on foot from {a} to {b}")
    out = [j]
    while out[-1] != i: out.append(came[out[-1]])
    pts = [a, *((np.array(np.unravel_index(q, n)) + lo) * STEP + (P.X0, P.Z0) for q in out[::-1][1:-1]), b]
    def costs(p, q): k = max(2, int(np.hypot(*(q - p)) / .25)); c = np.clip(np.round((p + (q - p) * np.linspace(0, 1, k)[:, None] - (P.X0, P.Z0)) / STEP).astype(int) - lo, 0, np.array(n) - 1); return cost[c[:, 0], c[:, 1]].max()
    level = np.maximum(1.25, [costs(p, q) for p, q in zip(pts, pts[1:])]); short = [pts[0]]; k = 0
    while k < len(pts) - 1: e = next((e for e in range(min(len(pts) - 1, k + 70), k + 1, -1) if costs(pts[k], pts[e]) <= level[k:e].max()), k + 1); short.append(pts[e]); k = e       # pull the string tight
    return short
def chain(points, zebra=-1, detour=True):
    """Joins nodes or points one after another."""
    ids = [q if isinstance(q, int) else node(q) for q in points]
    for a, b in zip(ids, ids[1:]):
        p, q = nodes[a], nodes[b]
        if detour and LineString([p, q]).intersects(blocked): m = [node(v) for v in way(p, q, 5.)[1:-1]]; full = [a, *m, b]
        else: full = [a, b]
        edges.extend((u, v, zebra) for u, v in zip(full, full[1:]))
    return ids
lines_ = {}; feet = []                                                    # a side of a road to walk on: [(station, node)]; every node beside a road
def side_line(key, road_, side, s0, s1, extra=()): ss = sorted({round(float(s), 2) for s in [*np.linspace(s0, s1, max(2, int(abs(s1 - s0) / 9) + 1)), *[e for e in extra if s0 < e < s1]]}); ids = chain([road_.at(s, side * road_.foot(s))[0] for s in ss]); lines_[key] = list(zip(ss, ids)); feet.extend(ids)
grounded = P.shore.buffer(-3); prepare(grounded); good = [s for s in np.arange(0, H.length, .5) if grounded.contains(Point(H.at(s, -14.4)[0])) and grounded.contains(Point(H.at(s, 14.4)[0])) and P.bridges.contains(Point(H.at(s)[0]))]
corner = {}                                                              # (arm, side of its road): the node where its footpath meets the junction
for r in ROADS:
    arms = r.arms if r is not H else [None, *r.arms, None]
    for k, (a, b) in enumerate(zip(arms[::2], arms[1::2])):
        for side in (-1, 1):
            side_line((r.name, side, k), r, side, a.corner if a else good[0] + 1, b.corner if b else good[-1] - 1, [z["s"] for z in P.ZEBRAS if z["road"] is r]); row = lines_[r.name, side, k]
            if a: corner[a, side] = row[0][1]
            if b: corner[b, side] = row[-1][1]
for j in JUNCTIONS:                                                      # round every corner, and over the dirt roads, which have no crossing
    for a, b in zip(j.arms, j.arms[1:] + j.arms[:1]): chain([corner[a, a.d], corner[b, -b.d]])
    for a in j.arms:
        if a.road.kind == "dirt": chain([corner[a, -1], corner[a, 1]], detour=False)
for k, z in enumerate(P.ZEBRAS):
    r = z["road"]; pair = [min((q for (n, sd, _), row in lines_.items() if n == r.name and sd == side for q in row), key=lambda q: abs(q[0] - z["s"]))[1] for side in (-1, 1)]; chain([pair[0], *([H.at(z["s"], 0)[0]] if r is H else []), pair[1]], k, False)
INSIDE, STAND, SIT, LIE = 0, 1, 2, 3; places = []; STREET, BEACH, OFFICE = 0, 1, 2; lonely = []
def place(name, p, yaw, act, clothes, ties, door_=None):
    """ties: the nodes that the way to it may start from. The nearest one counts."""
    p = np.array(p, float); a = min(ties, key=lambda q: math.dist(nodes[q], p))
    try: e = way(nodes[a], p)
    except SystemExit: lonely.append((name, [round(float(v)) for v in p])); return -1
    i = node(p); chain([a, *e[1:-1], i], detour=False); places.append(dict(name=name, node=i, act=act, x=float((door_ if door_ is not None else p)[0]), z=float((door_ if door_ is not None else p)[1]), yaw=yaw % 360, clothes=clothes)); return i
def door(t, dx, dz, stand=1.): return P.at(t, dx, dz + stand), P.at(t, dx, dz + .3), t["yaw"] + 180      # where a person stands in front of a door, the door itself and the way it looks
for n, h in enumerate(P.homes): t = h["house"]; p, d, yaw = door(t, *P.DOORS[t["kind"]][0], 1.9 if t["kind"] == "HousePorch" else 1.); place(f"Home {n}", p, yaw, INSIDE, STREET, feet, d)
for g in P.goals:
    ties = feet
    for q in g["doors"]: p, d, yaw = door(g["thing"], *q, g["stand"]); i = place(g["name"], p, yaw, INSIDE, g["clothes"], ties, d); ties = [i] if i >= 0 and len(g["doors"]) > 3 else ties
for t in P.things:
    if t["kind"] == "Bench" and t["y"] == 0: place("Bench", P.at(t, 0, .1), t["yaw"] + 180, SIT, OFFICE, feet)
for x, z, yaw in ((11, 145, 180), (-20, 146, 170), (-45, 149, 190), (38, 146, 180), (62, 146, 160), (84, 146, 200), (-110, 140, 180), (-150, 138, 170), (536, -140, 260), (534, -90, 250), (-96.5, 160, 180)): place("Sand", (x, z), yaw, STAND, BEACH, feet + [q["node"] for q in places if q["name"] == "Sand"])
sands = [q["node"] for q in places if q["name"] == "Sand"]
for t in P.things:                                                       # the towel beside each umbrella
    if t["kind"] == "Umbrella": place("Towel", P.at(t, 1.5, .4), t["yaw"], LIE, BEACH, sands)
for x, z, yaw in ((-62, 161, 180), (-20, 163, 175), (30, 163, 185), (80, 161, 180), (-140, 151, 190)): place("Shore", (x, z), yaw, STAND, BEACH, sands)
for x, z, yaw in ((-99.5, 200, 90), (-94.5, 214, 270), (-111, 252, 90), (-83, 254, 270), (-104, 260, 180)): place("Pier", (x, z), yaw, STAND, BEACH, sands + [q["node"] for q in places if q["name"] == "Pier"])
for n, h in enumerate(P.homes):                                          # yards: at the back of some houses
    if n % 3 == 0: t = h["house"]; p, _, yaw = door(t, 2.5, -P.SIZE[t["kind"]][1] / 2 - 2.6, 0); tie = [q["node"] for q in places if q["name"] == f"Home {n}"]; place("Yard", p, yaw + 180, STAND, STREET, tie) if tie else None
turns_ = defaultdict(int)
for s in list(spots):                                                    # from the door of a parked car to the door it was driven to
    f = np.array([-math.sin(math.radians(s["yaw"])), -math.cos(math.radians(s["yaw"]))]); left = np.array([f[1], -f[0]]); s["door"] = np.array([s["x"], s["z"]]) + left * 1.65 + f * .3; goal = sorted((q for q in places if q["name"] == s["place"] and math.dist(nodes[q["node"]], s["door"]) < 70), key=lambda q: math.dist(nodes[q["node"]], s["door"]))[:4]
    try: q = goal[turns_[s["place"]] % len(goal)]; turns_[s["place"]] += 1; s["goal"] = places.index(q); s["walk"] = way(s["door"], nodes[q["node"]])
    except (SystemExit, ZeroDivisionError): missed.append((s["place"], "nobody gets to a door")); spots.remove(s)

def check():
    """What must be true of the net. Prints what is not."""
    bad = [f"{a.name} does not meet {lanes[b].name}" for a in lanes for b in a.next if np.hypot(*(a.p[-1] - lanes[b].p[0])) > .6]
    for l in lanes:
        d = np.diff(l.p, axis=0); h = np.unwrap(np.arctan2(d[:, 1], d[:, 0])); seg = np.hypot(*d.T); k = np.abs(np.diff(h)) / np.maximum((seg[1:] + seg[:-1]) / 2, .1); r = 1 / max(k.max(initial=0), 1e-3); l.tight = r
        if r < 2.1: bad.append(f"{l.name}: too tight, {r:.1f} m")
        car = l.line.buffer(1.0)                                         # the car is 2 m wide
        for i in hard.query(car, "intersects"):
            if (area := car.intersection(solids[i][1]).area) > .05: bad.append(f"{l.name}: touches {solids[i][0]}, {area:.2f} m2 at {[round(v, 1) for v in solids[i][1].centroid.coords[0]]}")
    link_ = csr_matrix((np.ones(len(edges)), ([e[0] for e in edges], [e[1] for e in edges])), (len(nodes),) * 2); _, part = connected_components(link_, False); home = np.bincount(part).argmax(); bad += [f"nobody gets to {q['name']} at {q['x']:.0f}, {q['z']:.0f}" for q in places if part[q["node"]] != home]
    pairs = [(l.id, m) for l in lanes for m in [*l.next, l.left, l.right] if m >= 0]; _, part = connected_components(csr_matrix((np.ones(len(pairs)), tuple(zip(*pairs))), (len(lanes),) * 2), True, "strong"); home = np.bincount(part).argmax(); bad += [f"no way back from {l.name}" for l in lanes if l.kind != PARK and part[l.id] != home]
    return bad
def tables():
    """Rows for the data assets, in the order of the fields in RoadNet.cs and PathNet.cs."""
    r2 = lambda v: round(float(v), 2); points = []; lane_rows = []; nxt = []
    for l in lanes: lane_rows.append([l.name, len(points), len(l.p), float(l.limit), l.kind, l.rule, l.junction, l.group, side_of(l) if l.kind == TURN else 0, l.origin, l.left, l.right, l.against, l.reverse, l.lot, len(nxt), len(l.next)]); points += [(r2(x), r2(z)) for x, z in l.p]; nxt += l.next
    spot_rows = []; steps = []
    for s in spots: spot_rows.append([s["place"], s["lane"], r2(s["s"]), s["enter"], s["back"], s["out"], s["joins"], r2(s["at"]), s["lot"], r2(s["x"]), r2(s["z"]), r2(s["yaw"]), s["goal"], len(steps), len(s["walk"])]); steps += [(r2(x), r2(z)) for x, z in s["walk"]]
    roads = dict(Points=points, Lanes=lane_rows, Next=nxt, Conflicts=[[a, b, *map(r2, q), h] for a, b, *q, h in conflicts], Spots=spot_rows, Zebras=[[r2(z["a"][0]), r2(z["a"][1]), r2(z["b"][0]), r2(z["b"][1]), z["lights"], z["group"]] for z in zebras], Crossed=[[k, l, r2(s)] for k, l, s in crossed], Steps=steps)
    return roads, dict(Nodes=[(r2(x), r2(z)) for x, z in nodes], Edges=[list(e) for e in edges], Places=[[q["name"], q["node"], q["act"], r2(q["x"]), r2(q["z"]), r2(q["yaw"]), q["clothes"]] for q in places])
def draw(scale=5):
    from PIL import Image, ImageDraw
    P.draw(); im = Image.open(ROOT / "Design/plan.png"); im = im.resize((int(P.NX * P.PIECE * scale), int(P.NZ * P.PIECE * scale))); d = ImageDraw.Draw(im); q = lambda r: [((x - P.X0) * scale, (y - P.Z0) * scale) for x, y in r]
    for a, b, z in edges: d.line(q([nodes[a], nodes[b]]), fill="#d24a3e" if z >= 0 else "#f3eee0", width=2)
    for l in lanes: d.line(q(l.p), fill=("#5cc4ff", "#ffd350", "#ff84cc")[l.kind] if not l.reverse else "#ff5f5a", width=2); e = q([l.point(l.length * .55)])[0]; t = l.dir(l.length * .55) * 9; n = np.array([-t[1], t[0]]) * .5; d.polygon([tuple(np.array(e) + t), tuple(np.array(e) - t * .4 + n), tuple(np.array(e) - t * .4 - n)], fill="#231f3a")
    for s in spots: d.line(q(s["walk"]), fill="#9d8cc4", width=2)
    for p in places: x, z = q([nodes[p["node"]]])[0]; d.ellipse((x - 5, z - 5, x + 5, z + 5), fill="#4e9a52", outline="#231f3a")
    im.save(ROOT / "Design/net.png")
if __name__ == "__main__":
    import sys
    print(len(lanes), "lanes,", round(sum(l.length for l in lanes)), "m;", len(conflicts), "conflicts;", len(spots), "places to park;", len(nodes), "nodes;", len(edges), "edges;", len(places), "places;", len(zebras), "crossings"); [print("!", b) for b in check()]; print("left out:", missed, lonely); draw() if "--draw" in sys.argv else None
