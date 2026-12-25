"""How things get their place in the town. districts.py uses it to fill the town, plan.py turns the lists into ground and scenes."""
import random
from land import *
rng = random.Random(11)
things, cars, wires, lots, drives, lines, yellows, pools, homes, people, parks, goals, fenced = ([] for _ in range(13))
# things: kind, x, z, yaw, colour, y   homes: station, driveway, side, distance   parks: places to park that the traffic uses   goals: doors that people walk to   fenced: where nobody walks
# width and depth of what stands on the ground like a house
SIZE = dict(Diner=(17, 11), Motel=(30, 8.5), Bait=(8, 6.5), Garage=(15, 10), HouseHip=(13, 9.5), HouseGable=(11, 9), HousePorch=(12.5, 9), Shed=(3.4, 2.8), Tower=(3.2, 3.2), Pool=(8, 4.6),
    Police=(34, 20), PoliceBox=(8, 6), Bank=(20, 16), OfficeGlass=(18, 16), OfficeStone=(20, 14), Clinic=(22, 14), Apartments=(20, 12), ShopRow=(24, 11), GunShop=(12, 10), Boutique=(12, 10), MiniMart=(14, 11), Market=(24, 16), Hotel=(22, 14), Townhouse=(11, 9), Fountain=(9, 9),
    GasCanopy=(14, 8), CarDealer=(26, 14), Burger=(14, 11), Arcade=(26, 18), Screen=(22, 2.4), WaterTower=(7, 7), Warehouse=(24, 16), Container=(6.1, 2.5), Crane=(15, 21), Ship=(62, 13), Silo=(10, 10), Trailer=(12, 4.2), Shack=(7, 6), Hangar=(26, 19), ControlTower=(7, 7), Plane=(10.5, 8.4), Barracks=(22, 8), GuardTower=(3.4, 3.4), GuardHouse=(3.6, 3), ArmyTruck=(2.7, 7.2), Tank=(3.6, 7.4),
    Kiosk=(3.4, 3.2), Jetty=(3, 38), Pier=(8, 112), Boat=(2.6, 7), Sailboat=(3.2, 10), Lighthouse=(7, 7), FerrisWheel=(20, 7), Wreck=(2.2, 4.8), Ramp=(4, 7), Helipad=(12, 12), Radar=(5, 5))
# where the doors are in the model, looking at its front: x, distance of the front from the middle
DOORS = dict(HouseHip=[(.4, 4.75)], HouseGable=[(-1.4, 4.5)], HousePorch=[(.9, 2.7)], Diner=[(0, 5.5)], Motel=[(-15 + (k + .5) * 5 - 1.3, 4.25) for k in range(6)], Garage=[(3.7, 5.)], Bait=[(-2.4, 3.25)], Police=[(0, 10)], PoliceBox=[(-1.6, 3)], Bank=[(0, 8)], OfficeGlass=[(0, 8)], OfficeStone=[(-4, 7)], Clinic=[(0, 7)], Apartments=[(-5, 6), (5, 6)], ShopRow=[(-8, 5.5), (0, 5.5), (8, 5.5)],
    GunShop=[(-2.6, 5)], Boutique=[(2.6, 5)], MiniMart=[(3.2, 5.5)], Market=[(0, 8)], Hotel=[(0, 7)], Townhouse=[(-2.2, 4.5)], CarDealer=[(5, 7)], Burger=[(3, 5.5)], Arcade=[(0, 9)], Warehouse=[(7.5, 8)], Trailer=[(1.6, 2.1)], Shack=[(-1, 3)], Barracks=[(0, 4)], Kiosk=[(0, 1.6)])
LOW = ("Pool", "Helipad", "Fountain")                            # nothing to hide behind

