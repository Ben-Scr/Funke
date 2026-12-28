"""Compare repeatable Web exports across browsers. Save captures, GPU evidence and amplified RGB differences."""
import argparse
import hashlib
import json
from pathlib import Path

from PIL import Image, ImageChops, ImageFilter, ImageStat
from playwright.sync_api import sync_playwright

from web_device_loss_test import serve_export
from web_scene_test import FRAMES, run_scene
from web_smoke_lane import Lane, SOFTWARE_ARGS, default_funke

STATIC = ("Compute", "Sprite", "Sky", "Glass", "Glass-msaa", "Water", "Water-msaa", "Water-invalid", "Water-missing")
PROBES = "Assets/Scenes/Water.lightprobes"

TRACE = """
window.audit = {passes: {}, dispatches: {}, errors: [], msaa: false};
const request = GPUAdapter.prototype.requestDevice;
GPUAdapter.prototype.requestDevice = async function (desc) {
    const device = await request.call(this, desc);
    audit.adapter = [this.info.vendor, this.info.architecture];
    audit.fallback = this.info.isFallbackAdapter;
    device.addEventListener("uncapturederror", e => audit.errors.push(e.error.message));
    return device;
};
const multisampled = new WeakSet();
const createView = GPUTexture.prototype.createView;
GPUTexture.prototype.createView = function (...args) {
    const view = createView.apply(this, args);
    if (this.sampleCount === 4) multisampled.add(view);
    return view;
};
const begin = GPUCommandEncoder.prototype.beginRenderPass;
GPUCommandEncoder.prototype.beginRenderPass = function (desc) {
    const name = desc.label || "(unlabeled)";
    if (name === "renderer3d-meshes" && multisampled.has(desc.colorAttachments[0].view))
        audit.msaa = true;
    audit.passes[name] = (audit.passes[name] || 0) + 1;
    return begin.call(this, desc);
};
const bind = GPUComputePassEncoder.prototype.setPipeline;
const pipelines = new WeakMap();
GPUComputePassEncoder.prototype.setPipeline = function (pipeline) {
    pipelines.set(this, pipeline.label);
    return bind.call(this, pipeline);
};
const dispatch = GPUComputePassEncoder.prototype.dispatchWorkgroups;
GPUComputePassEncoder.prototype.dispatchWorkgroups = function (...args) {
    const name = pipelines.get(this);
    audit.dispatches[name] = (audit.dispatches[name] || 0) + 1;
    return dispatch.apply(this, args);
};
"""

def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")


def compare(reference, candidate, dest, mode):
    a, b = [Image.open(path).convert("RGB") for path in (reference, candidate)]
    if a.size != b.size:
        raise ValueError(f"{candidate}: {b.size} differs from {a.size}")
    diff = ImageChops.difference(a, b)
    dest.parent.mkdir(parents=True, exist_ok=True)
    diff.point(lambda v: min(255, v * 8)).save(dest)
    if not diff.getbbox():
        return dict(passed=True, mode=mode, meanAbsoluteError=0, aboveFive=0, maxDelta=0, outsideRange=0, maxOutside=0)
    r, g, blue = diff.split()
    peak = ImageChops.lighter(ImageChops.lighter(r, g), blue)
    changed = sum(peak.histogram()[6:])
    # Count both isolated edge changes and colors unseen in the surrounding reference pixels.
    outside = ImageChops.lighter(ImageChops.subtract(b, a.filter(ImageFilter.MaxFilter(5))),
                                 ImageChops.subtract(a.filter(ImageFilter.MinFilter(5)), b))
    r, g, blue = outside.split()
    excess = ImageChops.lighter(ImageChops.lighter(r, g), blue)
    outliers = sum(excess.histogram()[5:])
    maximum = excess.getextrema()[1]
    mae = sum(ImageStat.Stat(diff).mean) / 3
    # A probe bake comes from a different GPU. Allow one 8-bit rounding step, never a displaced edge.
    if mode in ("exact", "bake"):
        passed = peak.getextrema()[1] <= (1 if mode == "bake" else 0)
    else:
        # MSAA changes subpixel coverage along more edges than single sampling.
        fraction = 0.0015 if mode == "msaa" else 0.0005
        passed = (mae <= 0.2 and changed <= a.width * a.height * fraction
                  and outliers <= 8 and maximum <= 36)
    return dict(passed=bool(passed), mode=mode, meanAbsoluteError=mae, aboveFive=changed,
                maxDelta=peak.getextrema()[1], outsideRange=outliers, maxOutside=maximum)


