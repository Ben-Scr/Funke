"""Time actual rendering callbacks in single-threaded Web exports on localhost."""
import argparse
from contextlib import contextmanager
import functools
import http.server
import json
from pathlib import Path
import platform
import threading

from playwright.sync_api import sync_playwright

from compare import pairs, record, sha, summarize, validate_image
from scenes import CASES, W, H
from workloads import counts

STATIC = [c for c in CASES if not c.startswith("fall")]
# Use wall time at callback entry. Ignore callbacks without rendering, including Playwright's own.
PROBE = """
window.bench = {active:false, times:[], outside:0, seen:0};
let callback = null;
const raf = window.requestAnimationFrame.bind(window);
window.requestAnimationFrame = fn => raf(t => {
    callback = {time:performance.now(), drawn:false};
    try { return fn(t); }
    finally {
        if (callback.drawn && bench.active) bench.times.push(callback.time);
        callback = null;
    }
});
function watch(proto, key) {
    const original = proto[key];
    proto[key] = function(...args) {
        if (this.canvas?.width === 1280 && this.canvas.height === 720) {
            bench.seen++;
            if (callback) callback.drawn = true;
            else if (bench.active) bench.outside++;
        }
        return original.apply(this,args);
    };
}
"""
GODOT = """<!doctype html><style>body{margin:0;background:black}canvas{outline:none}</style>
<canvas id="canvas" width="1280" height="720"></canvas><script src="godot.js"></script>
<script>
const engine=new Engine({executable:"godot",mainPack:"godot.pck",
    canvas:document.getElementById("canvas"),canvasResizePolicy:0,args:["--","CASE"]});
engine.startGame().catch(console.error);
</script>"""
BOOT = """const path='/game/project.json';const fs=Module.FS||FS;
let project=JSON.parse(fs.readFile(path,{encoding:'utf8'}));
project.startupScene='CASE';fs.writeFile(path,JSON.stringify(project));"""


class Handler(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass


@contextmanager
def serve(root):
    handler = functools.partial(Handler, directory=str(root))
    with http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler) as server:
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        try:
            yield f"http://127.0.0.1:{server.server_port}/index.html"
        finally:
            server.shutdown()
            worker.join()


def capture_pose(page, case, folder):
    # Web playback follows wall time. Check both endpoints after the timed callbacks.
    waiting = {1: "full.png", 225: "frame.png"}
    for _ in range(24):
        sample = folder / "sample.png"
        page.screenshot(path=sample)
        for frame in list(waiting):
            try:
                validate_image(sample, case, frame)
            except ValueError:
                continue
            sample.replace(folder / waiting.pop(frame))
            break
        if not waiting:
            return
        page.wait_for_timeout(55)
    raise ValueError(f"Missing animation poses {waiting} in {folder}")


