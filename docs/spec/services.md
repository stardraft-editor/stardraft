# Services: updates, releases, crash reports, feedback, collaboration, CLI, simulation

This spec covers what the program does with the outside world and for people who work with it: updates and releases,
crash reports, feedback, collaborative editing, the command-line program, the simulation, the quality numbers (KPIs), and
the rules for the test harness. The rule prefix is SVC.

Related documents: `docs/dev/DEVELOPING.md` ("Crash reports, feedback and updates", "CI", "Commits and releases"),
`docs/dev/CLI.md`, `docs/dev/SIMULATION.md`, `docs/dev/KPI.md`, `tools/collab-relay/README.md`.

## Purpose and users

- **All users** get fixes without a manual download (updates), can tell the developers what is wrong (feedback, crash
  reports) and lose no work to a failed update.
- **Mappers who work together** share a map and edit it live (collaborative editing).
- **Scripts and AI agents** edit maps and projects with no window (the CLI).
- **Melee and scenario mappers** test balance with a simulation of mining, rush distance and fights.
- **The owner and the developers** make a release the same way each time, and see that the program does not get slower
  or worse (CI, KPIs, the test harness).

## Behavior

### Versions and builds

SVC-1: A build is a release build when CI gives it a version name (`STARDRAFT_VERSION_NAME`). Such a build is public
(`STARDRAFT_PUBLIC_BUILD`). Other builds (built here, master's CI builds, test builds) say the newest release tag
before their commit (a CI build of master adds its branch and "ci", as `0.9.2-master-ci`), or "dev", and they are not
public.

SVC-2: A release is the tag `v<version>`. Its title is "StarDraft 2 - v<version> (build <commit>)", with the first 7
characters of the commit. Check for updates compares this commit with the build's commit.

SVC-3: A preview tag is `v<version>-preview.<n>`. A daily alpha tag is `v<version>-alpha.<yyyymmdd>`. A test of the
release path is `ci-test-<n>` and makes a draft with no Discord post. Previews and alphas are pre-releases, never Latest.

SVC-4: Only the owner says when a release goes out. A push to a branch never makes a release.

### Releases

SVC-5: `python -I tools/release.py` does the release steps: `pending`, `shots`, `check`, `publish`, `untag`, and the
CI helpers `notes`, `discord`, `discord-text`, `title`, `ci-check`.

SVC-6: A release needs a `## <version>` section at the top of `docs/user/CHANGELOG.md`, with one line for each feature
that users get. The section holds no change for developers only, and the program is not an actor in it.

SVC-7: `release.py check <version>` changes nothing. It checks that the version comes after the newest tag, the push
account works, the working tree is clean, the changelog section and its pictures are good, the UI text and translation
tables pass, the KPIs meet their targets, and all targets build.

SVC-8: `release.py publish <version> --yes` commits "Changelog <version>", pushes that commit to the branch
`release-check/<version>` and waits for the Windows job of its run. A failed job stops the release before any tag. Then
it tags `v<version>` and pushes `master` and the tag together.

SVC-9: Windows ships first. `RELEASE_MAC` and `RELEASE_LINUX` are off for the tag's first release run. Each system whose
job passed is turned on and its release run runs again, which adds the disk image or the AppImage. The zip stays and no
second Discord post is made. Both variables are on again at the end.

SVC-10: The release run (`.github/workflows/release.yml`) takes the files that `build.yml` built and tested for the tag's
commit (job `tested`), and only packs, attaches and posts. With no such run, it builds and tests the commit itself.

SVC-11: A tagged commit's push builds as that version (`tools/ci/version_name.sh`). Two tags on one commit (a preview or an
alpha and then the release) give the release's version.

SVC-12: The release has `StarDraft-<version>-win64.zip` with `StarDraft 2.exe` and `stardraft-cli.exe`, is marked Latest,
and has as its text the version's changelog section and then the base section. The symbols (`StarDraft 2.pdb`) go to the
draft release `symbols-v<version>`, which only members see.

SVC-13: In Discord, each channel with a webhook gets the release's name and link, then the section as Discord text, then
each picture as a message of its own. The @NewReleases ping is only in #stardraft-general.

SVC-14: Only the newest version is released (CI refuses an older tag). A release that people have is never moved. A
problem in it is fixed in a new version. If the run stopped before the release was made, `release.py untag` removes the
tag and `publish` runs again.

SVC-15: `.github/workflows/alpha.yml` runs each day (05:17 UTC). When master's newest commit whose Build push run passed is
not the last alpha's commit, that commit gets the tag `v<next version>-alpha.<yyyymmdd>` and Release runs on it. The next
version is the newest release's last number plus 1. A second alpha on one day has the time after the date.

SVC-16: The alphas past the 7 newest are deleted with their tags and symbols. An alpha tag with no release (its run failed)
is deleted on a later day.

SVC-17: A push that changes only docs starts no CI run, except `README.md`, `docs/user/CHANGELOG.md`, `docs/user/images/`,
`docs/help/` and `tools/preview_notes.md`. A newer push to a branch stops that branch's older run. Runs of `master` and of tags always
go to their end.

SVC-18: Each job of each workflow runs on a runner of GitHub (no self-hosted runner). The tests that need the game's
data are not in a workflow: they run on a PC that has the game.

### Updates

SVC-19: A release build with Program options > General > Check for updates on (the default) looks for the newest release at
the start and each hour (by the clock, also after the computer slept), on a thread. When the release is newer than the build,
the top bar shows Update, and StarDraft asks as SVC-129 says.

SVC-129: For a newer release that the check found, StarDraft asks with Update and Not now, at the start (up to 30 seconds after it)
and when the user comes back to the program after 5 minutes or more in another program or asleep (releases::UpdateAsk). It never
asks during a press, a drag, a stroke, typing in a field, a pick on the map, an open dialog or menu, a build, or a
collaborative editing session. After a question there is no other one for a day, also for a later release; the top bar's Update
stays. Update does what SVC-23 says for the build and the system. With Check for updates off it does not ask.

