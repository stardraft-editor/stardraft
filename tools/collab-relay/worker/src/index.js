// StarDraft's collaboration relay on Cloudflare (collab.stardraft.app): the same protocol as ../relay.mjs, with a
// Durable Object for each room (WebSocket hibernation: an idle room costs nothing). It forwards encrypted frames between
// the host and each member and cannot read them; it keeps a room's two link tokens and its host token (hashes, not the
// secrets) while the room is open, and nothing after. It logs no addresses, room ids or contents.
//
// Usage totals (Workers Analytics Engine, binding USAGE, dataset stardraft_collab), anonymous: a data point for each
// room that starts, each room that ends and each request that a limit refuses, with numbers only. No address, room id,
// token, display name, chat or map content goes in (the relay cannot read names, chat or maps: they are encrypted).
// A room's end has its minutes, the most people in it at once, its joins and its host's reconnects. Query: ../usage.mjs.
//
// A host that loses its connection gets the room back with the host token ({"t":"resume"}) for HOST_GRACE_MS: the
// members' connections close then (they come back and wait for the host); a resume also closes them (a new host).
//
// Keep-alive: a client sends {"t":"ping"} when it heard nothing for PING_S seconds (the room's first answer says
// "ping": PING_S); the runtime answers {"t":"pong"} without waking the room (setWebSocketAutoResponse), so a quiet
// session does not drop. A ping is not data: a room with pings only still ends after IDLE_MS.
//
//   GET /                the server's name
//   GET /j/<room>        an invite link's page: it opens stardraft://join?link=... (the program asks first)
//   GET /relay           WebSocket: a host makes a room ({"t":"create",...})
//   GET /relay/<room>    WebSocket: a member joins it ({"t":"join",...})

const MAX_FRAME = 1024 * 1024;  // (a 256 x 256 map's terrain at join is about 530 KB)
const MAX_TEXT = 4096;
const MAX_MEMBERS = 8;
const MAX_SOCKETS = 16;  // in a room, with the ones that did not join yet
const ROOM_LIFETIME_MS = 24 * 3600e3;
const IDLE_MS = 30 * 60e3;
const HELLO_MS = 10e3;
const HOST_GRACE_MS = 120e3;  // a room waits this long for its host to come back (Session::kReconnectFor)
const PING_S = 25;  // seconds: a client pings when it heard nothing for this long (Cloudflare ends sockets idle for 100 s)
const PING = '{"t":"ping"}', PONG = '{"t":"pong"}';
const DATA_SAVE_MS = 60e3;  // the time of the last data goes into storage at most this often (it must outlive hibernation)
const RATE = {
  host: { bytes: 8 << 20, burstBytes: 16 << 20, msgs: 1500, burstMsgs: 3000 },
  member: { bytes: 1 << 20, burstBytes: 2 << 20, msgs: 100, burstMsgs: 200 },
  none: { bytes: 8192, burstBytes: 8192, msgs: 4, burstMsgs: 4 },
};
// One usage data point (see the top): blob 1 the event, blob 2 a reason (a fixed word); doubles: the event's numbers.
function usage(env, event, reason = '', numbers = []) {
  try { env?.USAGE?.writeDataPoint({ indexes: [event], blobs: [event, reason], doubles: numbers }); } catch { /* (no usage is no error) */ }
}

const ROOM_RE = /^[A-Za-z0-9_-]{12}$/;
const TOKEN_RE = /^[0-9a-f]{64}$/;

function randomId() {  // (72 bits: 12 characters; the link's secret is what keeps a room closed)
  const b = new Uint8Array(9);
  crypto.getRandomValues(b);
  return btoa(String.fromCharCode(...b)).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, '');
}
function sameToken(a, b) {
  if (typeof a !== 'string' || typeof b !== 'string' || a.length !== 64 || b.length !== 64) return false;
  const x = new TextEncoder().encode(a), y = new TextEncoder().encode(b);
  return crypto.subtle.timingSafeEqual(x, y);
}
const validToken = (t) => t === null || (typeof t === 'string' && TOKEN_RE.test(t));

