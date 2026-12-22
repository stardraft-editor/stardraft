// The screenshots of Report feedback (README.md). POST / with a PNG and the issues token stores it under a random
// name and answers {"url": "https://shots.stardraft.app/<name>.png"}; GET /<name>.png serves it, only with the read key
// (canRead). There is no list.
// The worker keeps no token: it compares the SHA-256 of the request's token with the secret TOKEN_SHA256.

const MAX_BYTES = 3 * 1024 * 1024;
// All the pictures together: at most this many bytes (the free R2 storage is 10 GB). The hourly cleanup deletes the
// oldest pictures until they are under it.
const MAX_TOTAL = 8 * 1000 * 1000 * 1000;
const PNG_MAGIC = [0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a];
const NAME = /^\/([0-9a-f]{32})\.png$/;

function text(status, body) {
  return new Response(body + "\n", { status, headers: { "Content-Type": "text/plain; charset=utf-8", "Cache-Control": "no-store" } });
}

function hex(bytes) {
  return [...bytes].map((b) => b.toString(16).padStart(2, "0")).join("");
}

async function sha256Hex(s) {
  return hex(new Uint8Array(await crypto.subtle.digest("SHA-256", new TextEncoder().encode(s))));
}

// The same text, in a time that does not depend on where they differ.
function sameText(a, b) {
  if (a.length !== b.length) return false;
  let d = 0;
  for (let i = 0; i < a.length; i++) d |= a.charCodeAt(i) ^ b.charCodeAt(i);
  return d === 0;
}

async function upload(request, env, url) {
  const m = /^Bearer (\S+)$/.exec(request.headers.get("Authorization") || "");
  const want = (env.TOKEN_SHA256 || "").trim().toLowerCase();
  if (!m || want.length !== 64 || !sameText(await sha256Hex(m[1]), want)) return text(401, "Unauthorized");
  if (env.UPLOAD_LIMIT) {
    const { success } = await env.UPLOAD_LIMIT.limit({ key: request.headers.get("CF-Connecting-IP") || "" });
    if (!success) return text(429, "Too many uploads");
  }
  if ((request.headers.get("Content-Type") || "").split(";")[0].trim().toLowerCase() !== "image/png") return text(415, "Only PNG");
  const length = Number(request.headers.get("Content-Length"));
  if (!Number.isFinite(length) || length <= 0) return text(411, "Length required");
  if (length > MAX_BYTES) return text(413, "At most 3 MB");
  const body = new Uint8Array(await request.arrayBuffer());
  if (body.length > MAX_BYTES) return text(413, "At most 3 MB");
  if (body.length < PNG_MAGIC.length || !PNG_MAGIC.every((b, i) => body[i] === b)) return text(415, "Only PNG");
  const name = hex(crypto.getRandomValues(new Uint8Array(16)));  // (128 bits: a name nobody guesses)
  await env.SHOTS.put(name + ".png", body, { httpMetadata: { contentType: "image/png" } });
  return Response.json({ url: `https://${url.host}/${name}.png` }, { status: 201, headers: { "Cache-Control": "no-store" } });
}

// Who may see a picture: only a request with the read key (its SHA-256 is the secret READ_SHA256). The issue has only
// the picture's name; without the key the answer is the same as for a name that does not exist.
async function canRead(request, env) {
  const m = /^Bearer (\S+)$/.exec(request.headers.get("Authorization") || "");
  const want = (env.READ_SHA256 || "").trim().toLowerCase();
  return !!m && want.length === 64 && sameText(await sha256Hex(m[1]), want);
}

async function serve(request, env, name) {
  if (!(await canRead(request, env))) return text(404, "Not found");
  const object = await env.SHOTS.get(name + ".png");
  if (!object) return text(404, "Not found");
  return new Response(request.method === "HEAD" ? null : object.body, {
    headers: {
      "Content-Type": "image/png",
      "Content-Length": String(object.size),
      "Cache-Control": "private, no-store",
      "X-Content-Type-Options": "nosniff",
      "Content-Security-Policy": "default-src 'none'",
    },
  });
}

// The hourly cleanup: when the pictures are more than MAX_TOTAL bytes, the oldest go until they are under it.
async function cleanup(env) {
  const all = [];
  let cursor;
  do {
    const page = await env.SHOTS.list({ cursor, limit: 1000 });
    for (const o of page.objects) all.push({ key: o.key, size: o.size, at: o.uploaded.getTime() });
    cursor = page.truncated ? page.cursor : undefined;
  } while (cursor);
  let total = all.reduce((n, o) => n + o.size, 0);
  if (total <= MAX_TOTAL) return;
  all.sort((a, b) => a.at - b.at);
  const gone = [];
  for (const o of all) {
    if (total <= MAX_TOTAL) break;
    gone.push(o.key), (total -= o.size);
  }
  for (let i = 0; i < gone.length; i += 1000) await env.SHOTS.delete(gone.slice(i, i + 1000));
}

export default {
  async scheduled(event, env, ctx) {
    ctx.waitUntil(cleanup(env));
  },

  async fetch(request, env) {
    const url = new URL(request.url);
    if (url.pathname === "/") return request.method === "POST" ? upload(request, env, url) : text(405, "Method not allowed");
    const m = NAME.exec(url.pathname);
    if (!m) return text(404, "Not found");
    if (request.method !== "GET" && request.method !== "HEAD") return text(405, "Method not allowed");
    return serve(request, env, m[1]);
  },
};