SVC-20: A build made here (no issues token) does not look for updates by itself.

SVC-21: The stable track is GitHub's latest release. With Daily alpha builds on, the newest alpha counts too. Its
default is off, but on in an alpha build (a version name with "-alpha."): the check each hour then finds the next alpha,
and the top bar shows Update (sdlUpdatePreviews). A release with no "(build" in its title is not of a track.

SVC-22: A release is newer than the build when its version numbers are higher. For a build whose version is not only numbers
(an alpha, a CI build) it is newer when it was published after the build's commit. A build of a later commit is never
offered an older release.

SVC-23: Help > Check for updates does one of these, by the build and the system: nothing (up to date), Install (a release
build with the release's file name, on Windows), Download (the browser gets the disk image or the new AppImage), Package (a
Flatpak: the package manager updates it), or the release page (a build made here, or no download for the system).

SVC-24: Install first asks about the changes of each tab. Then it downloads the zip, puts the new `StarDraft 2.exe` in place
of the running one (that one becomes `StarDraft 2.exe.old`), puts `stardraft-cli.exe` beside it, and starts the new program
with `--restart <process id>` and the open maps and projects.

SVC-25: The new program waits for the old one to end, then deletes `StarDraft 2.exe.old`. A new program that does not start
(a damaged download) goes, and the old one is in its place again. A new program that cannot make a graphics device on the
computer gives the old program back too.

SVC-26: A program file named `stardraft.exe` (up to 0.7) updates in the same way and keeps its name. A program file with
another name (`stardraft-testing.exe`) gets the release page.

SVC-27: A GET to GitHub's API uses the issues token. If GitHub refuses the token (401), the request goes again without it, so
that Check for updates works after the token ends.

SVC-28: The release notes (Help > Release notes, and Update in the top bar) show the release's notes. GitHub's answers are kept
in the cache folder, so that the notes show when GitHub cannot be reached.

### Crash reports

SVC-29: A crash writes `report.txt` (version, commit, system, video card, plugins line, the exception, the stack, the last
log lines) into the crashes folder, in a folder named by the time. On Windows it also writes `crash.dmp`. The handler also
catches `abort`, `terminate`, a pure virtual call and an invalid parameter.

SVC-30: The crashes folder is `%LOCALAPPDATA%\StarDraft\crashes` on Windows, `~/Library/Application Support/StarDraft/crashes`
on macOS, and `$XDG_STATE_HOME/StarDraft/crashes` on Linux.

SVC-31: On Windows the program may use at most three quarters of the computer's memory (at least 3 GB). Past that, an
allocation fails and the handler writes a report with "out of memory", so that a runaway ends the program and not the
computer.

SVC-32: Program options > Crash reports has three values. Ask is the default. After a crash with Ask, the next start asks:
Send, Always send, or Do not send. Send mode sends the report at once from a new process (`--send-crash <folder>`), and the
next start sends reports that did not go. Do not send marks the report "not sent: crash reports are off".

SVC-33: A build with no issues token sends nothing and asks nothing. Its crash message says where `report.txt` is and to
attach it to a report on GitHub or Discord.

SVC-34: A report is an issue with the label `crash`, or a comment on the open issue of the same crash. The issue title is
the place of the crash without the address that changes each time.

SVC-35: A report goes to a public issue. The user's folder in the log lines is "~" and the account's name is "<user>". The
report has no map.

SVC-100: The question at the next start has a text box: "What did you do before the crash? (optional)". With Send or
Always send, a text that is not empty goes into `note.txt` of the newest report folder. The sender puts the note, quoted,
before the report in the issue or the comment (at most 4000 bytes, cut at a whole character). The note is the user's
text as typed: the "~" and "<user>" changes of SVC-35 are not made in it.

SVC-36: A sender marks a report folder "sending" before it sends, so that only one program sends it. A mark that is older
than 10 minutes is of a sender that stopped, and it is taken again. A sent report folder is marked "sent".

SVC-37: Reports older than 30 days are deleted when Send mode checks the folder at the start.

SVC-38: After a crash, the next start keeps its graphics driver choice, unless the crash came while a frame was drawn or
the stack shows that it was in the driver in use (also on a thread of the driver itself). Then the next starts leave that
driver out (RND-6). On Windows, the report names the video card of the main screen and the graphics in use.

SVC-39: Only the crash handler uses the system's `MessageBoxW`. A crash is a text with the folder of the report.

### Feedback

SVC-40: A right click on almost any part gives "Report feedback on <the thing>…" at the end of the menu. Where a right click
opens no menu, one opens with only that item, also in an empty part of a list or a pane. Only the map while a tool is active,
the Custom isom terrain editor and the Ramp and bridge mapper keep the right button for themselves. Help > Report feedback, the top bar's Report feedback, and a link on the start
page open the same dialog. The glyph and its color (`kFeedback`) are the same everywhere.

SVC-41: A view names what is under the mouse (`feedbackName`), else its tooltip. Where that is nothing, or only the page or the
pane ("the Players page"), the name is the label painted there, else the label at the left in the same row, else the heading
above it (`apps/editor/sdl_feedback_name.inc`). A control in a table has the column's and the row's label: "Color (Player 1)".
Last comes the pane, else the workspace. Only texts of the program count: a name that the user gave (a map, a trigger, a
player, a file) never goes into a report. `tools/feedback_names.py` lists what each page, dialog and panel names.

SVC-42: The dialog says what the feedback is on, and after it, dim, where that is. It has a text box (at most 20 000 characters), Send and Cancel. Send is off while the box is empty.
Ctrl+Enter sends and Esc closes. The dialog says that feedback is anonymous and goes on the Discord server for review.

