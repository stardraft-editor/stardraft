// The screenshots of Report feedback (README.md). POST / with a PNG and the issues token stores it under a random
// name and answers {"url": "https://shots.stardraft.app/<name>.png"}; GET /<name>.png serves it. There is no list.
// The worker keeps no token: it compares the SHA-256 of the request's token with the secret TOKEN_SHA256.

const MAX_BYTES = 3 * 1024 * 1024;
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

async function serve(request, env, name) {
  const object = await env.SHOTS.get(name + ".png");
  if (!object) return text(404, "Not found");
  return new Response(request.method === "HEAD" ? null : object.body, {
    headers: {
      "Content-Type": "image/png",
      "Content-Length": String(object.size),
      "Cache-Control": "public, max-age=31536000, immutable",
      "X-Content-Type-Options": "nosniff",
      "Content-Security-Policy": "default-src 'none'",
    },
  });
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (url.pathname === "/") return request.method === "POST" ? upload(request, env, url) : text(405, "Method not allowed");
    const m = NAME.exec(url.pathname);
    if (!m) return text(404, "Not found");
    if (request.method !== "GET" && request.method !== "HEAD") return text(405, "Method not allowed");
    return serve(request, env, m[1]);
  },
};
