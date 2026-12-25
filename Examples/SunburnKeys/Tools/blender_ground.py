"""The ground of every piece of the town from ArtSource/ground.json: what you see, what you touch, the sea at the shore, and small growth with the wires.
blender --background --python Tools/blender_ground.py"""
import sys; sys.path.insert(0, str(__import__("pathlib").Path(__file__).resolve().parent))
from pix import *
import numpy as np
from mathutils.geometry import delaunay_2d_cdt
PLAN = json.loads((ROOT / "ArtSource/ground.json").read_text()); SIZE = PLAN["piece"]

def triangles(areas):
    """One triangle net for all areas together, so neighbours share their corners. Returns points, triangles, the area of each triangle, and for each point its source."""
    if not areas: return np.zeros((0, 2)), np.zeros((0, 3), int), np.zeros(0, int), []
    pts, edges, seen = [], [], {}
    def at(p): k = (p[0], p[1]); seen.setdefault(k, len(pts)); (pts.append(k) if seen[k] == len(pts) else None); return seen[k]
    for _, polys in areas:
        for poly in polys:
            for ring in poly: ids = [at(p) for p in ring]; edges += [(a, b) for a, b in zip(ids, ids[1:] + ids[:1]) if a != b]
    v, _, f, source, _, _ = delaunay_2d_cdt([V(p) for p in pts], list({tuple(sorted(e)) for e in edges}), [], 0, .008); q = np.array([tuple(p) for p in v]); f = np.array([t for t in f if len(t) == 3]); mid = q[f].mean(1); kind = np.full(len(f), -1)
    for k, (_, polys) in enumerate(areas):
        e = np.array([(*a, *b) for poly in polys for ring in poly for a, b in zip(ring, ring[1:] + ring[:1])]); inside = np.zeros(len(f), bool)
        for part in np.array_split(e, max(1, len(e) // 400)):
            y = mid[:, 1:2]; hit = (part[:, 1] > y) != (part[:, 3] > y)
            with np.errstate(divide="ignore", invalid="ignore"): x = part[:, 0] + (y - part[:, 1]) / (part[:, 3] - part[:, 1]) * (part[:, 2] - part[:, 0])
            inside ^= (np.sum(hit & (mid[:, 0:1] < x), 1) % 2).astype(bool)
        kind[inside & (kind < 0)] = k
    a, b, c = (q[f[:, i]] for i in range(3)); area = np.abs((b - a)[:, 0] * (c - a)[:, 1] - (b - a)[:, 1] * (c - a)[:, 0]); longest = np.max([np.hypot(*(b - a).T), np.hypot(*(c - b).T), np.hypot(*(a - c).T)], 0); thin = area / np.maximum(longest, 1e-9) < .03
    by = {}
    for t, tri in enumerate(f):
        for i in range(3): by.setdefault(tuple(sorted((tri[i], tri[(i + 1) % 3]))), []).append(t)
    for _ in range(4):                                                  # slivers between two areas take the colour of a neighbour
        for t in np.nonzero((kind < 0) & thin)[0]:
            near = [kind[o] for i in range(3) for o in by[tuple(sorted((f[t][i], f[t][(i + 1) % 3])))] if o != t and kind[o] >= 0]
            if near: kind[t] = near[0]
    keep = (kind >= 0) & (area > 1e-7); return q, f[keep], kind[keep], [[pts[i] for i in s] for s in source]
def heights(q, source, table, default=None):
    out = np.zeros(len(q)); known = [(p, table.get(f"{p[0]},{p[1]}", default)) for s in source for p in s[:1] if table.get(f"{p[0]},{p[1]}", default) is not None]; at = np.array([p for p, _ in known]) if known else None
    for i, s in enumerate(source):
        keys = [f"{p[0]},{p[1]}" for p in s]; hit = [table.get(k, default) for k in keys if table.get(k, default) is not None]
        out[i] = hit[0] if hit else (known[int(np.argmin(np.hypot(*(at - q[i]).T)))][1] if known else 0.)
    return out
def flat(name, piece, q, f, y, uv, extra=None):
    """Mesh whose triangles look up. World x, z become x, -y around the middle of the piece."""
    X, Z = piece["x"] + SIZE / 2, piece["z"] + SIZE / 2; vs = [(x - X, -(z - Z), h) for (x, z), h in zip(q, y)]; fs = []
    for t in f: a, b, c = (vs[i] for i in t); fs.append(tuple(int(i) for i in (t if (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]) > 0 else t[::-1])))
    if extra: n = len(vs); vs += extra[0]; fs += [tuple(i + n for i in t) for t in extra[1]]
    me = bpy.data.meshes.new(name); me.from_pydata(vs, [], fs); me.materials.append(bpy.data.materials.get("Swatch") or bpy.data.materials.new("Swatch")); lay = me.uv_layers.new(name="UV")
    for p in me.polygons:
        for li, vi in zip(p.loop_indices, p.vertices): lay.data[li].uv = uv(p.index, vi) if uv else (0, 0)
    o = bpy.data.objects.new(name, me); bpy.context.collection.objects.link(o); loose = bmesh.new(); loose.from_mesh(me); bmesh.ops.delete(loose, geom=[v for v in loose.verts if not v.link_faces], context="VERTS"); loose.to_mesh(me); loose.free()
    ups = []                                                            # hair-thin triangles have no direction of their own that can be trusted: they look up like the ground around them
    for p in me.polygons:
        a, b, c = (np.array(me.vertices[i].co, dtype=float) for i in p.vertices); n = np.cross(b - a, c - a); wide = np.linalg.norm(n) / max(1e-9, np.linalg.norm(b - a), np.linalg.norm(c - b), np.linalg.norm(a - c)); ups += [tuple(n / np.linalg.norm(n)) if wide > .06 else (0., 0., 1.)] * 3
    me.normals_split_custom_set(ups); return o
def growth(m, x, y, kind, g):
    if kind == 4: m.disc(x, y, -.05, g.uniform(.14, .3), g.uniform(.15, .28), "rock", "concrete", 6, .1); return
    n = 6 if kind < 3 else 4
    for k in range(n):
        a = TAU * k / n + g.uniform(-.4, .4); d, h, w = g.uniform(.02, .2), g.uniform(.22, .5), .075; bx, by = x + math.cos(a) * d, y + math.sin(a) * d; tx, ty = bx + math.cos(a) * h * .5, by + math.sin(a) * h * .5
        m.solid([(bx + w * math.cos(a + q), by + w * math.sin(a + q), -.03) for q in (0, 2.1, 4.2)], [(tx + .015 * math.cos(a + q), ty + .015 * math.sin(a + q), h) for q in (0, 2.1, 4.2)], "tuft")
    if kind == 3: c = g.choice(("white", "butter", "pink", "white")); [m.b(x + g.uniform(-.25, .25), y + g.uniform(-.25, .25), g.uniform(.25, .4), .11, .11, .09, c) for _ in range(4)]
def extras(piece):
    m = P(); X, Z = piece["x"] + SIZE / 2, piece["z"] + SIZE / 2; g = random.Random(piece["i"] * 10 + piece["j"])
    for x, z, kind, _ in piece["tufts"]: growth(m, x - X, -(z - Z), kind, g)
    for (ax, az, ah), (bx, bz, bh) in piece["wires"]: m.tube([(ax + (bx - ax) * t - X, -(az + (bz - az) * t - Z), ah + (bh - ah) * t - 4 * .75 * t * (1 - t)) for t in [k / 10 for k in range(11)]], .05, "ink", 4, caps=False)
    return m.object(f"Extras_{piece['i']}_{piece['j']}") if m.f else None
if __name__ == "__main__":
    cells = {}
    for piece in PLAN["pieces"]:
        tag = f"{piece['i']}_{piece['j']}"; q, f, kind, source = triangles(piece["ground"]); names = [palette.uv(n) for n, _ in piece["ground"]]; y = heights(q, source, piece["heights"], 0.)
        if len(f): ground = flat(f"Ground_{tag}", piece, q, f, y, lambda p, v: (names[kind[p]][0], 1 - names[kind[p]][1])); export(ground, f"Ground/Ground_{tag}"); print("ground", tag, len(f), "triangles")
        q, f, kind, source = triangles(piece["solid"]); X, Z = piece["x"] + SIZE / 2, piece["z"] + SIZE / 2; vs, fs = [], []
        for line in piece["wall"]:
            for a, b in zip(line, line[1:]): n = len(vs); vs += [(a[0] - X, -(a[1] - Z), -2.5), (b[0] - X, -(b[1] - Z), -2.5), (b[0] - X, -(b[1] - Z), 6.), (a[0] - X, -(a[1] - Z), 6.)]; fs += [(n, n + 1, n + 2), (n, n + 2, n + 3)]  # only the side of the town: a car that is pressed into the wall is pushed back in, never out
        if len(f) or fs: solid = flat(f"Solid_{tag}", piece, q, f, heights(q, source, piece["heights"], 0.), None, (vs, fs)); export(solid, f"Ground/Solid_{tag}")
        if piece["water"]:
            q, f, kind, source = triangles(piece["water"]); d = heights(q, source, piece["reach"]); export(flat(f"Shore_{tag}", piece, q, f, np.full(len(q), PLAN["sea"]), lambda p, v: (max(0., d[v] + .6) / 9.6 if v < len(d) else 0., 0.)), f"Ground/Shore_{tag}")
        e = extras(piece); (export(e, f"Ground/Extras_{tag}") if e else None)
        for o in list(bpy.data.objects):
            if o.name.endswith(tag): o.location = (X, -Z, 0)
    store("ground")
