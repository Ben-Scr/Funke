"""Export the native Web scene and check CPU/GPU particles and asynchronous surface picking."""
import argparse
import hashlib
import json
from pathlib import Path

from PIL import Image, ImageChops, ImageStat
from playwright.sync_api import sync_playwright

from web_device_loss_test import serve_export
from web_smoke_lane import Lane, SOFTWARE_ARGS, default_funke

FRAMES = (32, 120, 122, 124, 132, 136)
FOUNTAINS = {"gpu": 348, "cpu": 612}


def check_picks(messages, rejected):
    expected = {16: 1, 40: 1, 60: 0, 81: 0, 97: 1, 132: 1}
    pending, finished = set(), []
    for line in messages:
        if not line.startswith("PICK "):
            continue
        _, request, age, status, candidates, hits, y = line.split()
        request, status = int(request), int(status)
        assert request in expected and 0 < int(age) < 16, line
        if status == 1:  # Pending
            pending.add(request)
            continue
        finished.append(request)
        if rejected:
            assert status == 3 and hits == "0", line
        else:
            assert status == 2 and candidates == "1" and int(hits) == expected[request], line
            if int(hits):
                assert abs(float(y) - 2) < 0.02, line
    assert 16 in pending and finished == list(expected), (pending, finished)
    assert any("missingPickEntry" in m and "Moved.wgsl" in m for m in messages) == rejected


def check_skinning(stats, images):
    # Each region contains one model, separated from the spray and the other silhouettes.
    for frame in FRAMES:
        assert stats["frames"][str(frame)]["renderer3d-morph-skinning/dispatchWorkgroups"] > 0
    change = ImageChops.difference(images[32], images[120])
    for x, name in ((256, "rest"), (406, "scripted"), (554, "saved"), (704, "animated")):
        region = (x - 67, 14, x + 67, 205)
        red_change = ImageStat.Stat(change.crop(region)).mean[0]
        if name in ("rest", "saved"):
            assert red_change == 0, (name, red_change)
        else:
            assert red_change > 4, (name, red_change)
    # The saved blink weight raises the top of the mesh above the rest pose.
    rest = ImageStat.Stat(images[32].crop((224, 30, 288, 55))).mean[0]
    saved = ImageStat.Stat(images[32].crop((522, 30, 586, 55))).mean[0]
    assert saved > rest + 25, (saved, rest)


def measure(image, x):
    # The upper region sees the rising spray against the sky. The base intersects the red wall.
    sky = image.crop((x - 65, 235, x + 65, 345))
    wall = image.crop((x - 40, 420, x + 40, 520))
    return {"skyBlue": ImageStat.Stat(sky).mean[2], "wallGreen": ImageStat.Stat(wall).mean[1]}


def check_particles(messages, stats, images):
    counts = {}
    for line in messages:
        if line.startswith("FOUNTAIN "):
            _, frame, gpu, count, dt = line.split()
            assert abs(float(dt) - 1 / 60) < 0.00001, line
            counts[int(frame), int(gpu)] = int(count)
    for gpu in (0, 1):
        assert counts[32, gpu] == 600, counts
        assert all(counts[f, gpu] == 2360 for f in (120, 124, 132, 136)), counts

    for f in FRAMES:
        calls = stats["frames"][str(f)]
        assert stats["samples"][str(f)] == (4 if f >= 132 else 1), (f, stats["samples"])
        for stage in ("cull", "sort-block", "build"):
            assert calls[f"gpu-particles-{stage}/dispatchWorkgroups"] > 0, (f, calls)
        if f != 120:  # The last simulation step can still be queued on the frame that pauses.
            assert ("gpu-particles-simulate/dispatchWorkgroups" in calls) == (f == 32), (f, calls)
        pipeline = "renderer3d-particle-fx-pipeline" if f in (124, 132) else "renderer3d-particle-pipeline"
        assert calls[pipeline + "/draw"] == calls[pipeline + "/drawIndirect"] == 1, (f, calls)

    paused = ImageChops.difference(images[120], images[122]).crop((0, 230, 960, 540))
    assert not paused.getbbox(), "Paused particles moved"
    pixels = stats["pixels"]
    for side in FOUNTAINS:
        assert pixels[32][side]["skyBlue"] - pixels[120][side]["skyBlue"] > 20, pixels
        for hard, soft in ((122, 124), (136, 132)):
            assert pixels[hard][side]["wallGreen"] - pixels[soft][side]["wallGreen"] > 12, pixels
            assert abs(pixels[hard][side]["skyBlue"] - pixels[soft][side]["skyBlue"]) < 1, pixels
    for f in FRAMES:
        assert abs(pixels[f]["gpu"]["wallGreen"] - pixels[f]["cpu"]["wallGreen"]) < 10, pixels[f]


