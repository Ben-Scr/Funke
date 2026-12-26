// A browser may refuse single graphics commands, which leaves the scene dark without a word. This shows the first few
// messages, ready to be copied, so a report from any phone names the cause.
(() => {
	const errors = [];
	let box = null;
	function report(message) {
		if (errors.length >= 4 || errors.includes(message)) return;
		errors.push(message); console.error('Kellerkrawall GPU: ' + message);
		if (box) return;
		box = document.createElement('button');
		box.type = 'button'; box.textContent = 'Grafikfehler: antippen zum Kopieren';
		box.style.cssText = 'position:fixed;left:50%;top:50%;transform:translate(-50%,-50%);z-index:6;padding:12px 18px;border:3px solid #1d1426;border-radius:16px;background:#e2533a;color:#fff;font:18px Lilita,system-ui,sans-serif';
		box.onclick = async () => {
			const text = ['Kellerkrawall', navigator.userAgent, ...errors].join('\n');
			try { await navigator.clipboard.writeText(text); box.remove(); }
			catch { const area = document.createElement('textarea'); area.value = text; area.readOnly = true; area.style.cssText = box.style.cssText + ';width:min(90vw,520px);height:40vh'; box.replaceWith(area); area.select(); }
		};
		document.body.append(box);
	}
	const adapter = window.GPUAdapter?.prototype, request = adapter?.requestDevice;
	if (!request) return;
	adapter.requestDevice = async function (...args) {
		const device = await request.apply(this, args);
		device.addEventListener('uncapturederror', e => report(e.error?.message || 'unbekannt'));
		device.lost.then(i => { if (i.reason !== 'destroyed') report('Gerät verloren: ' + i.message); });
		return device;
	};
})();
