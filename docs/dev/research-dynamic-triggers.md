# Research: Dynamic triggers (LangUMS in the trigger editor)

Status: research, 2026-12-08. No code is changed. This report replaces the design in
`docs/dev/research-batch-triggers.md` sections 5 and 11 (the requirements, the classic trigger limits, the split leak
and the prior tools there are still valid).

Owner decisions (2026-12-08):

- Batch and loop triggers use LangUMS, a language that compiles to classic (non-EUD) triggers.
- The user edits it with a visual block editor of the same kind as the EUD Triggers workspace.
- The LangUMS source is saved as a file in the map's MPQ. On save, StarDraft compiles it and appends the output to
  the map's regular triggers.
- "Classic triggers" stays the name of the hand-made triggers. "Dynamic triggers" is a new tab or section.
- No separate compiler program. StarDraft takes in the LangUMS library as source (vendored, compiled in the
  process, changed as needed because upstream is not maintained), with a credit in Help > Credits.

Marks: **[C]** read in source code (cited), **[M]** measured here (section 1.9), **[V]** a page says it (cited),
**[I]** inference, **UNVERIFIED** where noted.

## 0. Summary

- **License: MIT** (`LICENSE.md`, Copyright 2017 Alexander Dzhoganov). StarDraft may copy, change and ship it. The
  only duty: keep the copyright and permission notice with the source and with the program. No source offer, no
  effect on StarDraft's own MIT license. **But** its map library `libchk` (a submodule) has **no license**. Do not
  copy libchk. StarDraft replaces it with its own `Chk` code anyway (section 2.3).
- **Upstream is dead**: last commit 2017-10-25, 145 commits, one author, 42 stars, one open issue (2021). C++ for
  Visual Studio 2015, Windows only as shipped. About 15,200 lines are needed (parser, AST, IR, optimizer, codegen).
- **It builds and runs in the process with small fixes [M]**: a test driver compiled the parser, IR and codegen with
  MSVC 2022 (64-bit), no MPQ and no CLI. All 32 upstream test sources compile. Each compile takes 0.1 to 2.2 ms.
  Two compiles of the same source give the same TRIG bytes (32 of 32).
- **Two real bugs were found [M]**: a 64-bit bug in the preprocessor (`#define` crashes on x64) and a heap overflow in
  libchk's string insert. Both go away in the vendored form (fix one, replace the other).
- **Important: LangUMS output is a small virtual machine, not "copies of triggers" [C, M].** Every program gets a
  base of about 13 triggers plus 5 "hyper triggers", and each event handler adds 3 to 5 triggers. Example [M]: one
  event handler for each of 8 players gives 47 triggers; 8 hand-made triggers do the same. A `while` loop with
  arithmetic costs about 100 triggers. It needs a trigger owner (Player 8 by default) that is a Computer player and
  is always in the game, about 415 death counters and at least 19 switches. The hyper triggers change how often the
  whole map's triggers run.
- **Recommendation**: vendor the compiler into `third_party/langums/`, cut the CLI, MPQ, log thread, debugger and
  libchk, and put a small adapter on StarDraft's `Chk`. Add a **direct mode** to the code generator: an event handler
  that uses only values known at compile time (the batch case: "for each player", "20 + 5n") becomes one plain
  classic trigger, with no virtual machine. The VM is used only when the program needs it (variables, `while`,
  `sleep`, `main`). This keeps the first version cheap and close to the owner's batch requirements.
- **Source**: the blocks are the source (`stardraft\dynamic-triggers.json`), like `triggers.json` for epScript. The
  LangUMS text is generated from them and saved too (`stardraft\dynamic-triggers.l`), so the map holds readable
  LangUMS source. A "LangUMS code" block holds hand-written text.
- **First version**: Dynamic triggers tab on the Classic triggers page, classic maps only, direct mode only
  (repeat over players, locations, units, numbers; index from 1; constant expressions), generated triggers at the
  end of TRIG with a fingerprint so the next save replaces them.

## 1. LangUMS itself

### 1.1 Facts

| Item | Value | Source |
| --- | --- | --- |
| License | MIT, Copyright 2017 Alexander Dzhoganov | [C] `LICENSE.md`; GitHub API `license: MIT` |
| Submodule libchk | **No license file**, no header notice. Same author. | [C] github.com/LangUMS/libchk; GitHub API `license: null` |
| Submodule stormlib | MIT (a 2017 copy of StormLib) | GitHub API |
| Language | C++ (C++14 with `std::experimental::filesystem`) | [C] `src/parser/preprocessor.cpp` |
| Build | Visual Studio 2015 solution (`langums/langums.sln`). No CMake, no Makefile. | [C]; README "Contributions of a Makefile ... are welcome" |
| Platforms | Windows only as shipped. The code is close to portable. Blockers: `std::exception(const char*)` (an MSVC extension, 8 files), missing `#include`s, `std::experimental::filesystem`, Win32 debugger. | [C], [M] |
| Last commit | 2017-10-25. First 2017-04-22. 145 commits, all by one author. | [C] `git log` |
| Issues | 8 in total. Open: #8 (2021) "sleep(..)/Wait(..) unusable". No reply. | GitHub API |
| Size | 36,374 lines in `src/`. Needed parts: about 15,200 lines (`parser/`, `ast/`, `compiler/`, `stringutil.h`). Not needed: debugger (Win32 process memory), rapidjson, cxxopts, CLI, MPQ wrapper, log thread, WAV reader. | [C] `wc -l` |
| Tests | 32 `.l` sources with `.ir` (IR text) and `.sha256` (hash of the whole `.scx`) files. `test-runner.exe` compares them. | [C] `test/` |
| Tools around it | VS Code extension (MIT, 2017), examples repo (no license). | GitHub API |

