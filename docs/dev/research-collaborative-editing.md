# Research: collaborative editing (R43, 1.0)

Status: research, 2026-12-08. Read only: no code changed. "Verified" means: seen in the code at this commit, or on a
primary page. "Unverified" means: a conclusion that a test must still show.

Goal: two or more people edit the same map at the same time (later: a project). The owner said yes for 1.0. Today the
feature is in every build (CMake `STARDRAFT_COLLAB`, on), but a public build hides its entry points until the About
window's hidden extra is unlocked (TRD-13, SHL-79).

## Summary

1. **Much more works than "a preview" says.** Terrain (ISOM, MTXM, TILE), units, doodads, sprites and locations (with
   their names, through STR/STRx) sync live, end-to-end encrypted, with join requests, roles, safety codes, reconnect
   with tickets, host handover, per-user undo, cursors, presence, follow, pings and chat.
2. **The relay already runs on Cloudflare.** `https://collab.stardraft.app/` answers "StarDraft collaboration relay"
   (HTTP 200, checked 2026-12-08), and `/relay` asks for a WebSocket (HTTP 426). It is a Worker with one Durable Object
   for each room, with hibernation. It is also the program's default server (SVC-58). So the "next step" of the
   roadmap note is done. What is left is to make it ready for the public.
3. **The model is server-authoritative, as Figma's.** The host program is the authority. The relay is a dumb pipe that
   cannot read the messages. This fits a CHK map better than a CRDT (Yjs, Automerge). Keep it.
4. **Main gaps to a public 1.0:** no Linux client (no WebSocket there); no version check between programs; triggers,
   map properties, players and .dat data are not shared; a 1 MB limit at join; the worker's idle timer does not work
   after hibernation; per-IP rate limits only; specs and README do not agree with the code; no automatic multi-client
   test in CI.
5. **Defects found** (each one is small): see "Defects and drift" below.

## 1. What works today

### Files

| Part | File |
|---|---|
| Model, protocol, crypto (no network, no UI) | `include/stardraft/collab.h`, `src/collab.cpp` (2463 lines) |
| UI, socket, timer | `apps/editor/sdl_collab.inc` (1572 lines) |
| WebSocket client | `apps/common/websocket.h`, `websocket_win32.cpp` (WinHTTP), `websocket_mac.mm` (NSURLSession), `websocket_none.cpp` (Linux: none) |
| Relay, local | `tools/collab-relay/relay.mjs` (Node, no packages) |
| Relay, public | `tools/collab-relay/worker/src/index.js`, `wrangler.toml` |
| Flags | `CMakeLists.txt:742` (`STARDRAFT_COLLAB`), `apps/editor/core/ids.inc:20-35` (`kCollab`, `kCollabPublic`), `apps/editor/core/fun_mode.inc:2` (`collabUi()`) |
| Spec | `docs/spec/services.md` SVC-49 to SVC-65, SVC-I7; `docs/spec/shell.md` SHL-56, SHL-79; `docs/spec/TRADEOFFS.md` TRD-13; `docs/spec/mods.md` MOD-19 |
| Test | `tools/tests/collab_test.cpp` (1081 lines; `CMakeLists.txt:600`) |

The branch `collab-terrain` is fully merged into master (`b83d2968`); `git log master..collab-terrain` is empty.

### What syncs

