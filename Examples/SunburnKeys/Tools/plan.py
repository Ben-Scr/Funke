"""The plan of Sunburn Keys, put together: roads.py (roads and junctions), land.py (the coast), place.py (how things get their place), districts.py (what stands where), and here the lines on the roads, what grows, and the ground as one picture of areas.
python Tools/plan.py writes what Blender needs into ArtSource/ground.json, and with --draw a picture of the plan into Design/plan.png."""
import json
from pathlib import Path
from shapely import contains_xy
from shapely.strtree import STRtree
from districts import *
ROOT = Path(__file__).resolve().parent.parent

for sgn in (-1, 1):                                                    # the end of the world is a building site
    s = H.near(sgn * END, H.p[0 if sgn < 0 else -1][1])
    for k in range(8): by(H, s, -EDGE + 1.6 + k * 2.75, "Barrier", yaw=turn(H.at(s)[1]))
    for k in range(5): by(H, s - sgn * 3, -EDGE + 2.6 + k * 4.4, "Cone")
    by(H, s, WALK0 + 1, "RoadClosed", yaw=25); by(H, s, -WALK0 - 1, "RoadClosed", yaw=25)
TURNS = [(H.near(-END, H.p[0][1]) + 12.7, -1), (H.near(END, H.p[-1][1]) - 12.7, 1)]       # where the highway ends one can turn back through the grass: station, and the way to the barrier

# ---- the ground that people made
lots_u = unary_union(lots + fields["tarmac"]); drives_u = unary_union(drives); homes_u = unary_union([footprint(t) for t in things if t["kind"] in SIZE and t["kind"] not in ("Boat", "Sailboat", "Ship", "Pier", "Jetty")]); parkland = unary_union(fields["park"]); plaza = unary_union(fields["plaza"]).difference(parkland); yards = unary_union(fields["yard"]); runway = unary_union(fields["runway"])
median = H.strip(0, H.length, -MEDIAN, MEDIAN).difference(ZONES[H].buffer(1)).buffer(-1.6).buffer(1.6, 24)
LIT = [a.s for a in H.arms if a.junction.lights and a.d > 0]
gaps = unary_union([H.strip(*sorted((s + k * .6, s + k * 7.6)), -MEDIAN - .6, MEDIAN + .6) for s, k in TURNS] + [H.strip(s - 13.7, s + 13.7, -MEDIAN - .6, MEDIAN + .6) for s in LIT])
green = median.difference(gaps).buffer(-1.6).buffer(1.6, 24)       # what is left of the grass between the lanes
bridges = box(-END + 40, -900, END - 44, 900)
walk = unary_union([H.strip(0, H.length, a, b) for a, b in ((-WALK1, -WALK0), (WALK0, WALK1))]).intersection(island.buffer(-6)).intersection(bridges)
def paved(r):
    """The stretches of a street with a pavement."""
    out, s0 = [], None
    for s in np.arange(0, r.length + 1, 1.): s = min(s, r.length); t = r.town(*r.at(s)[0]); (s0 := s) if t and s0 is None else None; (out.append((s0, s)), s0 := None) if s0 is not None and (not t or s >= r.length) else None
    return out
def pave_walk():
    global walk
    more = []
    for r in ROADS:
        if r.kind == "street": more += [r.strip(a, b, *o) for a, b in paved(r) for o in ((-PAVED, -HALF), (HALF, PAVED))]
    walk = unary_union([walk, *more]).difference(roads.union(tracks))
pave_walk()

# ---- lines on the roads
# zebra crossings. On the highway only at the lights, with an island of pavement between the lanes.
ZEBRAS = []; bars = []; islands = []; white = []; gold = []
def zebra(road, s, o0, o1, w=1.6):
    k = o0 + .25
    while k < o1 - .3: bars.append(road.strip(s - w, s + w, k, k + .5)); k += 1.