def overrides(game, case):
    # Mutate only responses. The same bytes on disk serve every browser.
    manifest = json.loads((game / "funke-content.json").read_bytes())
    files, sizes = manifest["files"], manifest["fileSizes"]
    assert PROBES in files and sizes[files.index(PROBES)] == (game / PROBES).stat().st_size
    project = json.loads((game / "project.json").read_bytes())
    scene = "SampleScene" if case == "Compute" else case.split("-")[0]
    project["startupScene"] = scene
    project["buildScenes"].remove(scene)
    project["buildScenes"].insert(0, scene)
    project.setdefault("graphics", {})["antiAliasing"] = "MSAA4x" if case.endswith("-msaa") else "Off"
    changes = {"project.json": json.dumps(project).encode()}
    if case == "Water-missing":
        sizes.pop(files.index(PROBES))
        files.remove(PROBES)
    if case == "Water-invalid":
        changes[PROBES] = b"xxxx" + (game / PROBES).read_bytes()[4:]
    for name, body in changes.items():
        sizes[files.index(name)] = len(body)
    changes["funke-content.json"] = json.dumps(manifest).encode()
    return changes


def check_scene(case, audit, image):
    def color(x, y, expected, tolerance=6):
        actual = image.getpixel((x, y))
        assert max(abs(a - b) for a, b in zip(actual, expected)) <= tolerance, (case, actual, expected)

    calls = audit["passes"]
    if case == "Compute":
        color(384, 270, (255, 0, 0))
        color(576, 270, (0, 255, 0))
        assert audit["dispatches"]["compute-shader"] == 2
    elif case == "Sprite":
        color(320, 270, (255, 0, 255))
        color(640, 270, (0, 255, 255))
    elif case == "Sky":
        color(50, 35, (0, 255, 255))
    elif case.startswith("Glass"):
        color(480, 270, (129, 5, 130))
        assert calls["renderer3d-oit-composite"] > 0
    else:
        color(480, 270, (118, 148, 186), 20)
        assert calls["renderer3d-reflection-meshes"] and calls["renderer3d-scene-input-surfaces"]
        live = case in ("Water-invalid", "Water-missing")
        for stage in ("distance", "color"):
            assert calls.get("renderer3d-light-probe-" + stage, 0) == (576 if live else 0)
        assert audit["dispatches"].get("renderer3d-light-probe-filter", 0) == (40 if live else 0)
    assert audit["msaa"] == case.endswith("-msaa"), (case, audit)

def capture(browser, url, directory, case, out):
    page = browser.new_page(viewport={"width": 960, "height": 540}, device_scale_factor=1)
    page.add_init_script(TRACE)
    errors = []
    page.on("pageerror", lambda e: errors.append(str(e)))
    page.on("console", lambda m: errors.append(m.text) if "WebGPU error" in m.text or "[error]" in m.text else None)
    changes = overrides(directory / "game", case)

    def replace(route):
        path = route.request.url.removeprefix(url + "game/")
        route.fulfill(body=changes[path], content_type="application/octet-stream")

    for path in changes:
        page.route("**/game/" + path, replace)
    try:
        page.goto(url)
        # Let the final live probe filters and any asynchronous pipeline creation settle.
        count = 80 if case in ("Water-missing", "Water-invalid") else 35
        label = "renderer2d-sprites" if case == "Sprite" else "renderer3d-meshes"
        page.wait_for_function("([key,n]) => audit.passes[key] >= n", arg=[label, count], timeout=90000)
        page.wait_for_function("n => new Promise(resolve => {const step=()=> --n ? requestAnimationFrame(step) : resolve(true); step()})",
                               arg=6)
        image = out / (case + ".png")
        page.screenshot(path=str(image))
        audit = page.evaluate("audit")
        audit["browser"] = browser.version
        audit["viewport"] = page.viewport_size
        audit["pixelRatio"] = page.evaluate("devicePixelRatio")
        audit["errors"].extend(errors)
        write(out / (case + ".json"), audit)
        print(out.name, case, audit["adapter"], audit["errors"][:2], flush=True)
        assert not audit["errors"], audit["errors"]
        check_scene(case, audit, Image.open(image).convert("RGB"))
    except Exception:
        print(case, errors[:4], flush=True)
        raise
    finally:
        page.close()