| Map part | Shared | How | Where |
|---|---|---|---|
| Terrain: ISOM, MTXM, TILE | Yes | Runs of absolute cell values. Last write in the host's order wins per cell. | `collab.cpp:436` diffTerrain, `:1558` flushLocal, `:1399` applyRemote |
| Units (UNIT) | Yes | Records removed and added; the host merges. A removed record that is not found is matched by its serial. | `collab.cpp:509-512` kObj, `:618` applyObjects |
| Doodads (DD2), sprites (THG2) | Yes | As units, matched by bytes | same |
| Locations (MRGN) | Yes | Changed slots | same |
| Strings (STR, STRx) | Yes, whole | Last edit wins for the whole section (up to 512 KB) | `collab.cpp:511` |
| Triggers, briefings (TRIG, MBRF) | No | | SVC-50 |
| Map properties, players, forces (SPRP, OWNR, FORC, SIDE, ...) | No | | SVC-50 |
| Unit settings, upgrades, techs (UNIx, UPGx, ...) | No | | |
| Map layers (StarDraft data) | No | Guest: Map layers mode is locked | `sdl_collab.inc:1273` |
| .dat / project data, EUD project | No | Guest: other workspaces are locked | `sdl_collab.inc:1278` |
| Map size, tileset | No | Resize is blocked; a size or era change ends the session | `map_resize_mode.inc:57`, `collab.cpp:1579` |

Consequence (verified by reading): a guest's map is a new empty map (`sdl_collab.inc:325`, `newMap`) with the host's
terrain and objects on it. It has no triggers, players or properties. Save is locked for a guest; Save as keeps this
partial copy. The host's file is the only full map.

A second consequence (unverified): the host can still edit triggers. A trigger edit changes STR, and STR goes to all
members whole. Two people that rename two different locations at the same time lose one name. Location names and
trigger strings share one last-write-wins unit.

### Protocol

- Transport: WebSocket to the relay. JSON control messages (`create`, `join`, `resume`, `tokens`, `kick`, `close`) and
  binary frames. The relay adds a 4-byte member id on the way to the host (`index.js:264-277`).
- Frames inside: `kHello`, `kHelloBack` (X25519 public keys), `kSealed` (`collab.cpp:40`).
- Messages inside a sealed frame: `mJoin` ... `mSaid`, 22 types (`collab.cpp:42`). Protocol number `kProto = 2`
  (`collab.cpp:31`).
- Rates: own edits at most 20 a second (`kFlushEvery`), object states from the host 10 a second, cursors 20 a second,
  presence 5 a second (`collab.cpp:36-48`).
- Object states from the host are deltas against what each member has, with an FNV hash; a mismatch asks for the whole
  section (`mObjResync`, `collab.cpp:2000-2012`). The host makes one delta for all members with the same copy.

### Conflicts

- Terrain: per cell, the host's order wins (SVC-51). A member's own cells that the host did not confirm yet keep the
  member's value (no flicker), as Figma does (`collab.h:12-14`, SVC-52).
- Edits from others wait while this user is in a stroke, or while Unit properties is open (`setHold`,
  `sdl_collab.inc:1319`).
- Objects: the host applies the member's removed/added records to its current list (`collab.cpp:1831` hostObjects).
  A unit that another person moved is still found by its serial. The host maps member serials to its own
  (`serialMap_`).
- No conflict is shown to the user. An edit of another person shows as a flash and in the activity list
  (`sdl_collab.inc:561` addChange).
- Risk (unverified): cell-level merges of two ISOM strokes that touch can leave ISOM and MTXM that do not agree at the
  seam (a tile edge that the isometric rules would not make). No test checks the isom rules after a concurrent edit.

### Undo

- Each user's undo is their own (SVC-53). Terrain: after an undo, cells that another user wrote last go back to the
  others' value (`collab.cpp:1588-1602`, `writer_`).
- Units, doodads, sprites (commit `3949d35e`): an undo takes back a change only while the object is as this user left
  it; brings an object back only when this user deleted it; removes only what this user placed (`collab.cpp:1712-1780`
  filterUndo). collab_test got 140 lines for it.
- Locations and strings: the slot or the whole section of the undo goes as an edit (no per-user filter seen). Unverified
  whether an undo can take back another person's later location edit.

### Join, rejoin, host

- Host: Invite (`sdl_collab.inc:374`). A protected map cannot be shared (`:377`). The host needs ISOM
  (`collab.cpp:824`).
- Guest: an invite link joins at once (`sdl_collab.inc:399`, commit `6d4b1bd1`). The host gets a "Join request" box with
  the 6-digit safety code (`:286-302`), or lets all in with the session window's auto-accept option (`gAutoAccept`,
  `:256`, for this session only).