def turn(face): return math.degrees(math.atan2(face[0], face[1]))         # a model looks south; this turns its front towards face
def put(kind, x, z, yaw=0., color=None, y=0.): things.append(dict(kind=kind, x=round(float(x), 2), z=round(float(z), 2), yaw=round(float(yaw) % 360, 1), color=color, y=round(float(y), 2))); return things[-1]
def beside(road, x, z, o, kind, color=None, face=None, along=0.):
    """Puts something o metres beside the road, near the given point, looking at the road or towards face."""
    s = road.near(x, z) + along; p, t = road.at(s, o); q = np.array([-t[1], t[0]]) * (-1 if o > 0 else 1); return put(kind, *p, turn(face if face is not None else q), color)
def by(road, s, o, kind, **k): p, t = road.at(s, o); return put(kind, *p, k.get("yaw", turn((-t[1] * (-1 if o > 0 else 1), t[0] * (-1 if o > 0 else 1)))), k.get("color"))
def at(t, dx, dz):
    """A point given in the model of a thing: dx to its right, dz towards its front."""
    a = math.radians(t["yaw"]); c, s = math.cos(a), math.sin(a); return np.array([t["x"] + c * dx + s * dz, t["z"] - s * dx + c * dz])
def footprint(t, grow=0.):
    if t["kind"] not in SIZE: return Point(t["x"], t["z"]).buffer(.8 + grow)
    w, d = SIZE[t["kind"]]; return Polygon([at(t, *q) for q in ((-w / 2, -d / 2), (w / 2, -d / 2), (w / 2, d / 2), (-w / 2, d / 2))]).buffer(grow, join_style=2)
def lot(road, s0, s1, o0, o1, doors, edge):
    """A paved place beside a road, with ways across the pavement at the given stations."""
    side = 1 if o0 > 0 else -1; lots.append(road.strip(s0, s1, min(o0, o1), max(o0, o1)).buffer(-1.2).buffer(1.2))
    for d in doors: lots.append(road.strip(d - 3.6, d + 3.6, *sorted((side * (edge - .6), o0 + side * 1.5))))
def bays(road, s0, n, o0, o1, step=3.): lines.extend(road.strip(s0 + k * step - .08, s0 + k * step + .08, *sorted((o0, o1))) for k in range(n + 1))
def park(road, s, o, kind, color, nose=1, skew=0.):
    p, t = road.at(s, o); q = np.array([-t[1], t[0]]) * nose; cars.append(dict(kind=kind, x=round(p[0], 2), z=round(p[1], 2), yaw=round(math.degrees(math.atan2(-q[0], -q[1])) + skew, 1), color=color))
def ride(kind, x, z, yaw, color, y=0.): cars.append(dict(kind=kind, x=float(x), z=float(z), yaw=float(yaw), color=color, y=float(y)))
def swap(x, z, kind, color):
    """What is parked nearest to this place becomes something else."""
    c = min(cars, key=lambda c: math.dist((c["x"], c["z"]), (x, z))); assert math.dist((c["x"], c["z"]), (x, z)) < 2, (kind, x, z); c.update(kind=kind, color=color)
PAINTS = ["d24a3e", "3f74c4", "e9e2cf", "4f8f8c", "7f6fa8", "edb53d", "3b3c57", "c6cad4", "ea8c35", "4fb04a"]
def stand(where, *who):
    """People who stand around in front of a building: wardrobe, place, and what they look at, in the model of the building."""
    for w, dx, dz, tx, tz in who: (x, z), (u, v) = at(where, dx, dz), at(where, tx, tz); people.append(dict(kind=w, x=round(float(x), 2), z=round(float(z), 2), yaw=round(math.degrees(math.atan2(x - u, z - v)), 1)))