The repository also has `langums.exe` and `test-runner.exe` as binaries. They were not run.

### 1.2 The language

From the README [C] and the parser [C]:

- C-like syntax. `fn main()` is the start. Statements end with `;`. `//` comments.
- One type: unsigned 32-bit integer. Overflow and underflow are detected (switch `ArithmeticUnderflow`).
- `global x = 10;` and `var y = 3;` (block scope). Static arrays `global a[8];`. Arrays can be indexed only by
  constants or Player constants (`a[Player2]`), not by a variable.
- Functions with arguments (by value) and a return value. All calls are inlined. No recursion.
- Operators: `+ - * /`, `< <= == != >= >`, `&& ||`, postfix `x++`, `x--`. Hex literals `0x..`.
- `if`, `if/else`, `while`. No `for` loop at run time, no `break` (**UNVERIFIED**: no `break` in the parser keywords).
- Event handlers: `cond1, cond2 => { body }`. They run only from `poll_events()`. Events are buffered.
- `unit Name { Health = 50, Invincible = true }`: unit properties (CUWP slots, at most 64).
- Preprocessor: `#define`, `#undef`, `#include file`, `#src map`, `#dst map`.
- Template functions `fn f<T, L>(T, L, qty)`: T and L are replaced at compile time (units, players, locations, texts).
- Repeat templates: `for <P, Msg> in (Player1, Player2), ("Foo", "Bar") { ... }`. Unrolled at compile time. Lists
  of the same length. Texts can be joined at compile time (`"Hello, " + Msg`). Inside a function, numbers work in
  the lists [M]. At the top level (around event handlers) a list of numbers fails with "Invalid identifier" [M].
- Multi-line texts `"""..."""`. Color codes as in SCMDraft (`<07>`). UTF-8 texts.
- `is_present(Player1, ...)` and `is_present()` (count of players).
- `random()` gives 0 to 255 (8 random switches).
- `sleep(ms)`: a Wait action in the program's trigger.

Built-in actions (README tables): `spawn` (with properties), `kill`, `remove`, `move`, `order`, `modify`, `give`,
`set_doodad`, `set_invincibility`, `run_ai_script`, `center_view`, `ping`, `talking_portrait`, `set_vision`,
`set_resource`, `add_resource`, `take_resource`, `print`, `play_sound`, `pause_game`, `unpause_game`,
`set_next_scenario`, `set_score`, `add_score`, `subtract_score`, `set_deaths`, `add_deaths`, `remove_deaths`,
`show_leaderboard`, `show_leaderboard_goal`, `leaderboard_show_cpu`, `end`, `set_alliance`,
`set_mission_objectives`, `move_loc`, countdown functions, `mute_unit_speech`, `unmute_unit_speech`,
`clear_buffered_events`, `debugger`.

Built-in conditions: `bring`, `commands`, `commands_least`, `commands_most`, `killed`, `killed_least`,
`killed_most`, `deaths`, `accumulate`, `most_resources`, `least_resources`, `elapsed_time`, `countdown`,
`opponents`, `score`, `lowest_score`, `highest_score`, `value(var, cmp, n)`.

Some arguments take expressions (`spawn(..., foo + 2, ...)`): the amount fields. The README marks them `Expression`.

Example (README):

```c
for <PlayerId> in (Player1, Player2, Player3, Player4, Player5, Player6) {
  accumulate(PlayerId, AtLeast, 10, Minerals),
  bring(PlayerId, AtLeast, 1, AllUnits, BuyMarines) => {
    take_resource(PlayerId, Minerals, 10);
    spawn(TerranMarine, PlayerId, 1, BuyMarines);
  }
}
fn main() { while (true) { poll_events(); } }
```

### 1.3 What it cannot do

- No text variables. Texts are constants (each different text is a map string).
- No variables of type unit, player or location at run time. Only templates (compile time).
- Arrays only with constant indexes.
- Multiplication is correct only up to `--copy-batch-size` (8192 by default). Division takes many cycles.
- At most 238 event handlers (one switch each) [V README]. The register pool is about 415 slots; overflow of the
  stack into the variables is not detected [V README "undefined behavior"].
