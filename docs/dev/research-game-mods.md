# Research: StarCraft: Remastered mods

December 2026. Sources: the Samase topic on staredit.net (https://staredit.net/topic/17430/, all 10 pages) and the public
source code of the loader's plugins and tools (github.com/neivv: mtl, aise, samase_plugin, samase_scarf, tatti3). The section
"Tried with Samase" says what was tried in the game.

## Confirmed by the author's posts or the source code

- Samase is a mod loader for StarCraft: Remastered by Neive. It takes a plain folder whose files are at the game's paths:
  `samase.exe C:\mod` with `C:\mod\arr\units.dat`. Only changed files need to be there.
- Options: `--log` (writes `samase.log` with the files that load), `--no_hd`, `--map <path>` (starts a map at once).
- To share a mod: `samase.exe "C:\mod" --pack mod.exe --pack-name "..." --pack-version "1.0" --pack_icon icon.png`, and
  `samase --unpack <exe> <folder>`.
- A file is looked for in this order: `Locales\<language>\Assets\<path>`, `<path>`, the other languages, the same without a
  `HD2` or `SD` prefix, then the game's own file.
- The newest builds, 64-bit too (`samase64.exe`), are in `bin/` of github.com/BoneHorror/sezam: the topic says so (post 188, February 2026), and
  the author gives them to that repository. The file in the author's first post is version 0.8.31 of August 2023.
- `.dat` files have the classic layout and size, or the extended format: `Dat+`, u16 major version 1, u16 minor version, u32
  entries, u32 fields, then for each field u16 id, u16 flags (the low 2 bits: 1, 2, 4 or 8 bytes a value), u32 offset, u32
  length. The ids of the classic fields follow the order of their arrays. More entries and an `arr/buttons.dat` are possible.
  The fields are in `datspec.md` of github.com/neivv/tatti3. techdata.dat's 32-bit field 4 is two 16-bit fields, and portdata.dat has 110
  entries with the idle and the talking portrait as two fields. The program there keeps units 228 to 260, weapon 130, upgrade
  61 and technology 44 for "none".
- Game text is `rez\stat_txt.json` (or `.xml`, which the loader takes first when a mod has both; not `.tbl`): a list of `{"id", "Key", "Value"}` that is merged with the game's by key.
  A value has its escapes twice, and the type 0 of a button text is `\\u0007`. aice and mtl read the file itself and count its entries, so a file with
  only some of the entries gives them other numbers than the game.
- AI scripts are `scripts\aiscript.bin`, animations `scripts\iscript.bin`, sprites `anim\main_xxx.anim`, `HD2\anim\...` and
  `SD\mainSD.anim` (a changed GRP does not change a sprite). Buttons, requirements and status screens are a 1.16.1 `.fgp`
  file in `Firegraft\`.
- These work with Samase alone. Plugins are DLLs in `samase\`, listed in the file `samase\plugins` (a line such as
  `samase/aise.qdp`): aise adds AI script commands, mtl adds upgrades and more (`samase\mtl.ini`).
- Licenses: Samase is closed source with no license to share it. mtl, aise, animosity and samase_scarf are Apache-2.0.
  samase_plugin and teippi (1.16.1 only) are MIT. tatti3 has no license, but StarDraft has permission to copy from it (December 2026).

## Not confirmed

- That Samase itself tells the classic format from the extended one by size and magic, as tatti3 does.
- Whether Samase takes an extended file that does not have the newer fields (for example `units.dat` with no button sets).
- Whether `--pack` includes files that StarDraft leaves out of an export (names with a dot in front).
- Whether the public builds of Samase run with the newest version of the game. One project reports that `samase64` runs with
  1.23.10.13515.
- Battle.net: the author says that packed mods work there, and also that Blizzard can ban for changed code.

## The author's repositories (github.com/neivv, read on 2026-12-26)

| Repository | What it is | License | State |
|---|---|---|---|
| mtl | Plugin: more limits and settings for mods | Apache-2.0 | Updated in May 2026, 64-bit in the source, no releases |
| aise | Plugin: more AI script commands | Apache-2.0 | Updated in July 2026, 64-bit in the source, last release in March 2023 |
| aice | Plugin: a text language in place of iscript.bin | Apache-2.0 | Updated in November 2026, 64-bit in the source, last release in March 2023 |
| samase_plugin | The interface that plugins use | MIT | Updated in July 2026 |
| animosity | Converts Remastered graphics (.anim, .dds.grp, .dds.vr4) to and from images | Apache-2.0 | Version 0.5.10 of May 2025 |
| tatti3 | Edits the extended .dat files, with requirements and buttons | None | Updated in December 2025, no releases |

The other repositories are libraries, forks and plugins for version 1.16.1. Samase itself is not there.

tatti3 keeps the extended format's minor version at 10. It adds default values to units, orders and upgrades files of an older version when it opens
them, but not to weapons, flingy, sprites and images files.

## Tried with Samase 0.10.28 (64-bit) and the game 1.23.10.13515

- A folder with a classic `units.dat` starts, and the values are in the game.
- An extended `weapons.dat` turns the extended mode on. The loader then stops with "Unable to extend dat files" at the first file of the
  set that is missing or classic. The order seen: units, flingy, sprites, images, upgrades, techdata, portdata, mapdata, orders, buttons.
- New entries of images.dat came late to Samase and still have problems, says a modder who uses them (2026-12-26). A mod can have new units, flingy and
  sprites that use an image of the game: images.dat then has 999 entries, in the extended format.
- The whole set with the default values of tatti3 starts and plays: a unit has its new hit points, its buttons and its upgrades.
- With a classic `weapons.dat`, the loader does not check the others, extended or not.
- The help names the options `--pack-name`, `--pack-version` and `--pack_icon`. `--pack_name` works too. `--map <file>` starts a map.
- The error box takes the window state of the program that started the loader: a hidden start hides the box, and the game waits for it.

## Maps and saved data

- A mod is files and plugins on the player's computer. A map does not have them in it, so each player needs the mod.
- The mtl plugin can load `.dat` files from inside a map, extended ones too, in place of the mod's (posts of its users, not tried).
- Saved values between games ("banks") are in the aise plugin: the AI script commands `save_bank`, `load_bank` and `bank_data`. A value has a
  category and a label, and the file is in the plugin's save folder on that computer. A map's triggers reach them through an AI script that
  they run.

## Plugins: what their readers take (from their sources, checked with the plugins' own parsers)

- `samase\plugins`: one path on a line, relative to the mod. aise 2.42.1, mtl 0.3.79 and aice 0.0.1 build as 64-bit with Rust (`third_party/samase-plugins/build.sh`).
- mtl: a list value has round brackets, `(1.0, 0.5, 0.5)`. `dat(file, field, entry)` takes numbers only. `samase\mtl_map.ini` works only in a map; the game stops when the mod has one. In a tooltip, `}}` is the character `}` also at the end of a value: put a space between two.
- aise: unit_name, ping, remove_creep, player_jump and lift_land do nothing in Remastered. Banks are in `Documents\StarCraft\Save`.
- aice: `scripts\iscript.txt` in the format of IceCC, up to 65535 bytes when compiled.

## What the other tools do, and what StarDraft has (2026-12-26)

The aim: a modder needs StarDraft and Samase only. The other programs' features are a list of needs here, not a design to copy.

| Need | The program that people use | StarDraft |
|---|---|---|
| Unit, weapon and other `.dat` values, new entries | Tatti 3, PyDAT | Yes |
| Requirements, button sets | Tatti 3, Firegraft | Yes; `.fgp` read (`Firegraft`) |
| Upgrade effects, units that share an upgrade or tech, buildings that the AI guards | Tatti 3 | No: kept in the files |
| Game text (`rez\stat_txt.json`): names of new units, tooltips | Tatti 3, PyTBL | Yes; for all languages, and for each language of the game |
| Graphics: frames of `.anim` and `mainSD.anim`, export and import of pictures, a GRP to `.anim`, command icons | Animosity, PyGRP | Yes; not Carbot's |
| Animation scripts (iscript) | PyICE, the plugin aice | Yes: a table of steps with a preview and a timeline, or as text; aice's commands too |
| Any other file of the game, seen and replaced (sounds, images, screens) | MPQ and CASC viewers | Yes: the Files page |
| Overlay positions (`.lo?`) | PyLO | Yes: in the Images tab |
| AI scripts | PyAI, the plugin aise | Yes, as blocks |
| Triggers in a map | PyTRG | Yes |
| Tilesets (cv5, vx4, vf4, vr4, dddata) | PyTILE | No for Remastered mods |
| Dialogs (`.bin`), fonts, game templates, palettes, PCX, the space background | PyBIN, PyFNT, PyGOT, PyPAL, PyPCX, PySPK | No |
| Archives (MPQ) | PyMPQ | Not needed: a mod is a folder |

PyMS works on the files of 1.16.1. Remastered reads some of these in other formats (text as JSON, art as `.anim`), so a need can have another file here.
