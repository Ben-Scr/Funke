// Rooms and lockstep for Kellerkrawall. Every device computes the same match from one seed and one shared list of
// decisions, so only those few characters travel. Three transports carry them: the live room of the page on claude.ai,
// Tools/LanServer in the local network, and direct.js without any server. All offer the same thing: each peer publishes
// one small object.
(() => {
	const VERSION = 3, SEATS = 3, GONE_MS = 4000, START_MS = 12000, TURN_MS = 45000;
	const now = () => performance.now();
	const listeners = new Set(), linkListeners = new Set();
	let transport = null, state = 'connecting', problem = '';
	const my = { v: VERSION, n: '', h: 0, r: null, t: 0, g: null, gid: null, L: '', P: null, H: null };
	let game = null, begun = false, pending = null;
	const finished = new Set(), seen = new Map(), joined = new Set();

	// ---- transports -------------------------------------------------------------------------------------------
	async function pageRoom() {
		const room = await window.claude.use('room');
		if (!room) return null;
		let dead = false;
		room.onPeers(() => tick(), () => { dead = true; state = 'off'; notify(); });
		return {
			kind: 'page',
			connected: () => !dead && room.connected(),
			me: () => room.peers().find(p => p.sameTab)?.peer ?? null,
			others: () => room.peers().filter(p => !p.sameTab && p.kind === 'viewer').map(p => [p.peer, p.presence]),
			publish: all => room.presence(all).catch(() => {}),
		};
	}
	async function lanServer() {
		const info = await fetch('lan/info').then(r => r.ok ? r.json() : null).catch(() => null);
		if (!info?.kellerkrawall) return null;
		const key = Array.from(crypto.getRandomValues(new Uint8Array(12)), b => b.toString(16).padStart(2, '0')).join('');
		const peers = new Map(); let me = null, last = null, busy = false, dirty = false;
		const events = new EventSource('lan/events?key=' + key);
		const send = async () => {
			if (busy) { dirty = true; return; }
			busy = true;
			do { dirty = false; await fetch('lan/presence?key=' + key, { method: 'POST', body: last }).catch(() => {}); } while (dirty);
			busy = false;
		};
		events.addEventListener('hello', e => { const d = JSON.parse(e.data); me = d.me; peers.clear(); for (const [id, p] of Object.entries(d.peers)) if (id !== me) peers.set(id, p); if (last) send(); tick(); });
		events.addEventListener('set', e => { const d = JSON.parse(e.data); if (d.id !== me) { peers.set(d.id, d.p); tick(); } });
		events.addEventListener('left', e => { peers.delete(JSON.parse(e.data).id); tick(); });
		return {
			kind: 'lan', urls: info.urls,
			connected: () => events.readyState === 1 && me !== null, me: () => me, others: () => [...peers],
			publish: all => { last = JSON.stringify(all); if (me) send(); },
		};
	}

	function direct() {
		if (!window.KellerDirect?.supported()) return null;
		return window.KellerDirect.start(() => tick(), (event, host) => {
			if (event === 'host') { if (!game) { my.r = host; my.t = Date.now(); } tick(); }
			for (const f of linkListeners) f(event);
		});
	}

	// ---- who is where -----------------------------------------------------------------------------------------
	const text = (v, max) => typeof v === 'string' ? v.replace(/[\u0000-\u001f|;,]/g, ' ').trim().slice(0, max) : '';
	function everyone() {
		const list = [];
		const me = transport?.me();
		if (me) list.push({ id: me, p: my, me: true });
		for (const [id, p] of transport?.others() ?? []) if (p && p.v === VERSION && typeof p.n === 'string') list.push({ id, p, me: false });
		return list;
	}
	// The creator sits first, then whoever came next. Every page sorts alike, so nobody has to hand out seats.
	const membersOf = (room, all = everyone()) => all.filter(e => e.p.r === room)
		.sort((a, b) => (b.id === room) - (a.id === room) || a.p.t - b.p.t || (a.id < b.id ? -1 : 1));
	function heroesOf(members) {
		const taken = new Set();
		return members.map(m => { let h = [0, 1, 2].includes(m.p.h) ? m.p.h : 0; while (taken.has(h)) h = (h + 1) % 3; taken.add(h); return h; });
	}
	function rooms() {
		const all = everyone(), ids = [...new Set(all.map(e => e.p.r).filter(Boolean))];
		return ids.map(id => { const m = membersOf(id, all); return { id, name: text(m[0].p.n, 14) || 'Jemand', count: Math.min(SEATS, m.length), playing: m.some(e => e.p.gid) }; });
	}
	function room() {
		if (!my.r) return null;
		const m = membersOf(my.r).slice(0, SEATS), heroes = heroesOf(m);
		return { id: my.r, host: !!m[0]?.me, busy: m.some(e => e.p.gid), members: m.map((e, i) => ({ id: e.id, name: text(e.p.n, 14) || 'Jemand', hero: heroes[i], me: e.me, playing: !!e.p.gid })) };
	}

	// ---- the match --------------------------------------------------------------------------------------------
	const here = id => id === transport?.me() || now() - (seen.get(id) ?? 0) < GONE_MS;
	function begin(g) {
		game = g; begun = true; pending = null; my.gid = g.id; my.L = ''; my.P = null; my.H = null; my.g = g;
		seen.clear(); joined.clear();
		for (const [id] of g.s) if (id) seen.set(id, now() + START_MS - GONE_MS);
	}
	const validGame = g => g && typeof g.id === 'string' && Number.isInteger(g.seed) && Array.isArray(g.s) && g.s.length === SEATS
		&& new Set(g.s.map(s => s?.[1])).size === SEATS && g.s.every(s => Array.isArray(s) && [0, 1, 2].includes(s[1]));

	let published = '';
	function tick() {
		if (!transport) return;
		const me = transport.me(), online = transport.connected();
		const next = me ? 'ready' : state === 'off' ? 'off' : 'connecting';
		if (next !== state) state = next;
		if (me && online) {
			const all = everyone();
			if (my.r && !game) {
				const m = membersOf(my.r, all);
				if (m.findIndex(e => e.me) >= SEATS) { problem = 'Der Raum ist schon voll.'; my.r = null; }
				for (const e of m) if (!game && validGame(e.p.g) && e.p.gid === e.p.g.id && !finished.has(e.p.g.id) && e.p.g.s.some(s => s[0] === me)) begin(e.p.g);
			}
			if (game) {
				const crew = all.filter(e => e.p.gid === game.id);
				for (const e of all) {
					if (e.p.gid === game.id) { seen.set(e.id, Math.max(seen.get(e.id) ?? 0, now())); joined.add(e.id); }
					else if (joined.has(e.id)) seen.set(e.id, -GONE_MS);
				}
				// The longest list wins; a page that fell behind simply catches up.
				for (const e of crew) {
					const log = text(e.p.L, 2000);
					if (log.length > my.L.length && log.startsWith(my.L)) my.L = log;
					else if (!log.startsWith(my.L) && !my.L.startsWith(log)) console.error('KellerNet: decisions diverged');
					if (!e.me && Array.isArray(e.p.H) && my.H && e.p.H[0] === my.H[0] && e.p.H[1] !== my.H[1]) console.error('KellerNet: matches diverged in round ' + my.H[0]);
				}
				const leader = game.s.find(([id]) => id && here(id))?.[0], waited = pending ? now() - pending.since : 0;
				const open = pending && pending.index === my.L.length;
				if (leader === me) {
					for (let again = true; again;) {
						again = false;
						for (const e of crew) if (Array.isArray(e.p.P) && e.p.P[0] === my.L.length && /^[!A-Z]$/.test(e.p.P[1])) { my.L += e.p.P[1]; again = true; break; }
					}
					if (open && pending.index === my.L.length && (!here(game.s[pending.seat][0]) || waited > TURN_MS)) my.L += '!';
				}
				// The leader's tab may be asleep: its timers still run, but it no longer knows whose turn it is.
				else if (open && waited > TURN_MS + 4000) my.P = [pending.index, '!'];
			}
		}
		const packed = JSON.stringify(my);
		if (packed !== published && me) { published = packed; transport.publish(JSON.parse(packed)); }
		notify();
	}
	let shown = '';
	function notify() {
		const view = JSON.stringify([state, rooms(), room(), !!game, problem]);
		if (view !== shown) { shown = view; for (const f of listeners) f(); }
	}

	const id = () => Math.random().toString(36).slice(2, 10);
	window.KellerNet = {
		// For the lobby
		get state() { return state; }, get kind() { return transport?.kind ?? null; }, get urls() { return transport?.urls ?? []; }, get playing() { return !!game; },
		rooms, room, takeProblem() { const p = problem; problem = ''; return p; },
		onChange(f) { listeners.add(f); f(); },
		// Introducing devices without a server (direct.js); null with every other transport
		get direct() { return transport?.kind === 'direct' ? transport : null; }, onLink(f) { linkListeners.add(f); },
		setName(n) { my.n = text(n, 14); tick(); },
		setHero(h) { const r = room(); if (r?.members.some(m => !m.me && m.hero === h)) return false; my.h = h; tick(); return true; },
		create() { if (state !== 'ready') return; my.r = transport.me(); my.t = Date.now(); tick(); },
		join(r) { my.r = r; my.t = Date.now(); tick(); },
		leaveRoom() { this.end(); my.r = null; tick(); },
		start() {
			const r = room();
			if (!r?.host || r.busy || game) return;
			const free = [0, 1, 2].filter(h => !r.members.some(m => m.hero === h));
			const seats = r.members.map(m => [m.id, m.hero, m.name]);
			while (seats.length < SEATS) seats.push(['', free.shift(), '']);
			begin({ id: id(), seed: Math.floor(Math.random() * 0x7fffffff), s: seats }); tick();
		},
		// For the game (Assets/Scripts/Net.cpp)
		takeMatch() { if (!begun || !game) return ''; begun = false; return [game.seed, game.s.findIndex(s => s[0] === transport.me()), ...game.s.map(s => s[1] + ',' + (s[0] ? text(s[2], 14) || 'Jemand' : ''))].join('|'); },
		count: () => my.L.length,
		value: i => i < my.L.length ? my.L.charCodeAt(i) : -1,
		waiting(index, seat) { pending = { index, seat, since: now() }; tick(); },
		propose(index, code) { my.P = [index, String.fromCharCode(code)]; tick(); },
		here: seat => !game || !game.s[seat][0] || here(game.s[seat][0]) ? 1 : 0,
		check(round, hash) { my.H = [round, hash]; tick(); },
		end() { if (game) { finished.add(game.id); game = null; begun = false; my.gid = null; my.g = null; my.L = ''; my.P = null; my.H = null; tick(); } },
	};
	(async () => {
		try { transport = window.claude?.use ? await pageRoom() : await lanServer() ?? direct(); } catch { transport = null; }
		if (!transport) state = 'off';
		notify(); tick();
		setInterval(tick, 250);
	})();
})();
