import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import test from 'node:test';
import vm from 'node:vm';
import { gzipSync } from 'node:zlib';

const source = await readFile(new URL('../../platforms/Funke.Platform.Web/Template/dotnet/main.js', import.meta.url), 'utf8');
const loader = source.slice(source.indexOf('const compressed ='), source.indexOf('\nasync function start('));

async function load(manifest, responses, { runtime = Promise.resolve(), progress = [] } = {}) {
  const files = new Map();
  const paths = [];
  const context = vm.createContext({
    status: { set textContent(value) { progress.push(value); } },
    setTimeout: callback => callback(),
    fetch: async url => {
      if (url === 'game/funke-content.json') return Response.json(manifest);
      if (typeof responses === 'function') return responses(url);
      if (!responses.has(url)) return new Response(null, { status: 404 });
      return new Response(Uint8Array.from(responses.get(url)));
    },
  });
  vm.runInContext(loader, context);
  const Module = {
    FS_createPath: (root, path) => paths.push(path),
    FS_createDataFile: (dir, name, data) => {
      assert.equal(files.has(`${dir}/${name}`), false);
      files.set(`${dir}/${name}`, [...data]);
    },
  };
  await context.loadContent(runtime.then(() => ({ Module })), new AbortController().signal);
  return { files, paths };
}

test('static gzip streams preserve WebAssembly MIME type and decoded bytes', async () => {
  const path = '_framework/game.wasm';
  const data = Uint8Array.of(0, 97, 115, 109);
  const context = vm.createContext({
    Response, DecompressionStream,
    fetch: async url => {
      assert.equal(url, path + '.gzip.bin');
      return new Response(gzipSync(data));
    },
  });
  vm.runInContext(loader.replace('/* compressed downloads */[]', JSON.stringify([[path, data.length]])), context);
  const response = await context.fetchResource(path);
  assert.equal(response.headers.get('Content-Type'), 'application/wasm');
  assert.deepEqual(new Uint8Array(await response.arrayBuffer()), data);
});

test('runtime accepts gzip decoded by the host and retries incomplete streams before compilation', async () => {
  const path = '_framework/dotnet.native.wasm';
  const data = Uint8Array.of(0, 97, 115, 109, 1, 0, 0, 0);
  const requests = [];
  const context = vm.createContext({
    Response, DecompressionStream, setTimeout: callback => callback(),
    fetch: async (url, options) => {
      requests.push(options.cache);
      if (requests.length === 1) return new Response(gzipSync(data).subarray(0, -4));
      if (requests.length === 2) return new Response(data.subarray(0, 4));
      return new Response(data, { headers: { 'Content-Encoding': 'gzip' } });
    },
  });
  vm.runInContext(loader.replace('/* compressed downloads */[]', JSON.stringify([[path, data.length]])), context);
  const result = await context.fetchRuntimeResource(path, new AbortController().signal);
  assert.deepEqual(requests, ['default', 'reload', 'reload']);
  assert.ok(await WebAssembly.compileStreaming(result));
});

test('permanent runtime download failures name the failed module and stop retrying', async () => {
  let attempts = 0;
  const path = '_framework/dotnet.native.wasm';
  const context = vm.createContext({
    setTimeout: callback => callback(),
    fetch: async () => { ++attempts; throw new Error('transfer interrupted'); },
  });
  vm.runInContext(loader.replace('/* compressed downloads */[]', JSON.stringify([[path, 8]])), context);
  const signal = new AbortController().signal;
  for (let i = 0; i < 3; ++i) {
    await assert.rejects(context.fetchRuntimeResource(path, signal), /dotnet.native.wasm after 3 attempts/);
  }
  assert.equal(attempts, 3);
});

test('legacy manifests still load loose files and empty files', async () => {
  const { files, paths } = await load({ directories: ['bin'], files: ['bin/Game.dll', 'empty'] },
    new Map([['game/bin/Game.dll', [1, 2]], ['game/empty', []]]));
  assert.deepEqual(files.get('/game/bin/Game.dll'), [1, 2]);
  assert.deepEqual(files.get('/game/empty'), []);
  assert.deepEqual(paths, ['game/bin']);
});