SVC-43: Send writes the feedback to a file in the feedback folder, then sends it as an issue with the label `feedback`. The
title is "Feedback on <thing>: <first line, at most 48 characters>". The body has the text and a footer with the thing, where
it is ("In: the Properties page > Forces"; in a dialog, its title first), the workspace and what it shows (the map's mode, tileset and
size; the data table and the entry's number), the version, the build time, the commit, the system and the plugins line. It has no user name.

SVC-44: Feedback that could not go waits in the feedback folder and is sent at the next start, and after a later send works.
A reply that was not read completely keeps the file (a second issue is better than a lost note).

SVC-45: `sent.tsv` in the feedback folder has one line (issue number, page, title) for each sent feedback. The feedback window lists them, newest first.

SVC-46: The status bar says "Sent the feedback as #<number>" and the Log has the issue's page. A build with no issues token
says where the feedback file is.

SVC-47: Each new issue (feedback, crash, or from GitHub) is posted in Discord (`.github/workflows/discord-issues.yml`): its
number, title, labels, the first 500 characters and its link, with no mentions from its text.

SVC-48: `stardraft-cli feedback "<text>"` files an issue with the same label, titled "Feedback on stardraft-cli: …". The user
folder shows as "~". `--dry-run` gives the text and sends nothing.

SVC-109: The feedback dialog has Add screenshot left of Send. It takes a picture of the StarDraft window (its views drawn
again off the screen, so the dialogs over it are not in it). On Windows, the Whole screen check box makes it a picture of
all monitors, without the feedback dialog where the system can leave it out. macOS and Linux take the window only. A
picture is made smaller to at most 3840 pixels on its longest side.

SVC-110: The picture opens in the Add screenshot dialog. A drag draws on it with a red marker. Undo and Ctrl+Z remove the
last stroke. Attach puts the picture with its strokes in the feedback dialog, and Cancel does not. The feedback dialog then
shows a small copy of it (a click draws on it again), Take again and Remove.

SVC-111: Send writes the picture as a PNG with the feedback file's name next to it, made smaller until it is at most 3 MB.
Before the issue is made, the PNG goes to `https://shots.stardraft.app` with the issues token. The picture's name (the last part of the
answer's address, without `.png`) goes in the feedback file's text as `Screenshot: <name>` above the `---` line, and the PNG is deleted. A picture that could
not go now (no answer, a server error, too many uploads) keeps the feedback waiting (SVC-44), and it goes at the next start.
A picture that the host refuses (another 4xx answer) is deleted, and the feedback goes without it. The PNG is written on
the thread that sends, and a thread that sends a feedback file is the only one that sends it.

SVC-112: The screenshot host (`tools/feedback-shots`) takes only a PNG (its signature) of at most 3 MB with a token whose
SHA-256 is its secret `TOKEN_SHA256`. It does not keep the token. Each picture gets a name of 128 random bits, is served as
`image/png` only to a request with the read key (whose SHA-256 is its secret `READ_SHA256`; without it the answer is 404,
as for a name that does not exist), with no cache, and is deleted after 30 days (the bucket's lifecycle rule). The
screenshot dialog says that only the StarDraft team can see the picture and that it is deleted after 30 days. All the pictures together stay under 8 GB: each hour
the oldest are deleted while they are more. It has no list of the
pictures. The program sends the issues token only to `api.github.com` and `shots.stardraft.app` (`httpTokenHost`).

### Collaborative editing

SVC-49: One program hosts a map and others join it with an invite link. One session exists at a time in a program. Windows,
macOS and Linux can host and join.

SVC-50: A session shares the map's terrain (ISOM, MTXM, TILE), units, doodads, sprites, locations (with their names)
and map notes (OBJ-127). A note that is drawn shows for the others when it is finished. The images, the locks and the order are shared; a hidden note is hidden for one member only. Two members' changes of different notes both stay; for the same note the last one wins.
Triggers, data, players and the other parts are not shared. While a map is shared, its triggers are read-only for the host
and the guests (TRG-140, TRD-13).

SVC-51: The host's order is the truth. An edit is a patch of absolute values; the last patch in the host's order wins for
each cell. A program reads its own edits as the difference of the map from what it sent last, so no tool needs to know
about sharing. What two people make at the same moment both stays: each program takes new unit serials, location slots and
strings from its own share of the free numbers (`Editor::setSharedNumbers`), so a member's new location can leave a gap in
the location IDs. A string edit has only the strings that changed, by their ids. Each state of the objects that the host
sends has the changes of one person.

SVC-52: A member's edits show at once. Values from others for cells that the member changed and the host has not confirmed
wait.

SVC-53: Undo and redo are each user's own. After an undo, only the cells that this user wrote last change. Other users'
cells stay.

SVC-54: An invite link is `https://<server>/j/<room>#<e|v><secret>` (the role letter, then the secret, with no dot) or `stardraft://join?link=<link>`. `e` gives the right
to edit, `v` the right to view. The secret is in the part after `#`, which browsers never send to a server. The room has 12
characters (72 bits); the secret (128 bits) is what keeps a room closed. A `stardraft://` link that the system gives to
the program asks before it joins, with the server's address (a web page can open such a link); a link that the user
pastes joins at once. The page at `/j/<room>` opens the `stardraft://` link by itself only on the first load in its
tab; a tab that the browser brings back when it starts shows the Open in StarDraft 2 button only.

SVC-55: Messages go through a relay that cannot read them. Members and host agree on keys (X25519) bound to the link's
secret, and each message is sealed (XChaCha20-Poly1305) with counters. The relay cannot read, change, replay or reorder them.

SVC-56: The host accepts each request to join. The host can change a role, remove a person, make new links (the old links
stop, people who joined stay) and hand the session over to an editor. A viewer's edits are put back.

SVC-57: Each pair of host and member has a safety code (6 digits) in the session's data (`Peer::code`,
`Session::safetyCode()`). The program does not show it.

SVC-58: The default server is `https://collab.stardraft.app`. Program options > Collaboration sets
the display name and the server. A server address is `https://host[:port]` with no path, or `http://` for this computer
only. A wrong address is not kept. The display name is asked once, when there is none, and has at most 32 characters.

SVC-59: A guest has the Map workspace only. Map layers, the map pages, the other workspaces and Save are not available. The map's
size cannot change while it is shared.

SVC-60: The session ends when the map's tab closes. A lost connection gives the session up to 120 s to come back; a member that
comes back with its ticket is let in again as the same person. An edit that the host did not apply before the connection was
lost goes again, once.

SVC-61: People show their cursor (at most 20 times a second), view, tool and selection (at most 5 times a second), can ping
a place, and can write a chat text of at most 255 bytes. A right click on the Chat column's lines copies the line
(Copy message) or all lines as "name: text" (Copy all). A ping looks as the game's minimap ping, on the minimap and on the
map, in the person's color: four sets of bars close in on the place in 0.5 s, then a square blinks there. The square stays
until 4 s after the ping. A new ping of the same person at the same place replaces the old one.

SVC-128: The map shows each person's brush at their cursor, in their color and its real shape: isometric diamonds, tiles, or
the circle of a spray or Erase. Following a person (their circle in the top bar, or Follow in the session window) shows
more, until it stops:

- What they are about to place, at half strength, where their click puts it: the unit, doodad or sprite, in a box in their
  color. Their eraser is red.
- Their view settings: the grid, the layers, locations, notes, fog of war, the terrain overlay, pathing, psi and power, creep
  and hitboxes, and the ranges of the units that they have selected.

The user's own view settings come back when following stops, when the person leaves and when the session ends, and while
another tab or workspace shows. A setting that the user changes while following becomes the user's own. The settings file
gets only the user's own settings. People who follow each other, also through others, keep their own settings and view. The
graphics (HD, SD), the animations, the overlays' colors, the in-game view and which single locations are hidden stay the user's.
A person's paste, symmetry copies and the red of a place that does not fit do not show.

SVC-62: The relay keeps no message and logs no address, room or content. Node relay (`tools/collab-relay/relay.mjs`): keeps
nothing on disk; 8 members in a room (the host is not counted), 200 rooms, 3 rooms and 16 connections for an address, 20 joins a
minute for an address, 1.5 MB a message. The Cloudflare worker (`tools/collab-relay/worker`, which runs
`https://collab.stardraft.app`): keeps each room's tokens and times in its storage (also the time of the last data, so that a
room that hibernates still ends after 30 minutes with no data); 8 members, 16 sockets in a room, 1 MiB a message, and for an
address 5 new rooms and 30 joins a minute (`wrangler.toml`). The worker keeps anonymous usage totals (Workers Analytics Engine): for each
room, when it started and ended, its minutes, the most people in it at once, its joins, its host's reconnects and why it
ended; and the requests that a limit refuses. They have no address, room id, token, display name, chat or map content
(`tools/collab-relay/usage.mjs`). Both: a room ends after 24 hours, after 30
minutes with no data, or when its host has been away for 120 s.

