"""python Tests/crop.py <name> [x y w h] [shot ...]: the middle of the pictures of a run (or that part of them, in shares of the picture) at full size, side by side."""
import sys, pathlib
from PIL import Image
S = pathlib.Path("C:/Users/benso/source/repos/Pending/Index/bin-int/_agent/run") / f"keys-{sys.argv[1]}"; box = [float(v) for v in sys.argv[2:6]] or [.35, .3, .3, .4]; only = sys.argv[6:]
ims = [Image.open(p).convert("RGB") for p in sorted((p for p in S.glob("*.png") if p.stem not in ("sheet", "crop") and (not only or p.stem in only)), key=lambda p: p.stat().st_mtime)]
ims = [i.crop((int(box[0] * i.width), int(box[1] * i.height), int((box[0] + box[2]) * i.width), int((box[1] + box[3]) * i.height))) for i in ims]
n = max(1, min(len(ims), int(1900 // ims[0].width))); w, h = ims[0].size; out = Image.new("RGB", (n * w, -(-len(ims) // n) * h))
for k, i in enumerate(ims): out.paste(i, (k % n * w, k // n * h))
out.save(S / "crop.png"); print(out.size, [p for p in only])
