# Research: custom keyboard shortcuts (R57)

Roadmap R57: a place where users change the keyboard shortcuts. Feedback #66 asks for it (2 people). Users who come
from ScmDraft 2, StarEdit, EUD Editor or the Warcraft III and StarCraft II editors want the keys that they know.
Today the shortcuts are fixed. Program options > Mouse and keyboard > Keyboard says "Soon you can change the
shortcuts here" (SHL-91, and a non-goal in shell.md).

This is research only. No code was changed.

## 1. Inventory

### 1.1 Where a key is defined today

A shortcut is defined in six places. Some keys are in two or three of them.

| Source | File | What it holds | Count |
|---|---|---|---|
| `kProgramKeys` | `apps/editor/core/map_edit_commands.inc` | Chord text and native id; `mapOnly` flag. This is the main key table. It runs before the menus' keys. | 86 rows on Windows and Linux, 88 on macOS |
| Command table (`gCommands`) | `apps/editor/core/map_commands.inc` (`addCommand`) | `Command::shortcut`, shown in the menu and used as a key | 34 commands with a key (of 85 `addCommand` calls) |
| Menu model texts | `apps/editor/core/menu_model.inc` (`menuItem(id, label, L"Ctrl+S")`) | Text after the label. `collectShortcuts` (sdl_menus.inc) also makes it a key. | 28 items, plus Ctrl+1 to Ctrl+9 for View > Workspaces |
| Two-key shortcuts | `assignMenuSequences` in `menu_model.inc` | A map from the English menu path to "Ctrl+K, G" | 89 items |
| Hard-coded keys | `MainView::key` and `mapKey` in `apps/editor/sdl_main_view.inc` | Number row, zoom, Space, Ctrl+Space, Enter, Esc, R, M, arrows | about 15 behaviors |
| Name tables for tips | `stripKeyName` (`core/palette_tools.inc`), tooltip strings | A copy of the tool keys as text | 21 names, about 45 tooltip strings |

So about 120 single-key bindings and 89 two-key bindings exist. About 200 commands have a key.

The command table (`include/stardraft/commands.h`, `src/commands.cpp`) has a string id ("view.grid"), a label, a menu
path and one `shortcut` string. `parseShortcut` reads "Ctrl+Shift+S" into a `KeyChord`. Only the Map workspace's
commands are in the table. File, Edit, the workspaces, Options and Help are menu-model items with native ids only
(`ids.inc`). They have no string id.

### 1.2 How a key press finds its command

`shortcutRun` (sdl_menus.inc) runs on each key that no view took:

1. `kProgramKeys` in order. The first row whose chord matches and whose command is enabled (`sdlEnabled`) runs.
   `mapOnly` rows run only in the Map workspace.
2. `gShortcuts`: the menu items' keys, collected from the menu model at each rebuild (`collectShortcuts`), with
   `platformShortcut` for macOS.
3. `gSequences`: the first key of a two-key shortcut. `sequenceKey` takes the second key.

