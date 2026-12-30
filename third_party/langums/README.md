# LangUMS in StarDraft

LangUMS is a C-like language for StarCraft use map settings (UMS) maps and its compiler to classic triggers, by
Alexander Dzhoganov: <https://github.com/LangUMS/langums> (MIT license, `LICENSE.md` here, unchanged). The project has
had no changes since 2017. StarDraft compiles it into the program (no separate exe): it is the compiler of the dynamic
triggers (`src/dynamic_triggers.cpp`, `include/stardraft/dynamic_triggers.h`).

## What is here

- `src/ast/ast.h`, `src/parser/`, `src/compiler/`, `src/stringutil.h`: LangUMS at commit `9948761` ("parser refactoring
  + multi-line string whitespace fix"), with the changes listed below.
- `src/log.h`: StarDraft's stand-in for LangUMS's log (the compiler sources include it; they log nothing).
- `chk/chk.h`, `chk/names.h`: StarDraft's own stand-in for libchk (see below).
- LangUMS's test programs (`test/*.l`) and their IR (`test/*.ir`) are in `tools/tests/data/langums/` (MIT, the same
  repository), unchanged.

Not here: `main.cpp`, the debugger, the test runner, `mpq_wrapper`, `wavinfo`, `pretty_errors`, cxxopts, StormLib,
rapidjson, the binaries and the test maps.

## libchk

LangUMS uses libchk (<https://github.com/LangUMS/libchk>) for the scenario.chk format. libchk has no license, so none
of its code is used. `chk/chk.h` is StarDraft's own code (MIT), with the names that the compiler calls (namespace
`CHK`), written from public facts: the trigger layout and the values of the conditions, actions, comparisons,
modifiers, resources and scores (the staredit.net wiki's Scenario.chk page; `include/stardraft/classic_triggers.h`),
the UPRP and UPUS layouts (the same wiki page). The strings and the locations are interfaces that StarDraft fills from
its map model. `chk/names.h` was made once by a script from LangUMS's README ("Built-in constants": the unit, player
and AI script names; a unit's index is its unit type id, the README lists them in that order) and `registermap.txt`
(the unit types whose death counters LangUMS takes for its registers), both MIT. Changes from those lists:

- The register units leave out Nuclear Missile, Disruption Web and Dark Swarm (they die in a normal game, so their
  death counters change).
- The AI scripts are the 70 whose four letters StarDraft has (custom levels, campaign levels, area towns, the special
  scripts and shared vision). The campaign town scripts (Terran3ZergTown and the like) are not there yet.
- The players that the README does not name (None, Current player, Foes, Allies, Non-allied victory players) have no
  name, so a program cannot name them.

## Changes to the LangUMS files

Each change is small; the files are otherwise as upstream (CRLF line ends as in the repository).

1. Exceptions: `std::exception(message)` (a Microsoft extension) is `std::runtime_error(message)`, in
   `compiler/compiler.h`, `compiler/ir_exceptions.h`, `compiler/registermap_parser.h`, `parser/parser.h`,
   `parser/preprocessor.h`, `parser/template_instantiator.h`.
2. `throw new X(...)` (a pointer that nothing catches) is `throw X(...)`: `compiler/registermap_parser.cpp` (3),
   `parser/parser.cpp` (1), `parser/preprocessor.cpp` (1).
3. Missing includes added: `<stdexcept>` (`stringutil.h`, `parser/preprocessor.h`, `parser/template_instantiator.h`),
   `<string>` (`ast/ast.h`), `<cmath>` and `<cstring>` (`compiler/compiler.cpp`), `<cstring>` and `<iterator>`
   (`compiler/ir.cpp`), `<iterator>` (`compiler/registermap_parser.cpp`).
4. libchk's headers: `#include "../libchk/src/chk.h"` (and `enums.h`) is `#include "../../chk/chk.h"`
   (`compiler/compiler.h`, `compiler/ir.h`, `compiler/registermap_parser.cpp`).
5. Loops over name tables used `sizeof(array)` (the size in bytes, past the end of a `std::string` array) and are
   `std::size(array)`: `compiler/ir.cpp` (AI scripts), `compiler/registermap_parser.cpp` (players, units).
6. The preprocessor (`parser/preprocessor.cpp`, `.h`):
   - 64-bit bug: the `#define` replacement loop kept the position in an `unsigned int` (`auto pos = 0u`), so
     `std::string::npos` never matched on x64 and every source with `#define` failed. It is `std::string::size_type`.
   - `#include` is refused ("#include is not available in StarDraft"): a map's program never reads files from the disk.
     `#src` and `#dst` (the input and output map) are ignored. `std::experimental::filesystem` and `ReadIncludeFile`
     are gone with it.
   - `#undef` returned its own line to the parser (a syntax error); it gives an empty line now.
7. The parser (`parser/parser.cpp`, `.h`):
   - Ranges in repeat templates: `for <I> in (2..25)` gives 2, 3, ..., 25 (both ends included; `5..1` counts down; at
     most 4096 numbers). They mix with numbers (`(1..3, 7)`) and with parallel lists
     (`for <I, Loc> in (1..8), ("Spawn 1", ..., "Spawn 8")`). New method `Parser::RepeatListNumber`.
   - A repeat template at the top level (around event handlers) did not read the next character after a comma, so a
     list of numbers failed there ("Invalid identifier"). It reads it now, as the repeat template in a function does.
   - An event condition's value can be a constant expression: numbers and names with `+ - * /` and parentheses, as
     `killed(Player1, AtLeast, 20 + 5 * N, ZergZergling)` in a repeat template. The AST optimizer folds it after the
     template is instantiated; a value that does not fold to a number is an error, as before. New methods
     `Parser::ConditionValue`, `ConditionTerm`, `ConditionAtom`.
8. `compiler/compiler.cpp`: the event condition `highest_score` made a "lowest score" condition; it makes a "highest
   score" condition now.
9. `compiler/triggerbuilder.cpp`: `set_invincibility` wrote the player as `playerId + 1` (the next player; LangUMS's
   player ids are 0-based, as every other action writes them). It writes `playerId` now.
10. The `<cctype>` tests got a plain `char` (undefined for the bytes of UTF-8 text, as in `print("안녕")`): they go
    through `IsSpace`, `IsDigit` and `IsXDigit` (`stringutil.h`), which take the byte as an `unsigned char`
    (`parser/parser.cpp`, `parser/parser.h`, `compiler/ir.cpp`).

11. Dynamic triggers, step 2 (`compiler/ir.cpp`, `compiler/ir_instructions.h`): the event condition `switch(n, Set)` /
    `switch(n, Cleared)` and the action `set_switch(n, Set | Clear | Toggle | Random)` for the map's own switches (n
    from 1 to 256; new IR instructions `UserSwitchCond` and `SetUserSw`; StarDraft builds them only in direct
    handlers). `play_sound(file, player)` read its player from argument 0; it reads argument 1 now.
