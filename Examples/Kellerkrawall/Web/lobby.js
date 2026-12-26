// The room menu on top of the canvas. Plain HTML, so names can be typed with every keyboard and read by every reader.
(() => {
	const HEROES = [['Pola', '#f2a92c'], ['Ede', '#8d6bb0'], ['Mox', '#5f9a4c']];
	const FIRST = ['Flinke', 'Wilde', 'Schräge', 'Müde', 'Kühne', 'Leise'], SECOND = ['Socke', 'Gurke', 'Knolle', 'Kelle', 'Motte', 'Bürste'];
	const pick = a => a[Math.floor(Math.random() * a.length)];
	const saved = () => { try { return localStorage.getItem('keller-name'); } catch { return null; } };
	const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };

	const style = el('style', { textContent: `
#lobby{position:fixed;inset:0;z-index:5;display:none;place-items:center;padding:16px;background:rgba(18,10,28,.62);-webkit-backdrop-filter:blur(5px);backdrop-filter:blur(5px);font:18px/1.35 Lilita,system-ui,sans-serif;color:#fbefd5;overflow:auto}
#lobby.on{display:grid}
#lobby *{box-sizing:border-box;font-family:inherit}
#lobby main{width:min(560px,100%);background:#2b1a3a;border:4px solid #1d1426;border-radius:26px;box-shadow:0 10px 0 #150d1e;padding:22px;display:grid;gap:14px;animation:lob .28s cubic-bezier(.2,1.5,.5,1)}
@keyframes lob{from{transform:scale(.86) translateY(24px);opacity:0}}
#lobby h2{margin:0;font-size:32px;line-height:1.05;font-weight:400;color:#f2b134}
#lobby p{margin:0;color:#cbb8dc;font-size:16px}
#lobby label{display:grid;gap:5px;font-size:16px;color:#cbb8dc}
#lobby input{font-size:20px;padding:10px 14px;border-radius:14px;border:3px solid #1d1426;background:#fbefd5;color:#1d1426;width:100%}
#lobby button{min-height:48px;padding:9px 18px;border:3px solid #1d1426;border-radius:16px;background:#4b3560;color:#fff;font-size:20px;cursor:pointer;box-shadow:0 4px 0 #150d1e;transition:transform .09s,box-shadow .09s,filter .15s}
#lobby button:hover:not(:disabled){filter:brightness(1.12)}#lobby button:active:not(:disabled){transform:translateY(3px);box-shadow:0 1px 0 #150d1e}
#lobby button:focus-visible,#lobby input:focus-visible{outline:3px solid #7de0d3;outline-offset:2px}
#lobby button:disabled{opacity:.5;cursor:default}
#lobby .go{background:#e2533a}#lobby .ok{background:#2fa79b}
#lobby .row{display:flex;gap:10px;flex-wrap:wrap}#lobby .row>*{flex:1 1 150px}
#lobby .list{display:grid;gap:8px}
#lobby .item{display:flex;align-items:center;gap:12px;background:#3d2750;border-radius:16px;padding:10px 12px}
#lobby .item span{flex:1;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}#lobby .item small{color:#cbb8dc;font-size:15px}
#lobby .dot{flex:none!important;width:36px;height:36px;border-radius:50%;border:3px solid #1d1426;display:grid;place-items:center;font-size:18px;color:#1d1426}
#lobby .empty{padding:16px;border:3px dashed #5a4270;border-radius:16px;text-align:center;color:#cbb8dc}
#lobby .note{color:#ffb39f}
#lobby .code{display:block;width:min(100%,340px,52vh);margin:auto;border-radius:14px;image-rendering:pixelated}
#lobby video{display:block;width:100%;max-height:44vh;object-fit:cover;border-radius:14px;background:#150d1e}
#lobby details{color:#cbb8dc;font-size:16px}#lobby details[open]{display:grid;gap:8px}#lobby summary{cursor:pointer;min-height:32px}
#lobby [hidden]{display:none!important}
@media(prefers-reduced-motion:reduce){#lobby main{animation:none}}` });
	const root = el('div', { id: 'lobby', role: 'dialog', ariaModal: 'true', ariaLabel: 'Mit Freunden spielen' });
	document.head.append(style); document.body.append(root);
	// The game listens for keys on the window; typing a name must not press buttons behind the menu.
	for (const type of ['keydown', 'keyup', 'keypress']) root.addEventListener(type, e => { if (type === 'keydown' && e.key === 'Escape') close(); e.stopPropagation(); });

	const net = window.KellerNet;
	const name = el('input', { id: 'keller-name', maxLength: 14, autocomplete: 'off', value: saved() || pick(FIRST) + ' ' + pick(SECOND) });
	name.addEventListener('input', () => { try { localStorage.setItem('keller-name', name.value); } catch {} net.setName(name.value); });
	net.setName(name.value);
	const title = el('h2'), hint = el('p'), note = el('p', { className: 'note', role: 'status' }), body = el('div', { className: 'list' }), foot = el('div', { className: 'row' });
	const label = el('label', { htmlFor: 'keller-name' }, 'Dein Name', name);
	const menu = el('main', {}, title, hint, label, note, body, foot), panel = el('main', { hidden: true });
	root.append(menu, panel);
	const button = (text, cls, act, disabled = false) => el('button', { type: 'button', textContent: text, className: cls, disabled, onclick: act });
	let open = false;

	// ---- meeting without a server: one QR code there, one back ----------------------------------------------------
	const TROUBLE = 'Das hat nicht geklappt. Beide Geräte müssen im selben WLAN sein. Gast-WLANs und VPNs sperren solche Verbindungen oft.';
	let stopCamera = null, step = 0;
	function closePanel(message = '') {
		++step; stopCamera?.(); stopCamera = null; net.direct?.cancel(); panel.hidden = true; panel.replaceChildren(); menu.hidden = false;
		if (message) note.textContent = message;
		draw();
	}
	function openPanel(heading, text, ...rest) {
		const say = el('p', { className: 'note', role: 'status' });
		panel.replaceChildren(el('h2', { textContent: heading }), el('p', { textContent: text }), ...rest, say, el('div', { className: 'row' }, button('Abbrechen', '', () => closePanel())));
		menu.hidden = true; panel.hidden = false; root.scrollTop = 0;
		return say;
	}
	const row = () => panel.lastElementChild;
	function byHand(code, taken) {
		const box = el('details', {}, el('summary', { textContent: 'Ohne Kamera: Code als Text' }));
		if (code) {
			const copy = button('Text kopieren', '', async () => { try { await navigator.clipboard.writeText(code); copy.textContent = 'Kopiert'; } catch { field.select(); } });
			const field = el('input', { value: code, readOnly: true, ariaLabel: 'Code zum Kopieren' });
			box.append(field, copy);
		}
		if (taken) {
			const field = el('input', { placeholder: 'Code vom anderen Gerät', autocomplete: 'off', ariaLabel: 'Code vom anderen Gerät' });
			box.append(field, button('Übernehmen', 'ok', () => taken(field.value)));
		}
		return box;
	}
	async function look(video, say, found, mine) {
		try {
			const stop = await window.KellerDirect.camera(video, found);
			if (mine === step) stopCamera = stop; else stop();
		} catch { if (mine === step) { video.hidden = true; say.textContent = 'Ohne Kamerazugriff geht es mit dem Text darunter.'; } }
	}
	async function invite() {
		const mine = ++step, video = el('video', { hidden: true });
		const say = openPanel('Mitspieler einladen', 'Einen Moment …', video), text = panel.children[1];
		// The camera comes first: with it allowed, browsers name the real local address, which connects more reliably.
		const found = async t => { const ok = await net.direct.accept(t).catch(() => false); if (ok && mine === step) say.textContent = 'Verbinde …'; return ok; };
		const by = async t => { if (!await found(t)) say.textContent = 'Das ist nicht der passende Code.'; };
		await look(video, say, found, mine);
		if (mine !== step) return;
		let code; try { code = await net.direct.invite(); } catch { return closePanel(TROUBLE); }
		if (mine !== step) return;
		const link = location.href.split('#')[0] + '#' + code, canvas = el('canvas', { className: 'code', role: 'img', ariaLabel: 'QR-Code zum Mitspielen' });
		await window.KellerDirect.draw(canvas, link);
		if (mine !== step) return;
		const give = byHand(link), take = byHand('', by), seen = !video.hidden || stopCamera;
		text.textContent = 'Schritt 1 von 2: Der Mitspieler scannt diesen Code mit der Kamera-App. Er muss im selben WLAN sein.';
		video.before(canvas); video.after(give);
		row().prepend(button('Weiter', 'go', e => {
			e.currentTarget.remove(); canvas.remove(); give.replaceWith(take); video.hidden = !seen; video.play().catch(() => {}); if (!seen) take.open = true;
			text.textContent = 'Schritt 2 von 2: Auf dem anderen Gerät steht jetzt auch ein Code. Halte deine Kamera darauf.';
		}));
	}
	async function reply(offer) {
		const mine = ++step;
		if (!net.direct) return;
		open = true; root.classList.add('on'); document.body.append(root);
		const canvas = el('canvas', { className: 'code', role: 'img', ariaLabel: 'QR-Code als Antwort' });
		const say = openPanel('Fast drin!', 'Halte diesen Code vor die Kamera des anderen Geräts. Dort vorher auf „Weiter“ tippen.', canvas);
		const code = await net.direct.answer(offer).catch(() => null);
		if (mine !== step) return;
		if (!code) return closePanel('Der Code passt nicht. Lass dir im Raum einen neuen zeigen.');
		canvas.after(byHand(code));
		await window.KellerDirect.draw(canvas, code);
		if (mine === step) say.textContent = '';
	}
	async function scan() {
		const mine = ++step, video = el('video'), found = async t => { const d = window.KellerDirect.decode(t); if (!d || d.answer) return false; setTimeout(() => { if (mine === step) reply(t); }); return true; };
		const say = openPanel('Raum betreten', 'Halte die Kamera auf den Code im Raum des anderen Geräts.', video);
		video.after(byHand('', async t => { if (!await found(t)) say.textContent = 'Das ist kein gültiger Code.'; }));
		await look(video, say, async t => { const ok = await found(t); if (ok) stopCamera = null; return ok; }, mine);
	}
	net.onLink(event => {
		if (event === 'open') { note.textContent = ''; if (!panel.hidden) closePanel(); }
		else if (event === 'failed') { if (!panel.hidden) closePanel(TROUBLE); }
		else if (event === 'lost' && !net.playing) note.textContent = 'Ein Gerät hat die Verbindung verloren.';
	});
	// A scanned invitation opens the page with the code behind the #.
	function invited() {
		const at = location.hash.indexOf(window.KellerDirect?.TAG ?? '\n');
		if (at < 0 || !net.direct || net.playing) return;
		const code = location.hash.slice(at); history.replaceState(null, '', location.pathname + location.search); reply(code);
	}
	addEventListener('hashchange', invited);

	function draw() {
		if (net.playing) { if (!panel.hidden) closePanel(); open = false; root.classList.remove('on'); return; }
		const problem = net.takeProblem(); if (problem) note.textContent = problem;
		root.classList.toggle('on', open);
		if (!open) return;
		const focus = document.activeElement?.dataset?.key, room = net.room();
		body.replaceChildren(); foot.replaceChildren();
		if (net.state !== 'ready') {
			title.textContent = 'Mit Freunden spielen'; label.hidden = true;
			hint.textContent = net.state === 'off' ? window.claude ? 'Auf claude.ai geht das nur angemeldet. Ganz ohne Konto und Server, direkt im WLAN, geht es mit der eigenen Webseite des Spiels.' : 'Dieser Browser lässt keine Verbindungen zu anderen Geräten zu.' : 'Verbindung wird aufgebaut …';
			foot.append(button('Zurück', '', close));
		} else if (!room) {
			title.textContent = 'Mit Freunden spielen'; label.hidden = false;
			hint.textContent = net.kind === 'lan' ? 'Alle in deinem Netzwerk sehen diese Räume. Adresse für die anderen: ' + net.urls.join(' oder ') : net.direct ? 'Eure Geräte verbinden sich direkt im WLAN, ohne Server. Einer erstellt den Raum, die anderen scannen seinen Code.' : 'Räume sieht jeder, der diese Seite gerade offen hat.';
			const rooms = net.rooms();
			for (const r of rooms) {
				const full = r.count >= 3, b = button(r.playing ? 'Läuft' : full ? 'Voll' : 'Rein da!', 'ok', () => { note.textContent = ''; net.join(r.id); }, full || r.playing);
				b.dataset.key = 'join' + r.id; b.ariaLabel = 'Raum von ' + r.name + ' betreten';
				body.append(el('div', { className: 'item' }, el('span', {}, 'Raum von ' + r.name, el('br'), el('small', { textContent: r.count + ' von 3 Plätzen besetzt' })), b));
			}
			if (!rooms.length && !net.direct) body.append(el('div', { className: 'empty', textContent: 'Noch kein Raum da. Mach einen auf!' }));
			foot.append(button('Raum erstellen', 'go', () => { note.textContent = ''; net.create(); }), ...(net.direct ? [button('Code scannen', 'ok', () => { note.textContent = ''; scan(); })] : []), button('Zurück', '', close));
		} else {
			const host = room.members[0];
			title.textContent = 'Raum von ' + host.name; label.hidden = false;
			hint.textContent = 'Wähl deine Figur. Freie Plätze übernimmt der Computer.';
			HEROES.forEach(([hero, colour], h) => {
				const m = room.members.find(x => x.hero === h);
				const dot = el('span', { className: 'dot', textContent: hero[0], style: 'background:' + colour });
				const line = el('span', {}, hero, el('br'), el('small', { textContent: !m ? 'frei' : m.me ? 'das bist du' : m.name + (m.playing ? ' ist noch in der letzten Partie' : '') }));
				const b = button(m?.me ? 'Gewählt' : m ? 'Besetzt' : 'Nehmen', m?.me ? 'ok' : '', () => { if (!net.setHero(h)) note.textContent = 'Die Figur ist schon weg.'; }, !!m);
				b.dataset.key = 'hero' + h; b.ariaLabel = hero + ' nehmen';
				body.append(el('div', { className: 'item' }, dot, line, b));
			});
			if (room.host && net.direct?.free && room.members.length < 3 && !room.busy) foot.append(button('Mitspieler einladen', 'ok', () => { note.textContent = ''; invite(); }));
			if (room.host) foot.append(button(room.busy ? 'Warte auf die anderen' : room.members.length > 1 ? 'Partie starten' : 'Allein starten', 'go', () => net.start(), room.busy));
			else foot.append(el('p', { textContent: room.busy ? 'Die letzte Partie läuft noch.' : host.name + ' startet die Partie.', style: 'align-self:center' }));
			foot.append(button('Raum verlassen', '', () => { note.textContent = ''; net.leaveRoom(); }));
		}
		if (focus) root.querySelector(`[data-key="${CSS.escape(focus)}"]`)?.focus();
	}
	function close() { if (!panel.hidden) return closePanel(); net.leaveRoom(); open = false; draw(); document.querySelector('canvas')?.focus(); }
	// The engine's full-page canvas moves everything else on the page into a hidden box, so the menu steps out of it again.
	window.KellerLobby = { get isOpen() { return open; }, open() { open = true; document.body.append(root); draw(); if (!matchMedia('(pointer:coarse)').matches) root.querySelector('.go')?.focus(); } };
	net.onChange(draw);
	const wait = setInterval(() => { if (net.state !== 'connecting') { clearInterval(wait); invited(); } }, 100);
})();