const SECURITY_HEADERS = {
  'Cache-Control': 'no-store',
  'Referrer-Policy': 'no-referrer',
  'X-Content-Type-Options': 'nosniff',
  'X-Frame-Options': 'DENY',
  'Strict-Transport-Security': 'max-age=31536000',
};

const SITE = 'https://stardraft.app';  // (the program's site: the invite page takes its logo and look)

function landingPage() {
  const nonce = randomId();
  const html = `<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>StarDraft 2 collaborative editing</title>
<link rel="icon" type="image/png" sizes="32x32" href="${SITE}/assets/app-32.png">
<link rel="stylesheet" href="https://fonts.googleapis.com/css2?family=Chakra+Petch:wght@500;600&family=IBM+Plex+Sans:wght@400;500;600&display=swap">
<style nonce="${nonce}">
:root{--bg:#0c0e11;--raise:#13161a;--line:#252a31;--grid:rgba(92,224,150,0.06);--text:#e9e5dc;--muted:#8e939b;--accent:#5ce096;--on-accent:#04130a;
--display:"Chakra Petch",system-ui,sans-serif;--sans:"IBM Plex Sans",system-ui,sans-serif}
*{box-sizing:border-box}
body{margin:0;min-height:100vh;display:flex;flex-direction:column;background:var(--bg);color:var(--text);font:16px/1.6 var(--sans);-webkit-font-smoothing:antialiased;position:relative}
body::before{content:"";position:fixed;inset:0;pointer-events:none;background-image:linear-gradient(var(--grid) 1px,transparent 1px),linear-gradient(90deg,var(--grid) 1px,transparent 1px);
background-size:32px 32px;background-position:-1px -1px;-webkit-mask-image:linear-gradient(#000 40%,transparent);mask-image:linear-gradient(#000 40%,transparent)}
nav,main,footer{position:relative;width:100%;max-width:40em;margin:0 auto;padding:0 24px}
nav{padding-top:20px;padding-bottom:20px}
.home{display:inline-flex;align-items:center;gap:10px;font:600 1rem var(--display);color:var(--text);text-decoration:none}
.home img{width:24px;height:24px}
main{flex:1;display:flex;flex-direction:column;justify-content:center;padding-top:32px;padding-bottom:48px;border-top:1px solid var(--line)}
h1{font:600 clamp(1.8rem,5vw,2.4rem)/1.2 var(--display);letter-spacing:.01em;margin:0 0 16px;display:flex;align-items:center;gap:14px}
h1 img{width:1.1em;height:1.1em;filter:drop-shadow(0 0 24px rgba(92,224,150,.25))}
.lede{font-size:1.2rem;margin:0 0 24px}
.btn{display:inline-block;padding:12px 20px;text-decoration:none;font-weight:600;font-size:.95rem;border:1px solid var(--accent);border-radius:2px;background:var(--accent);color:var(--on-accent)}
.btn:hover{filter:brightness(1.08)}
p.s{color:var(--muted);font-size:.9rem;margin:16px 0 0}
p.s b{color:var(--text);font-weight:500}
footer{padding-top:16px;padding-bottom:24px;color:var(--muted);font-size:.85rem}
footer a{color:inherit;text-underline-offset:2px}footer a:hover{color:var(--accent)}</style></head>
<body><nav><a class="home" href="${SITE}/"><img src="${SITE}/assets/app-32.png" alt="">StarDraft 2</a></nav>
<main><h1><img src="${SITE}/assets/app-256.png" alt="">Collaborative editing</h1><p class="lede" id="what">You have an invite to a StarDraft 2 session.</p>
<p><a class="btn" id="open" href="#">Open in StarDraft 2</a></p>
<p class="s">Nothing happens? Start StarDraft 2, select <b>File &gt; Collaborative editing &gt; Join session</b> and paste the address of this page.</p>
<p class="s">The map goes between the programs end to end encrypted. This server cannot read it.</p></main>
<footer>No StarDraft 2 yet? <a href="${SITE}/">Get it at stardraft.app</a></footer>
<script nonce="${nonce}">
const f = location.hash.slice(1);
if (/^[ev][A-Za-z0-9_-]{22}$/.test(f)) {
  document.getElementById('what').textContent = f[0] === 'e' ? 'You have an invite to edit in a StarDraft 2 session.' : 'You have an invite to view a StarDraft 2 session.';
  const link = 'stardraft://join?link=' + encodeURIComponent(location.href);
  const a = document.getElementById('open');
  a.href = link;
  // Only a tab's first load opens the program: a browser that brings the tab back when it starts (the tab's
  // sessionStorage comes back with it) shows the button and does not start StarDraft 2 again.
  let first = true;
  const key = 'opened:' + location.pathname + location.hash;  // (each invite: a new invite in the same tab opens)
  try { first = !sessionStorage.getItem(key); sessionStorage.setItem(key, '1'); } catch (e) {}
  if (first) location.href = link;
} else {
  document.getElementById('what').textContent = 'This invite link is not complete. Ask for the link again.';
  document.getElementById('open').remove();
}
</script></body></html>`;
  return new Response(html, {
    headers: {
      ...SECURITY_HEADERS,
      'Content-Type': 'text/html; charset=utf-8',
      'Content-Security-Policy': `default-src 'none'; script-src 'nonce-${nonce}'; style-src 'nonce-${nonce}' https://fonts.googleapis.com; font-src https://fonts.gstatic.com; img-src ${SITE}; base-uri 'none'; form-action 'none'; frame-ancestors 'none'`,
    },
  });
}

