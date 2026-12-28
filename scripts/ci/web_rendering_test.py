"""Check Web compute output, dispatch limits and audio shutdown using Playwright and Pillow."""
import argparse
from io import BytesIO
from pathlib import Path
import tempfile

from PIL import Image
from playwright.sync_api import sync_playwright

from web_device_loss_test import serve_export
from web_smoke_lane import Lane, SOFTWARE_ARGS, default_funke


PROBE = """
window.probe = { dispatches: 0, submissions: 0, errors: [], audio: [] };
const request = GPUAdapter.prototype.requestDevice;
GPUAdapter.prototype.requestDevice = async function (descriptor) {
    const device = await request.call(this, descriptor);
    probe.adapter = [this.info.vendor, this.info.architecture];
    device.addEventListener('uncapturederror', e => probe.errors.push(e.error.message));
    return device;
};
for (const [type, name, counter] of [[GPUComputePassEncoder, 'dispatchWorkgroups', 'dispatches'],
                                     [GPUQueue, 'submit', 'submissions']]) {
    const original = type.prototype[name];
    type.prototype[name] = function (...args) {
        ++probe[counter];
        return original.apply(this, args);
    };
}
const outputs = new WeakSet();
const resume = AudioContext.prototype.resume;
AudioContext.prototype.resume = function () {
    outputs.add(this);
    return resume.call(this);
};
const close = AudioContext.prototype.close;
AudioContext.prototype.close = function () {
    if (outputs.has(this)) probe.audio.push(this.state);
    return close.call(this);
};
window.addEventListener('unhandledrejection', e => probe.errors.push(String(e.reason)));
"""

# Preserve the byte count declared in the export manifest.
INVALID = {
    "buffers": (b"// reserved space for the ninth binding", b"// @property buffer item8 vec4<f32>", "found 9"),
    "threads": (b"workgroup_size(256", b"workgroup_size(257", "exceeds the limit"),
}


def check(browser, url, click=False, invalid=None):
    page = browser.new_page(viewport={"width": 960, "height": 540})
    messages, errors = [], []
    page.on("pageerror", lambda exc: errors.append(str(exc)))
    page.on("console", lambda msg: messages.append(msg.text))
    page.add_init_script(PROBE)
    if invalid:
        old, new, diagnostic = INVALID[invalid]

        def replace_shader(route):
            response = route.fetch()
            source = response.body()
            assert old in source and len(new) <= len(old)
            route.fulfill(response=response, body=source.replace(old, new.ljust(len(old))))

        page.route("**/Limits.wgsl", replace_shader)
    try:
        with page.expect_console_message(predicate=lambda msg: "WEBRENDER ready" in msg.text, timeout=60000):
            page.goto(url)
        if click:
            page.mouse.click(220, 180)
        image = Image.open(BytesIO(page.screenshot())).convert("RGB")
        left, right = (image.getpixel((x, 270)) for x in (384, 576))
        # Evaluating JavaScript before shutdown can grant user activation and hide an autoplay failure.
        page.locator("#status").filter(has_text="The game has ended").wait_for(timeout=60000)
        data = page.evaluate("window.probe")
        page.wait_for_timeout(350)
        final = page.evaluate("window.probe")
        assert final["submissions"] == data["submissions"] > 0
        assert not errors and not final["errors"], (errors, final)
        assert not any("Funke could not resume audio" in line or "WebGPU error" in line for line in messages)
        assert final["audio"] == ["running" if click else "suspended"], final
        assert any("WEBRENDER pattern=True" in line for line in messages)
        assert any(f"WEBRENDER limits={not invalid}" in line for line in messages)
        if invalid:
            assert any("Limits.wgsl" in line and diagnostic in line for line in messages)
        assert final["dispatches"] == (1 if invalid else 2), final
        assert left[0] > 180 and max(left[1:]) < 50 and right[1] > 180 and max(right[::2]) < 50, (left, right)
        print(invalid or "valid", final, left, right, flush=True)
    except Exception:
        print(errors, [m[:400] for m in messages if "WEBRENDER" in m or "error" in m.lower() or "wgsl" in m])
        raise
    finally:
        page.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--funke", type=Path, default=default_funke())
    parser.add_argument("--export", type=Path, help="Reuse a rendering fixture directory containing index.html")
    parser.add_argument("--channel", default="chrome")
    parser.add_argument("--software", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="funke-rendering-") as work:
        args.work_dir = Path(work)
        directory = args.export or Lane(args).export("rendering").parent
        flags = ["--autoplay-policy=document-user-activation-required"]
        if args.software:
            flags.extend(SOFTWARE_ARGS)
        with serve_export(directory) as url, sync_playwright() as runtime:
            browser = runtime.chromium.launch(channel=args.channel, headless=True, args=flags)
            print(args.channel, browser.version)
            check(browser, url)
            check(browser, url, click=True)
            for case in INVALID:
                check(browser, url, invalid=case)
            browser.close()


if __name__ == "__main__":
    main()