for j in JUNCTIONS:
    for a in j.arms:
        if a.zebra is None: continue
        if a.road is H: s = a.zebra; zebra(H, s, -EDGE, -MEDIAN); zebra(H, s, MEDIAN, EDGE); islands += [H.strip(s - 1.6, s + 1.6, u, v) for u, v in ((-MEDIAN + .2, MEDIAN - .2), (-WALK0 - .1, -EDGE + .1), (EDGE - .1, WALK0 + .1))]
        else: zebra(a.road, a.zebra, -HALF, HALF, 1.3)
        ZEBRAS.append(dict(road=a.road, s=a.zebra, arm=a, lights=j.id if j.lights else -1, group=(2 if a.road is j.main else 0), half=a.road.half))
busy = unary_union([drives_u, lots_u])
for r, x, z in ((L, -137, -98), (L, 26, -76), (L, -26, 62), (L, 74, 121), (L, 6, 119), (C, -432, -130), (C, -300, -229), (C, -120, -223), (C, 25, -222), (C, 160, -236), (C, 440, -226), (C, 511, -100), (Y, -140, -322), (Y, 60, -300), (B, -200, 30), (B, -90, 117), (S1, 110, -58), (K, 412, 180), (K, 520, 192), (K, 548, 130)):      # where people want to cross in between
    m = r.near(x, z); s = min((m + d for d in np.arange(-24, 24, .5)), key=lambda s: abs(s - m) + 99 * r.strip(s - 3.2, s + 3.2, -HALF - 3, HALF + 3).intersects(busy)); zebra(r, s, -HALF, HALF); ZEBRAS.append(dict(road=r, s=s, arm=None, lights=-1, group=0, half=HALF))
for side in (-1, 1):
    white.append(H.strip(0, H.length, *sorted((side * (EDGE - .55), side * (EDGE - .4)))).difference(ZONES[H])); gold.append(H.strip(0, H.length, *sorted((side * (MEDIAN + .3), side * (MEDIAN + .45)))).difference(ZONES[H].union(gaps)))
    o = side * (MEDIAN + EDGE) / 2; k = 2.
    while k < H.length - 4: d = H.strip(k, k + 2.8, o - .09, o + .09); white += [d] if not d.intersects(ZONES[H]) and all(abs(k + 1.4 - s) > 17 for s in LIT) else []; k += 8.
for r in ROADS:
    if r.kind != "street": continue
    k = 3.
    while k < r.length - 3: d = r.strip(k, k + 1.8, -.08, .08); gold += [d] if not d.intersects(ZONES[r]) and all(abs(k + .9 - z["s"]) > 2.9 for z in ZEBRAS if z["road"] is r) else []; k += 5.4
for j in JUNCTIONS:                                                    # stop lines, lights and signs: for whoever drives towards the junction
    for a in j.arms:
        r, q, ahead = a.road, a.cut, -a.d; right = lambda o: ahead * o
        if r is H:
            if not j.lights: continue
            white.append(H.strip(q - .25, q + .25, *sorted((right(MEDIAN + .7), right(EDGE - .7))))); t = H.at(q)[1] * -ahead; put("LightHighway", *H.at(q + ahead * .4, right(EDGE + .85))[0], turn(t))
            if any(b.road is not H and abs(j.out(b) @ np.array([-t[1], t[0]])) > .5 and j.out(b) @ np.array([-t[1], t[0]]) > 0 for b in j.arms): put("LightLeft", *H.at(q - ahead * .9, right(1.2))[0], turn(t))
        elif r is not j.main or j.lights:
            if r.kind == "street": white.append(r.strip(q - .25, q + .25, *sorted((right(.35), right(HALF - .4)))))
            p, t = r.at(q, right(r.half + 1.2)); put("StopSign" if not j.lights else "LightHighway" if r is j.main else "LightSide", *p, turn((-t[0] * ahead, -t[1] * ahead)))

