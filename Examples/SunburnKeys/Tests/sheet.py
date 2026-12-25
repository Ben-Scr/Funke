"""python Tests/sheet.py <folder> <out.png> [names]: screenshots side by side, half size"""
import sys, pathlib
from PIL import Image
d = pathlib.Path(sys.argv[1]); f = [d / f"{n}.png" for n in sys.argv[3:]] or sorted(d.glob("*.png"), key=lambda p: p.stat().st_mtime); f = [x for x in f if x.exists() and x.name != "sheet.png"]
im = [Image.open(x).convert("RGB") for x in f]; w, h = im[0].size; k = 2; c = 2 if len(im) > 1 else 1; s = Image.new("RGB", (w // k * c, h // k * -(-len(im) // c))); [s.paste(i.resize((w // k, h // k), Image.LANCZOS), (n % c * w // k, n // c * h // k)) for n, i in enumerate(im)]; s.save(sys.argv[2]); print(s.size, [x.stem for x in f])