def goal(t, name, clothes=0, stand_=1.2, doors=None): goals.append(dict(thing=t, name=name, clothes=clothes, stand=stand_, doors=doors if doors is not None else DOORS[t["kind"]])); return t
def carpark(name, road, s, side, bays_, deep=29., free=(), entry=True):
    """A car park in front of a building, with the same layout for every road: in at the far end, along the aisle, out at the near one. bays_: how many. free: bays that stay empty for the traffic. Returns the distance of the building's front."""
    big = road.kind == "highway"; w = WALK1 if big else PAVED if road.town(*road.at(s)[0]) else HALF + 1.4; lane = OUTER if big else SIDE; k = -side; half = max(17., bays_ * 1.5 + 5); edge = EDGE if big else HALF; first = -bays_ * 1.5
    lot(road, s - half, s + half, side * (w - .1), side * (w + deep), (s + k * 14, s - k * 14), edge); bays(road, s + first, bays_, side * (w + 7.4), side * (w + 12.6))
    P = lambda a, o: (s + k * a, side * o)
    for i in range(bays_):
        b = first + 3 * i + 1.5
        if i in free: parks.append(dict(name=name, road=road, enter=[P(26, lane), P(14, lane), P(14, w + 3.4), P(b, w + 3.4), P(b, w + 10)], back=[P(b, w + 10), P(b, w + 3.6), P(b + 6, w + 3.6)], out=[P(b + 6, w + 3.6), P(-14, w + 3.6), P(-14, lane), P(-27, lane)], r=(5., 3.9, 3.9)))
        elif rng.random() < .5: park(road, s + k * b, side * (w + 10), rng.choice(["Sedan", "Coupe", "Pickup"]), rng.choice(PAINTS), rng.choice((-1, 1)), rng.uniform(-3, 3))
    return side * (w + 14.5)
def shop(name, kind, road, s, side, n, free, color=None, clothes=0, along=0., gap=0., deep=None):
    """A building behind its own car park at a road."""
    d = SIZE[kind][1]; o = carpark(name, road, s, side, n, deep or 14.5 + d + 2 + gap, free) + side * (d / 2 + gap); t = goal(by(road, s + along, o, kind, color=color), name, clothes); return t
def home(road, s, side, kind, wall, car, back=14.5, extra=None, right=None):
    """A house with a garden, a driveway and a way to the door. car: what stands in the driveway for good, or nothing: then somebody of the traffic lives there."""
    i = len(homes); o = side * back; w = SIZE[kind][0]; h = by(road, s, o, kind, color=wall); d = s + (w / 2 - 2.2) * (1 if (i % 2 if right is None else right) else -1)
    if kind == "HouseHip": d = s - side * (w / 2 - 2.3)            # its garage is at its left when it looks at you
    drives.append(road.strip(d - 1.7, d + 1.7, *sorted((side * (road.half - .3), o - side * 2)))); drives.append(road.strip(s - .7, s + .7, *sorted((side * road.half, o - side * 3))))
    front = abs(o) - SIZE[kind][1] / 2 - 3.05 - (.3 if car == "Pickup" else 0); homes.append(dict(road=road, s=s, d=d, side=side, o=o, house=h, car=bool(car), park=front))      # the nose ends just before the house
    if car: park(road, d, side * front, car, PAINTS[i % 8], side, rng.uniform(-3, 3))
    by(road, d + 2.6, side * (road.half + 1.1), "Mailbox"); p, t = road.at(s, o + side * (SIZE[kind][1] / 2 + 5)); q = Point(p); extra = ("pool", "shed", "")[i % 3] if extra is None else extra
    if extra == "pool" and grass.contains(q.buffer(6)): pools.append(put("Pool", *p, turn((-t[1] * side, t[0] * side))))
    elif extra == "shed" and grass.contains(q.buffer(4)): put("Shed", *p, turn((-t[1] * -side, t[0] * -side)) + 90 * (i % 2))
    return h
def fence(points, kind="FenceChain", step=3.03, gaps=()):
    """A fence along a line of points. gaps: (x, z, metres) where it is open."""
    for a, b in zip(points, points[1:]):
        a, b = np.array(a, float), np.array(b, float); n = max(1, round(np.hypot(*(b - a)) / step)); u = (b - a) / np.hypot(*(b - a))
        for k in range(n):
            p = a + (b - a) * (k + .5) / n
            if all(math.dist(p, q[:2]) > q[2] for q in gaps): put(kind, *p, math.degrees(math.atan2(-u[1], u[0])))