# ---- lamps, wires, small things
class Near:
    """Finds what stands within some metres."""
    def __init__(self, cell=8.): self.cell, self.at = cell, {}
    def add(self, x, z): self.at.setdefault((int(x // self.cell), int(z // self.cell)), []).append((x, z))
    def free(self, x, z, gap): n = int(gap // self.cell) + 1; i, j = int(x // self.cell), int(z // self.cell); return all((x - a) ** 2 + (z - b) ** 2 > gap * gap for u in range(-n, n + 1) for v in range(-n, n + 1) for a, b in self.at.get((i + u, j + v), ()))
made = unary_union([roads, tracks, lots_u, drives_u, homes_u.buffer(.3), walk, plaza, yards, runway]); prepare([made, median, lots_u, drives_u, walk, homes_u, roads])
built = unary_union([roads, lots_u, drives_u, homes_u]); laid = unary_union([roads, lots_u, drives_u]); held = unary_union([drives_u, lots_u, walk, homes_u]); near_zone = {r: ZONES[r].buffer(2) for r in ROADS}; prepare([built, laid, held, *near_zone.values(), *ZONES.values()])
def free(x, z, r): return not Point(x, z).buffer(r).intersects(made)
s = 30.
while s < H.length - 20:
    p, t = H.at(s)
    if median.contains(Point(p).buffer(1.2)): put("LampDouble", *p, turn(t) + 90)
    s += 34
def lampy(r, s, o):
    p, t = r.at(s, o)
    if not Point(p).buffer(.4).intersects(built): by(r, s, o, "Lamp")
for j in JUNCTIONS:
    for a in j.arms:
        if a.road is H and j.main is H: lampy(H, a.s + a.d * 20, -a.d * 14.2)
for r in ROADS:                                                        # town streets have lamps in turn, the others wires on poles
    if r.kind != "street": continue
    for a, b in paved(r):
        for i, s in enumerate(np.arange(a + 16, b - 8, 24)): (lampy(r, s, (HALF + .7) * (1 if i % 2 else -1)) if not ZONES[r].contains(Point(r.at(s)[0])) else None); (put(("Bin", "Bench", "Hydrant", "NewsBox")[i % 4], *r.at(s + 9, (6.7 if i % 4 != 2 else 4.9) * (-1 if i % 2 else 1))[0], turn(r.at(s + 9, 1)[1] @ np.array([[0, 1 if i % 2 else -1], [-1 if i % 2 else 1, 0]])))) if not Point(r.at(s + 9, 6 * (-1 if i % 2 else 1))[0]).buffer(1.6).intersects(laid) else None
def wire(r, s0, s1, o):
    poles = []; s = s0
    while s < s1:
        p, t = r.at(s, o)
        if not near_zone[r].contains(Point(p)) and not Point(p).buffer(.6).intersects(held) and not r.town(*p): put("Pole", *p, turn(t) + 90); poles.append((s, p, t))
        s += 27
    for (a, p, t), (b, q, u) in zip(poles, poles[1:]):
        if b - a > 40: continue
        for k in (-1, 0, 1): wires.append([(*(p + np.array([-t[1], t[0]]) * k * .85), 7.5), (*(q + np.array([-u[1], u[0]]) * k * .85), 7.5)])
for r, s0, s1, o in ((L, 26, L.length - 20, -HALF - 2.1), (C, 20, C.near(150, -230), -HALF - 2.1), (Y, 20, Y.length - 16, HALF + 2.1), (O, 14, O.length - 12, -HALF - 2.1), (S1, 18, S1.near(180, -61), HALF + 2.1), (B, 22, B.near(-180, 75), HALF + 2.1), (G, 24, G.length - 20, TRACK + 2.), (G2, 14, G2.length - 10, -TRACK - 2.)): wire(r, s0, s1, o)

# ---- what grows
trees = Near(); standing = Near()
for t in things: standing.add(t["x"], t["z"])
def grow(kind, x, z, yaw=None): (trees if not kind.startswith("Bush") else bushes).add(x, z); put(kind, x, z, rng.uniform(0, 360) if yaw is None else yaw)
bushes = Near(); lamps = [t for t in things if t["kind"] == "LampDouble"]; s = 12.
while s < H.length - 10:
    p, _ = H.at(s + rng.uniform(-3, 3))
    if median.contains(Point(p).buffer(1.6)) and abs(p[0]) < END - 30 and all(math.hypot(p[0] - t["x"], p[1] - t["z"]) > 6 for t in lamps): grow(rng.choice(["TreeSmall", "PalmLow", "BushFlower", "Bush", "PalmTall"]), *p)
    s += 17
wood = grass.buffer(-3).difference(unary_union([roads.buffer(2.6), tracks.buffer(1.6), lots_u.buffer(1.4), drives_u.buffer(1.4), walk.buffer(1.2), homes_u.buffer(2.6), plaza.buffer(.5), yards.buffer(1.5), runway.buffer(9), quay.buffer(1), CINEMA.buffer(1)]))
beach = shore.buffer(-3).difference(unary_union([grass.buffer(1), roads.buffer(6), hard.buffer(3), pier.buffer(3)])); swamp = box(-640, 0, -226, 300); base_ = BASE.buffer(-4); prepare([wood, beach, swamp, base_])
for _ in range(30000):
    x, z = rng.uniform(-630, 620), rng.uniform(-410, 292); p = Point(x, z)
    if contains_xy(wood, x, z):
        thick = math.sin(x * .043 + 1) * math.cos(z * .051) * .5 + .5; gap = 5.4 + 5.5 * (1 - thick) + (3 if H.line.distance(p) < 26 else 0) + (5 if contains_xy(base_, x, z) or x > 146 and z < 24 else 0); r = rng.random()
        if trees.free(x, z, gap) and standing.free(x, z, 2.2): grow(("TreeBig" if r < .38 else "TreeRound" if r < .5 else "Mangrove" if r < .86 else "TreeDry") if contains_xy(swamp, x, z) else "TreeBig" if r < .48 else "TreeRound" if r < .7 else "PalmTall" if r < .82 else "TreeFlame" if r < .88 else "PalmLow" if r < .93 else "TreeSmall", x, z)
    elif contains_xy(beach, x, z) and trees.free(x, z, 11.4) and standing.free(x, z, 3) and rng.random() < .5: grow("Mangrove" if contains_xy(swamp, x, z) else rng.choice(["PalmTall", "PalmTall", "PalmLow"]), x, z)
for r in ROADS:                                                        # palms along the pavements of the town
    for a, b in paved(r) if r.kind == "street" else ():
        for s in np.arange(a + 28, b - 8, 24):
            for o in (-6.6, 6.6): p = r.at(s, o)[0]; grow("PalmTall", *p) if not Point(p).buffer(1.).intersects(built) and standing.free(*p, 2.2) and rng.random() < .7 and r is not K and r is not K2 else None
for _ in range(9000):
    x, z = rng.uniform(-630, 620), rng.uniform(-410, 230)
    if contains_xy(wood, x, z) and bushes.free(x, z, 13.) and trees.free(x, z, 2.7) and standing.free(x, z, 2.2): grow("Reed" if contains_xy(swamp, x, z) and rng.random() < .7 else rng.choice(["Bush", "Bush", "BushFlower"]), x, z)
for q in PONDS:
    ring = q.buffer(-1.).exterior
    for k in range(int(ring.length / 4)): p = ring.interpolate(k * 4 + rng.uniform(-1, 1)); put("Reed", p.x + rng.uniform(-1.5, 1.5), p.y + rng.uniform(-1.5, 1.5), rng.uniform(0, 360)) if rng.random() < .6 else None
near_drive = drives_u.buffer(.8); solid_ = unary_union([roads, drives_u, lots_u, plaza]); prepare([near_drive, solid_])
for h in [t for t in things if t["kind"].startswith("House") or t["kind"] in ("Townhouse", "Hotel", "Clinic", "Police", "Bank")]:         # bushes at the wall and a white fence beside the house
    a = math.radians(h["yaw"]); f = np.array([math.sin(a), math.cos(a)]); r = np.array([f[1], -f[0]]); w, d = SIZE[h["kind"]]; c = np.array([h["x"], h["z"]]); wide = h["kind"].startswith("House")
    for k in (-1, 0, 1) if wide else (-1.4, 1.4):
        p = c + f * (d / 2 + .9) + r * (k * w * .3 + rng.uniform(-.4, .4))
        if not near_drive.contains(Point(p)) and all(math.dist(p, at(h, *q)) > 1.7 for q in DOORS[h["kind"]]): put("Hedge" if k else "BushFlower", *p, h["yaw"])
    if wide and rng.random() < .6:
        for k in range(4):
            p = c + r * (w / 2 + 1.6) + f * (d / 2 - 1.6 - k * 3.)
            if not Point(p).buffer(1.6).intersects(solid_) and standing.free(*p, 1.6): put("FenceWhite", *p, h["yaw"] + 90)
far = unary_union([box(*j).buffer(1.2) for j in LANDINGS]); things = [t for t in things if not far.contains(Point(t["x"], t["z"]))]; things += [put("Jetty", (x0 + x1) / 2, (z0 + z1) / 2, 90 if x1 - x0 > z1 - z0 else 0) for x0, z0, x1, z1 in LANDINGS]
things = [t for t in things if not (gaps.contains(Point(t["x"], t["z"])) and not green.contains(Point(t["x"], t["z"])))]       # nothing grows where cars turn

# ---- the ground as one picture of areas: the first one that holds a point wins
patches = unary_union([Point(rng.uniform(-630, 620), rng.uniform(-410, 230)).buffer(rng.uniform(3, 11), 7) for _ in range(620)]).buffer(2.5).buffer(-2.5); mud = unary_union([Point(rng.uniform(-630, -240), rng.uniform(0, 230)).buffer(rng.uniform(2, 7), 7) for _ in range(70)]).buffer(2).buffer(-2)
rough = unary_union([H.strip(a, a + rng.uniform(5, 16), o, o + rng.uniform(1.6, 3.4)) for a, o in ((rng.uniform(5, H.length - 20), rng.choice([-10.6, -6.6, 3.2, 7.4])) for _ in range(40))] + [r.strip(a, a + rng.uniform(4, 12), o, o + 3) for r in ROADS if r.kind == "street" for a, o in ((rng.uniform(5, r.length - 15), rng.choice([-3.6, .5])) for _ in range(int(r.length / 42)))])
joints = [H.strip(s - .05, s + .05, *o) for s in np.arange(4, H.length, 3.) for o in ((-WALK1, -WALK0), (WALK0, WALK1))] + [r.strip(s - .05, s + .05, *o) for r in ROADS if r.kind == "street" for a, b in paved(r) for s in np.arange(a + 1.5, b, 3.) for o in ((-PAVED, -HALF), (HALF, PAVED))]
grid = lambda g, step: [box(*q) for x0, z0, x1, z1 in [p.bounds for p in g] for q in [(x - .05, z0, x + .05, z1) for x in np.arange(x0 + step, x1, step)] + [(x0, z - .05, x1, z + .05) for z in np.arange(z0 + step, z1, step)]]
town_walk = walk.union(plaza.difference(roads)).difference(lots_u.union(drives_u))
_left = grass.difference(unary_union([town_walk, roads, lots_u, drives_u, yards, quay, runway, tracks, green])); _hair = _left.difference(_left.buffer(-.2, join_style=2).buffer(.205, join_style=2))      # hairlines of grass between two paved areas
town_walk = unary_union([town_walk, *[g.buffer(.01) for g in getattr(_hair, "geoms", [_hair]) if g.length > 2 and g.distance(town_walk) < .05]]).difference(unary_union([roads, lots_u, drives_u])); ruts = tracks.buffer(-1.); prepare([roads, grass, shore])
edge = lambda g, w: g.difference(g.buffer(-w))
AREAS = [("yellow", unary_union(gold)), ("line", unary_union(white + lines + bars)), ("walk", unary_union(islands)), ("grass_d", edge(green, .35)), ("grass", green), ("road_d", rough.intersection(roads.buffer(-.8))), ("road", roads), ("lot_d", edge(drives_u, .16)), ("lot_d", edge(lots_u, .2).difference(roads.buffer(.5))), ("lot", lots_u.union(drives_u)), ("line", edge(runway, .5).difference(edge(runway, .2))), ("road_l", runway), ("dirt_d", tracks.difference(ruts)), ("dirt", tracks),
    ("walk_d", unary_union(joints + grid(fields["plaza"], 6.)).intersection(town_walk)), ("walk", town_walk), ("grass_d", edge(parkland, .4)), ("concrete_d", unary_union(grid(fields["yard"], 8.)).intersection(yards)), ("concrete", yards), ("concrete_d", unary_union(grid([quay], 8.)).intersection(quay)), ("concrete", unary_union([quay, bank.difference(island)])), ("grass_d", edge(grass, .5)), ("dirt", mud.intersection(grass).intersection(swamp)), ("grass_l", patches.intersection(grass)), ("grass", grass), ("rock", hard.difference(soft)), ("sand", shore.buffer(-1.6)), ("sand_w", shore.buffer(2)), ("rock", floor)]
REACH = (-.6, 1., 4., 9.)                                          # the sea near the shore comes in bands that know how far out they are
water = [(f"band{k}", shore.buffer(b).difference(shore.buffer(a))) for k, (a, b) in enumerate(zip(REACH, REACH[1:]))]

def rings(g, tol=.004):
    g = g.simplify(tol); polys = g.geoms if hasattr(g, "geoms") else [g]
    return [[[[round(x, 3), round(y, 3)] for x, y in r.coords[:-1]] for r in (p.exterior, *p.interiors)] for p in polys if p.geom_type == "Polygon" and p.area > .003]
def pieces():
    for j in range(NZ):
        for i in range(NX): yield i, j, box(X0 + i * PIECE, Z0 + j * PIECE, X0 + (i + 1) * PIECE, Z0 + (j + 1) * PIECE)
HELD = {(int((t["x"] - X0) // PIECE), int((t["z"] - Z0) // PIECE)) for t in things}
OPEN = {(i, j) for i, j, room in pieces() if not room.intersects(floor.buffer(9)) and (i, j) not in HELD}          # nothing but sea: these pieces have no scene
HOUSES = ("Diner", "Motel", "Bait", "Garage", "HouseHip", "HouseGable", "HousePorch", "Police", "PoliceBox", "Bank", "OfficeGlass", "OfficeStone", "Clinic", "Apartments", "ShopRow", "GunShop", "Boutique", "MiniMart", "Market", "Hotel", "Townhouse", "CarDealer", "Burger", "Arcade", "Warehouse", "Trailer", "Shack", "Hangar", "ControlTower", "Barracks", "Ship", "Lighthouse")
def soil():
    """What lies where, one letter for a square metre, row by row from the north-west: r road, w walk, g grass, s sand, o sea, l parking lot, d dirt, b house."""
    import PIL.Image as I, PIL.ImageDraw as D
    W, H_ = int(NX * PIECE), int(NZ * PIECE); out = np.full((H_, W), "o"); kinds = dict(yellow="r", line="r", road="r", road_d="r", road_l="r", lot="l", lot_d="l", walk="w", walk_d="w", concrete="w", concrete_d="w", grass="g", grass_d="g", grass_l="g", dirt="d", dirt_d="d", sand="s", sand_w="s", rock="o")
    for name, area in [("walk", decks), *AREAS][::-1]:
        im = I.new("1", (W, H_)); d = D.Draw(im)
        for poly in rings(area, .05):
            d.polygon([(x - X0, z - Z0) for x, z in poly[0]], 1)
            for hole in poly[1:]: d.polygon([(x - X0, z - Z0) for x, z in hole], 0)
        out[np.array(im)] = kinds[name]
    im = I.new("1", (W, H_)); d = D.Draw(im)                              # houses, for the map
    for t in things:
        if t["kind"] in HOUSES: d.polygon([(x - X0, z - Z0) for x, z in footprint(t).exterior.coords], 1)
    out[np.array(im)] = "b"
    return ["".join(r) for r in out]
def piece_of(x, z): return min(NX - 1, max(0, int((x - X0) // PIECE))), min(NZ - 1, max(0, int((z - Z0) // PIECE)))
def ground_at(t):
    """How high the ground is under a thing. Its own height counts from there; what swims brings the height of the sea."""
    return t["y"] if t["y"] < 0 or decks.contains(Point(t["x"], t["z"])) or t["kind"] in ("Pier", "Jetty") else height(t["x"], t["z"]) + t["y"]

def inside(line):
    """The town is on the right hand of this piece of the outer wall."""
    (ax, az), (bx, bz) = line[:2]; n = math.hypot(bx - ax, bz - az); return arena.contains(Point((ax + bx) / 2 - (bz - az) / n * .4, (az + bz) / 2 + (bx - ax) / n * .4))
def cut(areas, rest):
    out = []
    for name, g in areas:
        g = g.intersection(rest)
        if g.is_empty: continue
        rest = rest.difference(g); out.append((name, rings(g)))
    return [a for a in out if a[1]]
def export():
    tufts = []; tr = random.Random(5); open_ = grass.buffer(-.8).difference(made.buffer(.5)); prepare(open_)
    for _ in range(24000):
        x, z = tr.uniform(-630, 620), tr.uniform(-410, 292)
        if math.sin(x * .09) + math.cos(z * .11 + 2) + tr.uniform(-1.2, 1.2) > .3 and contains_xy(open_, x, z): tufts.append((round(x, 2), round(z, 2), tr.randrange(5), round(tr.uniform(0, 360))))
    out = []; parts = [(n, g) for n, g in AREAS]; hull = ends; solid_areas = [("grass", grass), ("sand", shore.difference(grass)), ("rock", floor.difference(shore))]
    for i, j, room in pieces():
        if (i, j) in OPEN: continue
        g = cut(parts, room.intersection(floor)); w = cut(water, room.intersection(shore.buffer(REACH[-1]))); solid = [(n, rings(room.intersection(a), .05)) for n, a in solid_areas]; edge_ = shore.boundary; hs = {}
        for part in (g, solid):
            for _, polys in part:
                for p in polys:
                    for r in p:
                        for x, z in r: hs[f"{x},{z}"] = None
        flat = grass.buffer(.01); prepare(flat)
        for k in hs: x, z = map(float, k.split(",")); hs[k] = 0. if contains_xy(flat, x, z) else round(height(x, z), 3)
        reach = {f"{x},{z}": round(min(REACH, key=lambda v: abs(v - (edge_.distance(Point(x, z)) * (-1 if contains_xy(shore, x, z) else 1)))), 2) for _, polys in w for p in polys for r in p for x, z in r}
        wall = hull.intersection(room); wall = [[[round(a, 2) for a in q] for q in l.coords] for l in (wall.geoms if hasattr(wall, "geoms") else [wall]) if not l.is_empty and l.geom_type == "LineString"]; wall = [v if inside(v) else v[::-1] for v in wall]
        out.append(dict(reach=reach, wall=wall, i=i, j=j, x=X0 + i * PIECE, z=Z0 + j * PIECE, ground=g, water=w, solid=[a for a in solid if a[1]], heights={k: v for k, v in hs.items() if v}, tufts=[t for t in tufts if piece_of(t[0], t[1]) == (i, j)], wires=[q for q in wires if piece_of((q[0][0] + q[1][0]) / 2, (q[0][1] + q[1][1]) / 2) == (i, j)]))
    (ROOT / "ArtSource/ground.json").write_text(json.dumps(dict(piece=PIECE, sea=SEA, pieces=out)))
def draw(scale=3):
    from PIL import Image, ImageDraw; import palette as pal
    im = Image.new("RGB", (int(NX * PIECE * scale), int(NZ * PIECE * scale)), "#2ea79c"); d = ImageDraw.Draw(im); q = lambda r: [((x - X0) * scale, (y - Z0) * scale) for x, y in r]
    for n, g in [*AREAS[::-1], ("wood", decks)]:
        for p in rings(g):
            r = [q(h) for h in p]; u, v = [max(0, int(min(c[i] for c in r[0])) - 1) for i in (0, 1)]; w, h_ = [int(max(c[i] for c in r[0])) + 2 for i in (0, 1)]
            if w <= u or h_ <= v: continue
            m = Image.new("L", (w - u, h_ - v), 0); e = ImageDraw.Draw(m); here = lambda c: [(x - u, y - v) for x, y in c]; e.polygon(here(r[0]), fill=255); [e.polygon(here(h), fill=0) for h in r[1:]]; im.paste(tuple(pal.rgb(pal.PLAIN[n])), (u, v, w, h_), m)
    for t in things: k = t["kind"]; c = "#2f5f4c" if k.startswith(("Tree", "Mangrove")) else "#22a04a" if k.startswith("Palm") else "#5f9750" if k.startswith(("Bush", "Hedge", "Reed")) else "#" + (t["color"] or "ffffff"); d.polygon(q(footprint(t, 1.2 if k.startswith(("Tree", "Mangrove")) else 0).exterior.coords), fill=c, outline="#231f3a") if k not in ("Pier",) else None
    for t in things:
        if t["kind"] in SIZE and t["kind"] not in ("Pier", "Container"): d.line(q([(t["x"], t["z"]), at(t, 0, SIZE[t["kind"]][1] / 2)]), fill="#231f3a", width=3); d.text(q([(t["x"] - 4, t["z"] - 2)])[0], t["kind"], fill="black")
    for c in cars: a = math.radians(c["yaw"]); f, r = np.array([-math.sin(a), -math.cos(a)]), np.array([math.cos(a), -math.sin(a)]); p = np.array([c["x"], c["z"]]); d.polygon(q([p + f * 2.4, p + f * 1.4 + r, p - f * 2.3 + r, p - f * 2.3 - r, p + f * 1.4 - r]), fill="#" + c["color"], outline="#231f3a")
    for w in wires: d.line(q([w[0][:2], w[1][:2]]), fill="#231f3a")
    for i in range(1, NX): d.line([(i * PIECE * scale, 0), (i * PIECE * scale, im.height)], fill="#ffffff")
    for j in range(1, NZ): d.line([(0, j * PIECE * scale), (im.width, j * PIECE * scale)], fill="#ffffff")
    im.save(ROOT / "Design/plan.png")
if __name__ == "__main__":
    import time, sys; from collections import Counter; t0 = time.time(); draw() if "--draw" in sys.argv else None; print("draw", round(time.time() - t0, 1)); export() if "--only" not in sys.argv else None; print("export", round(time.time() - t0, 1), "s"); print(Counter(t["kind"] for t in things).most_common(25), len(cars), "cars", len(OPEN), "pieces of open sea", max(Counter(piece_of(t["x"], t["z"]) for t in things).values()), "things at most")