- At most 7 members (`kMaxMembers`, `collab.cpp:35`), 8 join requests at one time.
- Welcome: role, id, host name, tile-group count, mod, ticket, members' secret, terrain and all object sections
  (`collab.cpp:2381-2390`). More than 1,000,000 bytes: the member is refused with "too large" (`collab.cpp:2391`).
- Mods: the welcome has the mod ("" or "cmbw"); the member opens the map with that mod's data, or is told to install it
  (`sdl_collab.inc:304-321`, MOD-19). A different tileset group count ends the session (`collab.cpp:2168`).
- Reconnect: the client tries after 1, 2, 4, 8, 8 ... seconds for 120 s (`sdl_collab.inc:221`, `kReconnectFor`).
  The host resumes its room with the host token; members come back with a ticket and the members' secret, as the same
  person; edits made while away go again on top of the host's map (`collab.cpp:2195` welcomeAgain).
- Handover: the host gives an editor the room's secrets and tickets, then leaves (`collab.cpp:2263`). The relay closes
  the others, who come back to the new host.
- Save: the host saves the real map. Guests cannot Save (`sdl_collab.inc:1286`). There is no "save for all" or
  autosave on the host for the session.

### The relay

| Limit | relay.mjs | worker (collab.stardraft.app) |
|---|---|---|
| Message | 1.5 MB (`relay.mjs:21`) | 1 MiB (`index.js:14`) |
| Members | 8 (host not counted) | 8 member+waiting sockets, 16 sockets a room (`index.js:16-17`) |
| Rooms | 200 total, 3 for an address | no total; 5 new rooms a minute for an address (`wrangler.toml`) |
| Joins | 20 a minute for an address | 30 a minute for an address (`wrangler.toml`) |
| Rate in a room | token buckets: host 8 MB/s, member 1 MB/s, 100 msg/s | same (`index.js:22-26`) |
| Room life | 24 h, 30 min with no data, 120 s with no host | same, by alarm (`index.js:307-327`) |
| Logs | room count only (`relay.mjs:292`, `:365`) | observability off (`wrangler.toml`) |

The README (`tools/collab-relay/README.md`) gives only the Node limits, as if the worker had them. SVC-62 is right.

### Security

- Invite link: `https://<server>/j/<room>#<e|v><secret>`. Room: 12 characters (72 bits, `collab.cpp:160`,
  `index.js:30`). Secret: 128 bits, in the fragment, which browsers do not send (`collab.cpp:361`).
- The relay gets only `relayToken(secret)` (a hash, `collab.cpp:354`), compares it in constant time
  (`index.js:36`), and cannot read or change messages.
- Keys: X25519 per member, BLAKE2b keyed with the link secret over the transcript, XChaCha20-Poly1305 with counters
  (`collab.cpp:750-815`). A frame that does not open ends the guest's session or drops the member.
- Which link opened the first sealed message gives the role. New links (`newLinks`) stop old links; people inside
  stay.
- A removed member's ticket is deleted, so the members' secret alone does not let them back in (`collab.cpp:2422`).
- Input checks on the guest side: patch shape and tile groups (`validPatch`), object sizes and unit types
  (`validObjects`), UTF-8 and control characters in names and chat (`cleanText`, `collab.cpp:100`).
- Protected maps: the host cannot invite (`sdl_collab.inc:377`). Verified only at Invite.

## 2. Gaps to a public 1.0

### Cloudflare hosting

Already done: Worker + SQLite-backed Durable Object per room, hibernation API (`acceptWebSocket`), custom domain,
rate-limit bindings, no logs.

