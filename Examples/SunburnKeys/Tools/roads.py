"""The roads of Sunburn Keys: centre lines with a cross section, and the junctions where they meet. x is east, z is south, in metres; o is metres to the right of the middle.
A new road is a line in ROADS and one meet() for every place where it touches another road. Lanes, turns, lights, zebra crossings and footpaths follow from that."""
import math
import numpy as np
from scipy.interpolate import CubicSpline
from shapely.geometry import LineString, Point, Polygon, box
from shapely.ops import unary_union
from shapely import prepare
MEDIAN, EDGE, WALK0, WALK1 = 2.4, 11.4, 13., 15.8                # highway, from the middle: grass, end of the asphalt, pavement
HALF, TRACK, PAVED = 4.3, 3.3, 7.4                                # half of a street and of a dirt road, and the outer edge of the pavement of a town street
FILLET = 7.                                                       # radius of the corners of a junction
END = 612.                                                        # the bridges at both ends of the highway are closed from here on
INNER, OUTER, SIDE = 4.65, 9.15, 2.15                             # the middle of the lanes: both of the highway, the one of a street


class Road:
    """kind: highway, street or dirt. town: where it has a pavement, as a function of a point."""
    def __init__(self, name, points, kind="street", town=None):
        self.name, self.kind, self.town = name, kind, town or (lambda x, z: False); self.half = dict(highway=EDGE, street=HALF, dirt=TRACK)[kind]; self.limit = dict(highway=17., street=11., dirt=8.)[kind]
        p = np.array(points, float); d = np.r_[0, np.cumsum(np.hypot(*np.diff(p, axis=0).T))]; f = CubicSpline(d, p) if len(p) > 2 else lambda q: p[0] + (p[-1] - p[0]) * (np.asarray(q) / d[-1])[:, None]
        fine = f(np.linspace(0, d[-1], max(400, int(d[-1] * 6)))); s = np.r_[0, np.cumsum(np.hypot(*np.diff(fine, axis=0).T))]; self.length = s[-1]; n = int(self.length / 1.2)
        self.s = np.linspace(0, self.length, n + 1); self.p = np.c_[np.interp(self.s, s, fine[:, 0]), np.interp(self.s, s, fine[:, 1])]
        t = np.gradient(self.p, self.s, axis=0); self.t = t / np.hypot(*t.T)[:, None]; self.line = LineString(self.p); self.arms = []
    def at(self, s, o=0.):
        """Point at station s, o metres to the right of the middle, and the direction of the road there."""
        p = np.array([np.interp(s, self.s, self.p[:, i]) for i in (0, 1)]); t = np.array([np.interp(s, self.s, self.t[:, i]) for i in (0, 1)]); t /= np.hypot(*t); return p + o * np.array([-t[1], t[0]]), t
    def strip(self, s0, s1, o0, o1):
        s = np.r_[s0, self.s[(self.s > s0 + .05) & (self.s < s1 - .05)], s1]; a, b = ([self.at(q, o)[0] for q in s] for o in (o0, o1)); return Polygon([*a, *b[::-1]]).buffer(0)
    def near(self, x, z): return self.line.project(Point(x, z))
    def side(self, x, z): s = self.near(x, z); p, t = self.at(s); return (x - p[0]) * -t[1] + (z - p[1]) * t[0]
    def foot(self, s): return 14.4 if self.kind == "highway" else 5.9 if self.town(*self.at(s)[0]) else self.half + .75