12. `parser/parser.cpp`, string literals: each `<XX>` code is read on its own (the second of two codes read both
    codes' digits), and a `<` that starts no code (`<3`) is text, also at the end of the string. The expected IR of
    `comparison_ops.l` (`tools/tests/data/langums/comparison_ops.ir`) has the whole texts now (`"6 < 2"`, not `"6 "`).
13. `parser/template_instantiator.cpp`: a repeat template inside a repeat template's statements (in a function or an
    event handler) is instantiated too: each copy of the outer one has the inner one with the outer one's items, also in
    the inner one's lists (`for <Q> in (P, Player8)`; `ast/ast.h`: `ASTRepeatTemplate::ReplaceListItem`). Before, the
    copy failed ("Unsupported AST node type").
14. Dynamic triggers, step 3 (`parser/preprocessor.cpp`): `#define` replaces its name only as a whole word and not in a
    string on the line (`#define P 3` does not change `Player1` or `"P"`); before, it replaced the text also inside
    longer words, and StarDraft's constants broke the program's other names.
15. `compiler/ir.cpp`: `pause_countdown`, `unpause_countdown`, `mute_unit_speech` and `unmute_unit_speech` were compared
    with `()` in the name (`"pause_countdown()"`), so no call found them ("Invalid function name"). They are compared
    without it now.
16. `parser/ast_optimizer.cpp`: a constant `-`, `/` or comparison in an action or a statement was folded with its two
    numbers in the wrong order (`10 / 2` gave 0). It keeps the order now; `ConditionValue` and
    `ConditionTerm` make their nodes in the order of the other expressions (the right operand first).
17. `parser/parser.cpp`, `.h`: a `-` after a value subtracts, with or without spaces. LangUMS read `20 - 15` as the
    number 20 (also `20 - a`), and in `a -3` it ignored `a`. A number has a `-` only before its digits and no spaces
    between them, and two values with no operator between them are an error (they were ignored).
18. `compiler/compiler.cpp`: a unit count or an amount from an expression (`move`, `modify`, `set/add/remove_score`,
    `set/add/remove_deaths`): the action went into the program's own trigger, not into the triggers of the number's bits,
    so it ran once with a wrong number.
19. `compiler/compiler.cpp`: a condition read a register in the same trigger that sets it, so it tested the old value
    (`n = 9; if (n == 9)`), and actions before an expression's amount could run after it. New method `StartNewTrigger`.
20. `compiler/compiler.cpp`: a product was right only for some numbers (`3 * 7` gave 27). `n * 7` multiplies each bit by
    the number, and `n * m` adds and doubles, one bit of the right number at a time.
21. `compiler/ir.cpp`: `a - b`, `<`, `<=`, `>` and `>=` with two expressions, or with the number on the left (`7 < b`), took
    the two sides in the wrong order or were wrong at the limit.
22. `compiler/ir.cpp`: `&&` and `||` jumped into the middle of a second part that is longer than one instruction, and
    `n || 5` tested `n`. A `while` loop in an `if` or in another loop jumped to an absolute instruction number of its own
    block; its jump is relative now (the `.ir` files in `tools/tests/data/langums` have `JMP -N`).
23. A number divided by 0 gives 0: before, the game's program never ended its loop, and a constant `5 / 0` stopped
    StarDraft. A constant subtraction stops at 0, as in the game. `n = n` keeps the number (it doubled it).
24. `parser/parser.cpp`: `+` with `-`, and `*` with `/`, go from left to right (`a - b + c` was `a - (b + c)`), and `!!x`
    is not an error.

Not changed (known): `//` starts a comment also inside a string (StarDraft writes `/` in a text as `<2F>`).