Pricing (https://developers.cloudflare.com/durable-objects/platform/pricing/): Workers Paid plan ($5 a month) includes
1 million DO requests and 400,000 GB-s a month; then $0.15 a million requests and $12.50 a million GB-s. Incoming
WebSocket messages count 20:1 (100 messages = 5 requests); outgoing messages and incoming protocol pings are free.
A hibernated object costs no duration. Each `setAlarm()` is a row write, and each alarm is a request. Free plan:
100,000 requests and 13,000 GB-s a day.

Estimate (unverified): an active session of 3 people sends about 20 cursor + 5 presence + up to 20 edit messages a
second from each member, about 50 incoming messages a second for the room. That is about 2.5 requests a second, or
9,000 requests an hour. The object does not hibernate while people move the mouse, so duration is about 128 MB x
3600 s = 460 GB-s an hour. 400,000 GB-s is about 870 room-hours a month in the plan. After that, about $0.006 a
room-hour. Cost is small; the risk is abuse, not normal use.

Limits (https://developers.cloudflare.com/durable-objects/platform/limits/): incoming WebSocket message up to 32 MiB;
soft limit of 1,000 requests a second for one object; 30 s CPU for each message. Our 1 MiB cap is ours, not
Cloudflare's: it can go up for large maps.

Hibernation (https://developers.cloudflare.com/durable-objects/best-practices/websockets/): in-memory state goes when
the object hibernates, and the constructor runs again on the next event. Alarms wake the object. The runtime answers
protocol pings itself, with no wake. Attachments are at most 16 KB.

Things to fix in the worker:

1. **The idle timer does not work after hibernation.** `this.lastData` is set in the constructor (`index.js:108`). An
   alarm wakes the object, the constructor sets `lastData` to now, and the check at `index.js:324` never sees 30 min of
   no data. A room with an open host connection and no edits lives the whole 24 h. Keep `lastData` in storage (write
   at most once a minute) or in the host's attachment.
2. **Token buckets are in memory** (`index.js:107`), so a room that wakes starts with full buckets. Small risk; note it.
3. **Rate limits by IP only.** Cloudflare says these are approximate, per location, and eventually consistent, and
   advises against IP keys (https://developers.cloudflare.com/workers/runtime-apis/bindings/rate-limit/). For room
   creation, add a strict global counter in one Durable Object (rooms open at one time), and a kill switch.
4. **No total room limit** on the worker (the Node relay has 200).
5. **A relay protocol version.** `v: 1` is checked (`index.js:198`); keep it and add a "relay too old/new" error code.
6. **Monitoring with no personal data.** Observability is off. Add counters only (rooms open, joins, refusals by code,
   bytes), with Workers Analytics Engine or a daily aggregate, never room ids or addresses.
7. **Keepalive.** The Node relay pings every 25 s (`relay.mjs:29`, "Cloudflare ends idle sockets at 100 s"). The worker
   does not ping. Check if the clients (WinHTTP, NSURLSession) send pings; no ping code was found in
   `websocket_win32.cpp`. A quiet session (no mouse moves) may drop. Unverified; test it.

### Reconnect

Works for host and members within 120 s (tickets, resume, welcomeAgain). Gaps:

- A member that edits while away sends the edits on top of the host's newer map; terrain values are absolute, so they
  win over newer edits by others. Show "your offline edits were sent" or ask.
- After 120 s the session ends for all. A longer grace (or "the host saves, the room stays") is a product question.
- A laptop sleep or a network change: test on WinHTTP and NSURLSession.

### Latency

The host's order is the truth, so a member's edit costs one round trip to be confirmed, through the relay's location.
Local edits show at once, so normal work does not wait. Cloudflare places the Durable Object near the first request
(the host). Members far away see others' edits later, with no harm. No numbers were measured; add them to the
stress test (it prints join time and time until all maps are the same: `collab_test.cpp:173-177`).

### Large maps

- The welcome is one message, at most 1,000,000 bytes (`collab.cpp:2391`). A 256 x 256 map's terrain is about 530 KB
  (`index.js:14`), units up to 295 KB, strings up to 512 KB. A large map with many strings is refused with a status
  line only on the host.
- Fix: split the welcome into chunks (each under the relay's cap), and compress (terrain compresses well). Raise the
  worker cap (Cloudflare allows 32 MiB).
- A whole-map terrain change (a fill or a "replace all") is one patch; check that its size stays under the cap.

### Version mismatch

- `kProto` is checked by the host; a mismatch drops the member with a kick (`collab.cpp:1063`). The member sees only
  "The connection to the server ended (removed)". No clear message.
- The program's version is sent but not used (`collab.cpp:1066`).
- Data differences (a different StarDraft data table, a new mod version) show only as a tileset group count check.
- Fix: send `kProto` and the version in the clear `kHello` (or have the host answer `mDeny` with a reason). Rule: same
  protocol number = can join; a different one = "Update StarDraft to <version> to join". Daily alpha and release
  users will often differ, so this is needed for 1.0.

### Platforms

Linux has no WebSocket client (`CMakeLists.txt:585`, `websocket_none.cpp`): a Linux user cannot host or join. R29 says
the Linux port is done, so this is a gap for a public 1.0. Options: a small client on top of the HTTPS code that Linux
already uses, or a third-party library (for example IXWebSocket, libwebsockets).

### Protected maps

Blocked at Invite only (`sdl_collab.inc:377`). Check other ways: a guest that hosts after a handover gets a map that is
not protected (fine: the source was not protected); a host that opens a protected map in the same tab is not possible
(the session is bound to one editor). Add a spec rule and a test.

### Privacy

- The relay sees addresses only in the rate limiter (Cloudflare's), keeps tokens and times in storage while a room is
  open, and deletes all at the end (`index.js:152-157`).
- Names, chat and the map are inside sealed frames.
- To check: whether the Log pane or the chat column (which have names and chat) go into crash reports or feedback
  issues. Not found in `apps/common/crash_report.cpp`, but the feedback path was not read.
- The invite page loads no third-party script (`index.js:51-79`, nonce CSP).

### Abuse

- A host can send a crafted map to a guest. Guest checks: patch shape, tile groups, object sizes and unit types. Not
  checked: doodad and sprite types (DD2, THG2), location coordinates, and the string section's content. A bad value
  could crash the guest's renderer. Add range checks and a fuzz test of `guestMessage`.
- A member can flood the host: the relay caps 1 MB/s and 100 messages a second for a member; the host then applies
  each edit. Consider a per-member edit-rate cap in the host.
- Spam joins: an invite link needs the 128-bit secret. The 72-bit room id alone does nothing.
- A link shared in public (a Discord channel): anyone with an edit link can request; the host still accepts each one
  unless auto-accept is on. Keep auto-accept off by default, and show the role in the request.
- Chat: it is in the session only; there is no moderation. Remove and New links are the tools. Enough for 1.0.

## 3. How other editors do it

- **Figma** (https://www.figma.com/blog/how-figmas-multiplayer-technology-works/): one server process per document is
  the authority. Last writer wins per property of an object, in the server's order. Local edits show at once; server
  values that conflict with unconfirmed local edits are ignored (no flicker). Object ids include a client id, so a
  client can make objects with no server round trip. Undo: undo then redo must give the document as it was. On
  reconnect: download a fresh copy and apply local edits on top. Figma chose this over OT and full CRDTs.
- **Yjs** (https://docs.yjs.dev/): a CRDT with shared Map and Array types; any order of updates gives the same result;
  transport is free (WebSocket, WebRTC). Its UndoManager undoes only transactions from tracked origins, so each user
  undoes their own (https://docs.yjs.dev/api/undo-manager). A Rust port (Yrs) has C bindings.
- **Automerge** (https://automerge.org/docs/hello/): a CRDT with full history (versions, branches, merges); Rust core
  with a C API; separate sync library.

Which fits a CHK map:

- StarDraft's model is already Figma's: host order, absolute values, unconfirmed-local wins, own undo, fresh copy on
  reconnect. Each CHK section maps well to a Figma "property": a terrain cell, a unit record (by serial), a location
  slot.
- A CRDT would add history overhead to 65,536-cell grids and thousands of units, and it would need a binding to the C++
  editor. Its gains (peer-to-peer, offline merge) are not goals: a session has a host that owns the file.
- The weak spot is sections that are one value today: STR and STRx (whole). Figma would make each string its own
  property. Next step: sync strings by index (slot-like, as MRGN), so a location rename and a trigger text do not
  collide.
- Triggers: a list of records, as units. Each trigger needs a stable id (the editor can keep one in memory for the
  session, as unit serials) so concurrent edits of two triggers both stay. Edits of the same trigger: last writer wins,
  as Figma's atomic values.
- Map properties, players, unit settings, upgrades, techs: small fixed sections; sync them as slots (one slot per
  player or per unit type). These are the cheapest next sections.
- Unit ids: today the host maps a member's serials (`serialMap_`). Figma's client-id-in-object-id would remove that
  table, but CHK serials are 32-bit and saved in the file; keep the map.

## 4. UX for 1.0

### Visibility (end of the easter egg)

- Make `collabUi()` true in public builds (`fun_mode.inc:2`), and remove TRD-13 (or change it to "the feature is
  labeled experimental"). Remove "(experimental)" from the menu when 1.0 ships.
- One entry point the user sees: the top bar's Invite button (already there with `collabUi()`, `docs/spec/shell.md:223`).
  File > Collaborative editing > Invite and Join session stay.
- Program options > Collaboration in public builds too (display name; server only under an "advanced" part, or not at
  all: a wrong server breaks invites).
- The first Invite shows one short sentence: what is shared (the map's terrain, units, doodads, sprites, locations) and
  that the members keep a copy (this is in the invite text already, commit `fc80d19b`).

### Presence

Done: cursors with names and colors that glide, cursor chat, a chat column, views on the minimap, follow, pings, the
others' selections and brushes, top bar circles, a dot on the tab (SHL-56), a status bar part. For 1.0 nothing more is
needed. Check: a member who idles shows that (a gray circle after N minutes).

### Conflicts shown

Today: none. For 1.0 (keep it small, UX-explore-not-read):

- When a person's edit lands under this user's selection or open Unit properties, a short flash on that object in the
  other person's color, and the object's properties refresh. No dialog.
- When an undo cannot take something back (filterUndo skipped it because another person changed it), a status line:
  "Not undone: <name> changed it after you."
- "Same unit selected as <name>" is there already (`awarenessTick`).

### What is blocked in a session

Today, for a guest: Map layers, the map pages (properties, players, classic triggers), the other workspaces, Save,
Resize (`sdl_collab.inc:1278-1290`). For the host: Resize only. For 1.0:

- The host's triggers and properties edits are not shared, and the members do not know. Either lock the same pages for
  the host (simple, honest), or share them (more work). Recommended for 1.0: share properties, players and unit
  settings (slots, cheap); lock triggers for all during a session until trigger sync is done.
- A guest's Save as: say that the copy has no triggers and players of the host's map, or offer "Ask the host for the
  file". Better: the welcome sends the whole CHK (all sections), and only the shared sections update live. Then Save
  as gives a real map.

## 5. Testing

- `collab_test` (`tools/tests/collab_test.cpp`) runs host and guests in one process through a real relay with real
  sockets and keys: join, edits both ways, viewer put-back, concurrent edits, undo/redo, roles, cursors, old and wrong
  links, end. `collab_test stress <data> <server> <members> <seconds>` edits at random (terrain, units, doodads,
  sprites, undo, redo) and checks that all maps are the same. `collab_test host` serves a real program as a guest.
- CI does not run it: it needs Node and the game files (`services.md:433`). For 1.0:
  1. A CI job that starts `relay.mjs` and runs `collab_test` and a 60 s `stress` with 4 members. Game data: use the
     data the CLI tests already use in CI, or a small synthetic tileset fixture.
  2. Run the same tests against `npx wrangler dev` of the worker, so the worker and the Node relay stay equal.
  3. Fuzz tests of `guestMessage` and `hostMessage` (random sealed contents after a real handshake).
  4. Isom check after stress: every ISOM edge is valid for the tileset (catches seam problems).
  5. Version mismatch, large map (chunked welcome), reconnect after 30 s and 130 s, handover under load.
- The soak harness (`apps/editor/sdl_soak.inc`) has no collab verbs. `sdlCollabWait` (`sdl_collab.inc:1387`) lets a
  snapshot's `--wait` run the session. Add soak verbs `collab host <link file>` and `collab join <link file>` so two
  real editor processes (off screen, no focus, no sound) can run a scripted session for N minutes, with `history` and
  a map hash at the end in both.

## Defects and drift (found while reading)

1. Worker idle timeout does not work after hibernation (`index.js:108`, `:324`). Rooms live 24 h.
2. SVC-54 and `collab.h:51` say the room id has 22 characters (128 bits). The code uses 12 (72 bits)
   (`collab.cpp:160`, `index.js:27-30`). Fix the spec and the comment.
3. README limits are the Node relay's only (the spec's own open question at `services.md:451`). Answer: the README
   gives both tables, as SVC-62.
4. `kProto` mismatch gives no clear message (`collab.cpp:1063`); the version is not used (`:1066`).
5. Guest does not check DD2/THG2 types or MRGN coordinates from the host (`validObjects`, `collab.cpp:664`).
6. The welcome's "too large" refusal shows only on the host's status bar (`collab.cpp:2391-2398`); the member sees
   "The host did not let you in."
7. No Linux client (`websocket_none.cpp`).

## Phased plan to a public 1.0

**Phase 1: make the base safe (small, no new features).**
Fix defects 1-6. Protocol and version in the handshake with a clear "update" message. Range checks and fuzz test.
Relay: global room counter, kill switch, aggregate counters. CI job for `collab_test` and stress against both relays.

**Phase 2: whole map in, more sections live.**
Welcome sends the whole CHK, chunked and compressed (no 1 MB limit). Strings by index. Properties, players, forces and
unit settings as slots. Keepalive check. Linux WebSocket client.

**Phase 3: triggers.**
Stable trigger ids for the session; trigger list as records; last writer wins per trigger. Until then, triggers are
locked for all in a session.

**Phase 4: public.**
`collabUi()` on in public builds, TRD-13 gone, Program options tab in public builds, help page, short first-use
sentence, release notes. A beta of 2-4 weeks with the Discord testers on daily alpha builds.

**Later (not 1.0):** projects (several maps, .dat data, EUD scripts). A project is a folder with many files; sharing it
needs a file-level model (Figma's "one document per server process" would be one room per file). Keep this out of
1.0.

## Risks

- ISOM seams after concurrent strokes (no test yet).
- Abuse of a free public relay: cost is small, but a flood could block real users. Rate limits by IP are approximate.
- Version drift between daily alpha and release users breaks joins without a clear reason until Phase 1.
- Guests that Save as a partial map and think it is the real one (until Phase 2).
- The guest map is a new map made by `newMap`; any section the editor needs that the welcome does not set has defaults.
  A mod map may need more sections (CMBW).

## Open questions for the owner

1. For 1.0, share triggers, or lock them during a session? (Recommended: lock in 1.0 Phase 1-2, share in Phase 3 if
   time allows.)
2. Can a member Save as a full map of the host's? (Recommended: yes, the welcome has the whole CHK; the host's map is
   not protected.)
3. Must Linux have collaborative editing at 1.0?
4. How long may a room wait for its host (today 120 s)? Should a room stay open with no host, so members can keep
   working and the host comes back later?
5. Is a session limited to the same StarDraft version (strict), or the same protocol number (looser)?
6. Should Program options let users set their own relay server in public builds (self-hosting), or is
   collab.stardraft.app the only server?
7. Auto-accept: keep it as a session option, or remove it for public builds?
8. Budget: is the Workers Paid plan ($5 a month and use above the plan) on the project's Cloudflare account, and who
   gets an alert when use goes up?
