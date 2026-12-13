#pragma once
// The conditions and actions of an imported trigger (EUD Editor 2 or 3: the epScript that the old editor's build writes
// for each one) as StarDraft blocks. A call becomes the block whose own code is that call (the same function, and each
// value the same: a unit by number or by name, a location, a player, a text), when that block also has no problem in the
// checker; any other code becomes an epScript block (cond.raw, act.raw) that holds it as it is.

#include <map>
#include <string>
#include <vector>

#include "stardraft/triggers.h"

namespace stardraft {

struct ImportBlockStats {
    int blocks = 0;                      // conditions and actions made
    int mapped = 0;                      // of them: blocks of their own
    int raw = 0;                         // of them: epScript blocks
    std::map<std::string, int> unmapped;  // the function (or "code") of each epScript block: how many
    void add(const ImportBlockStats& o);
    // "12 triggers: 340 conditions and actions, 300 as blocks, 40 as epScript (code 20, SetMemoryEPD 12, ...)".
    std::string line(int triggers, int topTypes = 5) const;
};

class ImportBlockMapper {
public:
    // `map`: the map's names (locations, switches, unit types), as the checker has them; `switchNames`: the map's switch
    // names, by index ("" none).
    ImportBlockMapper(const TriggerMapInfo& map, std::vector<std::string> switchNames);
    TriggerCall condition(const std::string& code);  // an epScript condition (an expression)
    TriggerCall action(const std::string& code);     // an epScript statement (with or without its ";")
    static TriggerCall rawCondition(const std::string& code);
    static TriggerCall rawAction(const std::string& code);
    ImportBlockStats stats;

private:
    TriggerCall map(const std::string& code, bool condition);
    // (types: each value's type, when the block's code is not one call of its values)
    bool check(const TriggerCall& c, bool condition, const std::string& name, const std::vector<std::string>& args,
               const std::vector<std::string>* types = nullptr);
    std::string canon(const std::string& type, const std::string& text) const;
    bool value(const std::string& type, const std::string& text, std::string& out) const;
    int unitId(const std::string& name) const;
    TriggerMapInfo map_;
    std::vector<std::string> switches_;
    std::map<std::string, std::vector<const TriggerDef*>> byName_[2];  // [condition]: the blocks whose code is one call
    struct Shown {
        const TriggerDef* def;
        int param;  // its value (the other one is "to")
        bool all;   // the call for all players
    };
    std::map<std::string, Shown> shown_;  // eudplib call -> a block whose code Build makes, with "who sees it"
    std::map<std::string, TriggerCall> made_[2];
};

// An epScript call "Name(a, b, c)" (a statement's ";" left out): its name and values, split at the commas outside brackets,
// strings and comments. False when the text is not one call.
bool importSplitCall(const std::string& code, std::string& name, std::vector<std::string>& args);

}  // namespace stardraft