test('parts download during runtime startup and finish out of order, including a short tail', async () => {
  let releaseRuntime;
  const runtime = new Promise(resolve => { releaseRuntime = resolve; });
  const inputs = new Map();
  const progress = [];
  const pending = load({ directories: ['bin'], files: ['bundle', 'bin/empty'], fileSizes: [5, 0],
    chunks: { bundle: { size: 5, partBytes: 2, parts: ['a', 'b', 'c'] } } },
    url => new Promise(resolve => inputs.set(url, bytes => resolve(new Response(Uint8Array.from(bytes))))),
    { runtime, progress });
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(inputs.size, 4);
  inputs.get('game/c')([5]);
  inputs.get('game/b')([3, 4]);
  inputs.get('game/bin/empty')([]);
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(progress.at(-1), 'Loading… 60%');
  inputs.get('game/a')([1, 2]);
  releaseRuntime();
  const { files, paths } = await pending;
  assert.deepEqual(paths, ['game/bin']);
  assert.deepEqual(files.get('/game/bundle'), [1, 2, 3, 4, 5]);
  assert.deepEqual(files.get('/game/bin/empty'), []);
  assert.equal(progress.at(-1), 'Loading… 100%');
});

test('loose files and all bundle parts share the 16-request limit', async () => {
  const parts = Array.from({ length: 40 }, (_, i) => String(i));
  let active = 0, peak = 0;
  const { files } = await load({ directories: [], files: ['loose', 'a', 'b'], fileSizes: [1, 40, 40],
    chunks: { a: { size: 40, partBytes: 1, parts }, b: { size: 40, partBytes: 1, parts } } },
    async () => {
      peak = Math.max(peak, ++active);
      await new Promise(resolve => setImmediate(resolve));
      --active;
      return new Response(new Uint8Array([42]));
    });
  assert.equal(peak, 16);
  assert.equal(files.size, 3);
});

test('retry replaces a partial stream without counting its progress twice', async () => {
  const progress = [];
  let attempts = 0;
  const { files } = await load({ directories: [], files: ['file'], fileSizes: [4] },
    () => new Response(Uint8Array.from(++attempts === 1 ? [9, 9] : [1, 2, 3, 4])), { progress });
  assert.deepEqual(files.get('/game/file'), [1, 2, 3, 4]);
  assert.deepEqual(progress, ['Loading… 50%', 'Loading… 100%']);
});

test('chunks reconstruct one original file alongside loose content', async () => {
  const { files } = await load({ directories: [], files: ['Assets.fbundle', 'project.json'],
    chunks: { 'Assets.fbundle': { size: 5, parts: ['part0', 'part1'] } } },
    new Map([['game/part0', [0, 1, 255]], ['game/part1', [3, 4]], ['game/project.json', [123, 125]]]));
  assert.deepEqual(files.get('/game/Assets.fbundle'), [0, 1, 255, 3, 4]);
  assert.deepEqual(files.get('/game/project.json'), [123, 125]);
  assert.equal(files.size, 2);
});

for (const [name, data, expected] of [
  ['missing', null, /Missing game file/],
  ['truncated', [1], /Incomplete game file/],
  ['oversized', [1, 2, 3], /Oversized game file/],
]) {
  test(`${name} chunk fails before exposing an invalid bundle`, async () => {
    await assert.rejects(load({ directories: [], files: ['Assets.fbundle'],
      chunks: { 'Assets.fbundle': { size: 2, parts: ['part0'] } } },
      new Map(data === null ? [] : [['game/part0', data]])), expected);
  });
  test(`${name} parallel part cannot spill into a neighbouring slice`, async () => {
    const responses = new Map([['game/tail', [3]]]);
    if (data) responses.set('game/part0', data);
    await assert.rejects(load({ directories: [], files: ['bundle'], fileSizes: [3],
      chunks: { bundle: { size: 3, partBytes: 2, parts: ['part0', 'tail'] } } }, responses), expected);
  });
}

const assetSource = await readFile(new URL('../../platforms/Funke.Platform.Web/Template/web-assets.js', import.meta.url), 'utf8');