export default {
  async fetch(req, env) {
    const url = new URL(req.url);
    if (req.method !== 'GET') return new Response(null, { status: 405 });
    if (url.pathname === '/') return new Response('StarDraft collaboration relay\n', { headers: { ...SECURITY_HEADERS, 'Content-Type': 'text/plain' } });
    if (/^\/j\/[A-Za-z0-9_-]{12}$/.test(url.pathname)) return landingPage();
    const m = url.pathname.match(/^\/relay(?:\/([A-Za-z0-9_-]{12}))?$/);
    if (!m) return new Response('Not found\n', { status: 404 });
    if (req.headers.get('Upgrade') !== 'websocket') return new Response('WebSocket only\n', { status: 426 });
    const ip = req.headers.get('CF-Connecting-IP') || 'none';
    const limit = m[1] ? env.JOIN_LIMIT : env.CREATE_LIMIT;
    if (limit && !(await limit.limit({ key: ip })).success) {
      usage(env, 'refused', m[1] ? 'join-rate' : 'create-rate');
      return new Response('Too many requests\n', { status: 429 });
    }
    const room = m[1] || randomId();
    const stub = env.ROOMS.get(env.ROOMS.idFromName(room));
    const headers = new Headers(req.headers);
    headers.set('X-Room', room);  // (set here: a client cannot choose them)
    headers.set('X-Create', m[1] ? '0' : '1');
    return stub.fetch(new Request(req.url, { headers }));
  },
};

export class Room {
  constructor(ctx, env) {
    this.ctx = ctx;
    this.env = env;
    this.buckets = new Map();  // socket -> token bucket (in memory: a room that wakes from hibernation starts full)
    // The time of the last data. In memory it goes when the room hibernates, so it is also in storage ('lastData',
    // written at most each DATA_SAVE_MS): the alarm reads the newer of the two.
    this.lastData = 0;
    this.lastSaved = 0;
    if (typeof WebSocketRequestResponsePair === 'function') ctx.setWebSocketAutoResponse(new WebSocketRequestResponsePair(PING, PONG));
  }

  noteData(now) {
    this.lastData = now;
    if (now - this.lastSaved < DATA_SAVE_MS) return;
    this.lastSaved = now;
    this.ctx.storage.put('lastData', now);  // (no await: the runtime keeps the order of writes)
  }