SVC-63: The feature is in the program in every build with `STARDRAFT_COLLAB` on, and `stardraft://` links open a session in
every such build. The entry points (the File menu items, Invite, Join session, View > Collaborators > Collaborators on minimap and Collaborators' changes) show in
every such build (TRD-13).

SVC-64: A guest gets the session's controls while in a session. A build with `STARDRAFT_COLLAB` off says that it cannot join
sessions.

SVC-108: Another member's change shows for 1.2 seconds on the changed places as a faint tint and a thin edge in that
member's color, which fade out. View > Collaborators > Collaborators' changes (on by default) turns this off; turning it off removes the
marks that show.

SVC-65: A shared Cosmonarchy map has its mod in the welcome, and each member opens the map with that mod's data.

SVC-106: The session's parts show only in the tab of the session's map: the chat column, the top bar's session button and
the others' circles, and the status bar's session part. In a tab of another map they do not show (nor Invite), the session's
window and the cursor chat close, and the session goes on; back in its tab, the chat keeps its lines. The session's window
from the menu or a key in another tab brings the session's map to the front first.

SVC-107: The host's protected tiles (Protect terrain, TER-42) are protected for all in the session, and the host makes
drawing areas: the map's menu on a terrain selection has Drawing area for, with each member who can edit (a check: the
selection's box is an area for the people checked; no people, no area) and Remove drawing areas here. In an area only
its people and the host can change the terrain. At most 32 areas, 16 people each; an area keeps a person who leaves and
comes back with the ticket, and goes only when it has no people, also none away. Each member's editor has the tiles that it cannot change as its protected tiles (its tools
keep off them; View > Map content > Protected terrain shows them), and members have no Protect terrain. The host checks each
terrain edit of a member: an edit that changes a tile (not only its ISOM) that the member cannot change goes back with
the reason, and so does a doodad placed or removed on such a tile. The areas show
on the map of all as a frame in the color of their first person, with the names. The session's end gives a member's map
no protected tiles; a new host keeps the old host's protected tiles and no areas. `collab_test` checks protection, an
area, a person added to it, and the host sending edits back.

SVC-101: Programs of the same protocol number work together (`Session::kProtocol`). The host tells a program of another number
its own version and number, and the member's program says who must update: "Update StarDraft to join this session" (the host
is newer) or "The host must update StarDraft before you can join" (the host is older). A host of protocol 2 and older says
nothing; the member's program then says that the host can have another version.