downtown = lambda x, z: x > 150 and z < 40 or x > 380
H = Road("Overseas Highway", [(-660, -16), (-540, -36), (-430, -46), (-300, -38), (-215, -40), (-130, -46), (-60, -30), (0, 4), (60, 34), (130, 44), (215, 36), (305, 28), (395, 18), (500, -4), (660, -24)], "highway")
L = Road("Palm Loop", [(-130, -46), (-138, -90), (-118, -122), (-70, -133), (-10, -128), (28, -100), (30, -55), (16, -20), (0, 4), (-18, 36), (-30, 72), (-14, 106), (30, 122), (85, 118), (122, 92), (130, 44)])
on = lambda road, x, z: tuple(road.at(road.near(x, z))[0])       # the point of a road that is nearest to this one
O0, B1, S0 = on(L, -47, -132), on(L, -9, 112), on(L, 28, -42)
C = Road("Coral Drive", [on(H, -430, -46), (-433, -110), (-424, -170), (-388, -218), (-320, -232), (-250, -226), (-160, -221), (-49, -226), (20, -222), (110, -227), (215, -240), (305, -240), (395, -240), (462, -214), (504, -150), (511, -80), on(H, 500, -4)], town=downtown)
O = Road("Orchid Avenue", [O0, (-44, -180), on(C, -49, -226), (-52, -272), (-40, -318)])
Y = Road("Hibiscus Lane", [on(C, -200, -223), (-207, -270), (-174, -314), (-100, -325), (-40, -318), (28, -315), (76, -288), on(C, 92, -226)])
A1 = Road("First Avenue", [on(H, 215, 36), (215, -60), (215, -150), on(C, 215, -240)], town=downtown)
A2 = Road("Second Avenue", [(305, -60), (305, -150), on(C, 305, -240)], town=downtown)
A3 = Road("Third Avenue", [on(H, 395, 18), (395, -60), (395, -150), on(C, 395, -240)], town=downtown)
S1 = Road("Harbour Street", [S0, (86, -56), (150, -62), (215, -60), (260, -60), (305, -60), (350, -60), (395, -60)], town=downtown)
S2 = Road("Bank Street", [(215, -150), (305, -150), (395, -150)], town=downtown)
B = Road("Ocean Walk", [on(H, -200, -40), (-205, 8), (-184, 68), (-138, 106), (-75, 119), B1], town=lambda x, z: z > 78 and x < -30)
K = Road("Dock Road", [on(H, 395, 18), (398, 72), (400, 112), (404, 160), (438, 196), (490, 204), (534, 180), (548, 140), (546, 112), (530, 60), on(H, 500, -4)], town=downtown)
K2 = Road("Container Row", [on(K, 400, 112), (472, 114), on(K, 546, 112)], town=downtown)
G = Road("Gator Trail", [on(H, -430, -46), (-434, 20), (-468, 90), (-440, 158), (-368, 184), (-312, 150), (-292, 90), (-276, 24), on(H, -262, -39)], "dirt")
G2 = Road("Otter Run", [on(G, -468, 90), (-446, 98), (-400, 80), (-344, 92), on(G, -292, 90)], "dirt")
ROADS = [H, L, C, O, Y, A1, A2, A3, S1, S2, B, K, K2, G, G2]


class Arm:
    """One road leaving a junction, with rising (d = 1) or falling (d = -1) stations. cut: where its lanes end, zebra: where one crosses it on foot."""
    def __init__(self, junction, road, s, d): self.junction, self.road, self.s, self.d = junction, road, s, d; self.inn, self.out = {}, {}; self.zebra = None; road.arms.append(self)
    def past(self, away, o=0.):
        """The first station outside of the roads that cross this one, widened by away. A road that ends here counts as if it went on straight."""
        mine = self.road.at(self.s)[1]; others = [a.road for a in self.junction.arms if a.road is not self.road and abs(float(a.road.at(a.s)[1] @ mine)) < .75]; s = self.s
        while -.5 <= s <= self.road.length + .5 and any(abs(r.side(*self.road.at(s, o)[0])) < r.half + away for r in others): s += self.d * .15
        return s
