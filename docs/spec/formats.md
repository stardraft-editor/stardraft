# File formats and game data

This spec covers the files that StarDraft reads and writes, and the game data it reads from the StarCraft install:
the scenario (CHK), map files (.scm, .scx, .chk), MPQ writing, game data (CASC, and the files of StarCraft 1.16.1),
tilesets, HD assets, string tables (.tbl), text encodings, the settings file, the project file (`project.stardraft`),
and the small readers (NRBF, Smacker, WebM, MSQC). The sources and how each format was worked out are in
`docs/dev/FORMATS.md`; this spec has the rules.

## Purpose and users

Every other area stands on these files. A map that StarDraft saves must open in StarCraft, in StarEdit and in other
editors. A map that StarDraft opens must come back as it was, except for what the user changed.

- **Classic mappers** need maps that stay valid and that other tools open. They never see a format.
- **EUD mappers** need the project folder and the `.eds` file to stay what euddraft reads.
- **Modders** (later) need game data from places other than the Remastered install (StarCraft 1.16.1 files, a mod).

## Behavior

### The scenario (CHK)

FMT-1: A `Chk` is an ordered list of raw sections (a 4-character name and bytes). It keeps the file order and the
duplicates.

FMT-2: A scenario that was parsed and not changed serializes to the same bytes, when its parse report has no flag
(no negative size, no truncated section, no bytes left over).

FMT-3: A section header is a 4-character name and a signed 32-bit size. A negative size makes the parser continue at
`start + size` (the section itself is not kept) and sets `negativeSize`. A jump to before the start of the data sets
`jumpBeforeStart` and stops the parse. A jump to an offset that was already read sets `loopDetected` and stops it.

FMT-4: A last section that claims more bytes than the file has keeps the bytes that are there and sets
`truncatedSection`. Fewer than 8 bytes after the last section set `trailingBytes` (not when a jump or a loop was
seen).

FMT-5: The parser reads a header only when 8 bytes remain, so it never reads past the end of the data.

FMT-6: For `UNIT`, `THG2`, `TRIG` and `MBRF`, the data the game sees is all the sections of that name joined in file
order. For every other section it is the last section of that name (`effective`, `find`).

FMT-7: `Chk::set` puts the new data into the first section of that name and removes the other sections of that name.
It appends the section when there was none. `Chk::remove` removes every section of the name.

FMT-8: A section that StarDraft does not know stays in the scenario as bytes and is written back in its place. A save
does not drop sections of other editors.

FMT-9: A new map has these sections from the start: TYPE (Brood War), VER (206), IVE2, VCOD (the 1040 verification
bytes), IOWN and OWNR (players 1-8 human, 9-11 inactive, 12 neutral), ERA, DIM, SIDE, MTXM, PUNI, UNIT, ISOM, TILE,
DD2, THG2, MASK, STR, UPRP, UPUS, MRGN (255 locations, with Anywhere), TRIG and the other sections that
`createNewScenario` writes. Its unit, upgrade and tech settings come from the game's .dat files.

FMT-10: A new map is made only when the game's .dat files have the sizes the code expects (units 19876, upgrades
1281, techdata 836, weapons 5460 bytes). Otherwise it stops with an error.

FMT-11: The tileset of a map is the ERA value masked to 3 bits (0 to 7: badlands, platform, install, ashworld,
jungle, desert, ice, twilight).

### Map files (.scm, .scx, .chk)

FMT-12: A .scm or .scx file is an MPQ archive that has the scenario as `staredit\scenario.chk`. A file with the
extension `.chk` is a raw scenario with no archive. The extension is compared in lower case.

FMT-13: StarDraft opens an archive with the MPQ version forced to 1 and read-only, so that maps with wrong header
fields (protected maps) open the way StarCraft opens them.

FMT-14: When the archive's default copy of the scenario is missing, does not read or is empty, StarDraft reads the
copy of the first other locale that reads, and tells that the scenario came from another locale. The map is then
view only (FMT-26).

FMT-15: The map's other files load on a thread after the scenario. Anything that needs them waits for that thread
(`finishFiles`), so the scenario shows before the sound files are read.

FMT-16: The files of an archive are found by the archive's file list plus extra names (for example sound paths
from the string table, for maps whose list was removed). The names are compared without case, and each is read
once. A name that is not in the archive is skipped.

FMT-17: The internal files `(listfile)`, `(attributes)` and `(signature)` are never read as map files and never
written. The scenario is not an "other file" either.

