"""Small modelling kit for Blender: lofts, tubes, lathes and boxes with named material slots. +Y is forward, Z is up.
U of the texture coordinates marks edges (1 = bevel): the paint shader wears those down to bare metal."""
import bpy, bmesh, math, sys
from mathutils import Vector as V, Matrix, Quaternion
from pathlib import Path
ROOT = Path(__file__).resolve().parent.parent
bpy.ops.wm.read_factory_settings(use_empty=True)
BUILT = []
TAU = math.tau


def spline(keys, t):
    """Smooth interpolation of [(t, a, b, ...)] rows."""
    ks = keys; n = len(ks)
    if t <= ks[0][0]: return list(ks[0][1:])
    if t >= ks[-1][0]: return list(ks[-1][1:])
    i = next(k for k in range(n - 1) if ks[k][0] <= t <= ks[k + 1][0]); a, b = ks[i], ks[i + 1]; h = b[0] - a[0]; u = (t - a[0]) / h; out = []
    for c in range(1, len(a)):
        def slope(j):
            if j == 0: return (ks[1][c] - ks[0][c]) / (ks[1][0] - ks[0][0])
            if j == n - 1: return (ks[-1][c] - ks[-2][c]) / (ks[-1][0] - ks[-2][0])
            l, r = (ks[j][c] - ks[j - 1][c]) / (ks[j][0] - ks[j - 1][0]), (ks[j + 1][c] - ks[j][c]) / (ks[j + 1][0] - ks[j][0]); return 0 if l * r <= 0 else 2 * l * r / (l + r)
        m0, m1 = slope(i) * h, slope(i + 1) * h; out.append((2 * u ** 3 - 3 * u * u + 1) * a[c] + (u ** 3 - 2 * u * u + u) * m0 + (3 * u * u - 2 * u ** 3) * b[c] + (u ** 3 - u * u) * m1)
    return out


