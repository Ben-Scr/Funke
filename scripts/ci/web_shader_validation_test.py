"""Inject a single broken shader into a running Web export. Requires Playwright and Pillow.

Choose a shader used on the opening screen. Leave an unrelated visible object in the scene.
The control must create a pipeline for the named shader. Both failure runs must keep drawing.
"""
import argparse
from io import BytesIO
import json
from pathlib import Path

from PIL import Image
from playwright.sync_api import sync_playwright

from web_device_loss_test import serve_export


PROBE = """
({shader, fault}) => {
    const probe = window.probe = {modules: 0, pipelines: 0, submissions: 0, scene: false, errors: []};
    const matches = label => label && label.replaceAll('\\\\', '/').endsWith(shader);
    const hook = (prototype, method, before) => {
        const original = prototype[method];
        prototype[method] = function (arg, ...rest) {
            return original.call(this, before(arg) ?? arg, ...rest);
        };
    };
    hook(GPUDevice.prototype, 'createShaderModule', descriptor => {
        if (!matches(descriptor.label)) return;
        ++probe.modules;
        if (fault === 'module') return {...descriptor, code: descriptor.code + '\\nfn brokenProbe() { missingProbeFunction(); }'};
    });
    for (const [method, stage] of [['createRenderPipeline', 'vertex'], ['createComputePipeline', 'compute']]) {
        hook(GPUDevice.prototype, method, descriptor => {
            if (!matches(descriptor[stage].module.label)) return;
            ++probe.pipelines;
            if (fault === 'pipeline') return {...descriptor, [stage]: {...descriptor[stage], entryPoint: 'missingProbeEntry'}};
        });
    }
    hook(GPUQueue.prototype, 'submit', () => { ++probe.submissions; });
    hook(GPUCommandEncoder.prototype, 'beginRenderPass', descriptor => {
        if (/^(renderer2d|renderer3d|guirenderer)-/.test(descriptor.label)) probe.scene = true;
    });
    const request = GPUAdapter.prototype.requestDevice;
    GPUAdapter.prototype.requestDevice = async function (descriptor) {
        const device = await request.call(this, descriptor);
        device.addEventListener('uncapturederror', event => probe.errors.push(event.error.message));
        return device;
    };
}
"""


def check(browser, url, shader, fault):
    page = browser.new_page(viewport={"width": 960, "height": 540})
    messages = []
    errors = []
    page.on("console", lambda message: messages.append(message.text))
    page.on("pageerror", lambda error: errors.append(str(error)))
    options = json.dumps({"shader": shader, "fault": fault})
    page.add_init_script(f"({PROBE})({options})")
    page.goto(url)
    page.wait_for_function("probe.modules > 0 && probe.scene")
    if fault != "module":
        page.wait_for_function("probe.pipelines > 0")
    first = page.evaluate("probe.submissions")
    page.wait_for_function("first => probe.submissions >= first + 60", arg=first)
    image = Image.open(BytesIO(page.screenshot())).convert("RGB")
    stats = page.evaluate("probe")
    page.close()
    assert not errors and not stats["errors"], (errors, stats)
    assert not any("Invalid CommandBuffer" in m or "WebGPU error" in m for m in messages), messages[-10:]
    assert any(low != high for low, high in image.getextrema()), "The entire frame is a single color"
    if fault == "module":
        assert stats["pipelines"] == 0, stats
    else:
        assert stats["pipelines"] > 0, stats
    if fault:
        marker = "missingProbeEntry" if fault == "pipeline" else "missingProbeFunction"
        reports = [m for m in messages if shader in m and marker in m]
        assert reports and len(reports) <= max(1, stats["pipelines"]), reports
    print(shader, fault or "control", stats)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("export", type=Path)
    parser.add_argument("shader", nargs="+", help="Shader file name or label suffix, e.g. Water.wgsl")
    parser.add_argument("--channel", default="chrome")
    args = parser.parse_args()
    if not (args.export / "index.html").is_file():
        parser.error("Choose the directory containing index.html")
    with serve_export(args.export) as url, sync_playwright() as runtime:
        browser = runtime.chromium.launch(channel=args.channel, headless=True)
        for shader in args.shader:
            for fault in ("", "module", "pipeline"):
                check(browser, url, shader, fault)
        browser.close()


if __name__ == "__main__":
    main()