def run_scene(browser, url, output, rejected, software):
    output.mkdir(parents=True, exist_ok=True)
    page = browser.new_page(viewport={"width": 960, "height": 540}, device_scale_factor=1)
    page.add_init_script(path=Path(__file__).with_name("web_scene_probe.js"))
    messages, errors, images = [], [], {}
    page.on("console", lambda m: messages.append(m.text))
    page.on("pageerror", lambda e: errors.append(str(e)))
    try:
        page.goto(url + ("?reject" if rejected else ""))
        for frame in FRAMES:
            page.wait_for_function("f => scene.paused === f", arg=frame, polling=50, timeout=60000)
            path = output / f"{frame}.png"
            page.screenshot(path=str(path))
            images[frame] = Image.open(path).convert("RGB")
            page.evaluate("scene.paused = 0")
        page.locator("#status").filter(has_text="The game has ended").wait_for(timeout=30000)
        stats = page.evaluate("scene")
        stats["pixels"] = {f: {side: measure(img, x) for side, x in FOUNTAINS.items()} for f, img in images.items()}
        stats["browser"] = browser.version
        stats["viewport"] = page.viewport_size
        stats["pixelRatio"] = page.evaluate("devicePixelRatio")
        stats["errors"].extend(errors)
        (output / "frames.json").write_text(json.dumps(stats, indent=2), encoding="utf-8")
        print(output.name, browser.version, stats["adapter"], stats["pixels"][124], flush=True)
        assert not stats["errors"], stats["errors"]
        unexpected = [m for m in messages if "WebGPU error" in m or
                      ("[error]" in m and not (rejected and "missingPickEntry" in m and "Moved.wgsl" in m))]
        assert not unexpected, unexpected
        if software:
            assert "swiftshader" in str(stats["adapter"]).lower(), stats["adapter"]
        check_picks(messages, rejected)
        check_skinning(stats, images)
        check_particles(messages, stats, images)
    finally:
        (output / "console.log").write_text("\n".join(messages + errors), encoding="utf-8")
        page.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--funke", type=Path, default=default_funke())
    parser.add_argument("--work-dir", type=Path, required=True, help="Fresh build and evidence directory")
    parser.add_argument("--export", type=Path, help="Reuse a native-rendering export containing index.html")
    parser.add_argument("--channel", default="chrome")
    parser.add_argument("--browser-executable", type=Path)
    parser.add_argument("--software", action="store_true")
    parser.add_argument("--browser-arg", action="append", default=[])
    args = parser.parse_args()
    directory = args.export or Lane(args).export("native-rendering").parent
    evidence = args.work_dir / "evidence"
    evidence.mkdir(parents=True, exist_ok=True)
    files = {f.name: hashlib.sha256(f.read_bytes()).hexdigest() for f in directory.glob("index.*")}
    (evidence / "hashes.json").write_text(json.dumps(files, indent=2), encoding="utf-8")
    flags = (SOFTWARE_ARGS if args.software else []) + args.browser_arg
    with serve_export(directory) as url, sync_playwright() as runtime:
        browser = runtime.chromium.launch(channel=None if args.browser_executable else args.channel,
                                          executable_path=args.browser_executable, headless=True, args=flags)
        run_scene(browser, url, evidence / "valid", False, args.software)
        run_scene(browser, url, evidence / "rejected", True, args.software)
        browser.close()


if __name__ == "__main__":
    main()
