# Research: StarCraft: Remastered mods

December 2026. Sources: the Samase topic on staredit.net (https://staredit.net/topic/17430/, all 10 pages) and the public
source code of the loader's plugins and tools (github.com/neivv: mtl, aise, samase_plugin, samase_scarf, tatti3). Nothing here
was tried in the game.

## Confirmed by the author's posts or the source code

- Samase is a mod loader for StarCraft: Remastered by Neiv. It takes a plain folder whose files are at the game's paths:
  `samase.exe C:\mod` with `C:\mod\arr\units.dat`. Only changed files need to be there.
- Options: `--log` (writes `samase.log` with the files that load), `--no_hd`, `--map <path>` (starts a map at once).
- To share a mod: `samase.exe "C:\mod" --pack mod.exe --pack_name "..." --pack_version "1.0" --pack_icon icon.png`, and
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
- Game text is `rez\stat_txt.json` (or `.xml`; not `.tbl`): a list of `{"id", "Key", "Value"}` that is merged with the game's.
- AI scripts are `scripts\aiscript.bin`, animations `scripts\iscript.bin`, sprites `anim\main_xxx.anim`, `HD2\anim\...` and
  `SD\mainSD.anim` (a changed GRP does not change a sprite). Buttons, requirements and status screens are a 1.16.1 `.fgp`
  file in `Firegraft\`.
- These work with Samase alone. Plugins are DLLs in `samase\`, listed in the file `samase\plugins` (a line such as
  `samase/aise.qdp`): aise adds AI script commands, mtl adds upgrades and more (`samase\mtl.ini`).
- Licenses: Samase is closed source with no license to share it. mtl, aise, animosity and samase_scarf are Apache-2.0.
  samase_plugin and teippi (1.16.1 only) are MIT. tatti3 has no license: use facts of the format, copy no code.

## Not confirmed

- That Samase itself tells the classic format from the extended one by size and magic, as tatti3 does.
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