FMT-18: A file that has no known name (StormLib's pseudo name `File00000001.ext`) cannot be written back under the
right name. It is left out of the save and listed as unreadable. A file that fails to read is left out and listed in
the same way. A failing decoy `scenario.chk` is not an error.

FMT-19: A save refuses (with the reason) when the map's files could not be read, so that it never loses them
silently.

FMT-20: A map archive is always written from scratch: MPQ version 1, with a listing file, every file compressed
with PKWARE implode (what StarEdit writes and every StarCraft version reads). The scenario is written first, then
the other files in their order.

FMT-21: The archive goes to `<path>.tmp` first and then replaces the target by a rename. The target may be the map
that the files were read from. A failed write removes the temporary file and leaves the old file as it was.

FMT-22: The archive's hash table size is a power of two, at least 16 and at least the number of files plus 4.

FMT-23: A raw `.chk` and every small user file (settings, project file, `.eds`, scripts, stamps) are written with
`writeFile`: a new file beside the target, then a rename (up to 10 tries, 50 ms apart, for a virus scanner that holds
the file). A full disk or a crash leaves the old file, never an empty or cut-off one.

FMT-24: A save writes the scenario that `savedChk` gives: OWNR is what the game reads (a Computer player with no
units and no start location is Inactive there), and IOWN keeps the type that the Players page shows. When OWNR is
already right, the scenario is written as it is.

FMT-25: For a game on the 1.16.1 engine (Cosmonarchy BW), each save and export writes the version and the strings of the
1.16.1 format (FMT-89; see MOD-17); the format of the map is not used. When the strings do not fit STR, nothing is written.

FMT-88: An open map has a format: StarCraft: Remastered or StarCraft 1.16.1 (`MapFormat`). When the map opens, it comes
from VER: 206 and 64 are Remastered; 205, 63, 59 and 57 are 1.16.1; any other version is Remastered. A new map is
Remastered unless the New page's Format row says 1.16.1. File > Reopen as and Save as change the format.

FMT-89: A save in the 1.16.1 format writes VER 205 for 206 and 63 for 64, and the strings in STR when they fit in 65535
bytes there (else in STRx, as they are: FMT-90). A save in the Remastered format writes VER 206 for 205 and 64 for 63,
and the strings as they are (STR or STRx, FMT-34). 59 and 57 (the original game's) stay: Remastered reads them.
Other versions stay as they are. The format changes only the saved file: the open map keeps its own version and
strings, and its undo steps.

FMT-90: File > Save and Save as of a map that is not a project's map are refused in the 1.16.1 (and Cosmonarchy BW)
format, with the reason, when the strings need more than 65535 bytes in STR (the 1.16.1 game reads no more); the user
can make the texts shorter or save in the Remastered format. The strings of the dynamic triggers that the save builds
count too. When the strings do not fit as they are, each save in these formats first leaves out the empty slots at the end
of the table (a map can have 32727 slots for 100 texts, and each takes 2 bytes). Every other save (a project's map and its build, Export, the command line; not of a Cosmonarchy map: FMT-25) keeps such strings in STRx, as
before, also the unused ones (a project's scripts and data can use a string by its id). Where strings must fit (File > Save and Save as
in these formats, each save and export of a Cosmonarchy map), they count without the ones that nothing uses: when all of them do not fit STR,
the save leaves out the strings that no field of the map (FMT-35) and no action of an unknown type uses, and the log of a File > Save says so. The other
strings keep their ids. Only when the slots still do not fit, a used string with an id over 1024 gets a free lower id in the file, with
every field that uses it; not in a map with an action of an unknown type that has a value. The open map keeps all its strings and ids.

FMT-91: The format changes only the version and the strings. The terrain, the tiles, the colors and the other data that
only Remastered reads stay as they are: a map saved for the 1.16.1 game can show them wrong there.

FMT-92: The Save as dialog's filters are the formats (StarCraft: Remastered maps, StarCraft 1.16.1 maps), Scenario data
and All files. The open map's format is first, because the system's dialog cannot select a filter. A format filter that
the user selected becomes the map's format; Scenario data, All files, a system that does not tell the filter and a
Cosmonarchy map keep the format. A save that fails keeps the format that the map had. For an open .chk file, Scenario
data is the first filter.

FMT-96: A filter that the user selected in place of the first one also decides the file: Scenario data writes a .chk and a
map filter a .scx, also when the name in the dialog still has the other extension. With the first filter or All files the typed extension
counts. When the file with the changed name is there, StarDraft asks before it replaces it.

FMT-97: A .chk file has the scenario only. Save as to a .chk asks first when the open map has sounds, other files, notes,
layers or the source of dynamic triggers, and lists them. A mission of a mod (SCR-92) keeps its sounds beside the .chk.

FMT-26: A protected map (the rules of `mapProtection`: scenario only in another locale, a jump to before the start,
a loop, a cut-off header, a fixed-size section that is too large, an MRGN that is not whole locations, a later MTXM
that is larger than the first, a VER above 206) opens view only. Save, export and copy refuse it.

FMT-27: After a save, the map is not modified and the saved state is the current state. The path of the map is the
saved path.

FMT-28: StarDraft keeps its own data in the archive in files under `stardraft\`: `layers.bin`, `layers-base.bin`,
`layers-map.txt`, `notes.txt`, `map.json`, `export.txt`, `history.bin` (FMT-94) `map-notes.json` and
`note-picture-<id>` (FMT-95). The scenario sections always hold the flattened map, so
other editors and the game see the map without the layers.

FMT-93: `stardraft\map.json` is the map's data: what StarDraft keeps about the map that the game does not read, so
that it goes with the map file (another folder, another computer, a repository). It is a JSON object with
`ProtectedTerrain` (the protected tiles, as `<width>,<height>:<first>+<count>,...`, written by each save),
`DoodadPins` (the pinned doodads, a list of ids), `Mod` (`cmbw` or `none`, written by a save with Cosmonarchy BW
installed) and `TerrainTools` (TER-131, written by each save in the editor: a list of the kind, `isometric`, `tile`, `custom` or
`rectangle`, then `diamonds <width> <height> <shape>` and `tiles <width> <height> <shape>`; height 0 is the same as the width, a
shape is `diamond`, `square` or `circle`). The program's other settings (how a map shows, its palette panels) are never in
it: they stay on the computer.
A `.chk` map has no archive and no map data.

FMT-94: `stardraft\history.bin` is the map's history (VIEW-96): `SDHI`, a u16 version (2), then one zstd frame (with its
checksum) that holds the chunks, each a four-letter tag, a u32 size and its data. `SEED`: the map's seed (u64) and the number of seeds taken
(u32). `TIP `: the parts of the map that the history covers, as at the last save. `STRT`: the user's name for the start (VIEW-90).
`ENTR`, one for each entry, the oldest first: fields (a tag byte, a size, the value) with the kind, the time (UTC), the
name, its number, the user's name for it, the seeds, a 32-bit hash of the state before the edit, and the change from
the state after the edit to the state before it. A stroke of two or more steps also has the step of each tile that it changed, in the
order of the tiles on the map. A part has a name (`chk:UNIT`, `map:protected`, `map:names`, `file:<path>`), so more
parts can be covered later. Changes are runs of copied and new bytes. The entries are packed together, so an entry costs little when it is
like the ones before it. A chunk or field that is not known is skipped. A file of a newer version, of version 1 (never in a public
build), or a damaged one, is not read: the map opens with no history, and a save keeps the file as it is. A state with more than 1024
parts, a part of more than 64 MB or 256 MB in all counts as damaged, and so do more than 4 GB of chunks. File > Export and Build (PRJ-113) leave the file out.

FMT-95: `stardraft\map-notes.json` is the map's notes (OBJ-127), a JSON object with the version (1 or 2) and the list of notes, from the
bottom up. A stroke has its points (map pixels), color (RRGGBB), thickness, whether it is closed, and its fill in
percent; a text has its place, text (UTF-8), size, card and shadow. Each note has an id, which stays the same while the note changes. A map
with no notes has no file. A damaged note is left out; a file of a newer version is kept as it is. The version is 2 only when a
note is an image or has a name, a lock or a changed order, so 0.9.8 opens all the other files. An image has its place, its size, its
transparency in percent and the id of its picture. The picture is the file `stardraft\note-picture-<id>`: a PNG or a JPEG of at most
2048 px a side and 240 KB, with a hash of its bytes (8 hex digits) as the id, so two notes can use one file. A save removes
a picture that no note uses. The pictures follow the notes file when a map is exported.

FMT-29: File > Export writes the flattened map without the layers' files. A file that the user set not to export stays
out, and the layers' files and the list itself never go.

FMT-30: Import from scmscx.com (File > Import from SCMSCX) downloads into the user's Downloads folder (a test uses
`STARDRAFT_SCMSCX_DOWNLOADS`). It never writes over a file: a taken name becomes `name (2).scx`. A file name loses
path letters, control codes and Windows device names, and gets an extension `.scx` when it has no map extension.

FMT-31: A downloaded file is a map only when an MPQ header (`MPQ\x1A` or `MPQ\x1B`) is at a multiple of 512 bytes
within the first 64 MiB. Otherwise the download is dropped with a message. The requests run on worker threads.

### Map strings

FMT-32: A map's strings are read from STRx when it is there, else from STR. Ids are 1-based, and id 0 means no string.
The count is limited to what the section can hold, and an offset past the end gives an empty string.

FMT-33: Map string bytes are kept as they are (no encoding is assumed). The editor shows them as UTF-8 when the
bytes are valid UTF-8, else as Windows-1252, and writes the text the user types as UTF-8.

FMT-34: A write has at least 1024 slots. Empty strings share one empty string. It writes STR when every offset fits
in 16 bits, and STRx otherwise, and removes the other section. When STR is full, equal texts share one place in it. A
table that was read from STRx stays STRx.

FMT-35: A string id in a map field is renumbered together with its string. One internal list (`stringFields` in `src/strings.cpp`)
holds these fields: scenario name and description, force names, unit names, location names, switch names, sound
files, trigger and briefing text and sound. "Used by" and renumbering both read it, so they agree.

FMT-36: Unit names are in UNIx for a Brood War map and in UNIS for others (UNIS when the map has only that). A
renumber changes both sections, and the uses come from the one the game reads.

FMT-37: A renumber that does not fit a 16-bit field changes nothing.

### Game data

FMT-38: StarDraft reads the game's files from a StarCraft: Remastered install (CASC, the folder that has
`.build.info`), or from the MPQs of an unmodded StarCraft 1.16.1 folder (`StarDat.mpq` and `BrooDat.mpq` in it; the
folder of a mod's own files is the mod's, MOD-7). Without game data, map editing is not available, and the start page
asks for the folder.

FMT-39: The install is found in this order: `--install`, `STARDRAFT_INSTALL`, the Windows program's `install.txt`
(Windows), the setting `StarCraftFolder`, Blizzard's registry entries (Windows), then the usual folders of the system
(`install_search.inc`; on macOS and Linux first the `scmirror` folder in the home folder). The first folder whose game data opens is the install. A StarCraft 1.16.1 folder
(FMT-38) that is named (`--install`, `STARDRAFT_INSTALL`, `install.txt`, the setting, the user's pick) opens in its
turn; the search takes one only when it finds no Remastered. It has SD art only: maps show in Standard definition, and
View > HD and Carbot are gray. A new classic map then has the StarCraft 1.16.1 format by default.

FMT-40: A candidate folder opens as itself; when it has no `.build.info`, the folder above it opens if that one has
`.build.info`, and so do the folders below it that have one. A folder that is no install never gives its parent.

FMT-41: The first error of a folder that exists is kept, so that a damaged install says why. When no folder opens,
the start page shows the banner that asks for the folder.

FMT-42: The folder that the user picks is saved in the setting `StarCraftFolder` (and, on Windows, in `install.txt`).
A test or snapshot run never changes the saved folder.

FMT-43: Game files are read by name from CASC. Reads go through one lock, because CascLib handles are not for two
threads at once. `readFileOffThread` uses a handle of its own (opened at the first read, about 60 ms), so that a
worker does not hold up the program's reads.

FMT-44: Game data can come from a `FileSource` instead of CASC (the StarCraft 1.16.1 MPQs and a mod's files). Every
reader uses `GameData::readFile` and does not know which source it is. A source may also give a `UnitDataLoader`
for unit data that is not in the classic .dat files.

FMT-45: The game's `.dat` and `.tbl` files are read by their game names (`arr\units.dat`, `rez\stat_txt.tbl`,
`arr\images.tbl`, `arr\sfxdata.tbl`) through `GameData::readFile`.

FMT-46: A `.tbl` string table is a 16-bit count, then 16-bit offsets from the file start, each to a NUL-terminated
string. A read never goes past the end of the file. An entry whose offset slot or string start is past the end gives
an empty string and counts as bad. A string with no NUL ends at the end of the file.

FMT-47: A table with a bad entry is an error that names the file and the number of bad strings (`tblDamaged`):
`stat_txt.tbl`, `images.tbl` and `sfxdata.tbl` are checked.

### Tilesets

FMT-48: A tileset is the files `TileSet\<name>.cv5`, `.vx4ex` (or `.vx4`), `.vr4`, `.wpe` and `.vf4`. The CV5 has
52-byte groups, the VX4EX 64-byte megatiles (16 references of 32 bits), the 1.16.1 VX4 32-byte megatiles (16 bits),
the VR4 64-byte minitiles, the VF4 32-byte flag sets. A file whose size is not a whole number of records is an error.

FMT-49: The VX4EX is read first. Only when it is missing is the VX4 read (the files of StarCraft 1.16.1).

FMT-50: The WPE has 256 entries of 4 bytes (RGB and a padding byte). A file of fewer than 1024 bytes is an error.

FMT-51: A tile value is `group << 4 | subtile`. A group past the end of the tileset gives no megatile (`megatileFor`
is -1) and no group (`groupFor` is null). Such tiles are shown magenta.

FMT-52: CV5 buildability 0x80 means not buildable, and 0x10 provides cover. VF4 bit 0 means walkable. A tile whose
group or megatile is not in the tileset is not walkable and not buildable.

FMT-53: After the files load, a mod may add terrains, pieces and groups to the tileset. A new load clears them first.

### HD assets

FMT-54: HD textures are DDS files with the DXT1 (BC1) or DXT5 (BC3) format only. A file without the `DDS ` mark, in
another format, or shorter than its pixel data is refused. Textures stay block-compressed in memory and go to the
GPU as they are.

FMT-55: The qualities are SD, HD2 and HD. HD2 files are under `HD2\` and have a texture scale of 0.5. The Carbot skin
has its own folders; an image or tile that it does not cover uses the normal art.

FMT-56: An image's `.anim` file starts with `ANIM`. A file without that mark, without frames, without a valid
diffuse layer, or with a frame table outside the file is an error with the file name. Images that have no `.anim` of their own reuse another image's art
(`SD\mainSD.anim` names it; at most 4 steps).

FMT-57: HD tiles (`TileSet\<name>.dds.vr4`) have one texture per megatile, in the same order as the SD megatiles.
They are read once for all users (`sharedHdTiles`), and the last ones read stay for the next map of the same
tileset. They go when no map is open.

FMT-58: A worker thread reads HD files through `readFileOffThread`. HD tiles, portraits and pictures load when they
first show, not at the start.

### Settings

FMT-59: The settings are in `settings.json` in `%APPDATA%\StarDraft` (Windows), `~/Library/Application Support/StarDraft`
(macOS) and `$XDG_CONFIG_HOME/StarDraft` or `~/.config/StarDraft` (Linux). `STARDRAFT_SETTINGS` or `--settings` give
another file.

FMT-60: The file is a JSON object with names (a name may have parts, "Layout/Volume") and values of three kinds:
a whole number, a text, a list of texts. Texts are UTF-8. Bytes are kept as hexadecimal text.

FMT-61: Every change reads the file again, then writes it at once, so a value that another StarDraft saved stays. A
value that is the same as before writes nothing.

FMT-62: A value of another kind (a fraction, true, an object, a list with other items) is kept as its JSON text and
written back unchanged, so a newer version's values are not lost.

FMT-63: A file that is not a JSON object gives no values (the defaults apply) and sets `readError`. The first save
keeps a copy of it next to it (`settings.json.unreadable`, `.unreadable2`, ...) before it writes. A byte order mark
at the start is ignored.

FMT-64: The names are written sorted. A number in the file is a whole number below 9e15; other numbers are foreign
values.

FMT-65: A value that the file does not have is read from the Windows registry (`HKCU\Software\StarDraft`), where
builds before the file kept it. The registry is not written. A run with a given settings file does not read it.

FMT-66: A test or snapshot run without a settings file of its own has no file at all: every setting has its default
value, and no change reaches the disk.

FMT-67: A file association is kept in the registry, not in the settings file.

FMT-98: Maps and projects have an icon each in Explorer and on Linux: a map's page has a piece of terrain, a project's
has the globe. The program file and the launchers have both, in the same order (`stardraft_sdl.rc`, `latest.rc`).

### Project files

FMT-68: An EUD project is a folder with `project.stardraft`, the map and the scripts. Build writes `<name>.eds` from
it, so euddraft can also build the folder alone.

FMT-69: `project.stardraft` is text in the syntax of `.eds`: `[section]` headers and `key : value` lines (`:`, `=` and
`\` in a key have a `\` before them). It is UTF-8 without a byte order mark, with CRLF line ends, and starts with a
comment.

FMT-70: Its first section is `[project]` (`name`, `map`, `output` and StarDraft's own keys). In the `.eds` it is
`[main]`, with `map` as `input`, and without `name`.

FMT-71: StarDraft's own keys (`debug`, `trace`, `remake`) are not written to the `.eds`. A trace build writes
`debug: 1` there. An older project's `doodadpins` and `protectedterrain` lines are not written to it either (the map's
data has them now: FMT-93).

FMT-72: A section that StarDraft does not write (euddraft plugins, other people's scripts) is kept as its lines.

FMT-73: A folder with only a `.eds` opens as a project, and `project.stardraft` is written from it.

FMT-74: A project name cannot be empty and cannot have `\ / : * ? " < > |`. A new project fails when its folder
exists and is not empty. The map is copied into the folder as `<name>.scx`.

FMT-75: A script is a section named by its path from the project folder. A linked script is outside the folder
(its section has `../` or a full path). StarDraft never writes to a linked file.

FMT-76: The freeze plugin is written off in the `.eds` where it does not work (macOS), whatever the project says.

### Small readers

FMT-77: The NRBF reader (EUD Editor 3's `.e3s` files) only reads data: it makes no .NET objects and runs no code.
It checks each length against the file, so a damaged or hostile file gives an error, not a crash.

FMT-78: The Smacker reader decodes `SMK2` and `SMK4` video (the portraits of StarCraft 1.16.1) without audio. It
refuses a size over 4096 x 4096, over 100000 frames, over 64 Mi pixels in all, a cut-off file and bad trees, with an
error.

FMT-79: Remastered portraits are WebM (VP8 or VP9) at 10 frames a second, decoded to RGBA frames. Reading the file
is separate from decoding it, so that decoding can run on another thread.

FMT-80: MSQC keys are the names of euddraft's `KeyCodeDict` (Windows virtual-key codes). An `[MSQC]` line that
StarDraft generates is a line whose result part has an `msqc_` variable (`msqcGeneratedLine`),
or the line `QCDebug : false` (TRG-174).

FMT-81: PNG files are written with stb_image_write. The PNG of a map image is written a band at a time.

### Text encodings

FMT-82: Library text is UTF-8. `text::decodeUtf8` is strict: no overlong forms, no surrogates, nothing above U+10FFFF.

FMT-83: `widen` reads UTF-8, else Windows-1252 (the bytes 0x81, 0x8D, 0x8F, 0x90 and 0x9D stay as they are). It is
the same on every system.

FMT-84: `widenLegacy` reads UTF-8, else Korean CP949 when the bytes are valid CP949, there is at least one common Hangul
syllable and the common syllables are at least half of the 2-byte codes, else Windows-1252. It is used for script
files, the command-line program's output and Quick Look.

FMT-85: `narrow` writes UTF-8. A lone surrogate becomes U+FFFD.

### Own formats

FMT-86: A terrain stamp is a JSON file `<tileset>/<name>.scterrain` with a `version`, a name, the tileset and its size
and tiles (it has no `"format"` field; a `"format"` in older files is read when it is "StarCraft custom terrain" or
"StarDraft terrain stamp"). A reader takes a file of a newer version when the fields are there and refuses one without them. Names are
at most 64 characters, and the file name at most 120. Files of 0.8 and earlier (`.sdstamp`) are read and moved to the
new name.

FMT-87: What a person makes with 1.0 opens in every later version of StarDraft. This starts with the release of 1.0. Until
then a format may change in one commit, and the files of alpha builds may stop working. The rules are FMT-99 to FMT-104.
(Maps and project files that other programs read are not "own" formats: FMT-1 to FMT-31 and FMT-68 to FMT-76 hold.)

### StarDraft's own files

| File | What it has | Its version | A file of a newer version |
| --- | --- | --- | --- |
| `project.stardraft` | the project (FMT-68) | `format` in `[project]`; none: 1 | does not open |
| `triggers.json` | the EUD triggers | `version`, 9 | opens; edits are not saved (PRJ-128) |
| `dat/strings.json`, `requirements.json`, `buttons.json`, `unit_display.json` | the Data workspace's edits | `version`, 1 | is not read and not written |
| `media.json` | music tracks and dot images | `version`, 1 | is not read and not written |
| `aiscripts.json` (project, mod, Cosmonarchy map) | the blocks of the AI scripts | `version`, 1 | is not read and not written |
| `stardraft\map.json` | the map's data (FMT-93) | none: names | values that are not known stay |
| `stardraft\map-notes.json` | the notes (FMT-95) | `version`, 1 or 2 | is not read and not written |
| `stardraft\layers.bin`, `layers-base.bin` | the layers | `LAY2` at the start | is not read and not written |
| `stardraft\history.bin` | the history (FMT-94) | after `SDHI`, 2 | is not read and not written |
| `stardraft\dynamic-triggers.json` | the dynamic triggers' blocks | `version`, 3 | is not read and not written |
| `stardraft\dynamic-triggers.txt` | which triggers the last build made | the first line, 1 | the triggers stay as they are |
| `.stardraft/mod.json`, `maps.json`, `values.json`, `screens.json` (mod) | the mod's name, maps, saved values, controls | `version`, 1 | is not written |
| `settings.json` | the settings (FMT-59) | none: names | values that are not known stay (FMT-62) |
| `<name>.scterrain` | custom terrain (FMT-86) | `version`, 1 | is read when its fields are there |
| `<name>.scpass` | ramp and bridge mappings | `version`, 2 | is not read |

`layers-map.txt`, `notes.txt` and `export.txt` are plain text with no version. The files in `generated/`, the cache, crash
reports and drafts are made again, or are for one computer only: they are not in these rules.

FMT-99: `tools/tests/data/formats/<release>/` has a sample of each file as that release writes it. `formats_test` opens the
samples of all releases in each build and compares all that they have. A sample of a release that is out never changes
and is never removed.

FMT-100: A new field, block or choice that an older version can leave out keeps the version number. A missing field has a
default that means the same as before the field was there.

FMT-101: A change that an older version would read wrong gets a higher version number. The reader takes each version from
1.0 on and changes the older ones as it reads them. The file is written in the new form at the next save, and not when it only opens.
A file that does not use the new part keeps the older number, so that older versions open it (as `triggers.json` and the
notes do). A change of the version number needs the owner's decision.

FMT-102: A name in a file never goes and never gets another meaning: a field, the id of a block, a parameter, a choice or a
setting. A block that goes from the lists still opens and builds, or becomes its new block as it is read.

FMT-103: A file of a newer version is never written over. StarDraft says that a newer version made it, and the file stays as it
is. When the map changes under layers of a newer version, `layers-map.txt` keeps the old check, so the newer version sees that
another program changed the map.

FMT-104: When a format changes, `formats_test` fails until there is a sample of the new form. Before 1.0 is out:
`formats_test --write tools/tests/data/formats/1.0` writes the samples again. After it: write them to a new folder and
keep only the files that changed and `blocks/`, in a folder with the number of the release that comes next. Write `blocks/`
again just before each release, so that it has the blocks that are new.

## Invariants

- The map stays valid when it is saved: the scenario has the sections that the game needs, OWNR is what the game
  reads (FMT-24), STR or STRx holds every string that a field names, and terrain is valid ISOM (the terrain engine
  corrects each edit).
- A save never loses data: no unread file (FMT-19), no empty or cut-off file (FMT-21, FMT-23), no section that
  StarDraft does not know (FMT-8).
- A scenario that is not edited writes back byte for byte (FMT-2). The corpus of Blizzard and ladder maps is the
  check: 304 of 332 maps are byte-identical, and the other 28 are protected maps.
- A parser never reads past the end of its data (FMT-5, FMT-46, FMT-77, FMT-78).
- A protected map is never saved (FMT-26).
- A test or snapshot run never changes the user's settings, folders, registry or Downloads.
- A file that is damaged or hostile gives an error message, not a crash.

## Deliberate tradeoffs

- **The archive is always rebuilt.** StarDraft does not update an MPQ in place. A save costs more, but the file is
  clean, the target may be the source, and a crash leaves the old file (FMT-20, FMT-21).
- **PKWARE only.** Every file is compressed with implode, as StarEdit does. Other methods would be smaller or faster
  but not read everywhere.
- **Protected maps are view only.** StarDraft opens them but does not save them, because a save would normalize or
  break what the author did on purpose (FMT-26).
- **STRx stays STRx.** A table that needed the extended format does not go back to STR by itself. StarCraft 1.16 and
  StarEdit do not open STRx; Undo takes the change back, and a 1.16.1 or Cosmonarchy save writes STR when it can (FMT-90).
- **Foreign data is kept.** Sections, settings values and project sections that StarDraft does not know stay as they
  are (FMT-8, FMT-62, FMT-72). The cost is that StarDraft cannot check them.
- **StarDraft's own formats are fixed from 1.0 on** (FMT-87). The cost is code that reads the older forms, for good.
- **Remastered first.** On a computer with both games, the search opens Remastered, because it has all the art. The
  user can name the 1.16.1 folder (FMT-39).

## Non-goals

- Writing a CASC storage or changing the install.
- Compression other than PKWARE, and encryption.
- Opening a map that StarCraft does not open.
- Cloud or sync of the settings file.

## Code map

- Scenario: `src/chk.cpp`, `include/stardraft/chk.h`, `src/byteio.h`, `src/new_map.cpp`, `include/stardraft/new_map.h`,
  `src/vcod.inc`, `src/map_protection.cpp`, `include/stardraft/map_protection.h`
- Map files: `src/map_file.cpp`, `include/stardraft/map_file.h`, `src/file_write.h`, `src/utf8.h`, `src/editor.cpp` (open, save,
  savedChk, mapFormat, export), `include/stardraft/editor.h`, `apps/editor/sdl_menus.inc` (Save as), `src/editor_history.cpp`, `include/stardraft/layers.h`,
  `src/layers.cpp`, `src/map_history.cpp`, `apps/editor/core/map_prefs.inc`, `apps/editor/sdl_scmscx.inc`
- Strings: `src/strings.cpp`, `include/stardraft/strings.h`, `src/tbl.h`, `apps/editor/core/strings.inc`,
  `apps/common/text_codec.h`, `apps/common/cp949_table.inc`, `tools/gen_cp949.py`
- Game data: `src/game_data.cpp`, `src/mpq_files.cpp`, `src/mpq_files.h` (the 1.16.1 MPQs), `include/stardraft/game_data.h`, `apps/editor/core/install_search.inc`,
  `apps/common/install.h`, `apps/common/install_win32.cpp`, `apps/editor/main_sdl.cpp` (openInstall)
- Tilesets and HD: `src/tileset.cpp`, `include/stardraft/tileset.h`, `src/hd_assets.cpp`, `include/stardraft/hd_assets.h`,
  `src/hd_preview.cpp`
- Settings: `src/settings.cpp`, `include/stardraft/settings.h`, `src/json.h`, `apps/editor/core/prefs.inc`,
  `apps/editor/core/app_settings.inc`, `apps/editor/shell_sdl.inc` (shellSettingsFile)
- Projects: `src/eud_project.cpp`, `include/stardraft/eud_project.h`, `src/euddraft.cpp`, `include/stardraft/euddraft.h`,
  `src/project_import.cpp`, `src/msqc.cpp`, `include/stardraft/msqc.h`
- Readers: `src/nrbf.cpp`, `include/stardraft/nrbf.h`, `src/smacker.cpp`, `src/portraits.cpp`,
  `include/stardraft/portraits.h`, `src/png_writer.cpp`, `include/stardraft/png_writer.h`
- Shared helpers: `src/crc32.h` (CRC-32 of PNG files and trigger fingerprints), `src/text_util.h` (ASCII text)
- Stamps: `src/terrain_stamp.cpp`, `include/stardraft/terrain_stamp.h`
- Sources of each format: `docs/dev/FORMATS.md`

## Tests

- `tools/tests/save_check.cpp` (every map: open, save, open again, compare sections; `--edit` after a stroke and a
  unit), `tools/tests/editor_test.cpp` (save and reopen), `tools/tests/new_map_test.cpp`.
- `tools/tests/strings_test.cpp` (uses follow strings, one undo step each, save and reopen), `tools/tests/unit_test.cpp`
  (UNIT writes back byte-identical), `tools/tests/classic_trigger_test.cpp` (TRIG and MBRF write back byte-identical),
  `tools/tests/briefing_test.cpp`.
- `tools/tests/formats_test.cpp` with `tools/tests/data/formats/` (each file of StarDraft's own, FMT-87, FMT-99 to FMT-104),
  `tools/tests/layers_test.cpp` (layers of a newer version stay).
- `tools/tests/settings_test.cpp` (each kind of value, foreign values, unreadable file), `tools/tests/platform_test.cpp`.
- `tools/tests/hd_test.cpp`, `tools/tests/terrain_render_test.cpp`, `tools/probes/terrain_check.cpp` (every map's
  tiles resolve, HD tiles match SD megatiles), `tools/tests/portrait_test.cpp` (WebM and Smacker).
- `tools/tests/import_test.cpp` (NRBF, also cut and damaged streams), `tools/tests/kit/text_codec_test.cpp`
  (UTF-8, CP949, Windows-1252, against Win32 on Windows), `tools/tests/layers_test.cpp`, `tools/tests/map_history_test.cpp` (FMT-94),
  `tools/tests/map_notes_test.cpp` (FMT-95).
- `tools/probes/chk_raw.cpp`, `chk_sections.cpp`, `protection_scan.cpp` (surveys of the corpus).
- `editor_test <install> <map> <dir> format`: the formats of the versions, a 1.16.1 save (VER 205, STR), a Remastered
  save of a 205 map (206), 1.16.1 saves of strings of more than 65535 bytes (STRx kept, or refused when required), and
  a mod's save (FMT-25, FMT-88 to FMT-90).
- Snapshot cases in `tools/sdl_snapshots.py`: `map-save-roundtrip`, `map-save-edited`, `map-text-korean-save`,
  `map-saveas-format`, `map-reopen-format`,
  `map-save-start-dialog`, `map-undo-saved`, `start-noinstall`, `start-noinstall-pick`, `start-noinstall-nodata`,
  `update-settings`, `update-registry`, `project-script-reopen`, `check-bundle`.

## Open questions

- The editor shows map strings with `widen` (UTF-8, else Windows-1252). The Korean CP949 path (`widenLegacy`) is used
  only for script files, the command-line program and Quick Look. It is not clear from the code whether a Korean map
  with CP949 strings should also show as Korean in the editor.
- `prefs::remove` also removes the value from the legacy registry key, although the registry is otherwise "not
  written" (FMT-65, `docs/dev/DEVELOPING.md`).
- The comment of `EudProject::create` and the layout in `eud_project.h` say that the map is copied to `map/<name>.scx`.
  The code copies it to `<name>.scx` in the project folder (FMT-74).
- `writeMap` renames its temporary file once, with no retry. `writeFile` retries up to 10 times. It is not clear
  whether a virus scanner can make a map save fail on Windows.
- The text says "ERA masked to 3 bits" (FMT-11). Whether a map with ERA above 7 should be refused is not decided
  in the code.
