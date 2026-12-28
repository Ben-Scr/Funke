"""Run the Web player JS against Chrome's HTML video decoder and WebGPU (requires Playwright and Chrome)."""
import base64
import re
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]


def main():
    from playwright.sync_api import sync_playwright

    source = (ROOT / "Funke-Engine/src/Video/VideoPlayersWeb.cpp").read_text(encoding="utf-8")
    clip = (ROOT / "Tests/Funke-Engine-Tests/fixtures/video/seek-colors.mp4").read_bytes()
    # Use the actual EM_JS bodies. Supply the Emscripten heap and object handles for this clip.
    functions = []
    for name in ("Open", "Seek", "Upload", "Close"):
        signature = re.search(r"EM_JS\(\w+, FunkeWeb_Video" + name + r", \((.*?)\), \{(.*?)\n\}\);", source, re.S)
        args = ", ".join(arg.split()[-1] for arg in signature[1].split(","))
        functions.append(f"function {name}({args}) {{{signature[2]}\n}}")
    with tempfile.TemporaryDirectory() as work, sync_playwright() as runtime:
        path = Path(work) / "probe.html"
        path.write_text("<!doctype html><title>Video seek readback</title>", encoding="utf-8")
        browser = runtime.chromium.launch(channel="chrome", headless=True)
        page = browser.new_page()
        page.goto(path.as_uri())
        result = page.evaluate("""async data => {
            const Module = {}, UTF8ToString = () => 'video/mp4';
            const HEAPU8 = Uint8Array.from(atob(data), c => c.charCodeAt(0));
            const WebGPU = { getJsObject: value => value };
            """ + "\n".join(functions) + """
            const adapter = await navigator.gpu.requestAdapter();
            if (!adapter) throw Error("No WebGPU adapter");
            const device = await adapter.requestDevice();
            const texture = device.createTexture({size: [64,48], format: 'rgba8unorm',
                usage: GPUTextureUsage.RENDER_ATTACHMENT | GPUTextureUsage.COPY_DST | GPUTextureUsage.COPY_SRC});
            const id = Open(0, HEAPU8.length, 0), el = Module.funkeVideos.map.get(id).el;
            const upload = () => Upload(id, device, texture, 64, 48);
            const colors = [];
            for (const targets of [[], [0.65], [0.1,0.7,0.15], [0.95], [0], [0]]) {
                for (const time of targets) Seek(id, time);
                if (el.seeking && upload()) throw Error("Published during seek");
                const until = performance.now() + 5000;
                while (!upload()) {
                    if (performance.now() > until || el.error) throw Error(el.error?.message || "Upload timeout");
                    await new Promise(resolve => setTimeout(resolve, 10));
                }
                const buffer = device.createBuffer({size: 4, usage: GPUBufferUsage.MAP_READ | GPUBufferUsage.COPY_DST});
                const commands = device.createCommandEncoder();
                commands.copyTextureToBuffer({texture, origin: [32,24]}, {buffer}, [1,1]);
                device.queue.submit([commands.finish()]);
                await buffer.mapAsync(GPUMapMode.READ);
                const [r,g,b] = new Uint8Array(buffer.getMappedRange());
                colors.push(r > 200 && b < 60 ? 'red' : b > 200 && r < 60 ? 'blue' : [r,g,b]);
                buffer.destroy();
            }
            Close(id);
            device.destroy();
            return colors;
        }""", base64.b64encode(clip).decode("ascii"))
        browser.close()
        if result != ["red", "blue", "red", "blue", "red", "red"]:
            raise AssertionError(result)
        print("Web video texture readback", result)


if __name__ == "__main__":
    main()
