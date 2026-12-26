// Browser test for rooms without a server: three separate browsers meet through real QR codes, the camera is a canvas.
// Usage: node Tools/test_direct.js [seconds the second player waits before showing the answer]   (needs Playwright)
const { chromium } = require('playwright'), http = require('http'), fs = require('fs'), path = require('path');
const web = path.join(__dirname, '../Web'), jsQR = require(path.join(web, 'vendor/jsQR.js')), wait = +(process.argv[2] || 0) * 1000;
const page = '<!doctype html><meta charset=utf-8><canvas></canvas><script src=direct.js></script><script src=net.js></script><script src=lobby.js></script>';
const failed = []; const check = (name, ok) => { console.log((ok ? 'ok   ' : 'FAIL ') + name); if (!ok) failed.push(name); };

(async () => {
	const server = http.createServer((q, r) => {
		const name = path.basename(q.url.split('?')[0]), file = [path.join(web, name), path.join(web, 'vendor', name)].find(f => name.endsWith('.js') && fs.existsSync(f));
		if (q.url === '/') { r.setHeader('content-type', 'text/html'); r.end(page); } else if (file) { r.setHeader('content-type', 'text/javascript'); r.end(fs.readFileSync(file)); } else { r.statusCode = 404; r.end(); }
	});
	await new Promise(r => server.listen(0, r));
	const url = 'http://localhost:' + server.address().port + '/', browsers = [], errors = [];
	async function device(name, camera = true, at = url) {
		const b = await chromium.launch(); browsers.push(b);
		const c = await b.newContext({ viewport: { width: 390, height: 720 } });
		if (camera) await c.grantPermissions(['camera'], { origin: new URL(url).origin });
		const p = await c.newPage(); p.on('pageerror', e => errors.push(name + ': ' + e.message));
		await p.addInitScript(([n, camera]) => {
			try { localStorage.setItem('keller-name', n); } catch {}
			const view = document.createElement('canvas'); view.width = 1280; view.height = 720;
			window.show = src => new Promise(done => { const i = new Image(); i.onload = () => { const c = view.getContext('2d'); c.fillStyle = '#887'; c.fillRect(0, 0, 1280, 720); c.save(); c.translate(640, 360); c.rotate(0.12); c.drawImage(i, -280, -280, 560, 560); c.restore(); done(); }; i.src = src; });
			navigator.mediaDevices.getUserMedia = async () => { if (!camera) throw new Error('denied'); setInterval(() => view.getContext('2d').fillRect(0, 0, 9, 9), 100); return view.captureStream(10); };
		}, [name, camera]);
		await p.goto(at); p.setDefaultTimeout(12000);
		return p;
	}
	const qr = async p => { await p.waitForSelector('#lobby canvas.code'); return p.waitForFunction(() => { const c = document.querySelector('#lobby canvas.code'); return c.width > 400 && c.toDataURL(); }).then(h => h.jsonValue()); };
	const read = (p, src) => p.evaluate(async src => { await new Promise(r => { if (window.jsQR) return r(); const s = document.createElement('script'); s.src = 'jsQR.js'; s.onload = r; document.head.append(s); }); const i = new Image(); i.src = src; await i.decode(); const c = document.createElement('canvas'); c.width = i.width; c.height = i.height; const g = c.getContext('2d'); g.drawImage(i, 0, 0); return jsQR(g.getImageData(0, 0, c.width, c.height).data, c.width, c.height).data; }, src);
	const members = p => p.evaluate(() => KellerNet.room()?.members.map(m => m.name).join() ?? '');
	const until = (p, text) => p.waitForFunction(t => (KellerNet.room()?.members.map(m => m.name).join() ?? '') === t, text).then(() => true, () => false);

	const a = await device('Anna');
	await a.waitForFunction(() => KellerNet.state === 'ready'); await a.evaluate(() => KellerLobby.open());
	await a.click('text=Raum erstellen'); await a.click('text=Mitspieler einladen');
	const code = await read(a, await qr(a)), text = code.split('#')[1];
	check('the invitation is a link to this page (' + code.length + ' characters)', code.startsWith(url + '#KK3'));
	const sdp = await a.evaluate(t => KellerDirect.decode(t).sdp, text), hosts = [...sdp.matchAll(/typ host/g)].length, ips = [...sdp.matchAll(/udp \d+ (\S+)/g)].map(m => m[1]);
	check('it names only local addresses: ' + ips.join(' '), hosts > 0 && ips.every(i => /^(10\.|192\.168\.|172\.(1[6-9]|2\d|3[01])\.|169\.254\.|f[cd]|fe[89ab])|\.local$/.test(i)));
	check('public addresses are thrown away', await a.evaluate(() => { const s = ips => 'a=ice-ufrag:abcd\r\na=ice-pwd:abcdefghijklmnopqrstuv\r\na=fingerprint:sha-256 ' + Array(32).fill('AB').join(':') + '\r\n' + ips.map(i => `a=candidate:1 1 udp 1 ${i} 5000 typ host\r\n`).join(''); const d = KellerDirect.decode(KellerDirect.encode(s(['8.8.8.8', '2001:db8::1', '192.168.1.7', 'fd00::5']), false, 7)); let only = false; try { KellerDirect.encode(s(['8.8.8.8']), false, 7); } catch { only = true; } return only && !/8\.8\.8|2001/.test(d.sdp) && /192\.168\.1\.7 5000/.test(d.sdp) && /fd00:0000/.test(d.sdp) && d.mark === 7; }));
	if (process.env.SHOTS) await a.screenshot({ path: process.env.SHOTS + '/direct-1.png' });

	const b = await device('Ben', false, code);
	const answer = await qr(b); if (process.env.SHOTS) await b.screenshot({ path: process.env.SHOTS + '/direct-2.png' });
	check('the invited page asks for no camera and clears the address', !(await b.url()).includes('#'));
	await a.click('text=Weiter'); if (wait) await a.waitForTimeout(wait);
	await a.evaluate(s => show(s), answer); if (process.env.SHOTS) { await a.waitForTimeout(150); await a.screenshot({ path: process.env.SHOTS + '/direct-3.png' }); }
	check('the second player is in the room after both scans', await until(a, 'Anna,Ben') && await until(b, 'Anna,Ben'));

	await a.click('text=Mitspieler einladen'); const second = await qr(a);
	const c = await device('Cem'); await c.waitForFunction(() => KellerNet.state === 'ready'); await c.evaluate(() => KellerLobby.open());
	await c.click('text=Code scannen'); await c.evaluate(s => show(s), second);
	const back = await qr(c);
	await a.click('text=Weiter'); await a.click('text=Ohne Kamera'); await a.fill('#lobby details input', 'KK3falsch'); await a.click('text=Übernehmen');
	check('a wrong code is refused', await a.waitForSelector('text=nicht der passende Code').then(() => true, () => false));
	await a.fill('#lobby details input', await read(c, back)); await a.click('text=Übernehmen');
	check('the third player joins, scanned on the page and answered as text', await until(a, 'Anna,Ben,Cem') && await until(b, 'Anna,Ben,Cem') && await until(c, 'Anna,Ben,Cem'));
	check('a full room invites nobody else', await a.locator('text=Mitspieler einladen').count() === 0);
	if (process.env.SHOTS) await a.screenshot({ path: process.env.SHOTS + '/direct-4.png' });

	await a.click('text=Partie starten');
	const match = p => p.waitForFunction(() => { window.m ??= KellerNet.takeMatch(); return window.m; }).then(h => h.jsonValue()), starts = await Promise.all([a, b, c].map(match));
	check('all three get the same match and their own seat: ' + starts.map(s => s.split('|')[1]).join(), new Set(starts.map(s => s.split('|').filter((_, i) => i !== 1).join('|'))).size === 1 && starts.map(s => s.split('|')[1]).join() === '0,1,2');
	const log = (p, n) => p.waitForFunction(n => KellerNet.count() >= n && Array.from({ length: n }, (_, i) => String.fromCharCode(KellerNet.value(i))).join(''), n, { timeout: 25000 }).then(h => h.jsonValue(), () => '-');
	await b.evaluate(() => KellerNet.propose(0, 66)); await log(a, 1); await c.evaluate(() => KellerNet.propose(1, 67));
	check('decisions reach everybody in order', (await Promise.all([a, b, c].map(p => log(p, 2)))).join() === 'BC,BC,BC');
	await browsers[2].close();
	for (const p of [a, b]) await p.evaluate(() => KellerNet.waiting(2, 2));
	check('a bot takes over for a player who left', (await Promise.all([a, b].map(p => log(p, 3)))).join() === 'BC!,BC!');
	await browsers[0].close(); await b.evaluate(() => KellerNet.waiting(3, 0));
	check('the match goes on when the creator leaves', await log(b, 4) === 'BC!!');
	check('no page errors ' + errors.join(' / '), !errors.length);
	await Promise.all(browsers.map(b => b.close().catch(() => {}))); server.close();
	console.log(failed.length ? failed.length + ' failed' : 'all passed'); process.exit(failed.length ? 1 : 0);
})().catch(e => { console.log('FAIL', e.message.slice(0, 600)); process.exit(1); });
