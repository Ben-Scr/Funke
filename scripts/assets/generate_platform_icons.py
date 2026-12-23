"""Draws the editor's build platform icons from geometry: neutral devices instead of vendor logos.

Writes Funke-Runtime/FunkeAssets/Textures/Editor/PlatformIcons/<name>.png (256x256, transparent
background): windows is a desktop monitor, linux a terminal window, macos a laptop, android and
ios are phones, visionos is a headset and web a globe. The editor tints ios as a silhouette, so
its screen is cut out.

The output is a pure function of the geometry below. --check regenerates every image in memory and
compares the decoded pixels with the files on disk.

Usage:
  python scripts/assets/generate_platform_icons.py [--out DIR] [--check]
"""
import argparse
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[2]
DEFAULT_OUT = ROOT / "Funke-Runtime" / "FunkeAssets" / "Textures" / "Editor" / "PlatformIcons"
SIZE = 256
SS = 8  # supersamples per pixel and axis

BLUE, BLUE_SCREEN = (64, 140, 240, 255), (205, 228, 255, 255)
AMBER, TERMINAL = (240, 170, 50, 255), (44, 46, 54, 255)
SILVER, SILVER_SCREEN = (164, 172, 186, 255), (72, 82, 104, 255)
GREEN, GREEN_SCREEN = (70, 176, 110, 255), (214, 244, 224, 255)
GREY = (142, 142, 147, 255)
VIOLET, VIOLET_LENS = (138, 112, 226, 255), (222, 212, 255, 255)
TEAL = (40, 164, 184, 255)
CLEAR = (0, 0, 0, 0)


class Canvas:
    def __init__(self):
        self.image = Image.new("RGBA", (SIZE * SS, SIZE * SS), CLEAR)
        self.draw = ImageDraw.Draw(self.image)

    def rect(self, x0, y0, x1, y1, radius, fill):
        self.draw.rounded_rectangle((x0 * SS, y0 * SS, x1 * SS - 1, y1 * SS - 1), radius * SS, fill=fill)

    def ellipse(self, x0, y0, x1, y1, fill=None, outline=None, width=0):
        self.draw.ellipse((x0 * SS, y0 * SS, x1 * SS - 1, y1 * SS - 1), fill=fill, outline=outline, width=width * SS)

    def polygon(self, points, fill):
        self.draw.polygon([(x * SS, y * SS) for x, y in points], fill=fill)

    def line(self, points, fill, width):
        self.draw.line([(x * SS, y * SS) for x, y in points], fill=fill, width=width * SS, joint="curve")
        for x, y in points:
            self.ellipse(x - width / 2, y - width / 2, x + width / 2, y + width / 2, fill=fill)

    def pixels(self):
        # Averages premultiplied samples, so transparent ones do not darken the edges.
        samples = np.asarray(self.image, dtype=np.float64).reshape(SIZE, SS, SIZE, SS, 4)
        alpha = samples[..., 3:] / 255.0
        coverage = alpha.mean(axis=(1, 3))
        color = (samples[..., :3] * alpha).mean(axis=(1, 3)) / np.maximum(coverage, 1e-9)
        return np.rint(np.concatenate([color, coverage * 255.0], axis=2)).astype(np.uint8)


def windows(c):
    c.rect(14, 34, 242, 188, 18, BLUE)
    c.rect(32, 52, 224, 170, 6, BLUE_SCREEN)
    c.rect(108, 186, 148, 214, 0, BLUE)
    c.rect(72, 208, 184, 226, 9, BLUE)


def linux(c):
    c.rect(14, 34, 242, 222, 22, AMBER)
    c.rect(30, 74, 226, 206, 10, TERMINAL)
    c.line([(60, 108), (92, 138), (60, 168)], AMBER, 16)
    c.line([(116, 170), (164, 170)], AMBER, 16)


def macos(c):
    c.rect(42, 48, 214, 178, 16, SILVER)
    c.rect(58, 64, 198, 164, 5, SILVER_SCREEN)
    c.rect(8, 182, 248, 208, 13, SILVER)


def android(c):
    c.rect(66, 12, 190, 244, 24, GREEN)
    c.rect(80, 40, 176, 212, 6, GREEN_SCREEN)
    c.ellipse(121, 19, 135, 33, fill=GREEN_SCREEN)
    c.rect(106, 224, 150, 232, 4, GREEN_SCREEN)


def ios(c):
    c.rect(62, 12, 194, 244, 32, GREY)
    c.rect(78, 28, 178, 228, 18, CLEAR)
    c.rect(106, 40, 150, 54, 7, GREY)
    c.rect(102, 206, 154, 214, 4, GREY)


def visionos(c):
    c.rect(10, 66, 246, 190, 54, VIOLET)
    c.rect(28, 84, 228, 172, 40, VIOLET_LENS)
    c.polygon([(98, 192), (116, 150), (140, 150), (158, 192)], VIOLET)
    c.polygon([(112, 192), (122, 166), (134, 166), (144, 192)], CLEAR)


def web(c):
    c.ellipse(14, 14, 242, 242, outline=TEAL, width=16)
    c.ellipse(78, 14, 178, 242, outline=TEAL, width=14)
    c.rect(20, 121, 236, 135, 0, TEAL)
    c.rect(38, 70, 218, 84, 0, TEAL)
    c.rect(38, 172, 218, 186, 0, TEAL)


ICONS = (android, ios, linux, macos, visionos, web, windows)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    parser.add_argument("--check", action="store_true", help="Compare with the files on disk instead of writing them.")
    args = parser.parse_args()
    different = []
    for icon in ICONS:
        canvas = Canvas()
        icon(canvas)
        pixels, path = canvas.pixels(), args.out / f"{icon.__name__}.png"
        if not args.check:
            Image.fromarray(pixels, "RGBA").save(path, optimize=True)
        elif not path.is_file() or not np.array_equal(np.asarray(Image.open(path).convert("RGBA")), pixels):
            different.append(path.name)
    if different:
        print("Differs from the geometry: " + ", ".join(different), file=sys.stderr)
        return 1
    print(f"{len(ICONS)} platform icons " + ("match" if args.check else f"written to {args.out}"))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