class Model:
    def __init__(self): self.v, self.f, self.m, self.uv = [], [], [], {}; self.at = Matrix.Identity(4); self.e = {}

    def face(self, pts, mat, uv=None):
        i = len(self.v); self.v += [self.at @ V(p) for p in pts]; self.f.append(tuple(range(i, i + len(pts)))); self.m.append(mat)
        if uv: self.uv[len(self.f) - 1] = uv

    def slab(self, pts, by, mat):
        """A flat piece with real thickness. Two single faces back to back don't work: object() turns loose sheets all to one side."""
        a = [V(p) for p in pts]; b = [p + V(by) for p in a]; self.grid([a, b], mat, True); i = len(self.v) - 2 * len(a); n = len(a)
        self.f += [tuple(range(i, i + n))[::-1], tuple(range(i + n, i + 2 * n))]; self.m += [mat, mat]

    def grid(self, rows, mat, close=False, uv=False, edge=None):
        """Quads between rows of points. mat: name or function(row, column) -> name."""
        i = len(self.v); w = len(rows[0])
        for r in rows: self.v += [self.at @ V(p) for p in r]
        for r in range(len(rows) - 1):
            for c in range(w if close else w - 1):
                d = (c + 1) % w; self.f.append((i + r * w + c, i + r * w + d, i + (r + 1) * w + d, i + (r + 1) * w + c)); self.m.append(mat(r, c) if callable(mat) else mat)
                if edge and edge(r, c): self.e[len(self.f) - 1] = 1.
                if uv: self.uv[len(self.f) - 1] = [(c / (w - 1), r / (len(rows) - 1)), ((c + 1) / (w - 1), r / (len(rows) - 1)), ((c + 1) / (w - 1), (r + 1) / (len(rows) - 1)), (c / (w - 1), (r + 1) / (len(rows) - 1))]

    def hull(self, keys, mat, slices=36, ring=32):
        """Body along Y. keys: (y, half width, bottom, top, squareness 2 = ellipse .. 8 = box)."""
        rows = []
        for k in range(slices + 1):
            y = keys[0][0] + (keys[-1][0] - keys[0][0]) * k / slices; w, z0, z1, p = spline(keys, y); row = []
            for i in range(ring):
                a = TAU * i / ring; c, s = math.cos(a), math.sin(a); e = 2 / p; row.append((w * math.copysign(abs(c) ** e, c), y, (z0 + z1) / 2 + (z1 - z0) / 2 * math.copysign(abs(s) ** e, s)))
            rows.append(row)
        self.grid(rows, mat, True); pick = lambda r: mat(r, 0) if callable(mat) else mat
        self.face(rows[0][::-1], pick(0)); self.face(rows[-1], pick(slices - 1))

    def tube(self, pts, r, mat, sides=8, smooth=0, caps=True):
        """Pipe through points; smooth > 0 rounds the path. r: number or one per point."""
        pts = [V(p) for p in pts]; rad = list(r) if isinstance(r, (list, tuple)) else [r] * len(pts)
        if smooth:
            q, qr = [], []
            for i in range(len(pts) - 1):
                p0, p1, p2, p3 = pts[max(i - 1, 0)], pts[i], pts[i + 1], pts[min(i + 2, len(pts) - 1)]
                for s in range(smooth): t = s / smooth; q.append(.5 * ((2 * p1) + (p2 - p0) * t + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t + (3 * p1 - p0 - 3 * p2 + p3) * t ** 3)); qr.append(rad[i] * (1 - t) + rad[i + 1] * t)
            pts, rad = q + [pts[-1]], qr + [rad[-1]]
        rows = []; n = None
        for i, p in enumerate(pts):
            d = (pts[min(i + 1, len(pts) - 1)] - pts[max(i - 1, 0)]).normalized()
            n = (d.cross(V((0, 0, 1))) if abs(d.z) < .95 else d.cross(V((1, 0, 0)))) if n is None else n - d * n.dot(d); n.normalize(); b = d.cross(n)
            rows.append([p + (n * math.cos(TAU * k / sides) + b * math.sin(TAU * k / sides)) * rad[i] for k in range(sides)])
        self.grid(rows, mat, True)
        if caps: self.face(rows[0][::-1], mat); self.face(rows[-1], mat)

    def lathe(self, prof, mat, axis="z", at=(0, 0, 0), n=24, caps=True):
        """Turn a profile [(radius, along)]. mat: name or one per segment."""
        ax = {"z": lambda r, h, a: (r * math.cos(a), r * math.sin(a), h), "x": lambda r, h, a: (h, r * math.cos(a), r * math.sin(a)), "y": lambda r, h, a: (r * math.sin(a), h, r * math.cos(a))}[axis]
        rows = [[V(at) + V(ax(r, h, TAU * k / n)) for k in range(n)] for r, h in prof]; small = [math.dist(a, b) < .024 and a[0] > .03 for a, b in zip(prof, prof[1:])]; self.grid(rows, (lambda r, c: mat[r]) if isinstance(mat, (list, tuple)) else mat, True, edge=lambda r, c: small[r])
        if caps:
            if prof[0][0] > .001: self.face(rows[0][::-1], mat if isinstance(mat, str) else mat[0])
            if prof[-1][0] > .001: self.face(rows[-1], mat if isinstance(mat, str) else mat[-1])

    def ball(self, c, r, mat, seg=20, rings=12, wobble=None):
        r = (r, r, r) if isinstance(r, (int, float)) else r; rows = []
        for k in range(rings + 1):
            t = math.pi * k / rings; rows.append([V(c) + V((r[0] * math.sin(t) * math.cos(TAU * i / seg), r[1] * math.sin(t) * math.sin(TAU * i / seg), -r[2] * math.cos(t))) * (wobble(k, i) if wobble and 0 < k < rings else 1) for i in range(seg)])
        self.grid(rows, mat, True)

    def box(self, c, s, mat, bevel=0., rot=None, taper=1.):
        """Rounded box; taper scales the top."""
        x, y, z = [q / 2 for q in s]; b = min(bevel, x * .98, y * .98, z * .98); M = Matrix.Translation(V(c)) @ (rot.to_matrix().to_4x4() if rot else Matrix.Identity(4)); keep = self.at; self.at = keep @ M
        if b <= 0: levels = [(-z, 0), (z, 0)]
        else: levels = [(-z, b), (-z + b * .3, b * .3), (-z + b, 0), (z - b, 0), (z - b * .3, b * .3), (z, b)]
        rows = []
        for h, i in levels:
            k = 1 + (taper - 1) * (h + z) / (2 * z); X, Y = x * k - i, y * k - i; e = b if b else 0; ring = []
            if not b: ring = [(X, -Y, h), (X, Y, h), (-X, Y, h), (-X, -Y, h)]
            else:
                q = max(b - i, .0005)
                for cx, cy, a0 in ((X - q, Y - q, 0), (-X + q, Y - q, 90), (-X + q, -Y + q, 180), (X - q, -Y + q, 270)): ring += [(cx + q * math.cos(math.radians(a0 + d)), cy + q * math.sin(math.radians(a0 + d)), h) for d in (0, 45, 90)]
            rows.append(ring)
        self.grid(rows, mat, True, edge=(lambda r, c: r != 2 or c % 3 != 2) if b else None); self.face(rows[0][::-1], mat); self.face(rows[-1], mat); self.at = keep

    def object(self, name, sharp=38):
        me = bpy.data.meshes.new(name); me.from_pydata(self.v, [], self.f); names = list(dict.fromkeys(self.m))
        for n in names: me.materials.append(bpy.data.materials.get(n) or bpy.data.materials.new(n))
        lay = me.uv_layers.new(name="UV")
        for k, (p, m) in enumerate(zip(me.polygons, self.m)):
            p.material_index = names.index(m); p.use_smooth = True
            for li in p.loop_indices: lay.data[li].uv = (self.e.get(k, 0.), 0.)
            if k in self.uv:
                for li, t in zip(p.loop_indices, self.uv[k]): lay.data[li].uv = (t[0], 1 - t[1])
        b = bmesh.new(); b.from_mesh(me); bmesh.ops.remove_doubles(b, verts=b.verts, dist=.0004); bmesh.ops.dissolve_degenerate(b, edges=b.edges, dist=.0002); outward(b); b.to_mesh(me); b.free()
        me.set_sharp_from_angle(angle=math.radians(sharp)); o = bpy.data.objects.new(name, me); bpy.context.collection.objects.link(o); return o