SVC-102: The welcome (the map for a new member) is compressed (zlib) and goes in parts of at most 256 KB, so a map of more
than 1 MB (the relay's message limit) can be shared. The welcome is at most 16 MB before compression. A refused welcome (too
large, the session full, the host's no) tells the member why.

SVC-103: A guest checks the host's objects before it shows them: the unit, sprite and doodad types must be in the game data
and the tileset, the doodads in the map, and the locations' edges in the largest map (256 x 256 tiles). A host whose map
breaks these limits cannot share it, and says why.

SVC-104: A connection that heard nothing for the time that the relay gives (`"ping"` in its first answer: 25 s) sends
`{"t":"ping"}`; the relay answers `{"t":"pong"}`. With no answer for 2.8 times that time, the connection is lost and the
program reconnects (SVC-60). A ping is not data: a room with pings only still ends after 30 minutes (SVC-62).

SVC-105: Linux and the BSDs connect with a socket of the system and the system's libssl (3 or 1.1), loaded at run time, so
that the program starts also with no libssl. No proxy is used. A wss:// connection checks the server's certificate and name.

### The command-line program

SVC-66: `stardraft-cli` edits maps and projects with no window and no GPU. It uses the editor's library, so an edit has the
same checks (placement, terrain correction, doodad rules). It builds with `-DSTARDRAFT_RENDERER=OFF`.

SVC-67: Each command writes one JSON object on stdout: `{"ok": true, ...}`, or `{"ok": false, "error": "..."}` with exit code 1.

SVC-68: A map is edited in a working folder next to it (`<map>.work`). The map file does not change until `save`. Each `apply` is
one undo step. `apply --expect <change>` refuses the edit when the map is at another change.

SVC-69: The operations of one `apply` all work or none does. Sprays take a seed, so a script gives the same result each time.

SVC-70: `save` refuses when another program changed the map file after `open` (`--force` writes over it, `--to` writes another
file), and refuses a map that StarCraft will not start for want of start locations (`--anyway` saves).

SVC-71: The StarCraft install is `--install`, else `STARDRAFT_INSTALL`, else the editor's setting, else the usual folders.

SVC-72: A map with layers made in the editor keeps them on `save` or is flattened, and the result says which (`"layers"`).

SVC-73: `serve` reads one JSON request on each line of stdin and writes one JSON answer on each line of stdout. The game data stay
open between requests.

SVC-74: `stardraft-cli skill` prints `apps/cli/SKILL.md`, the skill that tells an agent how to use the CLI. `stardraft-cli ops` lists
the operations.

SVC-75: The CLI has project commands (`project-new`, `project`, `project-apply`, `project-data`, `project-triggers`,
`project-build`). `project-build` runs the same steps as the editor's Build.

SVC-76: A release's zip has `stardraft-cli.exe` beside `StarDraft 2.exe`, and an update of the editor updates it too.

SVC-127: `render` draws the SD graphics, or StarCraft: Remastered's HD art with `--graphics hd` (HD2 files to zoom 2, else HD).
Without these files it fails and says so. An image without HD art comes from its SD graphics. `--area` is in map pixels.

SVC-77: What the editor does that is not map or project data (options, themes, language, help, updates, layout) is not in the
CLI.

SVC-113: The terrain operations `remix_terrain` (the Remix brush's fill of an area, by `seed`, `mode` auto, tiles or
isometric, and an optional `reference` rectangle), `protect_terrain` and `set_fog` work on an `area` with a `shape`, as the
editor's selection does. `remix_terrain` and the Remix brush make the same terrain from the same seed (one fill:
`stardraft/remix_run.h`). Protected tiles are not changed; an area with only protected tiles is an error. `get <map> fog`
and `get <map> terrain-protection` give a grid of each tile.

SVC-114: `apply --stage <file>` also writes the map's CHK after the edit to that file (not with `--dry-run` or when nothing
changed). The agent server uses it to give a live batch to the editor (SVC-118).

SVC-115: `pathing-repair <map> <empty staging folder> <options.json>` looks for tile edits near the start locations that
join the mining regions that a base's resources split, and writes the repaired map, its plan and its checks in the
staging folder. The source map does not change. The search stops at its deadline and says which splits it did not join.

### Agent interface (MCP)

SVC-116: `stardraft-cli mcp` is a local MCP server over stdio (JSON-RPC, one message a line; protocol versions 2024-11-05 to
2025-06-18). It offers the CLI's commands, the SCMSCX archive's map search and download, the pathing repair, and a managed
editor: the `StarDraft 2` beside it, or `--editor <program>`; with `--no-editor` or no such program there are no editor tools. The
tools and their arguments are in `apps/cli/mcp_tools.json`; arguments that do not fit, or a name twice in one object, are
refused. One tool runs at a time, also over several servers of the user; a ping has its answer meanwhile. The server sends no
desktop input: it never clicks, types, moves the mouse or takes the focus. It ends with its client; the editor stays open.