  async fetch(req) {
    const create = req.headers.get('X-Create') === '1', room = req.headers.get('X-Room');
    if (!ROOM_RE.test(room || '')) return new Response(null, { status: 400 });
    if (this.ctx.getWebSockets().length >= MAX_SOCKETS) return new Response('Room is full\n', { status: 429 });
    const meta = await this.ctx.storage.get('meta');
    if (create && meta) return new Response(null, { status: 409 });
    const pair = new WebSocketPair();
    const [client, server] = Object.values(pair);
    this.ctx.acceptWebSocket(server);
    server.serializeAttachment({ role: null, id: 0, create, room, at: Date.now() });
    if (!create && !meta) {  // (one answer for a room that is not there and a wrong token)
      server.send(JSON.stringify({ t: 'error', code: 'not-found' }));
      server.close(1008, 'not found');
    } else {
      await this.ctx.storage.setAlarm(Date.now() + HELLO_MS + 1000);
    }
    return new Response(null, { status: 101, webSocket: client });
  }

  sockets(role) {
    return this.ctx.getWebSockets().filter((w) => {
      const a = w.deserializeAttachment();
      return a && (role === undefined || a.role === role);
    });
  }
  hostSocket() { return this.sockets('host')[0]; }
  memberSocket(id) { return this.sockets('member').find((w) => w.deserializeAttachment().id === id); }

  spend(ws, role, bytes) {
    const r = RATE[role || 'none'], now = Date.now();
    let b = this.buckets.get(ws);
    if (!b || b.role !== role) b = { role, t: now, bytes: r.burstBytes, msgs: r.burstMsgs };
    const dt = (now - b.t) / 1000;
    b.t = now;
    b.bytes = Math.min(r.burstBytes, b.bytes + dt * r.bytes) - bytes;
    b.msgs = Math.min(r.burstMsgs, b.msgs + dt * r.msgs) - 1;
    this.buckets.set(ws, b);
    return b.bytes >= 0 && b.msgs >= 0;
  }

  send(ws, data) { try { ws.send(data); } catch { /* (gone) */ } }
  close(ws, code, why) { try { ws.close(code, why); } catch { /* (gone) */ } }

  async end(why) {
    const meta = await this.ctx.storage.get('meta');
    if (meta) {  // (minutes, the most people at once with the host, joins, the host's reconnects)
      usage(this.env, 'room-end', why, [(Date.now() - meta.created) / 60e3, meta.peak || 1, meta.joins || 0, meta.resumes || 0]);
    }
    for (const w of this.ctx.getWebSockets()) this.close(w, 1000, why);
    await this.ctx.storage.deleteAll();
    await this.ctx.storage.deleteAlarm();
  }

  async webSocketMessage(ws, msg) {
    const a = ws.deserializeAttachment();
    const size = typeof msg === 'string' ? msg.length : msg.byteLength;
    if (size > (typeof msg === 'string' ? MAX_TEXT : MAX_FRAME)) return this.close(ws, 1009, 'too big');
    if (msg === PING) return this.send(ws, PONG);  // (the runtime answers it itself; this is for a runtime that does not)
    if (!this.spend(ws, a.role, size)) return this.close(ws, 1008, 'rate');
    if (typeof msg !== 'string') return this.binary(ws, a, msg);
    let m;
    try { m = JSON.parse(msg); } catch { return this.close(ws, 1003, 'json'); }
    if (!m || typeof m !== 'object' || typeof m.t !== 'string') return this.close(ws, 1003, 'json');
    if (!a.role) {
      if (a.create && m.t === 'create') return this.create(ws, a, m);
      if (!a.create && m.t === 'join') return this.join(ws, a, m);
      if (!a.create && m.t === 'resume') return this.resume(ws, a, m);
      return this.close(ws, 1008, 'hello');
    }
    if (a.role !== 'host') return this.close(ws, 1008, 'not host');
    if (m.t === 'tokens') {
      if (!validToken(m.view) || !validToken(m.edit)) return this.close(ws, 1003, 'token');
      const meta = await this.ctx.storage.get('meta');
      meta.view = m.view, meta.edit = m.edit;
      await this.ctx.storage.put('meta', meta);
      return this.send(ws, JSON.stringify({ t: 'tokens-ok' }));
    }
    if (m.t === 'kick' && Number.isInteger(m.id)) {
      const w = this.memberSocket(m.id);
      if (w) {
        w.serializeAttachment({ ...w.deserializeAttachment(), role: 'gone' });
        this.close(w, 1000, 'removed');
      }
      return;
    }
    if (m.t === 'close') return this.end('closed');
    this.close(ws, 1003, 'unknown');
  }