Before `shortcutRun`, `MainView::key` handles the number row (players 1 to 12 by scan code, `KeyEvent::numberRow`),
the zoom keys (Ctrl with - + =, the number pad's + and -), Space (pie palette, held), Ctrl+Space (overview, held),
Enter (properties of the selection), Esc (a chain of closes and cancels), and the resize mode's Enter and Esc. After
it, `mapKey` handles Esc, R and Shift+R (turn), M and Shift+M (mirror) and the arrows (with Shift and Ctrl).

"Enabled" decides between rows with the same key. This is how one letter has two meanings today (see 1.4). A
custom keymap must keep this behavior or replace it with explicit scopes.

### 1.3 Keys outside the command table

These must move into one key table before a user can change them:

- **All of `kProgramKeys`.** The commands exist (native ids), but their keys are in a `constexpr` array. The menus
  show a second copy of the same text (`menuItem(ID_FILE_SAVE, L"&Save", L"Ctrl+S")`).
- **The menu-model texts.** They are display text, but `collectShortcuts` also binds them. Del (Delete), F2 (Rename
  location), Ctrl+Shift+F (Find in triggers), Ctrl+P (Find a command) and F1 (Documentation) are bound only here.
- **The 89 two-key shortcuts.** They are keyed by the English menu path. A renamed menu item loses its key with no
  warning.
- **The tool keys V, B, A, F and the shape keys** (I O P X E H J W K M N C Z, Shift+N, Shift+C, Shift+Z, Shift+F). They
  are in `kProgramKeys` (`ID_TOOL_KEY`, `ID_SHAPE_KEY`), but their tooltip names are a separate table (`stripKeyName`).
- **The map's own keys in `MainView::key` and `mapKey`.** R, Shift+R, M, Shift+M, Enter, the arrows. They have no
  command id.
- **Held keys.** Space (pie palette) and Ctrl+Space (overview) act while held. View > Quick access > Pie palette shows "Space
  (held)", which `parseShortcut` cannot read.
- **The number row.** Players 1 to 12 go by the key's place, not its character (VIEW-18). Ctrl with - + = zooms.
- **Page-local keys.** Classic triggers (Q, Del, Up, Down, Ctrl+C, X, V, D, Ctrl+Left, Ctrl+Right), the Triggers pane
  (F1, Del, Tab, Enter, Up, Down, Ctrl+Z, Ctrl+Y), the Data table (Tab, Enter, F2), Assets (F2, Del, Space), Help
  (Alt+Left, Alt+Right), Map strings (Alt+Up, Alt+Down), the quick picker (Ctrl+L, Ctrl+G), the simulation bar (Space,
  Esc). The mod tools (Terrain Builder, ramp and bridge mapper) have their own keys too.
- **Mouse modifiers.** Ctrl+click (eyedropper), Alt+wheel (brush size), Shift+drag and the others (PATTERNS.md,
  "Modifier keys"). These are not shortcuts. They stay fixed (UX-53).

### 1.4 Conflicts and duplicates today

- **T, C and A** are in `kProgramKeys` twice. On the Classic triggers page they add a trigger, a condition and an
  action. Elsewhere they fall through: T to Terrain mode (command table), C to a shape tool, A to the spray tool. The
  order of the rows and `sdlEnabled` decide.
- **M** is a shape key (`ID_SHAPE_KEY + 9`) and the map's mirror key. The command checks `cursorTurnable` first.
- **Ctrl+Shift+M, Ctrl+Alt+T and Ctrl+Shift+R** are in both the command table and `kProgramKeys`.
- **Ctrl+G and Ctrl+L** are Doodads and Locations mode in the Map workspace, and Grid and List in the quick picker.
  **Ctrl+F, Ctrl+E and Ctrl+A** have other meanings in the custom isom terrain editor. The local view wins.
- **Ctrl+D** is Duplicate. ScmDraft 2 and StarEdit use it for the doodad layer. StarDraft moved Doodads to Ctrl+G.
- **Two-key prefixes.** Ctrl+K, Ctrl+J, Ctrl+Shift+K and Ctrl+Shift+L must stay free as single keys. A single key on
  one of them would hide up to 40 commands, because singles are tried first.
- **AltGr.** On many European layouts AltGr is Ctrl+Alt. The layer keys (Ctrl+Alt+N, H, L, E, D, A), the terrain kinds
  (Ctrl+Alt+1 to 4) and the simulations (Ctrl+Alt+M, R, C) are letters on some layouts: Polish AltGr+L, A, E, N, C give
  ł, ą, ę, ń, ć; German AltGr+E gives € and AltGr+2 gives ². The kit's text fields do not take Ctrl+letter with Alt
  (`apps/kit/text_field.cpp`), so a field types the letter. On the map these keys run the command. This was not
  checked on a real Polish or German layout.
- **macOS.** `platformShortcut` removes Ctrl+M (Cmd+M is Minimize) and F1 from the menu. Cmd+H is the system's Hide,
  and View > Zoom > Fit map is Ctrl+H, which is Cmd+H there. No code removes it. This needs a check on a Mac.
- **Number keys.** `=` and Shift+= are player 12 in `kProgramKeys`, and `MainView::key` gives player 12 by place
  first. Recent files use 1 to 9 and 0 as menu access keys.
- **Key names.** `parseShortcut` reads F1 to F24, but `keyOfChord` (sdl_menus.inc) knows only F1 to F12, and no
  Backslash, Semicolon, Quote or Ins. A user could store a key that never runs.

## 2. Design

### 2.1 One keymap

Make one table, the keymap, the only source of keys. Each row is a binding:

- `command`: a stable string id ("file.save", "mode.terrain", "tool.brush").
- `keys`: one chord ("Ctrl+S") or two chords ("Ctrl+K, G").
- `scope`: where it runs (see 2.5).
- `platform`: all, or only Windows and Linux, or only macOS (for the rows that `platformShortcut` and the `#ifdef`
  rows make today).

The default keymap is data in the code (today's `kProgramKeys`, the table's shortcuts, the menu texts and the
`assignMenuSequences` map, merged). The user's changes are a list of differences on top of it. The menus, the
tooltips, the key hints, Find a command and the help page read keys from the keymap and never from literal text.

Every command that has a key, or can get one, needs a string id. The Map workspace's commands have one. The others
(about 120 menu-model ids in `ids.inc`) need a name table. The id is the key in the settings file, so it must not
change when a label changes. Do not use the English menu path, as `assignMenuSequences` does now.

### 2.2 The Options tab

Add a tab "Keyboard shortcuts" to Program options. It replaces the Keyboard note in Mouse and keyboard. The tab:

- **Preset** at the top: a drop-down (Default, ScmDraft 2 and StarEdit). Then **Reset all** (asks first).
- **Search** under it. It finds by command name, by menu path and by key. Typing "ctrl+d" finds every command on
  Ctrl+D. A key-search mode (as VS Code's "Record Keys" in its search box) is a later step.
- **The list**, grouped by menu (File, Edit, View, Mode, Tools, Options, Help), then Map keys (tools, shapes, held
  keys), then the page keys that can change. Each row: the name, the menu path dim, and up to two key chips. A chip
  shows the key as the system shows it (`shortcutText`: ⇧⌘S on macOS).
- **Record**: a click on a chip, or on "+" for a new key, starts recording. The chip says "Press a key". The next key
  with its modifiers is the new key. Esc stops recording and keeps the old key. A two-key shortcut: after the first
  chord, the chip waits 1 s for a second key (as SHL-33 waits now); no second key keeps the single chord.
- **Remove**: an x on the chip removes that key.
- **Changed rows** have the `ui::changedDot` and a Reset row action (back to the preset's key).
- **Conflicts**: when the new key is in use in an overlapping scope, the row shows a warning line: "Ctrl+D is also
  Duplicate (Edit)". Two buttons: "Use here" (removes it from the other command) and "Cancel". A key in two scopes
  that do not overlap (Map workspace and Classic triggers) is not a conflict. The list never keeps a real conflict:
  this is the rule that makes the result predictable.
- **Keys that cannot be used**: the row says why, with no change. Esc, Tab, Shift+Tab, Enter alone, F10 and Alt
  alone (the menu bar), Alt+F4, and on macOS Cmd+Q, Cmd+H, Cmd+M, Cmd+` and the real Control key (`chordIs` refuses
  it). The two-key prefixes are refused as single keys while they have second keys.

The window applies each change at once, as the other options do (SHL-84). While a chip records, the window's Esc and
Enter go to the chip, not to Close.

Find a command (Ctrl+P) gets one more way in: a right click on a row gives "Change shortcut…", which opens the tab
with the search set to that command. This keeps the place to change keys one click from where users look for keys.

The tab is a long list (about 230 rows). The options window draws rows on a canvas with kit widgets. A virtual list
(the Data list or the quick picker's list) fits better than one widget for each row.

### 2.3 Presets

A preset is a list of differences from Default, as the user's changes are.

**Default** is today's keys. UX-14 says a new feature does not change existing shortcuts.

**ScmDraft 2 and StarEdit.** StarDraft already uses most of their keys:

| Key | StarEdit and ScmDraft 2 | StarDraft Default | Preset |
|---|---|---|---|
| Ctrl+T | Terrain layer | Terrain mode (Map) | same |
| Ctrl+U | Unit layer | Units mode (Map) | same |
| Ctrl+L | Location layer | Locations mode (Map) | same |
| Ctrl+F | Fog of war layer | View > Fog of war | same |
| Ctrl+D | Doodad layer | Duplicate | Doodads mode in the Map workspace; Duplicate keeps Ctrl+D in the other workspaces |
| Ctrl+R | Sprites (ScmDraft, from the code's comment; not checked) | Sprites mode (Map) | same |
| 1 to 8 | Player of the unit on the cursor (ScmDraft) | Players 1 to 12 | same |
| Ctrl+arrow | Move a selected unit one grid step (ScmDraft) | arrows move the selection | same |
| Ctrl+click | Tile under the mouse (ScmDraft) | Eyedropper | same |

Sources: the StarCraft Atrium's Campaign Editor page lists Ctrl+T, D, U, L, F for the five layers
(<https://archive.rpgclassics.com/subsites/starcraft/campaigneditor.shtml>). The ScmDraft 2 command list on
Stormcoast Fortress has the same layer keys (<http://www.stormcoast-fortress.net/cntt/software/scmdraft/Commands/>;
its certificate failed, so this report has it only from a search summary). A staredit.net thread gives the number
keys, Ctrl+arrow and Ctrl+click (<https://staredit.net/topic/6634/>). StarEdit's toolbar has a Layer Picker with the
same five layers (<https://www.oocities.org/worldatwarus/edit.html>).

So this preset changes one key. It is worth shipping because users look for the name, but the real value is that
the list and the conflict rules exist.

**StarCraft II Editor** (a later preset). Its layers are single letters (D is Doodads) and its modules are F5 to F9
(Terrain, Triggers, Data, Text, Importer). Most functions have no default key. Users change keys in File > Configure
Controls (<https://s2editor-guides.readthedocs.io/New_Tutorials/01_Introduction/003_Navigating_the_Interface/>,
<https://s2editor-guides.readthedocs.io/Classic_Tutorials/01_Terrain_Module/2/>). A preset could map F5 to F9 to the
rail's workspaces. StarDraft's T, U, D, S, L mode keys already match its layer letters.

**EUD Editor 3 and the Warcraft III World Editor.** No key lists were found in this pass. Ask the users of #66.

**Export and import.** "Export…" writes the user's differences to a `.json` file; "Import…" reads one. This lets the
community share presets with no release.

### 2.4 Storage and versions

The settings file (`include/stardraft/settings.h`) keeps numbers, texts and lists of texts by name, and keeps values
of unknown kinds as they are. Use it:

```json
"Keys/Version": 1,
"Keys/Preset": "scmdraft",
"Keys/file.save": ["Ctrl+S", "F12"],
"Keys/edit.duplicate": [],
"Keys/view.grid": ["Ctrl+K, G"]
```

- Only commands that differ from the preset are stored. A new release's new default keys reach the user unless
  the user changed that command.
- An empty list means "no key" (the user removed the preset's key). `Settings::fromText` reads `[]` as an empty list.
- The chord text is the one `parseShortcut` reads, in English ("Ctrl", "Shift", "Alt", "Del"). Ctrl means Cmd on
  macOS, as now. The text is never translated.
- Load rules: an unknown command id is kept in the file and ignored (a newer or older version, a build without the
  mod). A chord that does not parse is ignored with a Log line. If a user key takes a key that a new default gives to
  another command, the user's key wins and the other command loses that key; the Log says so once.
- `Keys/Version` lets a later version change the format. No migration is needed now (the project has no
  back-compat rule yet), but the number costs nothing.
- Reset (SHL-89) removes the `Keys/` values too.
- Tests run with `gSettingsOff` and use the defaults. A snapshot needs another way in (see 5).

### 2.5 Scopes (per-mode keys)

Today, scope is implicit: `mapOnly`, `sdlEnabled` and the order of rows. Make it explicit with few scopes:

| Scope | Runs when |
|---|---|
| Everywhere | always (the window's keys) |
| Map | the Map workspace is shown |
| Map: Terrain, Units, Doodads, Sprites, Locations, Layers | that mode is on (for later; tool keys could use it) |
| Classic triggers, Triggers, Data, Assets, Help | that page is shown |

A press tries the narrowest scope that is active, then the wider ones. Two bindings of one key conflict only when
one scope contains the other. This replaces the row order and gives T, C, A their meaning by scope, not by
"enabled". The menu shows the Everywhere or Map key of a command.

Version 1 can have only Everywhere, Map and Classic triggers. The page keys of other views stay fixed.

### 2.6 Two-key shortcuts

Keep them. Store a two-key shortcut as "Ctrl+K, G" in the same list. The recorder accepts a second chord. The rule
of 7a54e2db (the second key is one letter or digit with no Shift) becomes a rule for the defaults, not for users. A
prefix (the first chord) cannot also be a single key; the conflict check says which commands use it as a prefix.

The `assignMenuSequences` map goes away. Its 89 rows become default bindings by command id.

### 2.7 Platform differences

- **macOS.** Ctrl is Cmd (`kShortcutCtrl`). The recorder writes "Ctrl" when the user presses Cmd. The real Control
  key cannot be recorded in version 1. The native menu bar takes keys with a modifier (`macKeyOf`,
  `sdl_native_menus.inc`) and rebuilds from the model, so changed keys reach it when the model reads the keymap. Keys
  with no modifier stay out of the native menu, as now. The per-platform rows (`platformShortcut`, the `#ifdef
  __APPLE__` rows) become rows with `platform`.
- **AltGr.** On Windows AltGr comes as Ctrl+Alt. While recording, if the key press also gives text (a `TextEvent`),
  it is AltGr: refuse it and say "This key types a character on your keyboard". When a text field has the keyboard,
  Ctrl+Alt+letter that gives text must type, not run a command. Today the map runs it. The default layer keys on
  Ctrl+Alt are a risk for Polish users (see 1.4).
- **Layouts.** Letters go by the layout's character (`keyOf` in `apps/kit_sdl/sdl_host.cpp` uses the SDL key code),
  so Ctrl+Z is the Z key on a German keyboard too. The number row goes by place. A user key on a digit with no
  modifier is a player key conflict in the Map scope, unless the player keys move into the keymap.
- **Key names.** One table must map names to `draw::Key` and back, used by `parseShortcut`, `keyOfChord`,
  `shortcutText`, the recorder and the macOS key equivalents. Today they disagree (F13 to F24, Backslash,
  Semicolon, Quote, Ins).

### 2.8 Texts that show keys

- **Menus.** `menuCommand`, `menuCommands` and `menuItem` take the key from the keymap by id. `menuItem` loses its
  shortcut argument. Find a command shows and searches the same text, so it follows.
- **Tooltips.** Replace the literal "(Ctrl+S)" in about 45 strings (top bar, Classic triggers, layers, map strings,
  Data, help, quick picker, tool strip) with a helper: `tipKey(L"Save", ID_FILE_SAVE)` gives "Save (Ctrl+S)", or
  "Save" with no key. The English text without the key is the translation key (SHL-I6), so the translation tables
  get shorter strings. `stripKeyTip` reads the keymap.
- **Key hints.** In `tool_hints.inc` the command hints (Q, Space, Ctrl+Space) read the keymap. The modifier hints
  (Shift, Ctrl+click, Alt+wheel) stay fixed.
- **Status messages.** "Ctrl+K: press the second key" already builds its text from the chord.
- **Help.** `docs/help/keyboard-shortcuts.md` (302 lines) is static and is also on the web. In the program, a token
  such as `{key:file.save}` could show the user's key; the web shows the default. A line at the top says "Your keys:
  Program options > Keyboard shortcuts". Simpler first step: the help page names the defaults and says that keys can
  change.

## 3. Code changes by file

| File | Change |
|---|---|
| `include/stardraft/commands.h`, `src/commands.cpp` | Add `Keymap`: bindings (command, one or two `KeyChord`s, scope, platform), `parseKeys("Ctrl+K, G")`, `keysText`, `lookup(chord, scope)`, `conflicts(binding)`, `applyOverrides(list)`, `overridesFrom(defaults)`. `KeyChord` gets `operator==`. One key-name table. Portable, no SDL: testable in `commands_test`. |
| `apps/editor/core/ids.inc` | A table from native id to stable string id for the menu-model commands, tool and shape keys, map keys. |
| `apps/editor/core/map_edit_commands.inc` | `kProgramKeys` becomes the default bindings (with scope and platform). |
| `apps/editor/core/map_commands.inc` | `addCommand` no longer gives a key; the table's shortcuts move to the defaults. `Command::shortcut` and `accelerator` go. |
| `apps/editor/core/menu_model.inc` | Menu items read keys from the keymap. `assignMenuSequences` becomes default bindings. "Space (held)" becomes a held-key binding shown with the word "held". |
| `apps/editor/sdl_menus.inc` | `shortcutRun`, `sequenceKey` and `collectShortcuts` read the keymap and the active scope. `platformShortcut` goes (platform rows). `keyOfChord` uses the shared name table. Find a command: "Change shortcut…" on a right click. |
| `apps/editor/sdl_main_view.inc` | R, Shift+R, M, Shift+M, Enter (properties) and Space and Ctrl+Space become commands with ids, so they can change. The number row and the zoom keys stay fixed in version 1. |
| `apps/editor/sdl_native_menus.inc` | No change in logic; it reads keys from the rebuilt model. Check that a rebuild happens after a key change (`shellMenusChanged`). |
| `apps/editor/core/views_options.inc` | A new tab and section `kShortcuts` (remove `kKeyboard`'s note); the list, search, preset, recorder, conflict line, Reset all, Export and Import. `OptionsHost` gets `setBinding`, `resetBinding`, `setPreset`, `exportKeys`, `importKeys`. |
| `apps/editor/sdl_options.inc` | The host side: settings, file pickers, rebuild menus after each change. |
| `apps/editor/core/prefs.inc`, `app_settings.inc` | Load the `Keys/` values at start, save on change. Reset removes them. |
| `apps/editor/core/palette_tools.inc` | `stripKeyName` reads the keymap. |
| `apps/editor/core/tool_hints.inc` | Command hints read the keymap. |
| `views_topbar.inc`, `views_rail.inc`, `views_toolstrip.inc`, `views_classic_triggers.inc`, `views_layers.inc`, `views_data_workspace.inc`, `views_map_pages.inc`, `views_map_strings.inc`, `views_help.inc`, `views_quick_pick.inc`, `views_briefing_page.inc`, `views_data_form.inc` | Tooltips through `tipKey`. Translation rows change (`apps/editor/res/lang/*.tsv`, `tools/ui_lang_gen.py`). |
| `apps/editor/main_sdl.cpp` | A test option, `--keys <file>` or `--bind id=Ctrl+Shift+Q`, so a snapshot can use a keymap while settings are off. |
| `docs/help/keyboard-shortcuts.md`, `docs/help/index.md` | Say that keys can change and where. |

## 4. Spec changes

- **shell.md SHL-91**: replace "Keyboard says that the shortcuts cannot be changed yet" with the new tab.
- **shell.md SHL-83**: the tab order gets Keyboard shortcuts (after Mouse and keyboard, or Mouse and keyboard becomes
  Mouse).
- **shell.md SHL-19**: "The menu bar takes its shortcuts from the keymap" (not from the table).
- **shell.md SHL-32**: the two-key shortcuts are default bindings by command id, not by menu path.
- **shell.md SHL-34**: the macOS rows are platform bindings; the user cannot record the Control key.
- **shell.md SHL-115** and **UX-23**: a tooltip's shortcut is the user's key.
- **shell.md**: remove the tradeoff "Shortcuts cannot be changed yet" and the non-goal "Shortcuts that the user
  changes".
- **shell.md, new rules (SHL-128 and on)**: one keymap is the only source of keys; a key change applies at once;
  the list never keeps a conflict in overlapping scopes; Esc, Tab, Enter, F10, Alt and the system keys cannot be
  recorded; a key that types a character (AltGr) cannot be recorded; Reset all asks; the user's changes are stored
  as differences from the preset; an unknown command id in the file is kept and ignored.
- **map-view.md**: remove the non-goal "No custom keyboard layout editor for the map keys". VIEW-18 (number row by
  place) stays fixed. Answer the open question about the letter keys.
- **UX.md UX-14**: add "a preset other than Default may change keys". UX-51: the usual keys are the defaults.
- **PATTERNS.md "Modifier keys"**: say that modifiers with the mouse are not shortcuts and do not change.

## 5. Tests

Without game data (`commands_test`):

- `parseKeys` and `keysText` round-trip for every default binding, and for "Ctrl+K, G", "Ctrl++", "Shift+=", F13.
- Every default chord maps to a `draw::Key` (catches the F13 and Backslash gaps).
- No two default bindings conflict in overlapping scopes (a CI check, as `spec_check.py` checks rules).
- No single default key is also a two-key prefix.
- Overrides: apply, remove (empty list), unknown id kept, bad chord ignored, user key beats a new default.
- Every menu command has a string id, and every id is unique.

Snapshot cases (`tools/sdl_snapshots.py`):

- `dialog-options-tab-shortcuts`: the tab, and `-light`.
- `dialog-options-shortcuts-search`: `--type ctrl+d` in the search.
- `dialog-options-shortcuts-record`: click a chip, `--key Ctrl+Shift+Q`, the row changed.
- `dialog-options-shortcuts-conflict`: record Ctrl+D on Doodads mode; the warning line shows.
- `dialog-options-shortcuts-reserved`: record Esc, then Cmd+H on macOS; the reason shows.
- `map-keys-custom`: `--bind file.save=F12`, `--check menus` shows F12 after Save; `--key F12` saves.
- `map-keys-preset-scmdraft`: with the preset, `--key Ctrl+D` in the Map workspace gives Doodads mode; in Data it
  duplicates.
- `map-keys-tooltip`: the top bar's Save tip shows the custom key.
- `map-keys-sequence-custom`: a custom two-key shortcut runs.
- `map-find-command` with a custom key: the row shows it and a search by it finds it.

All keys in snapshots go through posted messages off screen, as now (`--key`).

## 6. Smallest first version

1. One keymap in `commands.cpp` with string ids for every command that has a key today. The defaults are today's
   keys. Scopes: Everywhere, Map, Classic triggers.
2. Menus, `shortcutRun`, two-key shortcuts, Find a command, the tool tips and the key hints read it.
3. The Keyboard shortcuts tab: search, list by menu, click to record, remove, conflict line with "Use here", reset
   one, Reset all. No presets drop-down, no import or export.
4. Storage as in 2.4.
5. Fixed in version 1: the number row, the zoom keys, held keys, page-local keys, mouse modifiers.

Then: the ScmDraft 2 and StarEdit preset, export and import, the map keys (R, M, Enter, Space), per-mode scopes, and
the help page with the user's keys.

## 7. Risks

- **Breadth.** Keys are in six places and about 45 tooltip strings. Missing one leaves a tooltip with the old key.
  The CI check (no literal shortcut text in a tooltip) reduces this.
- **Order behavior.** T, C and A depend on row order and `sdlEnabled` today. Moving to scopes can change what a key
  does on a page that nobody tests.
- **Translations.** The tooltip strings change, so each language table needs new rows.
- **AltGr.** A user on a Polish layout may record Ctrl+Alt+L on purpose, or the defaults may already block letters.
- **macOS.** The native menu bar takes keys first. A custom key with a modifier that the system also uses (Cmd+H)
  may never reach the program.
- **UX-14.** A preset changes keys. It must be the user's choice, never a default.

## 8. Open questions

- Which keys do the two users of feedback #66 want, and from which editor? The answer picks the first preset.
- Should the tool keys (V, B, A, F, the shapes) and the mode letters be in the list in version 1? They are the most
  used keys, and the ones that differ most between editors.
- Should a command keep two keys (Ctrl+Y and Ctrl+Shift+Z for Redo) in the list, or one key and an "alternative"?
- Should the Ctrl+Alt defaults move off Ctrl+Alt to avoid AltGr letters? That is a change of default keys (UX-14).
- Does Cmd+H on macOS run View > Zoom > Fit map, or hide the program? Check on a Mac.
- Is the ScmDraft 2 sprite key Ctrl+R? The only source is a comment in the code.
- Should the keymap be per user only, or also per project (a team's keys in the project folder)? This report
  assumes per user.

## Sources

- StarCraft Atrium, Campaign Editor (StarEdit layer keys):
  <https://archive.rpgclassics.com/subsites/starcraft/campaigneditor.shtml>
- Stormcoast Fortress, ScmDraft 2 commands (not fetched: certificate error; seen in a search summary):
  <http://www.stormcoast-fortress.net/cntt/software/scmdraft/Commands/>
- staredit.net, "ScmDraft usage": <https://staredit.net/topic/6634/>
- StarEdit guide (Layer Picker): <https://www.oocities.org/worldatwarus/edit.html>
- StarCraft II Editor, Navigating the Interface (File > Configure Controls, F5 to F9):
  <https://s2editor-guides.readthedocs.io/New_Tutorials/01_Introduction/003_Navigating_the_Interface/>
- StarCraft II Editor, Terrain Module part 2 (D for Doodads):
  <https://s2editor-guides.readthedocs.io/Classic_Tutorials/01_Terrain_Module/2/>
- Visual Studio Code, Keyboard shortcuts (search, Show Same Keybindings, `when` clauses, chords, removing a default
  with "-command", keymaps from other editors): <https://code.visualstudio.com/docs/configure/keybindings>