class Junction:
    """The first road goes first. control: lights, or stop signs for the others."""
    def __init__(self, x, z, control, roads):
        self.id = len(JUNCTIONS); self.p = np.array(roads[0].at(roads[0].near(x, z))[0]); self.main, self.lights = roads[0], control == "lights"; self.arms = []; JUNCTIONS.append(self)
        for r in roads:
            s = r.near(*self.p); assert math.dist(r.at(s)[0], self.p) < 1.2, (r.name, r.at(s)[0], self.p)
            self.arms += [Arm(self, r, s, d) for d in (-1, 1) if (s > 8 if d < 0 else s < r.length - 8)]
        for a in self.arms:
            other = max(b.road.half for b in self.arms if b.road is not a.road); big = a.road.kind == "highway"; walks = -a.d * (2.2 if not big else 6.9)
            a.cut = a.s + a.d * 12. if big and not self.lights else a.past(5.5 if big else 4.5, walks) + (a.d * 4.4 if big else 0.)
            if big: a.corner = a.s + a.d * (other + 2.1); a.zebra = a.s + a.d * (other + 7.5) if self.lights else None
            else: a.corner = a.past(2.95) if a.road.kind == "street" else a.past(3.2); a.zebra = a.corner if a.road.kind == "street" else None
        self.arms.sort(key=lambda a: math.atan2(*(self.out(a)[::-1])))
    def out(self, a): return a.road.at(a.s + a.d * 2)[1] * a.d
JUNCTIONS = []
def meet(x, z, control, *roads): return Junction(x, z, control, roads)
meet(-430, -46, "lights", H, C, G); meet(-262, -39, "stop", H, G); meet(-200, -40, "stop", H, B); meet(-130, -46, "stop", H, L); MIDDLE = meet(0, 4, "lights", H, L); meet(130, 44, "stop", H, L); meet(215, 36, "lights", H, A1); meet(395, 18, "lights", H, A3, K); meet(500, -4, "lights", H, C, K)
meet(*O0, "stop", L, O); meet(*S0, "stop", L, S1); meet(*B1, "stop", L, B)
meet(-49, -226, "stop", C, O); meet(-200, -223, "stop", C, Y); meet(92, -226, "stop", C, Y); meet(-40, -318, "stop", Y, O)
meet(215, -240, "lights", C, A1); meet(305, -240, "stop", C, A2); meet(395, -240, "stop", C, A3)
meet(215, -60, "lights", A1, S1); meet(305, -60, "stop", S1, A2); meet(395, -60, "stop", A3, S1); meet(215, -150, "stop", A1, S2); meet(305, -150, "lights", S2, A2); meet(395, -150, "stop", A3, S2)
meet(400, 112, "stop", K, K2); meet(546, 112, "stop", K, K2); meet(-468, 90, "stop", G, G2); meet(-292, 90, "stop", G, G2)
for r in ROADS: r.arms.sort(key=lambda a: a.s + a.d * .01)

# ---- what lies on the ground
SPLINE = lambda r, a: r.strip(0, r.length, -a, a)
h_area = SPLINE(H, EDGE); street_area = unary_union([SPLINE(r, HALF) for r in ROADS if r.kind == "street"])
roads = unary_union([h_area, street_area]).buffer(FILLET, 24).buffer(-FILLET, 24)
tracks = unary_union([SPLINE(r, TRACK) for r in ROADS if r.kind == "dirt"]).union(h_area).buffer(4., 12).buffer(-4., 12).difference(roads)
def zone(road, wide):
    """The part of a road that belongs to its junctions: the other roads there, wide metres wider than they are."""
    parts = [b.road.strip(max(0, b.s - 40), min(b.road.length, b.s + 40), -b.road.half - wide, b.road.half + wide) for a in road.arms for b in a.junction.arms if b.road is not road]; return unary_union(parts).intersection(SPLINE(road, road.half + 4)) if parts else Polygon()
ZONES = {r: zone(r, 5.5 if r.kind == "highway" else 4.5) for r in ROADS}; zone_all = unary_union(list(ZONES.values())); prepare([roads, tracks, zone_all, *ZONES.values()])
