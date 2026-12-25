// Starts the game: the .NET runtime from runtime/, the engine from its compressed file and the game's files from data/, packed by Pack.py.
import { installRooms } from './rooms.js';
const $ = id => document.getElementById(id);
const play = $('play'), bar = $('bar'), note = $('note'), cover = $('cover'), canvas = $('canvas');
const touch = matchMedia('(pointer: coarse)').matches && !matchMedia('(any-pointer: fine)').matches;
globalThis.sunburnTouch = touch ? '1' : '';
document.documentElement.classList.toggle('touch', touch);
installRooms(globalThis);
document.documentElement.append($('turn'));                              // the game hides everything in the body

function front() {
  document.documentElement.append(cover);
  cover.style.display = '';
  cover.classList.remove('gone');
}
function fail(text) {
  front();
  play.disabled = true;
  play.textContent = 'Not running';
  note.className = 'error';
  note.textContent = text;
}
/** Quit in the menu: back to this page. */
function ended() {
  if (document.fullscreenElement) document.exitFullscreen().catch(() => {});
  front();
  note.textContent = 'Your game is saved in this browser.';
  play.disabled = false;
  play.textContent = 'Play again';
  play.addEventListener('click', () => location.reload(), { once: true });
}
/** Phones and tablets: the whole screen, held sideways. iPhones do not offer it; there the page stays as it is. */
async function wide() {
  try {
    await document.documentElement.requestFullscreen({ navigationUI: 'hide' });
    await screen.orientation.lock('landscape');
  } catch { /* the hint to turn the phone remains */ }
}

const unzipped = async name => {
  const answer = await fetch(`data/${name}`);
  if (!answer.ok) throw new Error(`${name}: ${answer.status}`);
  return answer.body.pipeThrough(new DecompressionStream('gzip'));
};

async function part({ name, size }, into, moved) {
  for (let attempt = 1; ; attempt++) {
    try {
      const reader = (await unzipped(name)).getReader();
      let at = 0;
      for (;;) {
        const { done, value } = await reader.read();
        if (done) break;
        into.set(value, at);
        at += value.length;
        moved(name, at);
      }
      if (at !== size) throw new Error(`${name} is incomplete`);
      return;
    } catch (error) {
      if (attempt === 3) throw error;
      await new Promise(next => setTimeout(next, 400 * attempt));
    }
  }
}

async function content(Module) {
  const index = await (await fetch('data/index.json')).json();
  const got = {}, all = new Uint8Array(index.size);
  const moved = (name, bytes) => {
    got[name] = bytes;
    const share = Object.values(got).reduce((a, b) => a + b, 0) / index.size;
    bar.style.width = `${share * 100}%`;
    play.textContent = `Loading ${Math.floor(share * 100)} %`;
  };
  let offset = 0;
  await Promise.all(index.parts.map(p => { const into = all.subarray(offset, offset += p.size); return part(p, into, moved); }));
  for (const dir of index.directories) Module.FS_createPath('/', `game/${dir}`, true, true);
  let at = 0;
  for (const [file, size] of index.files) {
    const slash = file.lastIndexOf('/');
    Module.FS_createDataFile(slash < 0 ? '/game' : `/game/${file.slice(0, slash)}`, file.slice(slash + 1), all.subarray(at, at += size), true, true, true);
  }
}

const engine = type => type === 'dotnetwasm' ? unzipped('engine.bin').then(body => new Response(body, { headers: { 'Content-Type': 'application/wasm' } })) : null;

async function start() {
  if (!navigator.gpu) return fail('This browser has no WebGPU, which the game draws with. Use a current Chrome, Edge, Safari or Firefox; an iPhone or iPad needs iOS 26 or newer.');
  if (!await navigator.gpu.requestAdapter()) return fail('The browser could not reach the graphics card (WebGPU). Check that hardware acceleration is on in its settings.');
  const { dotnet } = await import('./runtime/dotnet.js');
  // PlayerPrefs and the saved game live under $HOME; /libsdl is the folder kept in the browser's storage
  const { Module, runMain } = await dotnet.withResourceLoader(engine).withEnvironmentVariable('HOME', '/libsdl').create();
  Module.canvas = canvas;
  Module.funkeReportError = fail;
  Module.funkeGameEnded = ended;
  await content(Module);
  play.textContent = 'Play';
  play.disabled = false;
  await new Promise(go => play.addEventListener('click', go, { once: true }));
  if (touch) await wide();
  play.disabled = true;
  play.textContent = 'Starting';
  await new Promise(next => setTimeout(next, 50));
  await runMain();
  cover.classList.add('gone');
  setTimeout(() => { if (cover.classList.contains('gone')) cover.style.display = 'none'; canvas.focus(); }, 500);
}

start().catch(error => { console.error(error); fail(`The game could not start: ${error.message ?? error}`); });
