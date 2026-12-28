"""Exercise the actual Web development player with optional GPU timestamp queries."""
import argparse
from pathlib import Path

from playwright.sync_api import sync_playwright

from web_device_loss_test import serve_export
from web_smoke_lane import SOFTWARE_ARGS

TRACE = """
window.audit = {requests: [], resolves: 0, maps: 0, errors: [], repeated: 0};
const adapter = GPU.prototype.requestAdapter;
GPU.prototype.requestAdapter = async function (opts) {
    const result = await adapter.call(this, opts);
    if (!result) return result;
    audit.available = result.features.has('timestamp-query');
    if (location.search.includes("unsupported")) {
        const features = new Set(result.features);
        features.delete("timestamp-query");
        Object.defineProperty(result, "features", {value: features});
    }
    return result;
};
const device = GPUAdapter.prototype.requestDevice;
GPUAdapter.prototype.requestDevice = async function (desc) {
    const timing = Array.from(desc.requiredFeatures || []).includes("timestamp-query");
    audit.requests.push(timing);
    if (timing && location.search.includes('denied')) throw new Error('test refusal');
    const d = await device.call(this, desc);
    d.addEventListener("uncapturederror", e => audit.errors.push(e.error.message));
    return d;
};
const resolve = GPUCommandEncoder.prototype.resolveQuerySet;
GPUCommandEncoder.prototype.resolveQuerySet = function (...args) {
    if (args[0].type === 'timestamp') ++audit.resolves;
    return resolve.apply(this, args);
};
const map = GPUBuffer.prototype.mapAsync;
GPUBuffer.prototype.mapAsync = function (...args) {
    if (this.label.startsWith("gpu-timer-readback")) {
        ++audit.maps;
        if (audit.maps === 1 && location.search.includes("map-error"))
            return Promise.reject(new Error("test readback failure"));
    }
    return map.apply(this, args);
};
// Give one real render pass extra work in the timing test only.
const draw = GPURenderPassEncoder.prototype.drawIndirect;
GPURenderPassEncoder.prototype.drawIndirect = function (...args) {
    if (location.search.includes('heavy') && args[0].label === "gpu-particles-draw") {
        for (let i = 0; i < 15; ++i) draw.apply(this, args);
        ++audit.repeated;
    }
    return draw.apply(this, args);
};
"""


def run(browser, url, case):
    page = browser.new_page(viewport={"width": 960, "height": 540})
    messages, errors = [], []
    page.on("pageerror", lambda e: errors.append(str(e)))
    page.on("console", lambda m: messages.append(m.text))
    page.add_init_script(TRACE)
    try:
        page.goto(url + ("" if case == "off" else f"?funkeGpuTiming=1&case={case}"))
        page.locator("#status").filter(has_text="The game has ended").wait_for(timeout=120000)
        page.wait_for_timeout(150)
        audit, timing = page.evaluate("[audit, window.funkeGpuTiming]")
        print(case, audit, timing, flush=True)
        assert not errors and not audit["errors"], (errors, audit)
        assert not any("WebGPU error" in m for m in messages)
        assert sum("GPU timing unavailable" in m for m in messages) == int(case == "map-error" and audit["available"])
        if case == "off":
            assert not timing and audit["requests"] == [False] and not audit["resolves"]
            return
        assert timing["cpu"]["frames"] >= 140 and timing["cpu"]["totalMs"] > 0
        if case == "unsupported" or not audit["available"]:
            assert timing["status"] == "unsupported" and audit["requests"] == [False]
        elif case == "denied":
            assert timing["status"] == "rejected" and audit["requests"] == [True, False]
        elif case == "map-error":
            assert timing["status"] == "readback-error" and 0 < audit["maps"] < 100
            return
        else:
            assert timing["status"] == "enabled" and audit["requests"] == [True]
            assert audit["resolves"] >= audit["maps"] > 0
            passes = timing["passes"]
            assert all(p["count"] >= p["zeros"] >= 0 and p["totalNs"] >= 0 for p in passes.values())
            assert passes["GPU.renderer3d-meshes"]["count"] > 0
            particles = passes["GPU.renderer3d-particles"]
            assert particles["count"] > 0
            if case == "heavy":
                assert audit["repeated"] > 0 and particles["totalNs"] > 0
            return
        assert not timing["passes"] and not audit["maps"] and not audit["resolves"]
    except Exception:
        print(errors, [m[:240] for m in messages if "error" in m.lower() or "tim" in m.lower()][-12:])
        raise
    finally:
        page.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("export", type=Path, help="Native-rendering development export")
    parser.add_argument("--channel", default="chrome")
    parser.add_argument("--software", action="store_true")
    args = parser.parse_args()
    with serve_export(args.export) as url, sync_playwright() as runtime:
        browser = runtime.chromium.launch(channel=args.channel, headless=True, args=SOFTWARE_ARGS if args.software else [])
        for case in ("off", "normal", "unsupported", "denied", "heavy", "map-error"):
            run(browser, url, case)
        browser.close()


if __name__ == "__main__":
    main()
