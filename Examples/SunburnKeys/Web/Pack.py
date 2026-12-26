"""Packs a Web export of the game into a page that can be published where files are limited to 32 MB: python3 Pack.py <export> <page>.

The runtime goes to runtime/, the engine and the game's files become a few gzip files in data/, and index.html, main.js, rooms.js and the pictures come from this folder."""
import gzip
import json
import shutil
import sys
from pathlib import Path

PART = 14 * 1024 * 1024
HERE = Path(__file__).resolve().parent


def main() -> None:
    export, page = Path(sys.argv[1]), Path(sys.argv[2])
    if page.exists() and any(page.iterdir()) and not (page / "data" / "index.json").is_file():
        sys.exit(f"{page} is not empty and not a packed page")
    shutil.rmtree(page, ignore_errors=True)
    (page / "data").mkdir(parents=True)
    (page / "runtime").mkdir()
    for file in sorted((export / "_framework").iterdir()):
        if file.name == "dotnet.native.wasm":
            (page / "data" / "engine.bin").write_bytes(gzip.compress(file.read_bytes(), 9, mtime=0))
        elif file.suffix in (".js", ".wasm", ".json", ".dat"):
            shutil.copy2(file, page / "runtime" / file.name)

    manifest = json.loads((export / "game" / "funke-content.json").read_text(encoding="utf-8"))
    files, parts, chunk = [], [], bytearray()

    def flush() -> None:
        if not chunk:
            return
        name = f"part{len(parts)}.bin"
        (page / "data" / name).write_bytes(gzip.compress(bytes(chunk), 9, mtime=0))
        parts.append({"name": name, "size": len(chunk)})
        chunk.clear()

    for name in manifest["files"]:
        split = manifest.get("chunks", {}).get(name)
        data = b"".join((export / "game" / p).read_bytes() for p in split["parts"]) if split else (export / "game" / name).read_bytes()
        files.append([name, len(data)])
        for at in range(0, len(data), PART):
            piece = data[at:at + PART]
            if len(chunk) + len(piece) > PART:
                flush()
            chunk.extend(piece)
    flush()
    (page / "data" / "index.json").write_text(json.dumps({"size": sum(s for _, s in files), "directories": manifest["directories"], "files": files, "parts": parts}, separators=(",", ":")), encoding="utf-8")
    for file in HERE.iterdir():
        if file.suffix in (".html", ".js", ".ttf", ".png", ".jpg"):
            shutil.copy2(file, page / file.name)
    shutil.copy2(HERE.parent / "Assets" / "Fonts" / "PressStart2P.ttf", page)
    everything = [f for f in page.rglob("*") if f.is_file()]
    largest = max(everything, key=lambda f: f.stat().st_size)
    print(f"{len(everything)} files, {sum(f.stat().st_size for f in everything) / 1e6:.1f} MB, largest {largest.name} {largest.stat().st_size / 1e6:.1f} MB")


main()
