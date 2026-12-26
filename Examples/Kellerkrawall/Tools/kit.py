"""Shared helpers for the Kellerkrawall generators: stable GUIDs, .meta files, atomic writes, OBJ meshes."""
import hashlib, json, math, os
from pathlib import Path
import numpy as np

ROOT = Path(__file__).resolve().parents[1]
ASSETS = ROOT / "Assets"
KINDS = {".png": "Texture", ".wav": "Audio", ".ttf": "Font", ".scene": "Scene", ".material": "Material", ".obj": "Mesh", ".wgsl": "Shader"}
REGISTRY = {}


def gid(rel):
    """GUID derived from the asset path, so references survive regeneration."""
    return str(int.from_bytes(hashlib.sha256(("kellerkrawall/" + rel).encode()).digest()[:8], "big") % (2**62) + 1000)


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    if isinstance(data, str):
        data = data.encode("utf-8")
    if path.exists() and path.read_bytes() == data:
        return
    tmp = path.with_suffix(path.suffix + ".tmp")
    tmp.write_bytes(data)
    os.replace(tmp, path)


def meta(rel, extra=None):
    g = gid(rel)
    kind = KINDS[Path(rel).suffix]
    write(ASSETS / (rel + ".meta"), json.dumps({"AssetGUID": g, "uuid": g, "kind": kind, **(extra or {})}, indent=2))
    REGISTRY[rel] = g
    return g


def asset(rel, data, extra=None):
    g = meta(rel, extra)
    write(ASSETS / rel, data)
    return g


def col(h, a=1.0):
    """Hex colour as the engine's {r,g,b,a} object."""
    h = h.lstrip("#")
    return {"r": int(h[0:2], 16) / 255, "g": int(h[2:4], 16) / 255, "b": int(h[4:6], 16) / 255, "a": a}


class Mesh:
    def __init__(self):
        self.v, self.t, self.f = [], [], []

    def add(self, verts, faces, uvs=None):
        o = len(self.v)
        self.v += [tuple(map(float, p)) for p in verts]
        self.t += [tuple(map(float, u)) for u in (uvs if uvs is not None else [(p[0], p[1]) for p in verts])]
        self.f += [tuple(i + o for i in f) for f in faces]
        return self

    def obj(self, angle=42):
        """Smooths across edges below `angle` degrees and keeps the others sharp."""
        v = np.array(self.v)
        tris = [t for f in self.f for t in ([f] if len(f) == 3 else [(f[0], f[i], f[i + 1]) for i in range(1, len(f) - 1)])]
        fn, keep = [], []
        for t in tris:
            n = np.cross(v[t[1]] - v[t[0]], v[t[2]] - v[t[0]])
            if np.linalg.norm(n) > 1e-10:
                fn.append(n); keep.append(t)
        unit = [n / np.linalg.norm(n) for n in fn]
        near = {}
        for i, t in enumerate(keep):
            for c in t:
                near.setdefault(tuple(np.round(v[c], 4)), []).append(i)
        cos = math.cos(math.radians(angle))
        normals, index, faces = [], {}, []
        for i, t in enumerate(keep):
            row = []
            for c in t:
                n = sum((fn[j] for j in near[tuple(np.round(v[c], 4))] if unit[i] @ unit[j] >= cos), np.zeros(3))
                key = tuple(np.round(n / np.linalg.norm(n), 4))
                if key not in index:
                    index[key] = len(normals) + 1
                    normals.append(key)
                row.append(f"{c + 1}/{c + 1}/{index[key]}")
            faces.append("f " + " ".join(row))
        return "\n".join(["v %.5f %.5f %.5f" % p for p in self.v] + ["vt %.4f %.4f" % u for u in self.t]
                         + ["vn %.4f %.4f %.4f" % n for n in normals] + faces) + "\n"


def lathe(profile, seg=24, m=None):
    """Turns (radius, y) points, bottom to top, around Y."""
    m = m or Mesh()
    verts, uvs, faces = [], [], []
    for j, (r, y) in enumerate(profile):
        for i in range(seg + 1):
            a = 2 * math.pi * i / seg
            verts.append((r * math.sin(a), y, r * math.cos(a)))
            uvs.append((i / seg * 2, y))
    w = seg + 1
    for j in range(len(profile) - 1):
        for i in range(seg):
            a = j * w + i
            faces.append((a, a + 1, a + w + 1, a + w))
    return m.add(verts, faces, uvs)


def superbox(p=5.0, n=9, m=None):
    """A soft-cornered unit cube."""
    m = m or Mesh()
    for ax in range(3):
        for s in (-1, 1):
            verts, uvs, faces = [], [], []
            for j in range(n + 1):
                for i in range(n + 1):
                    a, b = math.tan((2 * i / n - 1) * math.pi / 4), math.tan((2 * j / n - 1) * math.pi / 4)
                    q = np.zeros(3); q[ax] = s; q[(ax + 1) % 3] = a; q[(ax + 2) % 3] = b
                    q = q / (np.sum(np.abs(q) ** p) ** (1 / p)) * 0.5
                    verts.append(q); uvs.append((i / n, j / n))
            for j in range(n):
                for i in range(n):
                    a = j * (n + 1) + i
                    f = (a, a + 1, a + n + 2, a + n + 1)
                    faces.append(f if s > 0 else f[::-1])
            m.add(verts, faces, uvs)
    return m


def extrude(points, depth, m=None):
    """A star-shaped outline (counter-clockwise in XY, seen from +Z) with thickness along Z."""
    m = m or Mesh()
    n, h = len(points), depth / 2
    front = [(0, 0, h)] + [(x, y, h) for x, y in points]
    back = [(0, 0, -h)] + [(x, y, -h) for x, y in points]
    m.add(front, [(0, i + 1, (i + 1) % n + 1) for i in range(n)])
    m.add(back, [(0, (i + 1) % n + 1, i + 1) for i in range(n)])
    side = [(x, y, z) for x, y in points for z in (h, -h)]
    return m.add(side, [(2 * i, 2 * i + 1, 2 * ((i + 1) % n) + 1, 2 * ((i + 1) % n)) for i in range(n)])


def torus(R, r, seg=24, ring=10, m=None):
    m = m or Mesh()
    verts, faces = [], []
    for i in range(seg):
        a = 2 * math.pi * i / seg
        for j in range(ring):
            b = 2 * math.pi * j / ring
            verts.append(((R + r * math.cos(b)) * math.sin(a), r * math.sin(b), (R + r * math.cos(b)) * math.cos(a)))
    for i in range(seg):
        for j in range(ring):
            a, b = i * ring + j, ((i + 1) % seg) * ring + j
            c, d = ((i + 1) % seg) * ring + (j + 1) % ring, i * ring + (j + 1) % ring
            faces.append((a, b, c, d))
    return m.add(verts, faces)
