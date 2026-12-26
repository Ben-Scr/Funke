// The room menu on top of the canvas. Plain HTML, so names can be typed with every keyboard and read by every reader.
(() => {
	const HEROES = [['Pola', '#f2a92c'], ['Ede', '#8d6bb0'], ['Mox', '#5f9a4c']];
	const FIRST = ['Flinke', 'Wilde', 'Schräge', 'Müde', 'Kühne', 'Leise'], SECOND = ['Socke', 'Gurke', 'Knolle', 'Kelle', 'Motte', 'Bürste'];
	const pick = a => a[Math.floor(Math.random() * a.length)];
	const saved = () => { try { return localStorage.getItem('keller-name'); } catch { return null; } };
	const el = (tag, props = {}, ...kids) => { const e = Object.assign(document.createElement(tag), props); e.append(...kids); return e; };

	const style = el('style', { textContent: `
#lobby{position:fixed;inset:0;z-index:5;display:none;place-items:center;padding:16px;background:rgba(18,10,28,.62);backdrop-filter:blur(5px);font:18px/1.35 Lilita,system-ui,sans-serif;color:#fbefd5;overflow:auto}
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
	root.append(el('main', {}, title, hint, label, note, body, foot));
	const button = (text, cls, act, disabled = false) => el('button', { type: 'button', textContent: text, className: cls, disabled, onclick: act });
	let open = false;

	function draw() {
		if (net.playing) { open = false; root.classList.remove('on'); return; }
		const problem = net.takeProblem(); if (problem) note.textContent = problem;
		root.classList.toggle('on', open);
		if (!open) return;
		const focus = document.activeElement?.dataset?.key, room = net.room();
		body.replaceChildren(); foot.replaceChildren();
		if (net.state !== 'ready') {
			title.textContent = 'Mit Freunden spielen'; label.hidden = true;
			hint.textContent = net.state === 'off' ? 'Hier gibt es gerade keine Verbindung zu anderen. Auf claude.ai musst du angemeldet sein. Im eigenen WLAN geht es über den LAN-Server aus dem Projekt.' : 'Verbindung wird aufgebaut …';
			foot.append(button('Zurück', '', close));
		} else if (!room) {
			title.textContent = 'Mit Freunden spielen'; label.hidden = false;
			hint.textContent = net.kind === 'lan' ? 'Alle in deinem Netzwerk sehen diese Räume. Adresse für die anderen: ' + net.urls.join(' oder ') : 'Räume sieht jeder, der diese Seite gerade offen hat.';
			const rooms = net.rooms();
			for (const r of rooms) {
				const full = r.count >= 3, b = button(r.playing ? 'Läuft' : full ? 'Voll' : 'Rein da!', 'ok', () => { note.textContent = ''; net.join(r.id); }, full || r.playing);
				b.dataset.key = 'join' + r.id; b.ariaLabel = 'Raum von ' + r.name + ' betreten';
				body.append(el('div', { className: 'item' }, el('span', {}, 'Raum von ' + r.name, el('br'), el('small', { textContent: r.count + ' von 3 Plätzen besetzt' })), b));
			}
			if (!rooms.length) body.append(el('div', { className: 'empty', textContent: 'Noch kein Raum da. Mach einen auf!' }));
			foot.append(button('Raum erstellen', 'go', () => { note.textContent = ''; net.create(); }), button('Zurück', '', close));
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
			if (room.host) foot.append(button(room.busy ? 'Warte auf die anderen' : room.members.length > 1 ? 'Partie starten' : 'Allein starten', 'go', () => net.start(), room.busy));
			else foot.append(el('p', { textContent: room.busy ? 'Die letzte Partie läuft noch.' : host.name + ' startet die Partie.', style: 'align-self:center' }));
			foot.append(button('Raum verlassen', '', () => { note.textContent = ''; net.leaveRoom(); }));
		}
		if (focus) root.querySelector(`[data-key="${CSS.escape(focus)}"]`)?.focus();
	}
	function close() { net.leaveRoom(); open = false; draw(); document.querySelector('canvas')?.focus(); }
	// The engine's full-page canvas moves everything else on the page into a hidden box, so the menu steps out of it again.
	window.KellerLobby = { get isOpen() { return open; }, open() { open = true; document.body.append(root); draw(); if (!matchMedia('(pointer:coarse)').matches) root.querySelector('.go')?.focus(); } };
	net.onChange(draw);
})();
