"""Exercise WebGPU loss, recovery by reload and missing adapters on a local Funke export.

Run with Python Playwright and installed Chrome. Pass a Web output directory containing
index.html. The fixture must stay running and draw continuously until the test stops it.
"""
import argparse
from contextlib import contextmanager
import functools
import http.server
from pathlib import Path
import threading

from playwright.sync_api import sync_playwright


class Server(http.server.ThreadingHTTPServer):
    request_queue_size = 128


class Handler(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def end_headers(self):
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        super().end_headers()


@contextmanager
def serve_export(directory):
    handler = functools.partial(Handler, directory=str(directory.resolve()))
    with Server(("127.0.0.1", 0), handler) as server:
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            yield f"http://127.0.0.1:{server.server_port}/"
        finally:
            server.shutdown()
            thread.join()


PROBE = """
window.probe = { submissions: 0 };
const request = GPUAdapter.prototype.requestDevice;
GPUAdapter.prototype.requestDevice = async function (descriptor) {
    const device = await request.call(this, descriptor);
    probe.device = device;
    probe.adapter = [this.info.vendor, this.info.architecture];
    device.lost.then(info => {
        probe.lossReason = info.reason;
        probe.atLoss = probe.submissions;
    });
    const submit = device.queue.submit.bind(device.queue);
    device.queue.submit = commands => {
        ++probe.submissions;
        submit(commands);
    };
    return device;
};
"""


def check(browser, url):
    page = browser.new_page(viewport={"width": 960, "height": 540})
    page.add_init_script(PROBE)
    page.goto(url)
    page.wait_for_function("probe.submissions >= 30")
    page.wait_for_timeout(1200)
    status = page.locator("#status")
    requested = page.evaluate("() => { probe.device.destroy(); return probe.submissions; }")
    page.wait_for_function("document.querySelector('#status').textContent.includes('Reload')")
    assert status.is_visible() and "graphics device" in status.inner_text(), status.inner_text()
    page.wait_for_timeout(750)
    before, after, reason = page.evaluate("[probe.atLoss, probe.submissions, probe.lossReason]")
    assert reason == "destroyed", reason
    print("Queue submissions at destroy request, loss notification and 750 ms later", requested, before, after)
    assert before == after, f"Queue submissions continued after device loss ({before} to {after})"
    page.reload()
    page.wait_for_function("probe.submissions >= 30")
    page.wait_for_timeout(1200)
    assert not status.text_content().strip(), status.text_content()
    print("Device loss stopped submissions at", after, "and reload resumed rendering on", page.evaluate("probe.adapter"))
    page.close()

    page = browser.new_page()
    page.add_init_script("GPU.prototype.requestAdapter = async () => null")
    page.goto(url)
    page.wait_for_function("document.querySelector('#status').textContent.includes('No WebGPU adapter')")
    assert page.locator("#status").is_visible()
    print("Missing adapter reported on the page")
    page.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("export", type=Path)
    parser.add_argument("--channel", default="chrome")
    args = parser.parse_args()
    if not (args.export / "index.html").is_file():
        parser.error("Choose the directory containing index.html")
    with serve_export(args.export) as url, sync_playwright() as runtime:
        browser = runtime.chromium.launch(channel=args.channel, headless=True)
        check(browser, url)
        browser.close()


if __name__ == "__main__":
    main()
