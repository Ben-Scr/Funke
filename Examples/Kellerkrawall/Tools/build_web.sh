#!/usr/bin/env bash
# Regenerates the assets, stages the content and runs Funke.Platform.Web's builder directly (no editor or CLI needed).
# Usage: Tools/build_web.sh <work dir> [--code-only]
set -euo pipefail
P="$(cd "$(dirname "$0")/.." && pwd)"; R="$(cd "$P/../.." && pwd)"; W="${1:?work dir}"; mkdir -p "$W/out"
if [ "${2:-}" != "--code-only" ]; then for g in gen_meshes gen_audio gen_art gen_scene; do python3 "$P/Tools/$g.py"; done; fi
C="$W/content"; rm -rf "$C"; mkdir -p "$C/Licenses/Funke"
cp "$P/project.json" "$C/"; (cd "$P" && find Assets -type f ! -name '*.cpp' ! -name '*.hpp' -print0 | xargs -0 cp --parents -t "$C")
(cd "$R/Funke-Runtime" && find FunkeAssets -type f ! -path '*/Editor/*' ! -name 'funke-wordmark*' -print0 | xargs -0 cp --parents -t "$C")
cp "$R/LICENSE.txt" "$R/THIRD_PARTY_LICENSES.md" "$C/Licenses/Funke/"
cat > "$W/request.json" <<J
{"protocol":1,"engineRoot":"$R","projectRoot":"$P","projectName":"Kellerkrawall","contentDir":"$C","outputDir":"$W/out","configuration":"Release","appName":"Kellerkrawall","appId":"com.funke.kellerkrawall","version":"1.0.0","entityBits":20,"modules":["Funke.3D"],"moduleRequirementsVersion":2,"scripting":[],"textShaping":false,"nativeScripts":true,"nativeDefines":[${KELLER_DEFINES:-}],"options":{}}
J
python3 "$R/platforms/Funke.Platform.Web/Builder/build.py" build --request "$W/request.json"

# The page around the canvas in the game's language, with a description for search.
python3 - "$W/out/Kellerkrawall/index.html" "$P" <<'PY'
import base64, os, re, shutil, sys
p = sys.argv[1]; s = open(p, encoding="utf-8").read()
def swap(pattern, text):
    global s
    s, n = re.subn(pattern, lambda _: text, s, count=1)
    assert n == 1, pattern
swap(r"(?i)^<!doctype ?html>", "<!DOCTYPE html>")
swap(r"<html lang=en>", "<html lang=de>")
swap(r",viewport-fit=cover", "")
swap(r"</title>", '</title><meta name="claude:search" content="Kellerkrawall ist ein eigenständiges 3D-Kartenspiel im Browser. Drei schräge Helden treten Kellertüren ein, verhauen animierte Monster, ziehen gefundenen Kram an und sammeln acht Sterne. Allein gegen zwei Computergegner oder in Räumen mit bis zu drei Leuten zusammen.">')
swap(r"Loading…", "Der Keller wird aufgeschlossen …")
swap(r"The game has ended. Reload the page to play again.", "Das Spiel ist beendet. Lade die Seite neu, um noch mal zu spielen.")
swap(r"This browser does not support WebGPU. Use a current Chrome, Edge, Safari or Firefox.", "Dieser Browser kann kein WebGPU. Bitte nimm ein aktuelles Chrome, Edge, Safari oder Firefox.")
# Some hosts hand out .data files only as downloads. As a script the assets load everywhere a page can.
data = p.replace("index.html", "index.data")
with open(data, "rb") as f: packed = base64.b64encode(f.read()).decode()
with open(data + ".js", "w") as f:
    f.write("Module.getPreloadedPackage = () => { const text = atob('" + packed + "'), bytes = new Uint8Array(text.length); for (let i = 0; i < text.length; i++) bytes[i] = text.charCodeAt(i); return bytes.buffer; };\n")
os.remove(data)
swap(r"<script async src=index.js></script>", "<script src=index.data.js></script><script src=index.js></script>")
# Rooms: the network layer and its menu, in the game's font.
web, out = os.path.join(sys.argv[2], "Web"), os.path.dirname(p)
for name in ("gpu.js", "net.js", "lobby.js", "direct.js", "vendor/jsQR.js", "vendor/jsQR-LICENSE.txt", "vendor/qrcode.js"): shutil.copy(os.path.join(web, name), out)
with open(os.path.join(sys.argv[2], "Assets/Fonts/LilitaOne-Regular.ttf"), "rb") as f: font = base64.b64encode(f.read()).decode()
swap(r"</head>", "<style>@font-face{font-family:Lilita;src:url(data:font/ttf;base64," + font + ")}</style></head>")
swap(r"<script src=index.data.js>", "<script src=gpu.js></script><script src=direct.js></script><script src=net.js></script><script src=lobby.js></script><script src=index.data.js>")
open(p, "w", encoding="utf-8").write(s)
PY