- `sleep` stops the whole program and all handlers while it waits (issue #8) [V], [C]: the program is one state
  machine.
- Handlers re-run while their conditions stay true (the event trigger is preserved) [C `TriggerBuilder` adds Preserve
  Trigger to every trigger]. There is no "run once" handler.
- Conditions are tested in the trigger owner's turn [C]. "Current Player" in a handler's condition means the owner,
  not "each player". Use a repeat template.
- Only Brood War maps, VER 205 [C `main.cpp`, `CHK_LATEST_MAP_VERSION 205`]. Remastered (206) maps are refused by the
  CLI. Only STR, no STRx [C libchk].
- Locations are found by their name in STR [C `GetLocationIdByName`]. Two locations with the same name are
  ambiguous.
- `--triggers-owner` has no effect: `main.cpp` reads it into a local variable and never uses it [C]. The owner is
  always Player 8.
- `print("x", Player3)` when the owner is Player 8 makes an extra trigger owned by Player 3 and a jump [C].

### 1.4 Registers (death counters) and switches

- A register is one death counter: a (player, unit type) pair. The default pool is every "unused" unit type
  (libchk's `UnusedUnitTypes`: turrets, Cargo Ship, Mercenary Gunship, Map Revealer, Disruption Web, unused
  buildings, crystals, mineral fields, geysers, beacons, ...) for players 1 to 8 [C `Compiler::Compiler`]. The
  sample file `registermap.txt` has 415 lines [C].
- `--reg file` replaces the pool with lines `Player1, TerranMarine` [C `registermap_parser.cpp`]. Fewer than 24:
  a warning.
- Registers 0 to 7 are reserved: instruction counter, copy storage, indirect jump address, three temps, two for
  multiply [C `ir_constants.h`]. Variables grow from the start, the stack from the end [V README].
- Switches are **fixed**, not from a pool: 0 instruction counter mutex, 1 events mutex, 2 underflow, 3-10 random
  bits, 11-18 "player is present", then one switch per event handler from 19 up [C `ir_constants.h`, `ir.cpp`]. A
  map whose classic triggers use switches 1 to 19+ breaks. StarDraft must remap them (section 2.5).
- The switch condition uses group 7 (Player 8) for the "current player" of a switch [C `g_RegistersOwnerPlayer`]; no
  effect in the game (switches are global) [I].

### 1.5 How the triggers are built

- Source → preprocessor → parser (AST) → AST optimizer (constant folding, template instantiation) → IR (a linear
  list of instructions) → IR optimizer → codegen (`Compiler::Compile`) [C].
- Each IR step gets an "address". A trigger runs when "deaths of register 0 = address" and switch 0 is clear [C
  `TriggerBuilder` constructor]. The last action sets register 0 to the next address (a jump). Every trigger has
  Preserve Trigger as action 0.
- A trigger is closed at 62 actions with a jump to a new address [C `GetActionCount() >= 62`].
- Copy, add, subtract, multiply use a "binary count-off": one trigger per power of two up to `--copy-batch-size`
  (14 triggers for 8192) [C `CodeGen_CopyReg`, `EmitMulInstructionCode`].
- Events: each handler has one trigger with its conditions and the action "set switch n" (when switch 1 is clear).
  `poll_events()` emits, at its call site, every handler's body behind "if switch n is set" [C `ir.cpp` poll_events].
  Two `poll_events()` calls copy all handlers twice.
- At the end: 5 hyper triggers (Always, Preserve, 63 × Wait 0) owned by the trigger owner [C].
- All triggers are owned by the trigger owner, except `print` and `is_present` helpers [C].
- The CLI sets the owner to Computer in OWNR (and IOWN) unless `--force` [C `main.cpp`].

### 1.6 How it reads and writes the map

- It copies the `.scx` to a temp file, opens it with StormLib, reads `staredit\scenario.chk`, changes TRIG, STR,
  UPRP, UPUS, WAV, OWNR, IOWN, writes the scenario back into the same archive [C `main.cpp`]. Other files in the
  archive stay.
- Without `--preserve-triggers` it **replaces** TRIG. With it, the LangUMS triggers go **first** and the old
  triggers after them [C end of `Compiler::Compile`].
- It never removes what an earlier compile added: strings, CUWP slots, WAV entries [C]. Running it twice on its own
  output with `--preserve-triggers` doubles the program [I].
- `play_sound("x.wav")` reads the file from the disk next to the map and adds it to the archive [C].

### 1.7 CLI and library use

CLI options [C `main.cpp`]: `--src`, `--dst`, `--lang`, `--reg`, `--strip`, `--preserve-triggers`,
`--copy-batch-size`, `--triggers-owner` (broken), `--disable-optimization`, `--disable-compression`, `--dump-ir`,
`--ir`, `--force`, `--quiet`, `--log-file`, `--debug`, `--debug-process`, `--debug-vscode`.

As a library: there is no library API, but the parts are separate classes. `Parser::Parse(text)`,
`ASTOptimizer::Process`, `IRCompiler::Compile` / `Optimize` / `GetInstructions`, `Compiler::Compile(instructions,
chk, preserve)`. The test driver (section 1.9) used them directly. Problems for a library: global state
(`g_RegisterMap`, `g_AddressToInstructionMap`, `g_RegistersOwnerPlayer`), so one compile at a time; a log singleton
with its own thread and a busy wait; exceptions as errors.

### 1.8 Output size and cost

Measured with the driver [M] (triggers in TRIG, including the 5 hyper triggers):

| Source | Triggers |
| --- | --- |
| `print("hi")` in `main` | 18 |
| 1 event handler with 1 spawn + `poll_events` loop | 26 |
| 8 handlers (repeat template over 8 players), 1 spawn each | 47 |
| Same with a `print` per player | 61 |
| `for <P, N> in (...)` with 3 spawns of `20 + 5 * N` in `main` | 15 (folded at compile time: 5 IR steps) |
| `while (i < 10) { spawn(..., 20 + 5 * i, ...); i++; }` | 127 |
| 5 waves with `sleep(10000)` | 96 |
| Score array, 2 handlers with `score[P] = score[P] + 1` | 153 |
| Upstream `multiplication.l` | 307 |
| Upstream `random.l` | 457 |
| Upstream `defend_the_probe.l` (265 lines, a full map) | 731 |

A trigger is 2400 bytes in the scenario. 731 triggers are 1.75 MB before compression. The compressed size is
**UNVERIFIED** (most bytes are 0, so implode packs them well [I]).

Run-time cost [I, from the code]: the program advances one or more addresses per trigger pass; the hyper triggers
make passes every few frames. All triggers of the owner are checked on every pass. The hyper triggers also make
**every** player's classic triggers run more often (research-batch-triggers.md 3.2), which changes maps that count on
the normal 2-second cycle. This needs an in-game check (G3 in section 6.2).

### 1.9 The measurement

A driver (`driver.cpp`, in a temp folder, not in the repo) compiled `parser/*.cpp`, `compiler/*.cpp`, `log.cpp` with
MSVC 2022, x64, `/std:c++17`. It made a synthetic scenario (VER 205, STR with 1024 slots, 255 locations named as the
test needs, UPRP, UPUS, empty TRIG) and called the classes above. Results:

- Build: needs forced includes (`<string>`, `<algorithm>`, ...) that VS2015 gave by accident. 65 warnings C4267
  (size_t to unsigned) at `/W3`.
- Bug 1 (64-bit): `Preprocessor::ProcessLine` uses `auto pos = 0u` with `std::string::find`. On x64, `npos` does not
  fit, the loop never ends and `replace` throws "invalid string position". Every source with `#define` failed. Fix:
  `size_t pos`. After the fix all passed.
- Bug 2 (libchk): `STRChunk::InsertString` writes at `m_Offsets[m_Strings.size() + 1]`, past the end when the
  table has no free slots (heap overflow, found with AddressSanitizer), and over a used slot when free slots are not
  at the end [C]. StarDraft's own string code replaces it.
- Also: `#define` replaces text inside other words (no word match) [C]; `#include` throws a pointer
  (`throw new PreprocessorException`) that nothing catches [C].
- All 32 test sources: compile time 0.1 to 2.2 ms each; two compiles give the same TRIG bytes. The IR was not
  compared with the upstream `.ir` files (the driver did not print it); the vendored tests must do that.

## 2. Fit with StarDraft

### 2.1 In the process, vendored (owner decision)

Compiled in the process is right: 0.1 to 2 ms per compile [M], so the checker can compile after each edit, like the
EUD checker runs `generate()` (TRG-77). No exe, no temp files, no process start, works the same on all three systems.

### 2.2 License duties (MIT)

- Keep the copyright line and the permission text in the vendored source: `third_party/langums/LICENSE.md`
  unchanged, and a note at the top of each changed file is good practice (not required).
- Ship the notice with the program: a row in `NOTICE.md` (like IsomTerrain) and the text in Help > Credits
  (`docs/help/credits.md`). MIT asks that the notice is "included in all copies or substantial portions", so the
  license text should be in the release package too. Whether today's release zip has `NOTICE.md` and the license
  texts is **UNVERIFIED**; check the release workflow once for all MIT parts.
- No source offer. No copyleft. StarDraft stays MIT. Changes need no publication.
- **libchk has no license.** Copying it is not allowed by default. Do not vendor it. Write the adapter from
  StarDraft's own data (unit ids and names, trigger layout from `classic_triggers.h`). If a later step needs libchk
  code, ask the author for a license first.
- Not vendored: the debugger, rapidjson, cxxopts, the stormlib copy, the binaries, the test maps (`test.scx`,
  `defend_the_probe.scx` have no stated license; make StarDraft's own test maps).

### 2.3 The vendoring plan (`third_party/langums/`)

Layout like `third_party/IsomTerrain/` (a `STARDRAFT.md` that lists the upstream commit `9948761` and every change):

| Keep | Change | Drop |
| --- | --- | --- |
| `parser/parser.*`, `ast/ast.h`, `parser/ast_optimizer.*`, `parser/template_instantiator.*` | Exceptions derive from `std::runtime_error`. Add the missing includes. | `main.cpp`, `cxxopts.h` |
| `compiler/ir*.{h,cpp}`, `register_aliases.*` | Fix the 64-bit loops. | `debugger/`, rapidjson |
| `compiler/compiler.*`, `triggerbuilder.*` | Use an adapter for the map (below). Append instead of prepend. Switch remap. Direct mode (2.6). | `mpq_wrapper.*`, stormlib |
| `parser/preprocessor.*` | Keep `#define` / `#undef` (word match). **Remove `#include`, `#src`, `#dst`**: a map must never read files from the disk. | `wavinfo.*` |
| `stringutil.h`, `pretty_errors.*` (as messages, not console output) | | `log.*` (replace with a messages list), `registermap_parser.*` (StarDraft makes the pool) |

The adapter (StarDraft's own code, not libchk's): a class with the few calls the codegen uses:
`InsertString(text) -> id` (through `classicStringId`, STR or STRx), `FindLocation(name or number)`, a free CUWP slot,
WAV entry, trigger output as `ClassicTrigger` list. Unit names (`TerranMarine`) and player names come from a table
in StarDraft (written from its own unit data). Global state goes into one context object, or one compile runs at a
time behind a mutex.

Build: one static library target `langums` in `CMakeLists.txt`, C++17 or 20 like the rest, its own warning level
(`/W3`, `-Wall` without `-Werror`), like the IsomTerrain part. No other dependencies. Linux and macOS builds are
**UNVERIFIED** (only MSVC was tried); the known blockers are in 1.1.

### 2.4 Appending to TRIG and removing the previous output

Today StarDraft writes TRIG from `ClassicTriggers` (`writeClassicTriggers`). Plan:

1. On save: take the map's classic triggers **without** the old generated block, compile, append the new block at
   the end, write TRIG.
2. Mark the block without using action slots: save a fingerprint in the map's own file (2.7): number of generated
   triggers, a CRC-32 of their 2400-byte records, the string ids, CUWP slots and switches that only they use.
3. On open: when the last n triggers match the fingerprint, they are the generated block. The Classic triggers page
   does not list them one by one. It shows one read-only row "Dynamic triggers: n triggers (generated)".
4. When they do not match (another editor changed or moved them): show them as classic triggers, and do not compile
   on save until the user decides: "Replace them with the dynamic triggers" or "Keep them as classic triggers and stop
   the dynamic triggers". Never delete triggers that StarDraft cannot prove it made.
5. Strings, CUWP slots and WAV entries of the old block are freed when nothing else uses them. `classicStringId` reuses a
   string with the same text; a use count for freeing is **UNVERIFIED** in today's code and may need to be added.

Option rejected: a marker Comment action in each generated trigger (research-batch-triggers.md 11). It costs one slot
in each trigger (LangUMS fills 62 + jump + preserve). It also needs a map string.

### 2.5 The register and switch pool

StarDraft makes the pool, not a file:

- Start with the unused unit types for players 1 to 8 (StarDraft's own list).
- Take out every (player, unit) pair that the map uses: Deaths conditions and Set deaths actions of the classic
  triggers (also EUD-marked ones, by their unit), units of that type placed on the map (UNIT section) for that player,
  Kill/Remove/Create of that type.
- Switches: take the switches that classic triggers use (conditions and Set switch), and the named switches (SWNM).
  Remap LangUMS's fixed switch ids to free switches in the codegen (one table, filled before codegen). Not enough free
  switches: an error, before anything changes.
- Show the use: "Dynamic triggers use 27 death counters and 21 switches". The References sidebar (dataRefs) can list
  the generated triggers for a switch or a counter.

### 2.6 Direct mode (recommended change to the codegen)

The owner's batch requirements (research-batch-triggers.md 1, 5) are compile-time copies. LangUMS can express them
(repeat templates, constant folding [M: `20 + 5 * N` folds]) but always wraps them in the VM. Add a mode:

- An event handler whose body has only actions with values known at compile time (no variables, no `if`, no `while`,
  no `sleep`, no `print` to another player) becomes **one classic trigger**: its conditions, its actions, the players
  of its repeat item, Preserve only when asked. More than 64 actions: split with the "Current Player" death counter
  link (research-batch-triggers.md 3.4).
- A program with no VM part has no hyper triggers, no owner player, no registers.
- A handler that needs the VM uses it, and the editor says so ("uses the program runner: +n triggers").

This also changes handler meaning: in direct mode a trigger runs once unless "Preserve" is on, like classic
triggers. The VM handlers always re-run. The block must show which.

### 2.7 Determinism

- Same source, same bytes [M, 32 of 32]. Keep it: the IR has no hash-order loops in the output path [C; the
  `unordered_map` of jump patch-ups changes only one action per trigger, in any order].
- The generated text from blocks must be stable (sorted, fixed formatting), like TRG-65.
- Add a test that compiles twice and compares, and a corpus test that compiles each source in a fresh process.

### 2.8 Errors mapped to blocks

Every LangUMS error has a character index: `ParserException::GetCharPosition`, `IRCompilerException` → AST node →
`GetCharIndex`, `CompilerException` → IR instruction → AST node [C]. The text generator writes a span table (block id →
start and end in the text), like `TriggerCodeLine` (TRG-70). An error selects the block whose span holds the index.
Without the preprocessor's text changes (StarDraft writes the final text, so `#define` is not needed in generated
code), the indexes are exact.

### 2.9 Compile speed

0.1 to 2.2 ms per source [M] on the upstream tests. A 731-trigger program took 2.2 ms. Compiling after each edit is
fine.

## 3. Storage in the MPQ

- Path: `stardraft\dynamic-triggers.json` (the blocks, the source; plus the output fingerprint) and
  `stardraft\dynamic-triggers.l` (the LangUMS text, generated, kept so the map holds readable LangUMS). This follows
  FMT-28 (StarDraft's files are under `stardraft\`).
- How StarDraft writes extra files: `Editor::files_` holds every archive file; `setQuietArchiveFile` and
  `setArchiveFiles` change them; `writeMap` rebuilds the archive with the scenario first and the other files in
  order (FMT-20) and a listfile [C `src/editor.cpp`, `include/stardraft/map_file.h`].
- Export: the EUD build drops all `stardraft\` files [C `src/eud_project.cpp` line 633]. File > Export has a "keep in
  export" choice per file (`Editor::keepInExport`, `canKeepInExport`; FMT-29); only the layers' files and the list
  never go. The generated triggers are in TRIG, so an exported map plays with or without the source. Open question 3.
- Size: the source is a few KB [I]. The generated triggers cost much more (1.8).
- Protected maps: StarDraft does not save them (FMT-26). No new case.

What other tools keep:

| Tool | Keeps unknown files in the MPQ? | Evidence |
| --- | --- | --- |
| StarDraft | Yes (all files with a name) | [C] FMT-16 to FMT-20 |
| Chkdraft | Yes. It opens the existing archive (Save As copies it first) and replaces only `staredit\scenario.chk` and its assets, then compacts. | [C] `src/mapping_core/map_file.cpp` `MapFile::save`, `mpq_asset_manager.cpp` (commit 04d05e3, 2026-12-04) |
| euddraft / eudplib (used by EUD Editor 3 and StarDraft's EUD build) | Yes, every file in the input's listfile. | [C] eudplib `src/rust/src/mpqapi.rs` `clone_with_sector_size`, `maprw/savemap.py` |
| LangUMS CLI | Yes (changes the scenario in the same archive) | [C] `main.cpp` |
| SCMDraft 2 | **UNVERIFIED** (closed source). A forum note says standard maps hold only the scenario and WAVs. | staredit.net/371611 (search snippet) |
| StarEdit (Blizzard) | **UNVERIFIED** | closed source |
| EUD Editor 3 | Does not save the map; its build uses euddraft (above). | [I] |

When the source file is lost (an editor that rebuilds the archive), the generated triggers stay and play. StarDraft
finds generated-looking triggers with no source by the fingerprint missing, shows them as classic triggers, and
says so. Checks D1 to D4 (section 6.2) settle SCMDraft 2 and StarEdit.

## 4. The visual editor

### 4.1 Blocks or text as the source

| | A: text is the source | B: blocks are the source (recommended) |
| --- | --- | --- |
| Saved | `.l` only | `.json` (source) + `.l` (output, kept for reading) |
| Blocks from text | A full parser back to blocks; comments and layout must survive; unknown parts become text blocks | Not needed |
| Like today | No | Yes: `triggers.json` → epScript (TRG-43) |
| Errors to blocks | Spans from the parse | Spans from the generator (exact) |
| Hand-written code | Natural | A "LangUMS code" block; and a one-way "Edit as text" that turns the set into one code block |
| Risk | The EUD research found 6-50% round-trip on real code (spec 4, "triggers.json is the source") | Low |

B satisfies "the LangUMS source is saved inside the map" because the `.l` file is there and readable, and it can go
to the upstream CLI as it is. Open question 1.

### 4.2 Reuse of the EUD block parts

The EUD workspace is data-driven: `TriggerDef` (block library from `research/data/trigger_blocks.json` →
`src/data/trigger_blocks.inc`), `TriggerCall` (values as strings, nested lists), `TriggerSet` (tree, undo, checks),
pickers by type (`TriggerPicker`), value pop-outs (TRG-58), quick add (TRG-63), expression parser (TRG-60), issue marks
(TRG-78) [C]. Reuse all of it with a **second block library** (`langums_blocks.json`) and a second generator
(`generateLangums`) in place of the epScript one. The tree has the same three categories with other meanings:

| EUD category | Dynamic triggers |
| --- | --- |
| Definitions (variables, Run-a-trigger functions) | Variables (`global`), unit property sets (`unit`), functions |
| On map start | `main()` before the loop |
| On every trigger cycle | Event handlers (`conditions => { }`) and the `poll_events` loop |

Blocks to reuse from the EUD library (same pickers): If/Then/Else (`act.if`), While (`act.while`), Repeat
(`act.repeat`), For each player (`act.foreachplayer`), Set variable, Wait, and the classic condition and action blocks
whose values are units, players, locations, numbers, texts.

New block kinds:

- **Repeat for each** (trigger level and action level): a list of players, locations, unit types, numbers (from A to
  B, step S) or texts; one or two named variables: the item and the index (from 1). Generated as a repeat template
  (`for <P, I> in (...), (1, 2, ...)`) or unrolled by the generator when the template cannot do it (numbers at the top
  level fail upstream [M]; fix in the vendored parser).
- **Event handler** (a trigger with conditions, actions and a "Run again while true" switch: Preserve in direct mode).
- **Unit properties** (`unit Name { ... }`), picker with HP, shields, energy, flags.
- **Value condition** (`value(var, cmp, n)`).
- **LangUMS code** (raw text, like the Raw epScript block).
- **Is present** as a number value block.

Values: a number value can be an expression with the loop variables (`20 + 5 * n`). Constant expressions fold in the
editor (TRG-60 parser) and in the compiler [M].

### 4.3 Text view

A read-only pane shows the generated `.l` with the selected block's span marked (as the EUD code view). "Copy" and
"Save as .l". Editing happens in blocks or in a LangUMS code block.

### 4.4 The owner's earlier requirements

| Requirement (research-batch-triggers.md) | Dynamic triggers |
| --- | --- |
| Numbered loop "do this N times" | Repeat for each number from 1 to N (compile time, direct mode) |
| Loop over players, locations, unit types, with index from 1 and the item | Repeat for each, item + index variables |
| Whole-trigger repeat (conditions change with the loop) | Repeat for each at trigger level → one handler per item |
| Expressions `20 + 5n` | Number values are expressions; folded at compile time |
| Variables that live in the game | `global` / `var` → death counters from the pool (VM mode) |
| Data tables | `global a[8]` with constant or player index only; open question 6 |
| Over 64 actions | Direct mode: split with a Current Player death counter. VM: LangUMS's own split at 62. |

## 5. UX in the trigger editor

- The Classic triggers page (workspace `classictriggers`) gets two tabs: **Classic triggers** and **Dynamic
  triggers**. No new workspace.
- Classic triggers tab: as today, plus one read-only row at the end, "Dynamic triggers: n triggers (made on save)",
  which opens the other tab.
- Dynamic triggers tab: the block tree (as the EUD workspace), the inspector, the check marks, and a status line:
  "On save: 47 triggers, 27 death counters, 21 switches" with the VM note when it is used. The text view is a toggle.
- A classic-map user who never opens the tab sees nothing new. A map with no dynamic triggers has no files, no
  generated triggers, no change on save (test: the corpus saves byte-identical).
- First use of a VM block: one inline message that the program needs a Computer player that is always in the game,
  with a player picker (default Player 8 when it is Computer or empty). StarDraft never changes a Human slot to
  Computer by itself (LangUMS does).
- EUD projects: the project's map has classic triggers that run beside the EUD code (`ctNoteText`, project case
  [C]). Recommend: no Dynamic triggers tab in projects in the first version. The EUD blocks already do loops and
  variables with far less cost, and LangUMS's hyper triggers and switches could clash with euddraft's timing [I].
  A project map that already has dynamic triggers keeps them (read only, generated block kept). Open question 4.
- Hide the existing batch rows (TRG-26 to TRG-30, `kClassicBatchesOffered = false`): they stay readable for old maps
  and are offered as "Convert to dynamic triggers".

## 6. Risks, tests, plan

### 6.1 Risks

| Risk | Effect | Answer |
| --- | --- | --- |
| License: libchk has none | Cannot copy it | Do not vendor; own adapter (2.3) |
| Unmaintained compiler | StarDraft owns every bug | Vendor at one commit, own tests (IR and TRIG goldens), fix in place; `STARDRAFT.md` lists changes |
| 64-bit and portability bugs | Crashes (found two) | ASan build of the corpus in CI on Windows; GCC/Clang builds |
| Output size | 15 to 700+ triggers; MB of scenario | Direct mode; show the count before save; a warning over a limit (open question 7) |
| Trigger cycle cost | Hyper triggers make all triggers run more often; changes old maps' timing | Direct mode has none; VM mode says so; in-game check G3 |
| Trigger owner | Must be a Computer player always in the game | Picker + check; never change Human slots silently |
| `sleep` blocks the VM (issue #8) | Handlers stop while one waits | Document; direct-mode Wait is a normal Wait in that trigger |
| Collisions with the map's counters and switches | Broken map logic | Pool from the map (2.5); switch remap; error when short |
| Desync | None expected: classic triggers run the same on every computer; `random()` uses Randomize switch, which is synced [I] | No local-only blocks in this tab (desync rule: only images, strings, sounds, wireframes, buttons may be local) |
| Other editors drop the source file | Loops lost, triggers stay | Fingerprint check (2.4); checks D1-D4 |
| Another editor edits generated triggers | Double or wrong logic on next save | Fingerprint mismatch stops the compile until the user decides |
| String table full (STR 64 KB) | Save fails | Count new strings before save; use STRx when the map has it |

### 6.2 Tests

Unit and corpus (in `tools/tests/`, built with the editor's tests):

- `langums_test`: the 32 upstream sources (rewritten as StarDraft test sources, not copied with the unlicensed test
  maps) compiled with the adapter; IR text and TRIG CRC goldens; compile twice → same bytes; ASan run in CI.
- Generator: blocks → text → compile; text goldens (diff-friendly); every block kind once.
- Error mapping: one bad value per block kind selects that block.
- Save cycle: open → save → open: classic triggers byte-identical (TRG-I6), generated block found by fingerprint,
  second save gives the same file.
- Removal: change the source, save: the old block is gone, its strings are freed, classic triggers unchanged.
- Mismatch: change one generated trigger by hand, save: no compile, the choice is offered, nothing deleted.
- Pool: a map whose triggers use switch 1 and Player 8's Map Revealer deaths: the output avoids both.
- Corpus: every map in the corpus saves byte-identical when it has no dynamic triggers.

In-game checks (single player, then a 2-player LAN game; record the results in this file):

- G1: a direct-mode repeat (8 players, "bring 1 marine to Shop → spawn 20 + 5n zerglings") makes 8 triggers; each
  player gets the right count once (and again only with Preserve).
- G2: a VM program (`while` with a counter and `sleep`) runs to the end; the owner is a Computer slot.
- G3: timing: a classic "elapsed time" + "add 1 to a counter each cycle" trigger, with and without the 5 hyper
  triggers; measure the counter after 60 seconds.
- G4: a 100-action direct trigger split in two, owned by a force with a Wait in part 2: no leak between players.
- G5: 2-player LAN game with `random()` and a VM loop: no desync for 10 minutes.
- G6: the owner player leaves (Human owner with `--force` style): confirm the program stops (so the check is needed).
- D1-D4: save a map with `stardraft\dynamic-triggers.*` in SCMDraft 2, StarEdit, Chkdraft and EUD Editor 3 (build);
  is the file still in the archive?

### 6.3 Phased plan

1. **Vendor and adapt** (no UI): `third_party/langums/`, CMake target, adapter on `Chk`, append + fingerprint,
   pool and switch remap, `langums_test`, CLI command `stardraft-cli dynamic-triggers compile <map> <file.l>` for
   tests. NOTICE.md and credits.
2. **Smallest useful version**: Dynamic triggers tab, classic maps only, **direct mode only**: event handlers with
   classic conditions and actions, Repeat for each (players, locations, unit types, numbers, texts) with item and
   index from 1, constant expressions, Preserve switch, split over 64. Generated text view. Save compiles. This is
   the batch feature that 7 requesters asked for, at the cost of plain triggers.
3. **VM mode**: variables, `if`, `while`, Wait, value condition, owner picker, cost line, unit properties.
4. **Text**: LangUMS code block, "Edit as text", import of a `.l` file (as one code block).
5. **Later**: convert old batch rows, functions and templates as blocks, EUD projects (if wanted).

## 7. Open questions for the owner

1. Source: blocks as the source with the `.l` as generated output (recommended), or the `.l` text as the source with
   blocks parsed from it?
2. Direct mode: may StarDraft change LangUMS's code generator so that compile-time-only handlers become plain classic
   triggers (recommended)? Without it, every dynamic trigger costs the VM (about 18 triggers at least, an owner
   player, hyper triggers).
3. Export: should `stardraft\dynamic-triggers.l` be kept in an exported map by default (others can read the source),
   or left out by default (the user can turn on "keep in export")?
4. EUD projects: no Dynamic triggers tab (recommended), or the same tab for the project's map?
5. Trigger owner for VM mode: always ask, or default to Player 8 when it is Computer or unused, and refuse when it is
   Human?
6. Data tables: is "array with a constant or player index" enough for the first VM version?
7. A warning limit for generated triggers (for example 1000) or no limit?
8. Ask the libchk author for a license (only needed if StarDraft wants to reuse libchk code; the plan does not)?
9. Old batch rows (TRG-26 to TRG-30): keep them readable and offer "Convert", or remove the code now (no back-compat
   needed yet)?

## 8. Sources

- LangUMS: https://github.com/LangUMS/langums (commit 9948761, 2017-10-25): `LICENSE.md`, `README.md`,
  `src/main.cpp`, `src/compiler/compiler.cpp`, `src/compiler/ir.cpp`, `src/compiler/ir_constants.h`,
  `src/compiler/triggerbuilder.cpp`, `src/parser/preprocessor.cpp`, `registermap.txt`, `test/`.
- LangUMS issues: https://github.com/LangUMS/langums/issues/8, https://github.com/LangUMS/langums/issues/7
- libchk: https://github.com/LangUMS/libchk (commit d1ff681, 2017-05-07; no license): `src/strchunk.h`, `src/enums.h`,
  `src/chk.h`.
- LangUMS org repos (licenses, dates): https://github.com/LangUMS
- Chkdraft: https://github.com/TheNitesWhoSay/Chkdraft (commit 04d05e3, 2026-12-04):
  `src/mapping_core/map_file.cpp`, `src/mapping_core/mpq_asset_manager.cpp`, `src/mapping_core/mpq_file.cpp`.
- eudplib: https://github.com/armoha/eudplib: `src/rust/src/mpqapi.rs`, `src/eudplib/maprw/savemap.py`,
  `src/eudplib/maprw/mpqadd.py`.
- staredit.net, extracting WAVs from a map: https://staredit.net/371611/ (search snippet only).
- StarDraft: `docs/dev/research-batch-triggers.md`, `docs/spec/triggers.md`, `docs/spec/formats.md` (FMT-16 to
  FMT-29), `include/stardraft/map_file.h`, `src/editor.cpp`, `src/eud_project.cpp`, `include/stardraft/triggers.h`,
  `src/triggers.cpp`, `NOTICE.md`.