function installAssets(plan, fetch, initial = [], XMLHttpRequest, budget) {
  const bundle = { contents: Uint8Array.from(initial), usedBytes: initial.length };
  const nodes = new Map([['/game/Assets.fbundle', bundle]]);
  const Module = { FS: {
    ErrnoError: class extends Error {},
    lookupPath: path => ({ node: nodes.get(path) }),
    mkdirTree() {},
    create(path) {
      const node = {};
      nodes.set(path, node);
      return node;
    },
  } };
  const context = vm.createContext({ fetch, XMLHttpRequest, console: { error() {} }, setTimeout: callback => callback() });
  vm.runInContext(assetSource, context);
  context.installWebAssets(Module, plan, budget);
  return {
    request: Module.funkeRequestAsset,
    scene: Module.funkeRequestScene,
    trim(scenes = [], assets = []) {
      if (!Module.funkeBeginPackTrim()) return false;
      scenes.forEach(Module.funkeKeepScene);
      assets.forEach(Module.funkeKeepAsset);
      Module.funkeEndPackTrim();
      return true;
    },
    read(position, length, path = '/game/Assets.fbundle') {
      const buffer = new Uint8Array(length);
      const n = nodes.get(path).stream_ops.read({}, buffer, 0, length, position);
      return [...buffer.slice(0, n)];
    },
  };
}

test('bundle index stays accessible and interleaved ranges share one on-demand request', async () => {
  let calls = 0;
  const { request, read } = installAssets([['later.bin', [['42', 1, 2], ['43', 4, 1]]]], async () => {
    ++calls;
    return new Response(new Uint8Array([2, 3, 5]));
  }, [1, 4, 6, 7]);
  assert.deepEqual(read(0, 4), [1]);
  assert.deepEqual(read(3, 1), [4]);
  assert.deepEqual(read(5, 2), [6, 7]);
  assert.equal(request('startup'), 1);
  assert.equal(calls, 0);
  assert.equal(request('43'), 0);
  assert.equal(request('42'), 0);
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(request('42'), 1);
  assert.equal(request('43'), 1);
  assert.equal(calls, 1);
  assert.deepEqual(read(1, 2), [2, 3]);
  assert.deepEqual(read(2, 1), [3]);
  assert.deepEqual(read(4, 1), [5]);
});

test('loose files are mounted at their original paths and deferred fetches are bounded', async () => {
  let active = 0, peak = 0;
  const plan = Array.from({ length: 10 }, (_, n) => [n + '.bin', [[String(n), 'models/' + n, 2]]]);
  const { request, read } = installAssets(plan, async () => {
    peak = Math.max(peak, ++active);
    await new Promise(resolve => setImmediate(resolve));
    --active;
    return new Response(new Uint8Array([0, 255]));
  });
  for (let i = 0; i < 10; ++i) assert.equal(request(String(i)), 0);
  for (let i = 0; i < 5; ++i) await new Promise(resolve => setImmediate(resolve));
  assert.equal(peak, 4);
  for (let i = 0; i < 10; ++i) {
    assert.equal(request(String(i)), 1);
    assert.deepEqual(read(0, 2, '/game/Assets/models/' + i), [0, 255]);
  }
});

test('scene preparation fetches only its material packs and shares outstanding asset requests', async () => {
  const calls = [];
  const { scene, request } = installAssets([
    ['a.bin', [['42', 'a.png', 1]], ['Beach', 'Forest']],
    ['b.bin', [['43', 'b.png', 1]], ['Beach']],
    ['c.bin', [['44', 'c.png', 1]], ['Forest']],
  ], async url => {
    calls.push(url);
    return new Response(new Uint8Array([5]));
  });
  assert.equal(scene('Menu'), 1);
  assert.equal(request('42'), 0);
  assert.equal(scene('Beach'), 0);
  assert.equal(scene('Beach'), 0);
  await Promise.resolve();
  assert.deepEqual(calls, ['web-assets/a.bin', 'web-assets/b.bin']);
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(scene('Beach'), 1);
  assert.equal(request('43'), 1);
  assert.equal(scene('Forest'), 0);
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(scene('Forest'), 1);
  assert.equal(scene('Beach'), 1);
  assert.equal(calls.length, 3);
});

