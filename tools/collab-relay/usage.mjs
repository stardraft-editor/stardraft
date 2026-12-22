// The collaboration relay's anonymous usage totals (worker/src/index.js: usage): rooms, minutes, people and refusals
// for each day. There are numbers only: no addresses, room ids, names, chat or maps.
//
//   CLOUDFLARE_ACCOUNT_ID=... CLOUDFLARE_API_TOKEN=... node tools/collab-relay/usage.mjs [days, default 30]
//
// The token needs the permission Account Analytics: Read.

const account = process.env.CLOUDFLARE_ACCOUNT_ID, token = process.env.CLOUDFLARE_API_TOKEN;
if (!account || !token) {
  console.error('set CLOUDFLARE_ACCOUNT_ID and CLOUDFLARE_API_TOKEN (Account Analytics: Read)');
  process.exit(2);
}
const days = Math.max(1, Math.min(90, parseInt(process.argv[2] || '30', 10) || 30));

async function sql(query) {
  const r = await fetch(`https://api.cloudflare.com/client/v4/accounts/${account}/analytics_engine/sql`, {
    method: 'POST', headers: { Authorization: `Bearer ${token}` }, body: query,
  });
  const text = await r.text();
  if (!r.ok) throw new Error(`${r.status}: ${text}`);
  return JSON.parse(text).data;
}

// (_sample_interval: Analytics Engine may sample; each row counts for that many events)
const rows = await sql(`
  SELECT toStartOfDay(timestamp) AS day, blob1 AS event, blob2 AS reason,
         SUM(_sample_interval) AS n,
         SUM(_sample_interval * double1) / SUM(_sample_interval) AS minutes,
         MAX(double2) AS peak, SUM(_sample_interval * double3) AS joins
  FROM stardraft_collab
  WHERE timestamp > NOW() - INTERVAL '${days}' DAY
  GROUP BY day, event, reason
  ORDER BY day, event, reason`);

const byDay = new Map();
for (const r of rows) {
  const d = String(r.day).slice(0, 10);
  if (!byDay.has(d)) byDay.set(d, { started: 0, ended: 0, minutes: 0, peak: 0, joins: 0, refused: {} });
  const o = byDay.get(d), n = Number(r.n);
  if (r.event === 'room-start') o.started += n;
  if (r.event === 'room-end') {
    o.minutes = (o.minutes * o.ended + Number(r.minutes) * n) / (o.ended + n);
    o.ended += n, o.joins += Number(r.joins), o.peak = Math.max(o.peak, Number(r.peak));
  }
  if (r.event === 'refused') o.refused[r.reason] = (o.refused[r.reason] || 0) + n;
}
console.log('day         rooms  ended  avg min  most people  joins  refused');
for (const [d, o] of byDay) {
  const refused = Object.entries(o.refused).map(([k, v]) => `${k} ${v}`).join(', ') || '-';
  console.log(`${d}  ${String(o.started).padStart(5)}  ${String(o.ended).padStart(5)}  ${o.minutes.toFixed(1).padStart(7)}  ${String(o.peak).padStart(11)}  ${String(o.joins).padStart(5)}  ${refused}`);
}
if (!byDay.size) console.log(`(no data in the last ${days} days)`);
