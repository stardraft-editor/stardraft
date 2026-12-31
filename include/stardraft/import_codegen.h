#pragma once
// The code that EUD Editor 2 and 3 make from their trigger editors, made here from the project file itself, so that File >
// Import a project needs no build folder for it (project_import.h). Each function writes the text that the old editor's
// build writes for the same data, as close as its rules allow; what it cannot make goes to `problems` (English, one
// line each, for the import report), and the rest is still written.
//
//   - EUD Editor 2's trigger editor (the .e2s's S_TriggerEditorSET): TriggerEditor.eps (src/import_ee2_triggers.cpp)
//   - EUD Editor 3's classic triggers (a TEFile of type ClassicTrigger): its .eps (src/import_ee3_classic.cpp)
//   - EUD Editor 3's block scripts (a TEFile of type GUIEps or GUIPy): its .eps or .py (src/import_ee3_blocks.cpp)

#include <map>
#include <set>
#include <string>
#include <vector>

#include "stardraft/import_blocks.h"
#include "stardraft/nrbf.h"
#include "stardraft/triggers.h"

namespace stardraft {

class GameData;

// What the generators may need from the map and the game (names that the old editors put into the code).
struct ImportCodeContext {
    const GameData* data = nullptr;          // the game's data (unit names, ...); can be null in tests
    std::vector<std::string> locationNames;  // the map's locations, by index (0-based, the map's MRGN order); "" none
    std::vector<std::string> switchNames;    // the map's switches, by index; "" none
    std::vector<std::string> unitNames;      // the map's own unit names (UNIx string), by unit id; "" when the game's
    // Players 1-8 (index 0-7): the force (0-3, FORC) and who controls the slot (the map's controller byte: 5 computer,
    // 6 human, ...: Editor::Controller). Empty when the map was not read.
    std::vector<int> playerForces, playerControls;
    TriggerMapInfo triggerMap;  // the map as the trigger checker has it (names of locations and unit types, sounds)
    // EUD Editor 2: all the sections of the .e2s ("BtnSET", "FileManagerSET", "PluginSET", ...: their lines, trimmed), for
    // the code that uses the project's other settings (button sets, texts). Null for EUD Editor 3.
    const std::map<std::string, std::vector<std::string>>* ee2Sections = nullptr;
};

// A global var or const of the epScript code whose name eudplib also has (a variable Gas, made for an older euddraft):
// euddraft 0.10 and later refuse it ("Name collision with eudplib global"). It is renamed in the whole code (Gas_, or
// Gas_2, ...), outside strings and comments and after no ".": in the old build every use in the file was the code's own.
// Each rename goes into `renamed` ("Gas is renamed Gas_").
std::string renameEudplibGlobals(const std::string& eps, std::vector<std::string>& renamed);

// EUD Editor 2: the lines of S_TriggerEditorSET (without the S_/E_ lines) to TriggerEditor.eps, and the modules that
// EUD Editor 2 writes beside it for it (name, text: "punitloop.py", ...) in `modules`. False only when the lines are not
// a trigger editor tree at all, or when not all of its code could be made (then `eps` and `problems` hold what was made
// and why the rest was not).
bool ee2TriggerEditorCode(const std::vector<std::string>& lines, const ImportCodeContext& ctx, std::string& eps,
                          std::vector<std::pair<std::string, std::string>>& modules, std::vector<std::string>& problems);

// EUD Editor 2's classic triggers as StarDraft triggers. ee2TriggerEditorCodeMarked makes the code of
// ee2TriggerEditorCode with marks (comments: ee3ClassicStripMarks takes them out) around each classic trigger's
// conditions and, for a trigger with no wait, its actions; and what each trigger is. ee2TriggerSet makes the triggers
// from it (as ee3ClassicTriggerSet): a trigger in Definitions / TriggerEditor for each one, run for each player in EUD
// Editor 2's order from Before the map's triggers; a trigger that waits keeps its actions in the code (its conditions are
// blocks). The rest of the code (variables, functions) is a Code variable; `mainEps` gets what stays in the file.
struct Ee2ClassicTrigger {
    std::string name;
    bool enabled = true, preserved = false, waits = false;
};
struct Ee2ClassicTriggers {
    std::vector<Ee2ClassicTrigger> triggers;
    std::vector<std::vector<size_t>> order;  // for each player (0-7): the triggers that run for them, in their order
};
bool ee2TriggerEditorCodeMarked(const std::vector<std::string>& lines, const ImportCodeContext& ctx, std::string& eps, Ee2ClassicTriggers& info,
                                std::vector<std::string>& problems);
// `others`: the project's other code (a global it names stays in the code).
bool ee2TriggerSet(const std::string& eps, const Ee2ClassicTriggers& info, ImportBlockMapper& mapper, TriggerSet& set, std::string& mainEps,
                   int& made, std::vector<std::string>& problems, const std::string& others = {});

// Helpers of the two: the position after the "}" that closes the "{" at `open` (npos: none), past strings and comments;
// a name for code made of `s`.
size_t importCloseOf(const std::string& t, size_t open);
std::string importIdent(const std::string& s);
std::string importUniqueIdent(const std::string& s, std::set<std::string>& taken);  // (not one of `taken`; added to it)
// The plain globals at the level of an imported file (before `headEnd`) as StarDraft variables: "var X = 5;", "var X;" and
// "var A, B;" (numbers), "const X = 5;" (a constant), "const X = PVariable();" and "const X = [8 numbers];" (per player;
// such a list only when each use of it takes an item). Each use in `eps` gets Build's name (v_X) and their lines leave
// the code. A name that `others` (the project's other code) uses, or that a call names as a value (f(X = 1)), stays.
std::vector<TriggerNode> importLiftGlobals(std::string& eps, size_t headEnd, const std::string& others);

// The marks of ee3ClassicTriggerCodeMarked taken out: the code that ee3ClassicTriggerCode makes (also after the macro step).
std::string ee3ClassicStripMarks(const std::string& eps);

// EUD Editor 3: a ClassicTriggerEditor (a TEFile's _Scripter of type ClassicTrigger) to its epScript. `fileName` is the
// TEFile's name (EUD Editor 3 passes it to GetFileText).
bool ee3ClassicTriggerCode(const nrbf::Graph& g, const nrbf::Object* scripter, const std::string& fileName, const ImportCodeContext& ctx,
                           std::string& eps, std::vector<std::string>& problems);

// EUD Editor 3's classic triggers as StarDraft triggers (for the project's main file only). First the same code as
// ee3ClassicTriggerCode, with marks around each trigger's conditions, actions and code, so that the Lua macro step expands
// the same text in the same order; `triggers` gets what each trigger is. Then, after the macro step, ee3ClassicTriggerSet
// reads the marks: each trigger becomes a trigger in Definitions / <file> (its conditions and actions as blocks where a
// block's code is the same, else epScript blocks), with a code item for the file's imports, variables and functions; a
// trigger in Before the map's triggers runs them for each player in EUD Editor 3's order (Player 1's triggers, then Player
// 2's, ...). `mainEps` gets what stays in the file (its imports); `made` the number of triggers made.
struct Ee3ClassicTrigger {
    std::string name;  // its comment (EUD Editor 3 shows it as its name)
    bool enabled = true, preserved = true, onlyCode = false, waitable = false;
    std::vector<int> players;  // 0-7, the players it runs for
};
bool ee3ClassicTriggerCodeMarked(const nrbf::Graph& g, const nrbf::Object* scripter, const ImportCodeContext& ctx, std::string& eps,
                                 std::vector<Ee3ClassicTrigger>& triggers, std::vector<std::string>& problems);
bool ee3ClassicTriggerSet(const std::string& eps, const std::string& fileName, const std::vector<Ee3ClassicTrigger>& triggers, ImportBlockMapper& mapper,
                          TriggerSet& set, std::string& mainEps, int& made, std::vector<std::string>& problems, const std::string& others = {});

// EUD Editor 3: a GUIScriptEditor (a TEFile's _Scripter of type GUIEps or GUIPy) to its epScript or Python.
bool ee3BlockScriptCode(const nrbf::Graph& g, const nrbf::Object* scripter, const std::string& fileName, bool python, const ImportCodeContext& ctx,
                        std::string& code, std::vector<std::string>& problems);

}  // namespace stardraft