  async create(ws, a, m) {
    if (m.v !== 1) return this.close(ws, 1008, 'version');
    if (!validToken(m.view) || !validToken(m.edit) || (!m.view && !m.edit) || !validToken(m.host ?? null) || !validToken(m.member ?? null)) return this.close(ws, 1003, 'token');
    if (await this.ctx.storage.get('meta')) return this.close(ws, 1008, 'exists');
    const created = Date.now();
    await this.ctx.storage.put('meta', { view: m.view, edit: m.edit, host: m.host ?? null, member: m.member ?? null, created, next: 1, hostGone: 0, peak: 1, joins: 0, resumes: 0 });
    usage(this.env, 'room-start');
    ws.serializeAttachment({ ...a, role: 'host', id: 0 });
    this.lastSaved = 0;
    this.noteData(created);
    await this.ctx.storage.setAlarm(created + 60e3);
    this.send(ws, JSON.stringify({ t: 'created', room: a.room, expires: created + ROOM_LIFETIME_MS, ping: PING_S }));
  }

  async join(ws, a, m) {
    const notFound = () => {
      this.send(ws, JSON.stringify({ t: 'error', code: 'not-found' }));
      this.close(ws, 1008, 'not found');
    };
    const meta = await this.ctx.storage.get('meta');
    const host = this.hostSocket();
    if (m.v !== 1 || m.room !== a.room || !meta || (!host && !meta.host) || !(sameToken(m.token, meta.view) || sameToken(m.token, meta.edit) || sameToken(m.token, meta.member))) return notFound();
    const people = this.sockets('member').length + this.sockets('waiting').length;
    if (people >= MAX_MEMBERS) {
      usage(this.env, 'refused', 'full');
      this.send(ws, JSON.stringify({ t: 'error', code: 'full' }));
      return this.close(ws, 1008, 'full');
    }
    const id = meta.next++;
    meta.joins = (meta.joins || 0) + 1;
    meta.peak = Math.max(meta.peak || 1, people + 2);  // (the host, the others and this one)
    await this.ctx.storage.put('meta', meta);
    if (!host) {  // (the host's connection was lost: the member waits for it)
      ws.serializeAttachment({ ...a, role: 'waiting', id });
      return;
    }
    ws.serializeAttachment({ ...a, role: 'member', id });
    this.send(ws, JSON.stringify({ t: 'joined', id, ping: PING_S }));
    this.send(host, JSON.stringify({ t: 'peer', id }));
  }

  // The host (or a new host it handed the room to) with the host token: the room is its again. The members connected
  // to the one before have its keys: their connections close (they come back); the waiting members join now.
  async resume(ws, a, m) {
    const meta = await this.ctx.storage.get('meta');
    if (m.v !== 1 || m.room !== a.room || !meta || !meta.host || !sameToken(m.token ?? m.host, meta.host) || !validToken(m.view) ||
        !validToken(m.edit) || !validToken(m.host) || !m.host || !validToken(m.member ?? null)) {
      this.send(ws, JSON.stringify({ t: 'error', code: 'not-found' }));
      return this.close(ws, 1008, 'not found');
    }
    for (const w of this.sockets('host')) {
      w.serializeAttachment({ ...w.deserializeAttachment(), role: 'replaced' });
      this.close(w, 1000, 'replaced');
    }
    for (const w of this.sockets('member')) {
      w.serializeAttachment({ ...w.deserializeAttachment(), role: 'gone' });
      this.close(w, 1012, 'new host');
    }
    meta.view = m.view, meta.edit = m.edit, meta.host = m.host, meta.member = m.member ?? meta.member ?? null, meta.hostGone = 0;
    meta.resumes = (meta.resumes || 0) + 1;
    await this.ctx.storage.put('meta', meta);
    ws.serializeAttachment({ ...a, role: 'host', id: 0 });
    this.lastSaved = 0;
    this.noteData(Date.now());
    this.send(ws, JSON.stringify({ t: 'resumed', room: a.room, ping: PING_S }));
    for (const w of this.sockets('waiting')) {
      const wa = w.deserializeAttachment();
      w.serializeAttachment({ ...wa, role: 'member' });
      this.send(w, JSON.stringify({ t: 'joined', id: wa.id, ping: PING_S }));
      this.send(ws, JSON.stringify({ t: 'peer', id: wa.id }));
    }
    await this.ctx.storage.setAlarm(Date.now() + 60e3);
  }