def measure(args, browser, url, case, engine, folder):
    folder.mkdir()
    page = browser.new_page(viewport=dict(width=W, height=H), device_scale_factor=1)
    if engine == "funke":
        document = (args.funke / "index.html").read_text(encoding="utf-8")
        token = "globalThis.funkeInstallAssets"
        if document.count(token) != 1:
            raise ValueError("Unexpected Funke web bootstrap")
        document = document.replace(token, BOOT.replace("CASE", case) + token)
        hook = 'watch(GPUCanvasContext.prototype,"getCurrentTexture");'
        ready = "Loaded scene: " + case
    else:
        document = GODOT.replace("CASE", case)
        hook = 'watch(WebGL2RenderingContext.prototype,"clear");'
        ready = f"BENCH_READY res://{case}.tscn {counts(case)[0]}"
    messages = []
    errors = []
    page.add_init_script(PROBE + hook)
    page.on("console", lambda m: messages.append(m.text))
    page.on("pageerror", lambda e: errors.append(str(e)))
    page.route("**/index.html", lambda r: r.fulfill(content_type="text/html", body=document))
    try:
        with page.expect_console_message(predicate=lambda m: ready == m.text.strip().split("] ")[-1],
                                         timeout=30000):
            page.goto(url)
        page.evaluate("bench.active=true")
        n = args.warmup + args.frames + 1
        page.wait_for_function(f"bench.times.length >= {n}", timeout=60000, polling=200)
        result = page.evaluate("""() => {
            bench.active=false;
            const c=document.querySelector('canvas'), gl=c.getContext('webgl2');
            const ext=gl?.getExtension('WEBGL_debug_renderer_info');
            return {times:bench.times, outside:bench.outside, size:[c.width,c.height],
                    gl:ext ? gl.getParameter(ext.UNMASKED_RENDERER_WEBGL) : null};
        }""")
        if result["outside"] or result["size"] != [W,H] or bool(result["gl"]) != (engine == "godot"):
            raise ValueError(f"Unexpected render path in {folder}")
        if engine == "godot":
            adapter = result["gl"]
        else:
            adapter = page.evaluate("""async() => {
                const a=await navigator.gpu.requestAdapter();
                return [a.info.vendor,a.info.architecture,a.info.description].join(' ').trim();
            }""")
        if engine == "funke" and not any("backend=WebGPU" in line and "backbuffer=1280x720" in line for line in messages):
            raise ValueError(f"Missing WebGPU backbuffer in {folder}")
        if not adapter or any(s in adapter.lower() for s in ("swiftshader","software","llvmpipe")):
            raise ValueError(f"Unexpected adapter {adapter}")
        image = folder / "frame.png"
        if case.startswith("animation"):
            capture_pose(page, case, folder)
        else:
            page.screenshot(path=image)
        shift = validate_image(image, case)
        if errors or any("[error]" in line.lower() or "ERROR:" in line for line in messages):
            raise ValueError(f"Browser errors in {folder}")
        times = result["times"][args.warmup:n]
        return [round(b-a, 6) for a,b in zip(times,times[1:])], image, shift, adapter
    finally:
        state = page.evaluate("({n:bench.times.length,outside:bench.outside,seen:bench.seen})")
        (folder / "console.log").write_text("\n".join(messages+errors+[str(state)]), encoding="utf-8")
        page.close()


def main():
    parser = argparse.ArgumentParser()
    for arg in ("funke","godot","output"):
        parser.add_argument(arg, type=lambda s: Path(s).resolve())
    parser.add_argument("--cases", nargs="+", choices=STATIC+["lighting-1000","city-11520","animation-1000"], default=STATIC)
    parser.add_argument("--repeats", type=int, default=5)
    parser.add_argument("--frames", type=int, default=180)
    parser.add_argument("--warmup", type=int, default=40)
    args = parser.parse_args()
    if args.repeats < 1 or args.frames < 1 or args.warmup < 1:
        parser.error("Use positive counts")
    args.output.mkdir(parents=True, exist_ok=False)
    results = []
    with serve(args.funke) as f, serve(args.godot) as g, sync_playwright() as pw:
        browser = pw.chromium.launch(channel="chrome", headless=True,
                                     args=["--enable-unsafe-webgpu", "--ignore-gpu-blocklist"])
        files = [p for d in (args.funke,args.godot) for p in d.iterdir() if p.is_file()]
        info = dict(platform=platform.platform(), chrome=browser.version, warmup=args.warmup,
                    frames=args.frames, repeats=args.repeats, sha256={p.name: sha(p) for p in files})
        (args.output / "metadata.json").write_text(json.dumps(info, indent=2) + "\n")
        for i, case, engine in pairs(args.cases, args.repeats):
            folder = args.output / f"{i}-{case}-{engine}"
            samples, path, shift, adapter = measure(args,browser,f if engine=="funke" else g,case,engine,folder)
            record(args.output,results,i,case,engine,samples,path,shift,gpu=adapter)
        browser.close()
    summarize(args.output, results, args.cases, args.repeats)


if __name__ == "__main__":
    main()
