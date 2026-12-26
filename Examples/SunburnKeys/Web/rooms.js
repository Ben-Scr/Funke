// Rooms for playing together. The game and this file leave texts for each other as globals called sunburn..., see WebPage.cs and PartyLink.cs.
//
//   lobby presence  r: {c: code, n: name}     the room somebody is in; a room is open as long as anybody is in it
//   room presence   s: line, c: clothes       what somebody does, and what they wear (PartyState.cs)
//
// There is no host and nothing is kept: whoever comes gets the presence of the others at once.

const Every = 55, MostPeople = 8, MostState = 2600, MostClothes = 300;
const isCode = v => typeof v === 'string' && /^[a-z0-9]{4,12}$/.test(v);
const line = (v, most) => typeof v === 'string' && v.length <= most && !/[\n\t]/.test(v) ? v : '';
const name = v => typeof v === 'string' ? v.replace(/[^A-Za-z0-9 _.-]/g, '').trim().slice(0, 24) : '';
const who = v => String(v).replace(/[^A-Za-z0-9_-]/g, '_');
const newCode = () => Array.from(crypto.getRandomValues(new Uint8Array(8)), b => 'abcdefghjkmnpqrstuvwxyz23456789'[b % 31]).join('');

export function installRooms(win) {
  for (const k of ['Rooms', 'Room', 'Me', 'Others', 'State', 'Clothes']) win['sunburn' + k] = '';
  win.sunburnNoRooms = 'Connecting to the others on this page';
  let lobby = null, room = null, code = '', turn = 0, offs = [], told = '', worn = '', sending = false;

  const list = () => {
    const rooms = new Map();
    for (const p of lobby?.peers() ?? []) {
      const r = p.presence?.r;
      if (p.kind === 'agent' || p.sameTab || !r || !isCode(r.c)) continue;
      const known = rooms.get(r.c);
      if (known) known.people++; else rooms.set(r.c, { people: 1, name: name(r.n) || 'ROOM' });
    }
    win.sunburnRooms = [...rooms].slice(0, 12).map(([c, r]) => `${c}\t${Math.min(r.people, 99)}\t${r.name}`).join('\n');
  };

  const look = () => {
    if (!room) return;
    const peers = room.peers();
    win.sunburnMe = who(peers.find(p => p.sameTab)?.peer ?? '');
    win.sunburnOthers = peers.filter(p => !p.sameTab && p.kind !== 'agent' && line(p.presence?.s, MostState)).slice(0, MostPeople - 1)
      .map(p => `${who(p.peer)}\t${p.presence.s}\t${line(p.presence.c, MostClothes)}`).join('\n');
  };

  const leave = () => {
    turn++;
    offs.forEach(off => off()); offs = [];
    if (room) { const old = room; old.presence({ s: null, c: null }).catch(() => {}).finally(() => old.leave().catch(() => {})); }
    room = null; code = '';
    win.sunburnRoom = win.sunburnOthers = '';
    lobby?.presence({ r: null }).catch(() => {});
  };

  const join = async (to, called) => {
    leave();
    if (!lobby) return;
    const mine = turn, next = isCode(to) ? to : newCode();
    try {
      const came = await lobby.join(`sun-${next}`);
      if (mine !== turn) { came.leave().catch(() => {}); return; }
      if (came.peers().filter(p => !p.sameTab && p.kind !== 'agent').length >= MostPeople) { came.leave().catch(() => {}); return; }
      room = came; code = next; told = worn = '';
      offs = [room.onPeers(look, lost)];
      look();
      win.sunburnRoom = code;
      await lobby.presence({ r: { c: code, n: name(called) || 'ROOM' } });
    } catch (e) { console.warn('Room:', e?.code ?? e); if (mine === turn) leave(); }
  };

  const lost = e => {
    console.warn('Rooms:', e?.code ?? e);
    leave();
    win.sunburnNoRooms = e?.code === 'not_granted' || e?.code === 'revoked' ? none : 'The connection to the others was lost. Reload the page.';
  };
  const none = 'Rooms need this page opened in Claude, with you signed in.';

  Object.defineProperty(win, 'sunburnJoin', { set(v) { const [to, called] = String(v).split('\t'); if (to || called) join(to, called); else leave(); } });

  const tell = async () => {
    if (!room || sending || !room.connected()) return;
    const s = win.sunburnState, c = win.sunburnClothes, patch = {};
    if (s !== told && line(s, MostState)) patch.s = s;
    if (c !== worn && line(c, MostClothes)) patch.c = c;
    if (!Object.keys(patch).length) return;
    sending = true;
    try { await room.presence(patch); if (patch.s) told = s; if (patch.c) worn = c; } catch { /* the next one goes */ }
    sending = false;
  };

  (async () => {
    lobby = await win.claude?.use?.('room').catch(() => null) ?? null;
    if (!lobby) { win.sunburnNoRooms = none; return; }
    lobby.onConnection(on => { win.sunburnNoRooms = on ? '' : 'Connecting to the others on this page'; }, lost);
    lobby.onPeers(list, lost);
    setInterval(tell, Every);
  })();
}
