"""Draws the engine's built-in default sprite textures from geometry, so their origin is provable.

Writes Funke-Runtime/FunkeAssets/Textures/Default/<Name>.png: Square, Circle, Capsule,
IsometricDiamond, HexagonFlatTop, HexagonPointedTop, 9Sliced, Spike, SpikeBorder and
SquareBorder. Every shape is white (RGB 255 everywhere, also where alpha is 0, so bilinear
filtering never bleeds a dark fringe) and anti-aliased by 16x16 supersampling per pixel.
Pixel.png and Invisible.png (1x1) are not touched.

The output is a pure function of the geometry below: --check regenerates every image in memory
and compares the decoded pixels with the files on disk (byte hashes may differ between zlib
builds, the pixels may not).

9Sliced is a rounded rectangle inset 2 px with a 60 px corner radius, so any nine-slice border
of 62 px or more keeps the corners intact (64 is the usual choice).

Usage:
  python scripts/assets/generate_default_textures.py [--out DIR] [--check] [--also DIR ...]
"""
import argparse
import math
import sys
from pathlib import Path

import numpy as np
from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_OUT = ROOT / "Funke-Runtime" / "FunkeAssets" / "Textures" / "Default"
SS = 16  # supersamples per pixel and axis
SQRT3 = math.sqrt(3.0)


# Each shape is an "inside" predicate on sample coordinates (pixels, origin top-left, y down).

def square(x, y):
    return np.ones_like(x, dtype=bool)


def circle(x, y):
    return (x - 128.0) ** 2 + (y - 128.0) ** 2 <= 127.0 ** 2


def capsule(x, y):
    # 256x512: two radius-127 caps joined by a straight body.
    cy = np.clip(y, 128.0, 384.0)
    return (x - 128.0) ** 2 + (y - cy) ** 2 <= 127.0 ** 2


def isometric_diamond(x, y):
    # 2:1 diamond touching all four edges of the 256x128 canvas.
    return np.abs(x - 128.0) / 128.0 + np.abs(y - 64.0) / 64.0 <= 1.0


def _hexagon(u, v):
    # Regular hexagon, circumradius 128, vertices on the u axis.
    r = 128.0
    au, av = np.abs(u), np.abs(v)
    return (av <= r * SQRT3 / 2.0) & (SQRT3 * au + av <= SQRT3 * r)


def hexagon_flat_top(x, y):
    return _hexagon(x - 128.0, y - 128.0)


def hexagon_pointed_top(x, y):
    return _hexagon(y - 128.0, x - 128.0)


def _rounded_rect(x, y, x0, y0, x1, y1, radius):
    qx = np.maximum(np.maximum(x0 + radius - x, x - (x1 - radius)), 0.0)
    qy = np.maximum(np.maximum(y0 + radius - y, y - (y1 - radius)), 0.0)
    return (x >= x0) & (x <= x1) & (y >= y0) & (y <= y1) & (qx * qx + qy * qy <= radius * radius)


def nine_sliced(x, y):
    return _rounded_rect(x, y, 2.0, 2.0, 254.0, 254.0, 60.0)


# Spike: equilateral triangle standing on the bottom edge, base 256 px, apex at the top centre.
SPIKE_APEX_Y = 256.0 - 128.0 * SQRT3
BORDER = 5.0  # stroke width of the two outline shapes, drawn inwards


def _triangle_distance(x, y):
    """Signed distance (negative inside) to the spike, as the max over its three edge lines."""
    base = y - 256.0
    # Left edge from (0,256) to (128,apex), right edge mirrored; outward normals (-sqrt3/2,-1/2)
    # and (sqrt3/2,-1/2).
    left = (-(SQRT3 / 2.0) * x - 0.5 * (y - 256.0))
    right = ((SQRT3 / 2.0) * (x - 256.0) - 0.5 * (y - 256.0))
    return np.maximum(base, np.maximum(left, right))


def spike(x, y):
    return _triangle_distance(x, y) <= 0.0


def spike_border(x, y):
    d = _triangle_distance(x, y)
    return (d <= 0.0) & (d > -BORDER)


def square_border(x, y):
    inner = (x > BORDER) & (x < 256.0 - BORDER) & (y > BORDER) & (y < 256.0 - BORDER)
    return ~inner


SHAPES = {
    "Square": ((256, 256), square),
    "Circle": ((256, 256), circle),
    "Capsule": ((256, 512), capsule),
    "IsometricDiamond": ((256, 128), isometric_diamond),
    "HexagonFlatTop": ((256, 256), hexagon_flat_top),
    "HexagonPointedTop": ((256, 256), hexagon_pointed_top),
    "9Sliced": ((256, 256), nine_sliced),
    "Spike": ((256, 256), spike),
    "SpikeBorder": ((256, 256), spike_border),
    "SquareBorder": ((256, 256), square_border),
}


def render(size, inside):
    w, h = size
    offs = (np.arange(SS, dtype=np.float64) + 0.5) / SS
    xs = (np.arange(w, dtype=np.float64)[:, None] + offs[None, :]).reshape(-1)  # w*SS
    alpha = np.empty((h, w), dtype=np.uint8)
    for row in range(h):
        ys = row + offs
        X, Y = np.meshgrid(xs, ys)  # SS x w*SS
        hits = inside(X, Y).reshape(SS, w, SS).sum(axis=(0, 2))
        alpha[row] = np.floor(hits * 255.0 / (SS * SS) + 0.5).astype(np.uint8)
    rgba = np.full((h, w, 4), 255, dtype=np.uint8)
    rgba[..., 3] = alpha
    return Image.fromarray(rgba)


def target_path(directory, name):
    """Existing file with that name in any letter case (older copies may use circle.png), else <name>.png."""
    wanted = (name + ".png").lower()
    if directory.is_dir():
        for p in directory.iterdir():
            if p.name.lower() == wanted:
                return p
    return directory / (name + ".png")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", type=Path, default=DEFAULT_OUT, help="target folder (default: engine FunkeAssets)")
    ap.add_argument("--also", type=Path, action="append", default=[], help="extra folders to write the same files to")
    ap.add_argument("--check", action="store_true", help="compare instead of writing; exit 1 on a difference")
    args = ap.parse_args()

    images = {name: render(size, fn) for name, (size, fn) in SHAPES.items()}
    failed = False
    for directory in [args.out, *args.also]:
        for name, img in images.items():
            path = target_path(directory, name)
            if args.check:
                same = path.exists() and np.array_equal(
                    np.asarray(Image.open(path).convert("RGBA")), np.asarray(img))
                print(f"{'ok  ' if same else 'DIFF'} {path}")
                failed |= not same
            else:
                directory.mkdir(parents=True, exist_ok=True)
                img.save(path, format="PNG", optimize=True)  # no metadata chunks
                print(f"wrote {path}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
