// Boots the .NET WebAssembly runtime, copies the game content into the virtual filesystem at /game
// and runs the generated host program, whose Main starts the engine. runMain (not runMainAndExit)
// keeps the runtime alive after Main returns, because the engine runs from requestAnimationFrame.
import { dotnet } from './_framework/dotnet.js';

const status = document.getElementById('status');
const canvas = document.getElementById('canvas');

// SDL hides every other page element once the canvas fills the page; messages bring the status back.
function showStatus(text, kind) {
  document.body.appendChild(status);
  status.classList.add(kind);
  status.textContent = text;
}

function reportError(text) {
  showStatus(text, 'error');
}

const compressed = new Map(/* compressed downloads */[]);

async function fetchResource(path, signal, attempt = 1) {
  const options = { signal, cache: attempt === 1 ? 'default' : 'reload' };
  if (!compressed.has(path)) return fetch(path, options);
  const response = await fetch(path + '.gzip.bin', options);
  if (!response.ok) throw new Error(`Missing compressed resource: ${path} (${response.status})`);
  // Fetch may already have decoded Content-Encoding. Inspect the bytes because
  // a CDN may also apply transport compression on top of the packaged gzip.
  let body = new Uint8Array(await response.arrayBuffer());
  if (body[0] === 0x1f && body[1] === 0x8b) {
    const stream = new Response(body).body.pipeThrough(new DecompressionStream('gzip'));
    body = new Uint8Array(await new Response(stream).arrayBuffer());
  }
  if (body.length !== compressed.get(path)) throw new Error(`Unexpected download size for ${path}`);
  return new Response(body, {
    headers: { 'Content-Type': path.endsWith('.wasm') ? 'application/wasm' : 'application/octet-stream' },
  });
}

// Once .NET starts compiling a stream, a failed read aborts the runtime. Finish
// the transfer and any retries before giving the compiler its in-memory response.
const runtimeFailures = new Map();
async function fetchRuntimeResource(path, signal) {
  // .NET can call its resource loader again after a rejection. Keep one retry
  // budget per file for this page load, without retaining successful responses.
  if (runtimeFailures.has(path)) throw runtimeFailures.get(path);
  for (let attempt = 1; ; ++attempt) {
    try {
      return await fetchResource(path, signal, attempt);
    }
    catch (error) {
      if (signal.aborted) throw error;
      if (attempt >= 3) {
        const failure = new Error(`Could not load ${path} after 3 attempts. ${error.message}`);
        runtimeFailures.set(path, failure);
        throw failure;
      }
      await new Promise(resolve => setTimeout(resolve, 250 * attempt));
    }
  }
}