SVC-117: Each file or folder an agent names is inside the server's workspace (`--workspace`), after `..` and links
resolve: in the arguments and in the operations that name files (`copy_players`, `link_script`, `set_output`,
`add_map`, and from the project's folder `add_script` and `set_section`). The map that a working folder names is inside it too. A project
operation's text is one line and begins no section, and the map and output in a project's lines are inside the workspace. A link on the way is refused, and on Windows a device name. A network path, a device path or a file stream is refused. A download is HTTPS only, with no user name in
the address, connects directly (not through a proxy) to public addresses only (the address connected to is checked, also
after a redirect), at most 64 MiB, and never replaces a different file. `project_build` (it runs the project's plugins) is offered only with `--allow-build`.

SVC-118: The managed editor is `StarDraft 2 --mcp-session <folder>`. The server makes the folder (new, empty, its own)
and a random 256-bit key. It gives the key and the workspace in the editor's environment (`STARDRAFT_MCP_KEY`,
`STARDRAFT_MCP_ROOT`), never on the command line; the editor takes them out of its environment at once. The editor does
not start a session for a folder that is not absolute, is a link, is not empty, is not the user's own or lets other
users write in it, or with no key or workspace (it ends with code 1).

SVC-119: The session is files in the folder: the server writes `request.json` through a rename; the editor renames it to
`working.json`, answers in `response.json` (written beside it, then renamed) and removes `working.json`. A response that
could not be written is written again before the next request. `ready.json` says the protocol (3). The editor looks
every 125 ms, on its main thread.

SVC-120: Each request has the session's key, compared in a time that does not depend on where it differs. A request with
a wrong key gets an error; after three, the session stops answering (the editor stays open). A request of more than
2 MB, one that is not one JSON object, or one nested too deep gets an error.

SVC-121: The files of a request (a snapshot, a staged batch, a render) are in the session folder, or in a folder in it,
with plain names, and never the session's own files. A map that the session opens or saves is a `.scm`, `.scx` (or, to
open, `.chk`) in the workspace. A save never writes over another file (only over the map's own file), never saves a
project's map (it is saved with its project), a protected map, a shared map as a guest or a Cosmonarchy BW map.

SVC-122: Only the commands on the session's list run (undo and redo, the View menu's options, the theme, Tint icons,
Diagnostics, the simulation's play controls). A request waits while the user is in a dialog, a drag, an open list or a brush stroke.

SVC-123: The managed editor reads the user's settings and writes none: an option it changes stays in that run. It keeps
no recent files, no last session and no files of its maps' own settings, does not open the last session or the last
project at its start, does not ask questions at its start,
does not check for updates and does not send waiting feedback. It is not the program that the next map opens in.

### Simulation

SVC-78: The simulation is experimental (`STARDRAFT_SIMULATION`). Tools > Simulation (experimental) has mining, rush distance and combat and the
bar's commands (Play or pause, Restart, Skip to end, Slower, Faster, Simulation settings, Close).

SVC-79: The editor and the CLI use one engine interface (`maplab::createBarSimulator()`, `tools/map_lab/bar_sim.h`). Mining
and rush distance run on the Map Simulation engine (`third_party/map-simulation/`, MIT; its SOURCE.json lists each local change). Combat runs on
StarDraft's own engine (`tools/sim/`).

SVC-80: The simulation plays a game of the open map live on the map, including its unsaved edits, at the game's Fastest speed times
the bar's speed. While the bar shows, the commands that change the map are gray, and the map shows the game and not the map.
Cancel or Esc ends it and the map shows again.

SVC-125: The play bar is at the bottom middle of the map: Play or Pause, what runs and its time, Slower and Faster with the speed between
them, "..." and Close. "..." has Restart, Skip to end (when the simulation has an end), the settings, who fights whom (combat) and Report
feedback. Report shows, highlighted, only when there are results: the simulation ended, or the mining (which has no end) measured for a
game minute; before that the mining's "..." has Show report. Report, the speed, "..." and Close have their places: none moves when
Report comes or when the simulation ends (the bar gets wider to the left for the result). Test: `map-sim-bar`.

SVC-126: A combat plays at once. It needs two units that can fight. When the alliances leave one side only, each player fights alone,
and one player's units fight each other (the bar's "Who fights whom" shows it; the setting stays). Turrets sit at the place that
the base's frame gives them, as on the map. Test: `map-sim-combat-one`.

SVC-81: Mining works at the map's bases (start locations and placed depots), at most 8 at a time. The default is Player 1's start
location. Workers are 1 to 8 for each mineral field or 1 to 60 for each base. Fields do not run out. The
measure starts after a 30-second warm-up. Placed buildings stay on the map and the workers go around them.

SVC-124: With Mine gas (off at first), each base also has 1 to 60 gas workers (3 at first), besides those on minerals, at the nearest
geyser or gas building within its range. The simulation puts a finished gas building of the base's race on a geyser. A label over it has the gas a
minute (after the warm-up) and its last three round trips in frames. A geyser that is empty gives 2 gas a trip. With Mine gas off, the
minerals are the same as without this rule. Test: `map-sim-mining-gas`.

SVC-82: A map with no start location and no placed depot has no Bases list, and mining does not start.

SVC-83: Rush distance measures one route from A to B. A and B default to the first two start locations. Player vision is off in
each fresh session.

SVC-84: The Cosmonarchy BW maps mine on StarDraft's own engine and have no boost searches.

SVC-85: Restart, Skip to end and the timeline run the game on a thread of their own, so that the window stays usable.

SVC-86: The CLI has `simulate-mining` (with `--gas` or `--gas-workers 1` to `60`) and `simulate-combat` (`apps/cli/simulate.inc`) on the same
engines.

### Quality numbers (KPIs)

SVC-87: `tools/kpi.py` measures the quality numbers the same way each time, with the testing build, no window, the game's own maps
(96 x 96, 128 x 128, 256 x 256) and a settings file of its own for each run.

SVC-88: The areas are perf (start, first frame, stroke, scroll and zoom steps, memory, growth over 25 map opens), ux (failed
snapshot cases, text violations, missing translations, symbols from a font, bare search cues), code (failed tests, unused
static functions, large files, warnings) and docs (help check, broken links).

SVC-89: `docs/dev/kpi/targets.json` has the target of each KPI. A count that must stay at zero has target 0. When work makes a
KPI better, its target becomes the new number in the same change.

SVC-90: `release.py check` runs `kpi.py gate <version>` on `docs/dev/kpi/<version>.json` (made by `kpi.py record <version>`). A
missed target stops the release, unless `targets.json` accepts it for that version with a reason.

### Harness: tests and snapshots

SVC-91: A snapshot (`--snapshot`) draws one frame with no window (`SDL_VIDEODRIVER=offscreen`). It asks nothing, sends nothing,
plays no sound, shows no message box, and changes no settings.

SVC-92: A test run (a snapshot, `--silent`, `--noactivate`) has the default settings and saves nothing, unless it gets a settings
file with `--settings`. The environment variables `STARDRAFT_SETTINGS` and `STARDRAFT_STAMPS_DIR`, and `--stamps`, give a test its
own files.

SVC-93: A test run plays no sound. Sound goes through `openPlayback`, which gives nothing in a test run.

