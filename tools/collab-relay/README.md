# Collaboration relay

StarDraft's shared maps go through this relay. It forwards encrypted messages between the host of a shared map and the
people who join it. It cannot read them: the keys are in the invite links' fragments (the part after `#`), which browsers
never send to a server. It keeps nothing on disk and logs no addresses, room ids or contents.

The Cloudflare worker counts its use, anonymously (Workers Analytics Engine, dataset `stardraft_collab`): a data point
for each room that starts, each room that ends (its minutes, the most people in it at once, its joins, its host's
reconnects and why it ended) and each request that a limit refuses. There are numbers only: no address, room id,
token, display name, chat or map. `node tools/collab-relay/usage.mjs [days]` shows them for each day (it needs
`CLOUDFLARE_ACCOUNT_ID` and a `CLOUDFLARE_API_TOKEN` with Account Analytics: Read).

Node 18 or later, no packages:

```
node tools/collab-relay/relay.mjs --port 8787
```

It listens on 127.0.0.1 only. To let others join from the internet, run a Cloudflare tunnel to it:

```
cloudflared tunnel --url http://localhost:8787
```

cloudflared prints an address such as `https://abc-def.trycloudflare.com`. In StarDraft, set
**File > Collaborative editing > Collaboration server** to it before you invite. The invite links then use that address.

What the relay serves:

- `GET /j/<room>`: the invite link's page. It opens `stardraft://join?link=...` (the program asks before it joins).
- `GET /relay` and `GET /relay/<room>`: the WebSocket. The host sends `create` with two tokens (one from each invite
  link's secret) to `/relay`; the others send `join` with the token of their link to `/relay/<room>`. After that, binary messages go from the host to one member, and from a
  member to the host. Members never talk to each other directly, and no one sees another's IP address.

The same relay runs on Cloudflare (`worker/`: a Durable Object for each room) at `https://collab.stardraft.app`, the
program's default server. `npx wrangler dev` in `worker/` runs it on this computer first.

A client that heard nothing for 25 seconds sends `{"t":"ping"}`; the relay answers `{"t":"pong"}` (the room's first
answer, `created`, `joined` or `resumed`, has `"ping": 25` when the relay does this). A ping is not data: a room with
pings only still ends after 30 minutes. The Node relay also sends WebSocket pings every 25 seconds.

The two relays have different limits:

| Limit | Node relay (`relay.mjs`) | Cloudflare worker (`worker/`, collab.stardraft.app) |
| --- | --- | --- |
| A message | 1.5 MB | 1 MiB (the program sends a map in parts of 256 KB) |
| Members in a room | 8 (the host is not counted) | 8 members and waiting members; 16 sockets in a room |
| Rooms | 200 in all, 3 for an address | no total; 5 new rooms a minute for an address (`wrangler.toml`) |
| Joins | 20 a minute for an address; 16 connections for an address | 30 a minute for an address (`wrangler.toml`) |
| Rate in a room | host 8 MB/s, a member 1 MB/s and 100 messages a second | the same |
| A room ends | after 24 hours, after 30 minutes with no data, or when its host is away for 120 seconds | the same (an alarm each minute; the time of the last data is kept in the room's storage, so it is also correct after the room hibernates) |
| What it keeps | nothing on disk | each room's tokens and times in its storage, while the room is open |

To put a change of `worker/` on collab.stardraft.app: `npx wrangler deploy` in `worker/` (the Cloudflare account of
stardraft.app). The program works with the worker before and after a deploy: it pings only a relay that says
`"ping"`, and each part of a map is smaller than either relay's message limit.