async function loadContent(runtime, signal) {
  const response = await fetch('game/funke-content.json', { cache: 'no-cache', signal });
  if (!response.ok) throw new Error(`Missing game manifest (${response.status})`);
  const manifest = await response.json();
  const fsReady = runtime.then(({ Module }) => {
    for (const dir of manifest.directories) {
      Module.FS_createPath('/', `game/${dir}`, true, true);
    }
    return Module;
  });

  const total = manifest.fileSizes?.reduce((sum, size) => sum + size, 0);
  let received = 0;
  let percent = -1;
  let loaded = 0;
  const advance = (bytes) => {
    received += bytes;
    if (!total || signal.aborted) return;
    const value = Math.floor(100 * received / total);
    if (value > percent) {
      percent = value;
      status.textContent = `Loading… ${value}%`;
    }
  };

  // Each request owns a disjoint slice. Stream into it without buffering whole parts in parallel.
  const download = async (file, target) => {
    let credited = 0;
    for (let attempt = 1; ; ++attempt) {
      try {
        const response = await fetchResource(`game/${file}`, signal, attempt);
        if (!response.ok) throw new Error(`Missing game file: ${file} (${response.status})`);
        if (!target) return new Uint8Array(await response.arrayBuffer());
        let offset = 0;
        const reader = response.body.getReader();
        for (;;) {
          const { done, value } = await reader.read();
          if (done) break;
          if (offset + value.length > target.length) {
            await reader.cancel();
            throw new Error(`Oversized game file: ${file}`);
          }
          target.set(value, offset);
          offset += value.length;
          // A retry overwrites the same bytes. Count only new progress.
          if (offset > credited) {
            advance(offset - credited);
            credited = offset;
          }
        }
        if (offset !== target.length) throw new Error(`Incomplete game file: ${file}`);
        return target;
      }
      catch (error) {
        if (attempt >= 3 || signal.aborted) throw error;
        await new Promise((resolve) => setTimeout(resolve, 250 * attempt));
      }
    }
  };

  const mount = async (file, data) => {
    const Module = await fsReady;
    if (signal.aborted) return;
    const slash = file.lastIndexOf('/');
    Module.FS_createDataFile(slash < 0 ? '/game' : `/game/${file.slice(0, slash)}`,
      file.slice(slash + 1), data, true, true, true);
    if (!total) status.textContent = `Loading… ${++loaded}/${manifest.files.length}`;
  };

  // Loose files and individual parts share the same request limit across all bundles.
  function* requests() {
    for (const [index, file] of manifest.files.entries()) {
      const chunks = manifest.chunks?.[file];
      if (!chunks) {
        yield async () => {
          const target = manifest.fileSizes && new Uint8Array(manifest.fileSizes[index]);
          await mount(file, await download(file, target));
        };
        continue;
      }

      const data = new Uint8Array(chunks.size);
      if (!chunks.partBytes) {
        // Older manifests give only the total size, so part offsets depend on earlier responses.
        yield async () => {
          let offset = 0;
          for (const part of chunks.parts) {
            const bytes = await download(part);
            if (offset + bytes.length > data.length) throw new Error(`Oversized game file: ${file}`);
            data.set(bytes, offset);
            offset += bytes.length;
          }
          if (offset !== data.length) throw new Error(`Incomplete game file: ${file}`);
          await mount(file, data);
        };
        continue;
      }

      let remaining = chunks.parts.length;
      if (remaining !== Math.ceil(data.length / chunks.partBytes)) throw new Error(`Invalid parts: ${file}`);
      for (const [i, part] of chunks.parts.entries()) {
        yield async () => {
          await download(part, data.subarray(i * chunks.partBytes, (i + 1) * chunks.partBytes));
          if (--remaining === 0) await mount(file, data);
        };
      }
    }
  }
  const queue = requests();
  const worker = async () => {
    for (const request of queue) {
      if (signal.aborted) return;
      await request();
    }
  };
  await Promise.all([fsReady, ...Array.from({ length: 16 }, worker)]);
}

async function start() {
  if (!navigator.gpu) {
    reportError('This browser does not support WebGPU. Use a current Chrome, Edge, Safari or Firefox.');
    return;
  }
  // Application.PersistentDataPath derives from $HOME; /libsdl is the IndexedDB-backed folder the
  // engine mounts before scripts run, so PlayerPrefs and SaveData survive reloads.
  const controller = new AbortController();
  if (compressed.size) {
    dotnet.withResourceLoader((type, name) => {
      const path = '_framework/' + name;
      if (compressed.has(path)) return fetchRuntimeResource(path, controller.signal);
    });
  }
  const runtime = dotnet.withEnvironmentVariable('HOME', '/libsdl').create();
  const [{ Module, runMain }] = await Promise.all([runtime, loadContent(runtime, controller.signal)])
    .catch(error => {
      controller.abort();
      throw error;
    });
  Module.canvas = canvas;
  globalThis.funkeInstallAssets?.(Module);
  Module.funkeReportError = reportError;
  Module.funkeGameEnded = () => showStatus('The game has ended. Reload the page to play again.', 'ended');
  status.textContent = '';
  await runMain();
}

start().catch((error) => {
  console.error(error);
  reportError(`The game failed to start: ${error.message ?? error}`);
});