SVC-94: A real-window test (`--noactivate`, `tools/sdl_window_test.py`) never takes the focus and never comes to the front. It
runs with settings in a new temporary folder and a test pipe of its own for the single-instance check.

SVC-95: A test run keeps a crash report on disk and sends nothing ("a test run: not sent"). `--crash-test` crashes on purpose.
`--check crashes` prints the reports and what the next start does.

SVC-96: Update tests use no network: `--update-test <zip>` installs a zip in a copy of the program, `--release <file>` gives the
newest release.

SVC-97: Feedback in a test run is printed and not sent. `stardraft-cli feedback` is tested only with `--dry-run`, because a local
build can have the issues token.

SVC-98: A test that needs files gets a new, empty scratch folder. The tests that need no game data run in CI; those that need the
game's data run on the owner's runner.

SVC-99: The snapshot cases of `tools/sdl_snapshots.py` check what the run prints. `--jobs <n>` runs n cases at once; each case has
its own files.

## Invariants

- SVC-I1: A feedback issue, a crash report or an update check sends no map and no user name. The user's folder is "~". A
  screenshot goes only when the user attached it.
- SVC-I2: The issues token is not in the repository. CI gives it, or a build made here reads `.issues-token` (not in git) or the
  environment. A build with no token sends nothing and says where the files are.
- SVC-I3: An update never leaves the user without a program that starts: a program that does not start goes back.
- SVC-I4: A release that people have is never moved. Only the newest version is released.
- SVC-I5: A tag's release has the files that CI built and tested for that commit.
- SVC-I6: A test run never takes the focus, never plays sound, never moves the mouse, and never reads or writes the user's
  settings, recent files, panes or custom terrain.
- SVC-I7: In a session, the host's order is the truth, and the relay cannot read, change, replay or reorder a message.
- SVC-I8: A CLI command that edits is all or none, and a CLI map file changes only on `save`.
- SVC-I9: A feedback or a crash report that could not go is not lost: it waits on disk.
- SVC-I10: The simulation is rules and public data only: its combat engine was written from plain-language rules and the public
  layouts of the game's files, with no code of another engine.
- SVC-I11: Every release meets its KPI targets, or `targets.json` accepts the miss for that version with a reason.
- SVC-I12: An agent reaches only what the user gave it: the files in its workspace, the session's own folder, and the
  listed editor commands. It cannot type, click or read the screen.

## Deliberate tradeoffs

- **A crash report goes to a public issue.** Developers need the stack and the log lines. The report holds no map, the user's
  folder is "~", and the default is Ask. The cost: a user must trust the text of the question.
- **Windows ships first.** The macOS and Linux files come when their jobs pass. A runner that is not free for hours does not hold
  back the release.
- **Releases are made from the tested build.** The release run packs the files of the push run instead of building again, so that
  the user gets the files that passed the tests.
- **Daily alphas are opt-in.** Only users who turn on Daily alpha builds see them. They have the newest changes and more errors.
- **A shared map's triggers are read-only.** Triggers are not shared, so nobody edits them in a session (TRD-13).
- **The relay is a dumb pipe.** It forwards sealed messages, so the host and the members decide. The cost: the relay cannot repair
  or check an edit.
- **The CLI has no GPU and no window.** Its picture of a map is the `render` command, and the editor's UI is out of scope.
- **The simulation is experimental.** It is behind a build flag and in a submenu, and its numbers are for a person to compare, not
  a promise of the game's result.
- **A KPI target is its baseline.** A KPI that gets better gets a harder target (the ratchet), so that no release makes it worse.
  A miss is accepted for one version with a reason.

## Non-goals

- Updates that install on macOS and Linux inside the program (macOS opens the disk image, an AppImage the new AppImage, a Flatpak
  uses its package manager).
- Telemetry. The program sends nothing but what the user sends (feedback) or allows (crash reports).
- Collaboration of triggers, data and other parts of a map, and sessions of more than one map at a time.
- A relay that checks or repairs edits.
- Releases from a branch that is not `master`, except the preview tags.
- A simulation that claims to match the game exactly.

## Code map

| Part | Files |
| --- | --- |
| Releases, update check, crash text | `apps/editor/core/releases.inc`, `apps/editor/sdl_updates.inc`, `apps/common/update.h`, `apps/common/update_win32.cpp`, `apps/common/update_posix.cpp` |
| Release tools | `tools/release.py`, `tools/ci/`, `.github/workflows/release.yml`, `.github/workflows/alpha.yml`, `.github/workflows/build.yml`, `.github/workflows/mac-release.yml`, `.github/workflows/nightly.yml`, `.github/workflows/data.yml` |
| Version and token | `CMakeLists.txt` (`STARDRAFT_VERSION_NAME`, `STARDRAFT_ISSUES_TOKEN`), `apps/common/build_stamp.h` |
| Crash handler and reports | `apps/common/crash_report.h`, `apps/common/crash_report.cpp`, `apps/common/crash_win32.cpp`, `apps/common/crash_posix.cpp`, `apps/editor/shell_sdl_win.inc` |
| Feedback | `apps/editor/core/feedback_send.inc`, `apps/editor/core/views_feedback.inc`, `apps/editor/core/views_screenshot.inc`, `apps/editor/sdl_options.inc`, `apps/editor/sdl_menus.inc`, `apps/editor/sdl_feedback_name.inc`, `tools/feedback_names.py`, `apps/editor/shell_sdl_win.inc` (Whole screen), `.github/workflows/discord-issues.yml` |
| Feedback screenshots host | `tools/feedback-shots/README.md`, `tools/feedback-shots/worker/wrangler.toml`, `tools/feedback-shots/worker/src/index.js` |
| Collaboration | `include/stardraft/collab.h`, `src/collab.cpp`, `src/collab_links.cpp`, `src/collab_bytes.h`, `apps/editor/sdl_collab.inc`, `apps/editor/core/others_tools.inc`, `apps/editor/core/view_look.inc`, `apps/common/websocket.h`, `websocket_win32.cpp`, `websocket_mac.mm`, `websocket_posix.cpp`, `websocket_proto.h`, `tools/collab-relay/` |
| CLI | `apps/cli/main.cpp` and its `.inc` files, `apps/cli/pathing_repair.cpp`, `apps/cli/SKILL.md`, `docs/dev/CLI.md`, `include/stardraft/remix_run.h`, `src/remix_run.cpp` |
| Agent interface | `apps/cli/mcp.inc`, `apps/cli/mcp_files.inc`, `apps/cli/mcp_repair.inc`, `apps/cli/mcp_system.cpp`, `apps/cli/mcp_system.h`, `apps/cli/mcp_tools.json`, `apps/common/public_address.h`, `tools/mcp/smoke_test.py`, `tools/mcp/start_test.py`, `apps/editor/sdl_mcp.inc`, `apps/editor/sdl_mcp_actions.inc`, `docs/dev/agent-interface.md`, `docs/skills/stardraft-pathing-repair/` |
| Simulation | `tools/sim/`, `tools/map_lab/`, `third_party/map-simulation/`, `apps/editor/sdl_simulation.inc`, `apps/editor/sdl_mining_panel.inc`, `apps/editor/sdl_rush_panel.inc`, `apps/cli/simulate.inc`, `docs/dev/SIMULATION.md` |
| KPIs | `tools/kpi.py`, `docs/dev/kpi/`, `docs/dev/KPI.md` |
| Harness | `tools/sdl_snapshots.py`, `tools/sdl_window_test.py`, `apps/editor/main_sdl.cpp` (the options), `apps/editor/sdl_soak.inc`, `apps/editor/sdl_files.inc` (`openPlaybackSdl`) |