  binary(ws, a, msg) {
    if (a.role === 'waiting') return;  // (no host to give it to yet)
    if (!a.role || a.role === 'gone' || a.role === 'replaced') return this.close(ws, 1008, 'hello');
    this.noteData(Date.now());
    const data = new Uint8Array(msg);
    if (a.role === 'host') {
      if (data.length < 4) return this.close(ws, 1003, 'short');
      const to = this.memberSocket(new DataView(data.buffer, data.byteOffset).getUint32(0));
      if (to) this.send(to, data.subarray(4));
      return;
    }
    const host = this.hostSocket();
    if (!host) return;
    const out = new Uint8Array(data.length + 4);
    new DataView(out.buffer).setUint32(0, a.id);
    out.set(data, 4);
    this.send(host, out);
  }

  async webSocketClose(ws) { await this.gone(ws); }
  async webSocketError(ws) { await this.gone(ws); }

  async gone(ws) {
    const a = ws.deserializeAttachment();
    this.buckets.delete(ws);
    if (!a) return;
    if (a.role === 'host') {  // (the host may come back with the host token: the members' connections close)
      const meta = await this.ctx.storage.get('meta');
      if (!meta || !meta.host) return this.end('host left');
      meta.hostGone = Date.now();
      await this.ctx.storage.put('meta', meta);
      for (const w of this.sockets('member')) {
        w.serializeAttachment({ ...w.deserializeAttachment(), role: 'gone' });
        this.close(w, 1012, 'host away');
      }
      await this.ctx.storage.setAlarm(Date.now() + 30e3);
      return;
    }
    if (a.role === 'member' || a.role === 'gone') {
      const host = this.hostSocket();
      if (host) this.send(host, JSON.stringify({ t: 'left', id: a.id }));
    }
  }

  // Each minute: connections that did not create or join in time go; a room ends after its lifetime, when it had no
  // data for IDLE_MS, or when its host is gone.
  async alarm() {
    const now = Date.now();
    for (const w of this.ctx.getWebSockets()) {
      const a = w.deserializeAttachment();
      if (a && !a.role && now - a.at > HELLO_MS) this.close(w, 1008, 'hello');
    }
    const meta = await this.ctx.storage.get('meta');
    if (!meta) {
      if (this.ctx.getWebSockets().length) await this.ctx.storage.setAlarm(now + HELLO_MS);
      return;
    }
    if (!this.hostSocket()) {  // (a room that woke with no host, after a restart of the server: the grace starts now)
      if (!meta.host) return this.end('expired');
      if (!meta.hostGone) meta.hostGone = now, await this.ctx.storage.put('meta', meta);
      if (now - meta.hostGone > HOST_GRACE_MS) return this.end('expired');
      return this.ctx.storage.setAlarm(now + 30e3);
    }
    // (the time of the last data: in memory, or in storage when the room woke from hibernation)
    const last = Math.max(this.lastData, (await this.ctx.storage.get('lastData')) || meta.created);
    if (now - meta.created > ROOM_LIFETIME_MS || now - last > IDLE_MS) return this.end('expired');
    await this.ctx.storage.setAlarm(now + 60e3);
  }
}
