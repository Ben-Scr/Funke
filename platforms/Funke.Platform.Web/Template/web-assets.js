// Bundle offsets are logical. Keep startup bytes and fetched packs separate so unopened levels
// cost neither a network request nor a second, fully expanded bundle allocation.
function installWebAssets(Module, plan, budget = 64 * 1024 * 1024) {
  const fs = Module.FS;
  const assets = new Map();
  const scenes = new Map();
  const readyScenes = new Set();
  const resident = new Set();
  const keepScenes = new Set();
  const keepPacks = new Set();
  let bytesHeld = 0, clock = 0, retryIn = 0, frame = 0;
  const spans = [];
  const queue = [];
  let active = 0;

  function remember(pack, bytes) {
    pack.waiters.clear();
    pack.data = bytes;
    pack.lastUse = ++clock;
    resident.add(pack);
    bytesHeld += bytes.length;
    retryIn = 0;
  }

  // The player supplies one snapshot between frames, never during a stream read.
  // A working set larger than the budget must remain readable without sync HTTP.
  Module.funkeBeginPackTrim = () => {
    ++frame;
    if (!budget || bytesHeld <= budget || active) return false;
    if (retryIn) { --retryIn; return false; }
    keepScenes.clear();
    keepPacks.clear();
    return true;
  };
  Module.funkeKeepScene = name => keepScenes.add(name);
  Module.funkeKeepAsset = id => keepPacks.add(assets.get(id));
  Module.funkeEndPackTrim = () => {
    for (const pack of [...resident].sort((a, b) => a.lastUse - b.lastUse)) {
      if (bytesHeld <= budget) break;
      if (pack.readFrame === frame - 1 || keepPacks.has(pack) || pack.owners.some(name => keepScenes.has(name))) continue;
      for (const name of pack.preload) readyScenes.delete(name);
      bytesHeld -= pack.data.length;
      pack.data = null;
      pack.started = false;
      resident.delete(pack);
    }
    // Avoid rebuilding a protected working set every frame. New packs retry immediately.
    if (bytesHeld > budget) retryIn = 60;
  };

  async function fetchPack(pack) {
    // Let synchronous reads in this same Wasm call satisfy a queued request first.
    await Promise.resolve();
    for (let attempt = 1; !pack.data; ++attempt) {
      try {
        const response = await fetch(pack.url);
        if (pack.data) return;
        if (!response.ok) throw new Error(`${pack.url}: HTTP ${response.status}`);
        const bytes = new Uint8Array(await response.arrayBuffer());
        if (pack.data) return;
        if (bytes.length !== pack.size) throw new Error(`Invalid asset pack size: ${pack.url}`);
        remember(pack, bytes);
      }
      catch (error) {
        if (pack.data) return;
        if (attempt === 3) throw error;
        await new Promise(resolve => setTimeout(resolve, 250 * attempt));
      }
    }
  }

  function pump() {
    while (active < 4 && queue.length) {
      const pack = queue.shift();
      ++active;
      fetchPack(pack).catch(error => {
        console.error(error);
        // A scene may have already failed on another pack and stopped polling this one.
        for (const caller of pack.waiters) pack.failures.add(caller);
        pack.waiters.clear();
        pack.started = false;
      }).finally(() => {
        --active;
        pump();
      });
    }
  }

  // AssetLoader polls once per frame. Concurrent requests for the same pack share one download.
  function requestPack(pack, caller) {
    if (!pack) return 1;
    // A caller can retry while a different scene still needs the previous result.
    if (pack.failures.delete(caller)) return -1;
    if (pack.data) return 1;
    pack.waiters.add(caller);
    if (!pack.started) {
      pack.started = true;
      queue.push(pack);
      pump();
    }
    return 0;
  }

  Module.funkeRequestAsset = id => requestPack(assets.get(id), id);
  Module.funkeRequestScene = name => {
    const packs = scenes.get(name);
    if (!packs || readyScenes.has(name)) return 1;
    let status = 1;
    // The per-scene pack list is distinct from every asset ID and survives across polls.
    for (const pack of packs) status = Math.min(status, requestPack(pack, packs));
    if (status < 0) {
      for (const pack of packs) pack.waiters.delete(packs);
    }
    if (status === 1) readyScenes.add(name);
    return status;
  };

  function readNow(pack) {
    if (pack.url) pack.readFrame = frame;
    if (pack.data) {
      if (pack.url) pack.lastUse = ++clock;
      return pack.data;
    }
    // Explicit synchronous loads cannot yield to fetch. Only this compatibility path may block.
    // Window does not allow responseType=arraybuffer for a synchronous XMLHttpRequest.
    const request = new XMLHttpRequest();
    request.open('GET', pack.url, false);
    request.overrideMimeType('text/plain; charset=x-user-defined');
    request.send();
    if (request.status !== 200 || request.responseText.length !== pack.size) {
      throw new Error(`Failed to load ${pack.url} (${request.status})`);
    }
    const text = request.responseText;
    const bytes = new Uint8Array(pack.size);
    for (let i = 0; i < bytes.length; ++i) bytes[i] = text.charCodeAt(i);
    pack.failures.clear();
    remember(pack, bytes);
    return bytes;
  }

  function mount(node, segments) {
    node.usedBytes = segments.at(-1).end;
    node.stream_ops = { ...node.stream_ops, read(stream, buffer, offset, length, position) {
      if (!length || position >= node.usedBytes) return 0;
      let low = 0, high = segments.length - 1;
      while (low < high) {
        const mid = (low + high) >>> 1;
        if (segments[mid].end <= position) low = mid + 1;
        else high = mid;
      }
      // A stdio read can include speculative bytes from the next asset. Return a short read at
      // the boundary instead of triggering a network request for an unrelated neighbour.
      const { start, end, pack, base } = segments[low];
      const count = Math.min(end - position, length);
      const begin = base + position - start;
      try {
        buffer.set(readNow(pack).subarray(begin, begin + count), offset);
        return count;
      }
      catch (error) {
        console.error(error);
        throw new fs.ErrnoError(29); // EIO
      }
    }};
  }

  for (const [file, entries, preload = [], owners = preload] of plan) {
    const pack = { url: 'web-assets/' + file, size: 0, preload, owners, waiters: new Set(), failures: new Set() };
    for (const scene of preload) {
      if (!scenes.has(scene)) scenes.set(scene, []);
      scenes.get(scene).push(pack);
    }
    for (const [id, location, size] of entries) {
      assets.set(id, pack);
      if (typeof location === 'number') {
        spans.push({ start: location, end: location + size, pack, base: pack.size });
      }
      else {
        const path = '/game/Assets/' + location;
        fs.mkdirTree(path.slice(0, path.lastIndexOf('/')));
        const node = fs.create(path, 0o444);
        mount(node, [{ start: 0, end: size, pack, base: pack.size }]);
      }
      pack.size += size;
    }
  }
  if (!spans.length) return;
  const node = fs.lookupPath('/game/Assets.fbundle').node;
  const initial = { data: node.contents };
  const regions = [];
  let cursor = 0, base = 0;
  for (const span of spans.sort((a, b) => a.start - b.start)) {
    if (span.start > cursor) {
      regions.push({ start: cursor, end: span.start, pack: initial, base });
      base += span.start - cursor;
    }
    regions.push(span);
    cursor = span.end;
  }
  regions.push({ start: cursor, end: cursor + node.usedBytes - base, pack: initial, base });
  mount(node, regions);
}
