"""Modelling helpers for the pixel look, on top of bkit: every face takes its colour from a cell of Swatches.png, edges stay hard.
One screen pixel is 0.075 m, so nothing thinner than that is worth building. +Y is north, a building's front looks to -Y, a car's nose to +Y."""
import sys; sys.path.insert(0, str(__import__("pathlib").Path(__file__).resolve().parent))
from bkit import *
import palette, random, json
TEXEL = .075
FONT = json.loads((ROOT / "Tools/letters.json").read_text())


class P(Model):
    def object(self, name, sharp=0):
        me = bpy.data.meshes.new(name); me.from_pydata(self.v, [], self.f); m = bpy.data.materials.get("Swatch") or bpy.data.materials.new("Swatch"); me.materials.append(m); lay = me.uv_layers.new(name="UV")
        for p, c in zip(me.polygons, self.m):
            u, v = palette.uv(c)
            for li in p.loop_indices: lay.data[li].uv = (u, 1 - v)
        b = bmesh.new(); b.from_mesh(me); bmesh.ops.remove_doubles(b, verts=b.verts, dist=.0004); bmesh.ops.dissolve_degenerate(b, edges=b.edges, dist=.0002); outward(b); b.to_mesh(me); b.free()
        o = bpy.data.objects.new(name, me); bpy.context.collection.objects.link(o); return o

    def b(self, x, y, z, w, d, h, mat, top=None, rot=0.):
        """Box standing on z. top: other colour for the upper face."""
        M = self.at; self.at = M @ Matrix.Translation((x, y, z)) @ Matrix.Rotation(rot, 4, "Z"); X, Y = w / 2, d / 2; lo = [(-X, -Y, 0), (X, -Y, 0), (X, Y, 0), (-X, Y, 0)]; hi = [(a, b_, h) for a, b_, _ in lo]
        self.solid(lo, hi, mat, top); self.at = M

    def solid(self, lo, hi, mat, top=None, bottom=None):
        """Between two outlines with the same number of points. mat: one colour or one per side."""
        n = len(lo); i = len(self.v); self.v += [self.at @ V(p) for p in lo] + [self.at @ V(p) for p in hi]
        for k in range(n): j = (k + 1) % n; self.f.append((i + k, i + j, i + n + j, i + n + k)); self.m.append(mat if isinstance(mat, str) else mat[k])
        side = mat if isinstance(mat, str) else mat[0]; self.f.append(tuple(range(i + n, i + 2 * n))); self.m.append(top or side); self.f.append(tuple(range(i, i + n))[::-1]); self.m.append(bottom or side)

    def frustum(self, x0, x1, y0, y1, z0, X0, X1, Y0, Y1, z1, mat, top=None): self.solid([(x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0)], [(X0, Y0, z1), (X1, Y0, z1), (X1, Y1, z1), (X0, Y1, z1)], mat, top)
    def rod(self, a, b_, r, mat, n=6): self.tube([a, b_], r, mat, n)
    def disc(self, x, y, z, r, h, mat, top=None, n=12, r2=None):
        q = r if r2 is None else r2; self.solid([(x + r * math.cos(TAU * k / n), y + r * math.sin(TAU * k / n), z) for k in range(n)], [(x + q * math.cos(TAU * k / n), y + q * math.sin(TAU * k / n), z + h) for k in range(n)], mat, top)
    def clump(self, c, r, mat, seed=0, flat=.8, n=11, rings=7, rough=.13):
        """Leaves: a lumpy ball. The shader paints its tones."""
        g = random.Random(seed); rows = []
        for k in range(rings + 1):
            t = math.pi * k / rings; rows.append([V(c) + V((r * math.sin(t) * math.cos(TAU * (i + k * .5) / n), r * math.sin(t) * math.sin(TAU * (i + k * .5) / n), -r * flat * math.cos(t))) * (1 + (g.uniform(-rough, rough) if 0 < k < rings else 0)) for i in range(n)])
        self.grid(rows, mat, True)
    def letters(self, text, x, z, y, mat, size=.15, depth=.08, centre=True):
        """Pixel letters on a wall that looks to -Y; size is the edge of one of their pixels. x, z: middle and foot of the line."""
        wide = sum(len(FONT[c][0]) + 1 for c in text) - 1; at = x - wide * size / 2 if centre else x
        for c in text:
            rows = FONT[c]
            for r, line in enumerate(rows):
                k = 0
                while k < len(line):
                    if line[k] == "#":
                        e = k
                        while e < len(line) and line[e] == "#": e += 1
                        self.b(at + (k + e) / 2 * size, y - depth / 2, z + (len(rows) - 1 - r) * size, (e - k) * size, depth, size, mat); k = e
                    else: k += 1
            at += (len(rows[0]) + 1) * size
        return wide * size