Other files of this area:

- `apps/cli/data.inc`: CLI: the Data workspace of an EUD project, as JSON.
- `apps/cli/map_more.inc`: CLI: switch names, map strings, sounds, spray and decorate, replace, map revealers.
- `apps/cli/map_parts.inc`: CLI: classic triggers, briefings and unit, upgrade and technology settings.
- `apps/cli/render_hd.inc`: CLI: `render --graphics hd`, the map's area from the HD art.
- `apps/cli/project.inc`: CLI: EUD projects.
- `apps/cli/tools.inc`: CLI: the pathing check, campaigns and the search in classic triggers.
- `apps/cli/terrain.inc`: CLI: the operations on a terrain area (remix, protection, fog).
- `apps/cli/pathing_repair.h`: CLI: the pathing repair's search (`pathing-repair`).
- `apps/cli/triggers.inc`: CLI: the EUD triggers of a project.
- `apps/common/http.h`: one HTTPS request (crash reports, feedback, the update check).
- `apps/editor/sdl_shot_state.inc`: a snapshot's input lines.
- `apps/editor/sdl_cursor_check.inc`: --cursors: the cursors that the window shows, for a snapshot.
- `apps/editor/sdl_window_test.inc`: --noactivate, --frames and --wintest: tests of the real window that never take the desktop.

## Tests

- `platform_test` (self-update parts: unpack, replace, restore, roll back, and the crash report's title), `settings_test`.
- `collab_test <StarCraft folder> <relay address>` (host and guests through a running relay: joining, edits both ways, roles,
  undo, old and wrong links, the end; the object limits, the welcome in parts, a map of more than 1 MB, keep-alive pings,
  programs of another protocol). It needs Node and the game's files, and CI does not run it. `collab_test stress` edits at
  random with many members and checks that all maps are the same.
- `websocket_test [<relay address>]` (the WebSocket protocol's parts; with an address, this system's client through the relay:
  a ping, a room, messages of each frame length both ways). CI's Linux job runs it through `relay.mjs`, and `--open` against
  `wss://collab.stardraft.app` (TLS).
- `sim_test`, `mining_workbench_test` (the simulation), and `third_party/map-simulation/verify_source.py`.
- Snapshot cases: `update-release`, `update-release-older`, `update-release-token`, `update-release-drafts`, `update-topbar`, `update-ask`, `update-ask-download`,
  `update-settings`,
  `update-checks`, `update-registry`, `changelog`, `changelog-light`, `changelog-offline`, `changelog-links`,
  `dialog-feedback`, `dialog-feedback-shot`, `dialog-screenshot`, `feedback-window-picture`, `map-rclick-feedback`, `map-feedback-cycle`, `map-sim-floating-windows`, `map-sim-mining`,
  `map-sim-mining-panel`, `map-sim-mining-workbench`, `map-sim-rush`, `map-sim-rush-fog`, `map-sim-waits`,
  `map-simreport-mining`, `map-simreport-rush`.
- `--check crashes`, `--check settings`, `--check update`, and `--update-test <zip>` print what the next start does.
- `tools/kpi.py gate <version>` (KPI targets), `tools/ci/pdb_check.py` (the symbols match the program).
- `build.yml` builds `stardraft_cli` and runs `stardraft-cli ops`.
- `tools/mcp/start_test.py -- <start>` (the server starts from a package: CI, the Windows build, the macOS app, the Linux install and the AppImage);
- `tools/mcp/smoke_test.py --cli <cli> [--install <game>]` (the server's tools, and the paths and downloads it refuses);
  `--editor-api-exe <editor>` also tests the managed editor in a small window that never takes the focus: the session's
  refusals at its start, live batches, render, save, the listed commands, the key, the paths, broken requests, and that
  its settings file does not change.

## Open questions

- The harness rules (no focus, no sound, no user settings) are in DEVELOPING.md and in code comments. The code does not show one
  test that checks all three for every case.
- The CLI parity table in `docs/dev/CLI.md` lists the editor's capabilities as of its last update. The code does not say who
  keeps it equal to the editor.
- Whether the macOS and Linux builds keep the same update steps as Windows for the cache folder of the release notes is not clear
  from the code.
