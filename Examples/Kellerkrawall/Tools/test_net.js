// Plays the room logic (Web/net.js) with several browser pages and no game: node Tools/test_net.js page|lan [address]
// "page" stands in for claude.ai's live room, "lan" talks to a running LanServer that serves the Web folder.
const { chromium } = require('playwright'), http = require('http'), fs = require('fs'), path = require('path'), assert = require('assert');
const [mode = 'page', address] = process.argv.slice(2), web = path.join(__dirname, '../Web');
const html = '<!DOCTYPE html><meta charset=utf-8><body><canvas></canvas><script src="net.js"></script><script src="lobby.js"></script>';
const wait = ms => new Promise(r => setTimeout(r, ms));
function fakeRoom() {
	const channel = new BroadcastChannel('room'), peer = Math.random().toString(36).slice(2, 12), all = new Map([[peer, {}]]), fs = [];
	let last = 0; const change = () => fs.forEach(f => setTimeout(f));
	const say = () => channel.postMessage({ peer, p: all.get(peer) });
	channel.onmessage = ({ data }) => { if (data.gone) all.delete(data.peer); else { const fresh = !all.has(data.peer); all.set(data.peer, data.p); if (fresh) say(); } change(); };
	addEventListener('pagehide', () => channel.postMessage({ peer, gone: true })); setTimeout(say);
	const room = { online: true, connected: () => room.online, onPeers: f => { fs.push(f); }, peers: () => [...all].map(([id, presence]) => ({ peer: id, presence, sameTab: id === peer, kind: 'viewer' })),
		presence: async patch => { const next = { ...all.get(peer) }; for (const k in patch) if (patch[k] === null) delete next[k]; else next[k] = patch[k]; all.set(peer, next); setTimeout(say, Math.random() * 30); change(); } };
	window.claude = { use: async name => name === 'room' ? room : null };
}
// The smallest possible lockstep game: seats answer in turn, bots and "!" cost nothing.
function play(rounds) {
	return new Promise(done => {
		const n = window.KellerNet; let i = 0, seats = null, me = -1, asked = false;
		const timer = setInterval(() => {
			if (!seats) { const m = n.takeMatch(); if (!m) return; const p = m.split('|'); me = +p[1]; seats = p.slice(2).map(s => s.split(',')); window.match = m; }
			for (;;) {
				if (i >= rounds) { clearInterval(timer); return done(n.count()); }
				const seat = i % 3 % seats.filter(s => s[1]).length;
				if (!asked) { asked = true; n.waiting(i, seat); if (seat === me && !window.mute) setTimeout(k => n.propose(k, 66 + (k * 7) % 20), Math.random() * 25, i); }
				if (n.value(i) < 0) return;
				window.log = (window.log || '') + String.fromCharCode(n.value(i)); i++; asked = false;
			}
		}, 8);
	});
}
(async () => {
	const server = http.createServer((q, r) => { const f = q.url === '/' ? html : fs.readFileSync(path.join(web, path.basename(q.url))); r.writeHead(200, { 'content-type': q.url === '/' ? 'text/html' : 'text/javascript' }); r.end(f); });
	if (mode === 'page') await new Promise(r => server.listen(0, r));
	const url = mode === 'page' ? 'http://localhost:' + server.address().port + '/' : address;
	const browser = await chromium.launch(), context = await browser.newContext({ ignoreHTTPSErrors: true }), errors = [];
	const open = async (name) => {
		const p = await context.newPage(); p.setDefaultTimeout(6000); p.on('console', m => { if (m.type() === 'error') errors.push(name + ': ' + m.text()); }); p.on('pageerror', e => errors.push(name + ': ' + e.message));
		if (mode === 'page') await p.addInitScript(fakeRoom);
		await p.goto(url); await p.waitForFunction(() => KellerNet.state === 'ready'); await p.evaluate(() => KellerLobby.open()); await p.fill('#keller-name', name); return p;
	};
	const [anna, ben, cem, dora] = [await open('Anna'), await open('Ben'), await open('Cem'), await open('Dora')];
	await anna.click('text=Raum erstellen');
	for (const p of [ben, cem]) await p.click('text=Rein da!');
	await dora.waitForSelector('text=3 von 3'); assert(await dora.isDisabled('.item button'), 'a full room must be closed');
	const picks = await Promise.all([anna, ben, cem].map(p => p.evaluate(() => KellerNet.room().members.map(m => m.name + m.hero).join())));
	assert.equal(new Set(picks).size, 1); assert.equal(new Set(picks[0].match(/\d/g)).size, 3, 'every player needs another hero: ' + picks[0]);
	await cem.evaluate(() => { window.mute = false; });
	let runs = [anna, ben, cem].map(p => p.evaluate(play, 90).catch(() => -1));
	await anna.click('text=Partie starten');
	await dora.waitForSelector('text=Läuft');
	await wait(500); await cem.close(); await wait(600); await anna.close();      // first a guest, then the creator
	assert.equal(await runs[1], 90);
	const log = await ben.evaluate(() => window.log); assert.equal(log.length, 90); assert(log.includes('!'), 'missing players must be replaced'); assert.match(log.replace(/!/g, ''), /^[B-V]+$/);
	await ben.evaluate(() => KellerNet.end());
	// A second match in the same room, this time to the end with everybody present.
	await dora.waitForSelector('text=Rein da!'); await dora.click('text=Rein da!'); await ben.evaluate(() => KellerLobby.open()); await ben.click('text=Partie starten');
	runs = [ben, dora].map(p => { return p.evaluate(() => { window.log = ''; }).then(() => p.evaluate(play, 120)); }); assert.deepEqual(await Promise.all(runs), [120, 120]);
	const logs = await Promise.all([ben, dora].map(p => p.evaluate(() => window.log + window.match.split('|')[0]))); assert.equal(logs[0], logs[1]); assert(!logs[0].includes('!'));
	assert.deepEqual(errors, []); console.log(mode, 'ok'); await browser.close(); process.exit(0);
})().catch(e => { console.error(mode, 'FAILED', e); process.exit(1); });