def done(m, path):
    o = m.object(path.split("/")[-1]); return export(o, path)


def sheet(path, objects, w=960, h=540, turn=45., pitch=41.81, columns=None):
    """What the game would show, one picture pixel for one of the game: same angle and size, no smoothing."""
    sc = bpy.context.scene; mt = bpy.data.materials["Swatch"]; mt.use_nodes = True; nt = mt.node_tree; bs = nt.nodes["Principled BSDF"]
    if not any(n.type == "TEX_IMAGE" for n in nt.nodes): t = nt.nodes.new("ShaderNodeTexImage"); t.image = bpy.data.images.load(str(ROOT / "Assets/Textures/Swatches.png")); t.interpolation = "Closest"; nt.links.new(t.outputs[0], bs.inputs["Base Color"]); bs.inputs["Roughness"].default_value = 1; bs.inputs["Specular IOR Level"].default_value = 0
    for o in bpy.data.objects: o.hide_render = True
    a, e = math.radians(turn), math.radians(pitch); right = V((math.cos(a), math.sin(a), 0)); away = V((-math.sin(a), math.cos(a), 0)); u = v = 0.; row = 0; copies = []; limit = w * TEXEL
    for o in objects:
        c = o.copy(); bpy.context.collection.objects.link(c); c.hide_render = False; pts = [V(q) for q in o.bound_box]; us = [p.dot(right) for p in pts]; vs = [p.dot(away) * math.sin(e) + p.z * math.cos(e) for p in pts]; dx, dy = max(us) - min(us) + .5, max(vs) - min(vs) + .5
        if u + dx > limit: u = 0; v += row; row = 0
        c.location = right * (u - min(us) + .25) - away * ((v + max(vs) + .25) / math.sin(e)); u += dx; row = max(row, dy); copies.append(c)
    cam = bpy.data.objects.new("C", bpy.data.cameras.new("C")); sc.collection.objects.link(cam); sc.camera = cam; cam.data.type = "ORTHO"; cam.data.ortho_scale = max(w, h) * TEXEL; cam.data.clip_end = 1200; cam.rotation_euler = (math.pi / 2 - e, 0, a)
    cam.location = right * limit / 2 - away * (h * TEXEL / 2 / math.sin(e)) + (-away * math.cos(e) + V((0, 0, math.sin(e)))) * 400
    sun = bpy.data.objects.new("S", bpy.data.lights.new("S", "SUN")); sc.collection.objects.link(sun); sun.data.energy = 3.0; sun.data.angle = 0; sun.rotation_euler = V((.389, .884, -.9)).to_track_quat("-Z", "Y").to_euler()
    sc.world = bpy.data.worlds.new("W"); sc.world.use_nodes = True; sc.world.node_tree.nodes["Background"].inputs[0].default_value = (.42, .42, .85, 1); sc.world.node_tree.nodes["Background"].inputs[1].default_value = .8
    sc.render.engine = "BLENDER_EEVEE"; sc.eevee.taa_render_samples = 1; sc.render.filter_size = 0.01; sc.render.resolution_x, sc.render.resolution_y = w, h; sc.view_settings.view_transform = "Standard"; sc.render.film_transparent = False; sc.render.filepath = str(ROOT / path); bpy.ops.render.render(write_still=True)
    for c in copies + [cam, sun]: bpy.data.objects.remove(c)
def store(name): bpy.ops.wm.save_as_mainfile(filepath=str(ROOT / f"ArtSource/{name}.blend"), compress=True)