def check_adapter(browser, url, out):
    page = browser.new_page()
    try:
        page.goto(url + "game/project.json")
        info = page.evaluate("""async () => {
            if (!navigator.gpu) return {error: "WebGPU unavailable"};
            const adapter = await navigator.gpu.requestAdapter({powerPreference: "high-performance"});
            if (!adapter) return {error: "No WebGPU adapter"};
            const { vendor, architecture, isFallbackAdapter } = adapter.info;
            return {vendor, architecture, isFallbackAdapter};
        }""")
        write(out / "adapter.json", dict(browser=browser.version, **info))
        if "error" in info:
            raise RuntimeError(f"{out.name}: {info['error']}")
    finally:
        page.close()


def run_browser(runtime, target, out, static, native):
    software = target == "swiftshader"
    if target in ("firefox", "webkit"):
        browser = getattr(runtime, target).launch(headless=True)
    else:
        browser = runtime.chromium.launch(channel="chrome" if software else target, headless=True,
                                          args=SOFTWARE_ARGS if software else [])
    try:
        with serve_export(static) as url:
            check_adapter(browser, url, out)
            for case in STATIC:
                capture(browser, url, static, case, out)
        with serve_export(native) as url:
            run_scene(browser, url, out / "animated", False, software)
    finally:
        browser.close()


def compare_runs(out, targets):
    results = {}
    primary = targets[0]
    for target in targets:
        folder = out / target
        for variation in ("Water-invalid", "Water-missing"):
            results[f"{target}/{variation}-recovery"] = compare(
                folder / "Water.png", folder / (variation + ".png"), out / "diff" / target / (variation + "-recovery.png"), "bake")
        results[f"{target}/live-probes"] = compare(folder / "Water-missing.png", folder / "Water-invalid.png",
                                                    out / "diff" / target / "live-probes.png", "exact")
        if target == primary:
            continue
        for case in (*STATIC, *(f"animated/{f}" for f in FRAMES)):
            path = case + ".png"
            meta = "animated/frames.json" if case.startswith("animated/") else case + ".json"
            ref, other = (json.loads((out / t / meta).read_text(encoding="utf-8")) for t in (primary, target))
            assert ref["viewport"] == other["viewport"] and ref["pixelRatio"] == other["pixelRatio"]
            strict = ref["adapter"] == other["adapter"] and {primary, target} <= {"chrome", "msedge"}
            msaa = case.endswith("-msaa") or case in ("animated/132", "animated/136")
            mode = "exact" if strict else ("msaa" if msaa else "single")
            results[f"{target}/{case}"] = compare(out / primary / path, folder / path, out / "diff" / target / path, mode)
    write(out / "comparison.json", {"reference": primary, "results": results})
    failures = {name: row for name, row in results.items() if not row["passed"]}
    print(f"{len(results)} image comparisons, {len(failures)} failures")
    if failures:
        raise RuntimeError(f"Image comparisons failed: {failures}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--funke", type=Path, default=default_funke())
    parser.add_argument("--work-dir", type=Path, required=True, help="Fresh build and evidence folder")
    parser.add_argument("--targets", nargs="+", default=["chrome", "msedge", "swiftshader"],
                        choices=["chrome", "msedge", "swiftshader", "firefox", "webkit"])
    parser.add_argument("--static-export", type=Path)
    parser.add_argument("--native-export", type=Path)
    args = parser.parse_args()
    if len(set(args.targets)) < 2 or len(set(args.targets)) != len(args.targets):
        parser.error("Choose at least two distinct targets")
    lane = Lane(args)
    static = args.static_export or lane.export("comparison").parent
    native = args.native_export or lane.export("native-rendering").parent
    out = args.work_dir / "evidence"
    for name, directory in (("static", static), ("native", native)):
        hashes = {f.relative_to(directory).as_posix(): hashlib.sha256(f.read_bytes()).hexdigest()
                  for f in sorted(directory.rglob("*")) if f.is_file()}
        write(out / (name + "-hashes.json"), hashes)
    with sync_playwright() as runtime:
        for target in args.targets:
            run_browser(runtime, target, out / target, static, native)
    compare_runs(out, args.targets)


if __name__ == "__main__":
    main()