test('pack budget protects shared scenes, retained assets and deferred data without eager fetches', async () => {
  const calls = [];
  const { request, scene, trim, read } = installAssets([
    ['shared', [['1', 1, 1]], ['A', 'B']],
    ['unused', [['2', 2, 1]], ['A']],
    ['held', [['3', 3, 1]]],
    ['direct', [['4', 4, 1]], [], ['B']],
  ], async url => {
    calls.push(url);
    return new Response(new Uint8Array([calls.length]));
  }, [100, 101], undefined, 3);
  assert.equal(scene('A'), 0);
  assert.equal(scene('B'), 0);
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(calls.length, 2);
  assert.equal(request('3'), 0);
  assert.equal(request('4'), 0);
  assert.equal(trim(), false);
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(scene('A'), 1);
  assert.equal(trim(['B'], ['3']), true);
  assert.equal(scene('B'), 1);
  assert.deepEqual(read(0, 1), [100]);
  assert.deepEqual(read(1, 1), [1]);
  assert.deepEqual(read(3, 1), [3]);
  assert.deepEqual(read(4, 1), [4]);
  assert.deepEqual(read(5, 1), [101]);
  assert.equal(scene('A'), 0);
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(scene('A'), 1);
  assert.deepEqual(read(2, 1), [5]);
  assert.equal(calls.at(-1), 'web-assets/unused');
});

test('additive levels may exceed the budget until released and a zero budget retains all packs', async () => {
  for (const limit of [0, 1]) {
    const { scene, trim } = installAssets([
      ['a', [['1', 'A.png', 1]], ['A']], ['b', [['2', 'B.png', 1]], ['B']],
    ], async () => new Response(new Uint8Array([42])), [], undefined, limit);
    scene('A');
    scene('B');
    await new Promise(resolve => setImmediate(resolve));
    trim(['A', 'B']);
    assert.equal(scene('A'), 1);
    assert.equal(scene('B'), 1);
    for (let frame = 0; frame < 61; ++frame) trim(['B']);
    assert.equal(scene('B'), 1);
    assert.equal(scene('A'), limit ? 0 : 1);
  }
});

test('an evicted loose file is still available to explicit synchronous reads', async () => {
  let downloads = 0;
  const { scene, trim, read } = installAssets([
    ['a', [['1', 'A.png', 2]], ['A']],
  ], async () => new Response(new Uint8Array([1, 2])), [], class {
    open() {}
    overrideMimeType() {}
    send() { ++downloads; this.status = 200; this.responseText = '\x01\x02'; }
  }, 1);
  scene('A');
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(trim(), true);
  assert.deepEqual(read(0, 2, '/game/Assets/A.png'), [1, 2]);
  trim();
  assert.deepEqual(read(0, 2, '/game/Assets/A.png'), [1, 2]);
  assert.equal(downloads, 1);
});

test('a same-turn synchronous read satisfies both the scene and asset queues', async () => {
  let fetches = 0, reads = 0;
  const { request, read, scene } = installAssets([['shared.bin', [['42', 1, 2]], ['Play']]], async () => {
    ++fetches;
    return new Response(new Uint8Array([0, 0]));
  }, [1], class {
    open(method, url, async) { assert.deepEqual([method, url, async], ['GET', 'web-assets/shared.bin', false]); }
    overrideMimeType() {}
    send() { ++reads; this.status = 200; this.responseText = '\x80\xff'; }
  });
  assert.equal(scene('Play'), 0);
  assert.equal(request('42'), 0);
  assert.deepEqual(read(1, 2), [128, 255]);
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(fetches, 0);
  assert.equal(scene('Play'), 1);
  assert.equal(request('42'), 1);
  assert.deepEqual(read(1, 2), [128, 255]);
  assert.equal(reads, 1);
});

