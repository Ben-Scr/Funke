const fs = require('node:fs');
const path = require('node:path');

async function main() {
  let input = '';
  for await (const chunk of process.stdin) input += chunk;
  const options = JSON.parse(input);
  let playwright;
  try { playwright = require('playwright'); }
  catch { playwright = require('playwright-core'); }
  const messages = [];
  const errors = [];
  // Milliseconds from navigation start to the first console line containing each marker (QAL-021 cold start).
  const markerSeenMs = {};
  let navigationStart = 0;
  let browser;
  let page;
  try {
    browser = await playwright.chromium.launch({
      headless: !options.headed,
      executablePath: options.executable || undefined,
      channel: options.channel || undefined,
      args: options.browserArgs,
    });
    fs.writeFileSync(path.join(options.output, 'runtime.json'), JSON.stringify({
      node: process.version, browser: browser.version(), channel: options.channel,
      executable: options.executable, arguments: options.browserArgs,
    }, null, 2));
    page = await browser.newPage({ viewport: { width: options.width, height: options.height } });
    await page.route('**/favicon.ico', route => route.fulfill({ status: 204 }));
    // Errors a test provokes on purpose (--allow-error) stay in the log but do not fail the run.
    const allowed = text => (options.allowErrors || []).some(part => text.includes(part));
    page.on('console', message => {
      const expected = message.type() === 'error' && allowed(message.text());
      messages.push(`[${expected ? 'expected-error' : message.type()}] ${expected ? message.text().replace(/\[(error|critical)\]/gi, '[expected]') : message.text()}`);
      if (message.type() === 'error' && !expected) errors.push(message.text());
      for (const marker of options.markers)
        if (!(marker in markerSeenMs) && message.text().includes(marker)) markerSeenMs[marker] = Date.now() - navigationStart;
    });
    page.on('pageerror', error => errors.push(error.message));
    page.on('crash', () => errors.push('Browser renderer crashed.'));
    page.on('response', response => {
      if (response.status() >= 400 && !new URL(response.url()).pathname.endsWith('/favicon.ico'))
        errors.push(`HTTP ${response.status()}: ${response.url()}`);
    });
    navigationStart = Date.now();
    await page.goto(options.url, { waitUntil: 'domcontentloaded', timeout: options.timeout * 1000 });
    // Recorded so a pass on SwiftShader/WARP is labelled software, never taken as hardware GPU evidence.
    const adapter = await page.evaluate(async () => {
      const found = navigator.gpu && await navigator.gpu.requestAdapter();
      if (!found) return null;
      const info = found.info || {};
      return { vendor: info.vendor || '', architecture: info.architecture || '', device: info.device || '',
               description: info.description || '', isFallbackAdapter: info.isFallbackAdapter === true };
    });
    fs.writeFileSync(path.join(options.output, 'runtime.json'), JSON.stringify({
      node: process.version, browser: browser.version(), channel: options.channel,
      executable: options.executable, arguments: options.browserArgs, webgpuAdapter: adapter,
    }, null, 2));
    if (!adapter)
      throw new Error('The selected browser cannot create a WebGPU adapter.');
    await waitUntilReady(async () => {
      if (options.collectMetrics) await collectMetrics(browser, page, options.output, markerSeenMs);
    });
    if (options.reload) {
      const firstRun = messages.splice(0);
      try {
        fs.renameSync(path.join(options.output, 'game.png'), path.join(options.output, 'before-reload.png'));
        await page.reload({ waitUntil: 'domcontentloaded', timeout: options.timeout * 1000 });
        await waitUntilReady();
        // Leaving tears the page down like closing the tab, while errors are still heard.
        await page.goto('about:blank');
        await page.waitForTimeout(500);
        if (errors.length) throw new Error(errors.join('\n'));
      } catch (error) {
        error.message = `After reloading the page: ${error.message}`;
        throw error;
      } finally { messages.unshift(...firstRun, '[harness] page reloaded'); }
    }
  } finally {
    fs.writeFileSync(path.join(options.output, 'game.log'), messages.concat(errors.map(error => `[error] ${error}`)).join('\n'));
    if (page && !fs.existsSync(path.join(options.output, 'game.png')))
      await page.screenshot({ path: path.join(options.output, 'failure.png') }).catch(() => {});
    if (browser) await browser.close();
  }

  async function waitUntilReady(onReady) {
    const deadline = Date.now() + options.timeout * 1000;
    let readySince = 0;
    while (Date.now() < deadline) {
      if (errors.length) throw new Error(errors.join('\n'));
      const status = await page.locator('#status.error').allTextContents();
      if (status.length) throw new Error(status.join('\n'));
      if (options.markers.every(marker => messages.some(message => message.includes(marker)))) {
        readySince ||= Date.now();
        if (Date.now() - readySince >= options.settle * 1000) {
          await onReady?.();
          await page.locator('#canvas').screenshot({ path: path.join(options.output, 'game.png') });
          if (errors.length) throw new Error(errors.join('\n'));
          return;
        }
      }
      await page.waitForTimeout(100);
    }
    throw new Error(`Timed out waiting for script markers: ${options.markers.join(', ')}`);
  }
}

// QAL-021: memory and CPU of the page once the markers appeared. The wasm heap only grows, so its size is the peak.
async function collectMetrics(browser, page, output, markerSeenMs) {
  const result = { markerSeenMs };
  result.page = await page.evaluate(() => {
    let wasmMemoryBytes = null;
    for (let id = 0; id < 4 && wasmMemoryBytes === null; id++) {
      try { wasmMemoryBytes = globalThis.getDotnetRuntime?.(id)?.Module?.HEAPU8?.length ?? null; } catch { }
    }
    const memory = performance.memory || {};
    return { wasmMemoryBytes, jsHeapUsedBytes: memory.usedJSHeapSize ?? null, jsHeapTotalBytes: memory.totalJSHeapSize ?? null,
             crossOriginIsolated: globalThis.crossOriginIsolated === true, userAgent: navigator.userAgent,
             hardwareConcurrency: navigator.hardwareConcurrency, deviceMemory: navigator.deviceMemory ?? null };
  });
  try {
    const session = await page.context().newCDPSession(page);
    await session.send('Performance.enable');
    result.cdp = Object.fromEntries((await session.send('Performance.getMetrics')).metrics.map(m => [m.name, m.value]));
  } catch (error) { result.cdpError = String(error); }
  try {
    const session = await browser.newBrowserCDPSession();
    result.processes = (await session.send('SystemInfo.getProcessInfo')).processInfo;
  } catch (error) { result.processError = String(error); }
  fs.writeFileSync(path.join(output, 'metrics.json'), JSON.stringify(result, null, 2));
}

main().catch(error => { console.error(error.stack || String(error)); process.exitCode = 1; });
