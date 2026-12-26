// Rooms without any server: the devices talk to each other over WebRTC. A browser cannot search the network, so two QR
// codes introduce each pair of devices. There is no STUN or TURN server and every address outside the local network is
// thrown away, so a connection never leaves it.
(() => {
	const TAG = 'KK3', QUIET_MS = 5000, LINKS = 2;
	const bytesOf = s => new TextEncoder().encode(s);
	const base64 = b => btoa(String.fromCharCode(...b)).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, '');
	const unbase64 = s => Uint8Array.from(atob(s.replace(/-/g, '+').replace(/_/g, '/')), c => c.charCodeAt(0));
	const hex = b => Array.from(b, v => v.toString(16).padStart(2, '0')).join('');
	const unhex = s => Uint8Array.from(s.match(/../g) ?? [], h => parseInt(h, 16));

	// ---- addresses --------------------------------------------------------------------------------------------
	function v6(ip) {
		if (!/^[0-9a-f:]+$/i.test(ip)) return null;
		const [head, tail] = ip.split('::'), part = s => s ? s.split(':') : [];
		const a = part(head), b = part(tail), gap = 8 - a.length - b.length;
		if (tail === undefined ? gap : gap < 1) return null;
		return unhex([...a, ...Array(Math.max(0, gap)).fill('0'), ...b].map(w => w.padStart(4, '0')).join(''));
	}
	const localV4 = b => b[0] === 10 || b[0] === 172 && b[1] >> 4 === 1 || b[0] === 192 && b[1] === 168 || b[0] === 169 && b[1] === 254;
	const localV6 = b => (b[0] & 0xfe) === 0xfc || b[0] === 0xfe && (b[1] & 0xc0) === 0x80;
	// One address as kind and bytes, or null when it is not a local one. Browsers hide addresses behind a random .local name.
	function pack(ip) {
		if (/^[0-9a-f-]{36}\.local$/i.test(ip)) return [1, unhex(ip.slice(0, 36).replace(/-/g, ''))];
		if (/^\d+(\.\d+){3}$/.test(ip)) { const b = Uint8Array.from(ip.split('.'), Number); return localV4(b) ? [0, b] : null; }
		const b = v6(ip);
		return b && localV6(b) ? [2, b] : null;
	}
	function unpack(kind, b) {
		if (kind === 0) return localV4(b) ? b.join('.') : null;
		if (kind === 1) return hex(b).replace(/^(.{8})(.{4})(.{4})(.{4})(.{12})$/, '$1-$2-$3-$4-$5') + '.local';
		return localV6(b) ? hex(b).match(/.{4}/g).join(':') : null;
	}

	// ---- what a QR code carries: the few parts of a session description that differ -------------------------------
	function encode(sdp, answer, mark) {
		const line = k => sdp.match(new RegExp('^a=' + k + ':(.*)$', 'm'))?.[1].trim() ?? '';
		const ufrag = bytesOf(line('ice-ufrag')), pwd = bytesOf(line('ice-pwd')), print = unhex(line('fingerprint').replace(/^sha-256 /i, '').replace(/:/g, ''));
		if (print.length !== 32) throw new Error('fingerprint');
		const out = [answer ? 1 : 0, mark >> 8, mark & 255, ufrag.length, ...ufrag, pwd.length, ...pwd, ...print];
		let count = 0;
		for (const [, ip, port] of sdp.matchAll(/^a=candidate:\S+ 1 udp \d+ (\S+) (\d+) typ host/gim)) {
			const a = pack(ip);
			if (a && count++ < 4) out.push(a[0], ...a[1], port >> 8, port & 255);
		}
		if (!count) throw new Error('no local address');
		return TAG + base64(Uint8Array.from(out));
	}
	function decode(text) {
		const at = text.indexOf(TAG);
		if (at < 0) return null;
		try {
			const b = unbase64(text.slice(at + TAG.length).trim()); let i = 0;
			const take = n => { if (i + n > b.length) throw new Error('short'); return b.slice(i, i += n); };
			const word = () => { const s = new TextDecoder().decode(take(take(1)[0])); if (!/^[\w+/-]{4,256}$/.test(s)) throw new Error('ice'); return s; };
			const answer = take(1)[0] === 1, mark = take(2), ufrag = word(), pwd = word(), print = take(32), hosts = [];
			while (i < b.length) { const kind = take(1)[0], ip = unpack(kind, take(kind ? 16 : 4)), port = take(2); if (ip) hosts.push([ip, port[0] << 8 | port[1]]); }
			const sdp = ['v=0', 'o=- 1 2 IN IP4 127.0.0.1', 's=-', 't=0 0', 'a=group:BUNDLE 0', 'm=application 9 UDP/DTLS/SCTP webrtc-datachannel', 'c=IN IP4 0.0.0.0',
				'a=ice-ufrag:' + ufrag, 'a=ice-pwd:' + pwd, 'a=fingerprint:sha-256 ' + hex(print).toUpperCase().match(/../g).join(':'), 'a=setup:' + (answer ? 'active' : 'actpass'),
				'a=mid:0', 'a=sctp-port:5000', 'a=max-message-size:262144', ...hosts.map(([ip, port], n) => `a=candidate:${n + 1} 1 udp ${2122260223 - n} ${ip} ${port} typ host`), 'a=end-of-candidates', ''].join('\r\n');
			return { answer, mark: mark[0] << 8 | mark[1], sdp };
		} catch { return null; }
	}

	// ---- the transport: the creator's device passes everything on to the others -----------------------------------
	function start(tick, onLink) {
		const me = hex(crypto.getRandomValues(new Uint8Array(6))), peers = new Map(), links = new Set();
		let last = null, invite = null, waiting = null;
		const send = (link, m) => { if (link.channel.readyState === 'open') try { link.channel.send(JSON.stringify(m)); } catch {} };
		const others = (from, m) => { for (const l of links) if (l !== from) send(l, m); };
		function drop(link, id) { if (link.ids.delete(id) && peers.delete(id)) { if (link.host) others(link, { gone: id }); tick(); } }
		function lost(link) {
			if (!links.delete(link)) return;
			for (const id of [...link.ids]) drop(link, id);
			link.pc.close(); onLink('lost');
		}
		function open(host) {
			const pc = new RTCPeerConnection({ iceServers: [] }), link = { pc, host, ids: new Set(), seen: performance.now(), up: false };
			link.channel = pc.createDataChannel('keller', { negotiated: true, id: 0 });
			link.channel.onopen = () => {
				links.add(link); link.up = true; link.seen = performance.now();
				if (invite === link) invite = null;
				send(link, { hello: me, p: last });
				if (host) for (const [id, p] of peers) send(link, { id, p });
				onLink('open');
			};
			link.channel.onmessage = e => {
				let m; try { m = JSON.parse(e.data); } catch { return; }
				link.seen = performance.now();
				if (typeof m?.hello === 'string') { link.first = m.hello; if (!host) onLink('host', m.hello); m = { id: m.hello, p: m.p }; }
				// Only the creator's device speaks for others.
				const id = m?.id ?? link.first;
				if (typeof id !== 'string' || id === me || host && id !== link.first) return;
				if (m.gone) { if (!host) drop(link, m.gone); return; }
				if (m.p && typeof m.p === 'object') { link.ids.add(id); peers.set(id, m.p); if (host) others(link, { id, p: m.p }); tick(); }
			};
			link.channel.onclose = () => lost(link);
			pc.onconnectionstatechange = () => {
				if (pc.connectionState !== 'failed') return;
				// The answering side gives up early while people are still scanning; it keeps trying (see answer).
				if (link.up) lost(link); else if (host) { if (invite === link) invite = null; pc.close(); onLink('failed'); }
			};
			return link;
		}
		const gathered = pc => new Promise(done => {
			if (pc.iceGatheringState === 'complete') return done();
			pc.addEventListener('icegatheringstatechange', () => { if (pc.iceGatheringState === 'complete') done(); }); setTimeout(done, 2500);
		});
		// A sleeping phone falls silent without closing anything. It counts as gone until it speaks again.
		setInterval(() => {
			const t = performance.now();
			for (const l of [...links]) {
				if (l.pc.connectionState === 'closed') { lost(l); continue; }
				if (last) send(l, { id: me, p: last });
				if (l.host) for (const [id, p] of peers) if (!l.ids.has(id)) send(l, { id, p });
				if (t - l.seen > QUIET_MS) for (const id of [...l.ids]) drop(l, id);
			}
		}, 1000);
		// Leaving the page says goodbye at once instead of falling silent.
		addEventListener('pagehide', () => { for (const l of links) l.pc.close(); });
		return {
			kind: 'direct', me: () => me, connected: () => true, others: () => [...peers],
			publish: all => { last = all; others(null, { id: me, p: all }); },
			get free() { return [...links].filter(l => l.host).length < LINKS; },
			async invite() {
				invite?.pc.close();
				const link = invite = open(true), mark = crypto.getRandomValues(new Uint16Array(1))[0];
				await link.pc.setLocalDescription(await link.pc.createOffer()); await gathered(link.pc);
				link.mark = mark;
				return encode(link.pc.localDescription.sdp, false, mark);
			},
			async accept(text) {
				const d = decode(text);
				if (!d?.answer || !invite || d.mark !== invite.mark || invite.pc.signalingState !== 'have-local-offer') return false;
				await invite.pc.setRemoteDescription({ type: 'answer', sdp: d.sdp });
				return true;
			},
			cancel() { for (const l of [invite, waiting]) if (l && !l.up) l.pc.close(); invite = waiting = null; },
			async answer(text) {
				const d = decode(text);
				if (!d || d.answer) return null;
				for (const l of [...links]) if (!l.host) lost(l);
				const link = open(false);
				await link.pc.setRemoteDescription({ type: 'offer', sdp: d.sdp });
				await link.pc.setLocalDescription(await link.pc.createAnswer()); await gathered(link.pc);
				waiting?.pc.close(); waiting = link;
				const again = setInterval(() => {
					if (link.up || link.pc.connectionState === 'closed') { clearInterval(again); if (waiting === link) waiting = null; return; }
					for (const [candidate] of d.sdp.matchAll(/candidate:.*/g)) link.pc.addIceCandidate({ candidate, sdpMid: '0', sdpMLineIndex: 0 }).catch(() => {});
				}, 5000);
				return encode(link.pc.localDescription.sdp, true, d.mark);
			},
		};
	}

	// ---- QR codes ---------------------------------------------------------------------------------------------
	const loaded = {};
	const load = file => loaded[file] ??= new Promise((ok, no) => { const s = document.createElement('script'); s.src = file; s.onload = ok; s.onerror = no; document.head.append(s); });
	async function draw(canvas, text) {
		await load('qrcode.js');
		const code = window.qrcode(0, 'L'); code.addData(text); code.make();
		const n = code.getModuleCount(), edge = 4, size = Math.max(4, Math.floor(1000 / (n + edge * 2)));
		canvas.width = canvas.height = (n + edge * 2) * size;
		const c = canvas.getContext('2d'); c.fillStyle = '#fff'; c.fillRect(0, 0, canvas.width, canvas.height); c.fillStyle = '#000';
		for (let y = 0; y < n; ++y) for (let x = 0; x < n; ++x) if (code.isDark(y, x)) c.fillRect((x + edge) * size, (y + edge) * size, size, size);
	}
	// Calls found(text) for what the camera sees until it returns true. The result stops the camera.
	async function camera(video, found) {
		const stream = await navigator.mediaDevices.getUserMedia({ audio: false, video: { facingMode: { ideal: 'environment' }, width: { ideal: 1280 }, height: { ideal: 720 } } });
		let on = true, busy = false; const canvas = document.createElement('canvas'), c = canvas.getContext('2d', { willReadFrequently: true });
		const stop = () => { on = false; clearInterval(timer); for (const t of stream.getTracks()) t.stop(); video.srcObject = null; };
		video.muted = true; video.playsInline = true; video.setAttribute('playsinline', ''); video.srcObject = stream; video.play().catch(() => {});
		load('jsQR.js').catch(() => {});
		const timer = setInterval(async () => {
			if (busy || !window.jsQR || !video.videoWidth) return;
			busy = true;
			const k = Math.min(1, 800 / Math.max(video.videoWidth, video.videoHeight)), w = canvas.width = Math.round(video.videoWidth * k), h = canvas.height = Math.round(video.videoHeight * k);
			c.drawImage(video, 0, 0, w, h);
			const hit = window.jsQR(c.getImageData(0, 0, w, h).data, w, h, { inversionAttempts: 'dontInvert' });
			if (on && hit?.data && await found(hit.data)) stop();
			busy = false;
		}, 160);
		return stop;
	}
	window.KellerDirect = { TAG, supported: () => typeof RTCPeerConnection === 'function' && isSecureContext, start, draw, camera, encode, decode };
})();