def outward(b):
    """Every connected piece faces away from its middle; the engine does not draw back faces."""
    bmesh.ops.recalc_face_normals(b, faces=b.faces); b.faces.ensure_lookup_table(); seen = set()
    for f0 in b.faces:
        if f0.index in seen: continue
        seen.add(f0.index); isle, todo = [], [f0]
        while todo:
            f = todo.pop(); isle.append(f)
            for e in f.edges:
                for g in e.link_faces:
                    if g.index not in seen: seen.add(g.index); todo.append(g)
        area = sum(f.calc_area() for f in isle) or 1; mid = sum((f.calc_center_median() * f.calc_area() for f in isle), V()) / area
        if sum(f.normal.dot(f.calc_center_median() - mid) * f.calc_area() for f in isle) < -1e-7: bmesh.ops.reverse_faces(b, faces=isle)


def carve(o, cutter, sharp=38):
    """Boolean difference; the cut keeps the cutter's materials."""
    c = cutter.object("cut") if isinstance(cutter, Model) else cutter
    for x in (o, c): b = bmesh.new(); b.from_mesh(x.data); bmesh.ops.recalc_face_normals(b, faces=b.faces); b.to_mesh(x.data); b.free()
    m = o.modifiers.new("cut", "BOOLEAN"); m.object = c; m.solver = "EXACT"; m.operation = "DIFFERENCE"; m.material_mode = "TRANSFER"
    dg = bpy.context.evaluated_depsgraph_get(); me = bpy.data.meshes.new_from_object(o.evaluated_get(dg)); o.modifiers.clear(); o.data = me; bpy.data.objects.remove(c)
    for p in me.polygons: p.use_smooth = True
    me.set_sharp_from_angle(angle=math.radians(sharp)); return o


def join(objects, name):
    bpy.ops.object.select_all(action="DESELECT")
    for o in objects: o.select_set(True)
    bpy.context.view_layer.objects.active = objects[0]; bpy.ops.object.join(); o = bpy.context.object; o.name = o.data.name = name; return o


def export(o, path):
    bpy.ops.object.select_all(action="DESELECT"); o.select_set(True); f = ROOT / "Assets/Models" / f"{path}.glb"; f.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.export_scene.gltf(filepath=str(f), export_format="GLB", use_selection=True, export_yup=True, export_animations=False, export_apply=True); BUILT.append(o); return o


def sheet(path, colors, objects=None, per_row=6, gap=1.2, tilt=62, turn=35, res=(1800, 1000)):
    """Contact sheet, for judging shapes without the game."""
    objects = objects or BUILT; sc = bpy.context.scene; lin = lambda h: [((int(h[i:i + 2], 16) / 255) ** 2.2) for i in (1, 3, 5)] + [1]
    for mt in bpy.data.materials: mt.use_nodes = True; n = mt.node_tree.nodes["Principled BSDF"]; n.inputs["Base Color"].default_value = lin(colors.get(mt.name, "#C0C0C0")); n.inputs["Roughness"].default_value = .45
    size = max(max(o.dimensions) for o in objects) + gap; copies = []
    for o in bpy.data.objects: o.hide_render = True
    for i, o in enumerate(objects): c = o.copy(); bpy.context.collection.objects.link(c); c.hide_render = False; c.location = (i % per_row * size, -(i // per_row) * size * 1.15, 0); c.rotation_euler = (0, 0, math.radians(180 - turn)); copies.append(c)
    rows = (len(objects) - 1) // per_row + 1; w, h = size * min(per_row, len(objects)), size * rows
    cam = bpy.data.objects.new("C", bpy.data.cameras.new("C")); sc.collection.objects.link(cam); sc.camera = cam; cam.data.type = "ORTHO"; cam.data.ortho_scale = max(w, h * res[0] / res[1]) * 1.02; cam.data.clip_end = 4000
    t = math.radians(tilt); mid = V(((min(per_row, len(objects)) - 1) * size / 2, -(rows - 1) * size * 1.15 / 2, size * .22)); cam.location = mid + V((0, -math.sin(t), math.cos(t))) * 900; cam.rotation_euler = (t, 0, 0)
    sun = bpy.data.objects.new("S", bpy.data.lights.new("S", "SUN")); sc.collection.objects.link(sun); sun.data.energy = 3.2; sun.rotation_euler = (.7, .25, .5)
    sc.world = bpy.data.worlds.new("W"); sc.world.use_nodes = True; sc.world.node_tree.nodes["Background"].inputs[0].default_value = (.55, .7, .9, 1); sc.render.engine = "BLENDER_EEVEE"; sc.render.resolution_x, sc.render.resolution_y = res; sc.view_settings.view_transform = "Standard"
    sc.render.filepath = str(ROOT / path); bpy.ops.render.render(write_still=True)
    for c in copies + [cam, sun]: bpy.data.objects.remove(c)
