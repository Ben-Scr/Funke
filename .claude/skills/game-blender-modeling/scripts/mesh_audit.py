"""Small-mesh diagnostic: JSON list of world-space triangles; no destructive edits.

Reports degenerate or non-finite triangles and pairs of coplanar triangles whose
overlap has real area. The pair search is quadratic. Requires NumPy.
"""
import argparse
import itertools
import json

import numpy as np


def cross2(a, b):
    return a[0] * b[1] - a[1] * b[0]


def area(polygon):
    if len(polygon) < 3:
        return 0.0
    total = sum(cross2(polygon[i], polygon[(i + 1) % len(polygon)]) for i in range(len(polygon)))
    return abs(total) / 2


def overlap(a, b, eps):
    """Overlapping area of two triangles, 0 unless b lies in the plane of a."""
    n = np.cross(a[1] - a[0], a[2] - a[0])
    n = n / np.linalg.norm(n)
    if np.max(abs((b - a[0]) @ n)) > eps:
        return 0.0
    # Project both onto the plane's dominant axis pair, then clip a against b.
    axis = np.argmax(abs(n))
    subject = list(np.delete(a, axis, 1))
    clip = np.delete(b, axis, 1)
    if cross2(clip[1] - clip[0], clip[2] - clip[0]) < 0:
        clip = clip[::-1]
    for u, v in zip(clip, np.roll(clip, -1, axis=0)):
        out = []
        for s, t in zip(subject, subject[1:] + subject[:1]):
            ds = cross2(v - u, s - u)
            dt = cross2(v - u, t - u)
            if (ds >= 0) != (dt >= 0):
                out.append(s + (t - s) * ds / (ds - dt))
            if dt >= 0:
                out.append(t)
        subject = out
        if not subject:
            return 0.0
    return area(subject)


def audit(triangles, eps=1e-6):
    if eps <= 0:
        raise ValueError('epsilon must be positive')
    a = np.asarray(triangles, dtype=float).reshape(-1, 3, 3)
    bad, valid, pairs = [], [], []
    for i, t in enumerate(a):
        if not np.isfinite(t).all() or np.linalg.norm(np.cross(t[1] - t[0], t[2] - t[0])) <= eps ** 2:
            bad.append(i)
        else:
            valid.append(i)
    for i, j in itertools.combinations(valid, 2):
        if np.any(a[i].max(0) + eps < a[j].min(0)) or np.any(a[j].max(0) + eps < a[i].min(0)):
            continue
        if overlap(a[i], a[j], eps) > eps ** 2:
            pairs.append([i, j])
    return {'degenerate_or_nonfinite': bad, 'coplanar_overlap_candidates': pairs, 'triangle_count': len(a)}


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('json')
    p.add_argument('--epsilon', type=float, default=1e-6, help='world-space tolerance')
    args = p.parse_args()
    with open(args.json) as f:
        result = audit(json.load(f), args.epsilon)
    print(json.dumps(result, indent=2))
    raise SystemExit(1 if result['degenerate_or_nonfinite'] or result['coplanar_overlap_candidates'] else 0)