test('synchronous success wins over an outstanding fetch and failure leaves it usable', async () => {
  for (const status of [200, 503]) {
    let finish, decoded = 0;
    const { request, read } = installAssets([['pack.bin', [['7', 1, 1]]]],
      () => new Promise(resolve => { finish = resolve; }), [1], class {
        open() {}
        overrideMimeType() {}
        send() { this.status = status; this.responseText = 'x'; }
      });
    assert.equal(request('7'), 0);
    await Promise.resolve();
    if (status === 200) assert.deepEqual(read(1, 1), [120]);
    else assert.throws(() => read(1, 1), /29/);
    finish({ ok: true, arrayBuffer() { ++decoded; return new Uint8Array([42]).buffer; } });
    await new Promise(resolve => setImmediate(resolve));
    assert.equal(request('7'), 1);
    assert.equal(decoded, status === 200 ? 0 : 1);
    assert.deepEqual(read(1, 1), [status === 200 ? 120 : 42]);
  }
});

test('failed or truncated packs report failure to the asset loader after three attempts', async () => {
  let calls = 0;
  const { request, scene } = installAssets([['lost.bin', [['44', 'image.png', 2]], ['Play']]], async () => {
    if (++calls === 1) return new Response(null, { status: 404 });
    return new Response(new Uint8Array([0]));
  });
  assert.equal(request('44'), 0);
  assert.equal(scene('Play'), 0);
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(request('44'), -1);
  assert.equal(scene('Play'), -1);
  assert.equal(calls, 3);
});

test('after a failed poll, a new scene and asset request share one retry', async () => {
  let online = false, calls = 0;
  const { request, scene } = installAssets([['pack', [['44', 'z.png', 2]], ['Play']]], async () => {
    ++calls;
    return online ? new Response(new Uint8Array([120, 121])) : new Response(null, { status: 503 });
  });
  assert.equal(scene('Play'), 0);
  assert.equal(request('44'), 0);
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(request('44'), -1);
  assert.equal(scene('Play'), -1);
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(calls, 3);
  online = true;
  assert.equal(scene('Play'), 0);
  assert.equal(request('44'), 0);
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(request('44'), 1);
  assert.equal(scene('Play'), 1);
  assert.equal(calls, 4);
});

test('synchronous recovery clears an earlier failure across pack eviction', async () => {
  let calls = 0;
  const { request, scene, trim, read } = installAssets([['pack', [['44', 'z.png', 2]], ['Play']]],
    async () => ++calls <= 3 ? new Response(null, { status: 503 }) : new Response(new Uint8Array([120, 121])),
    [], class {
      open() {}
      overrideMimeType() {}
      send() { this.status = 200; this.responseText = 'xy'; }
    }, 1);
  assert.equal(request('44'), 0);
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(calls, 3);
  assert.deepEqual(read(0, 2, '/game/Assets/z.png'), [120, 121]);
  assert.equal(scene('Play'), 1);
  for (let i = 0; i < 70; ++i) trim();
  assert.equal(request('44'), 0);
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(scene('Play'), 1);
  assert.equal(calls, 4);
});

for (const order of ['solo', 'retry first', 'retry last']) {
  const shared = order !== 'solo';
  test('late failure of a second pack only belongs to pending callers, ' + order, async () => {
    let finish, online = false, calls = 0;
    const delayed = new Promise(resolve => { finish = resolve; });
    const tick = () => new Promise(resolve => setImmediate(resolve));
    const { scene, request } = installAssets([
      ['a', [['44', 'a.png', 2]], ['Play']],
      ['b', [['45', 'b.png', 2]], ['Play', 'Other']],
    ], async url => {
      ++calls;
      if (!online && url.endsWith('/b')) await delayed;
      return online ? new Response(new Uint8Array([1, 2])) : new Response(null, { status: 503 });
    });
    assert.equal(scene('Play'), 0);
    if (shared) {
      assert.equal(scene('Other'), 0);
      assert.equal(request('45'), 0);
    }
    await tick();
    assert.equal(scene('Play'), -1);
    finish();
    await tick();
    assert.equal(calls, 6);
    online = true;
    if (order === 'retry first') assert.equal(scene('Play'), 0);
    if (shared) {
      assert.equal(scene('Other'), -1);
      assert.equal(request('45'), -1);
    }
    if (order !== 'retry first') assert.equal(scene('Play'), 0);
    await tick();
    assert.equal(scene('Play'), 1);
    assert.equal(calls, 8);
  });
}
