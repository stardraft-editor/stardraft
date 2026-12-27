#pragma once
// A Firegraft project (.fgp): the requirements, button sets and status panels that a StarCraft: Remastered mod can have in
// samase\firegraft.fgp or firegraft\*.fgp (docs/spec/game-mods.md). Read only: Samase's extended .dat files hold the same
// requirements and buttons, and into() moves them there. The format is the one that Tatti 3 by Neive reads
// (https://github.com/neivv/tatti3). GPU-free.
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "stardraft/dat_edit.h"
#include "stardraft/dat_extras.h"

namespace stardraft {

class Firegraft {
public:
    // A unit that does not have the game's own values. Firegraft lists only changed units.
    struct Unit {
        int unit = 0;            // 0-227; 228-249 are the game's own states (several units selected, a replay)
        int buttonSet = 0;       // Firegraft's number of the set: a key of sets(), else one of the game's sets
        int linked = 0xFFFF;     // the unit whose buttons go with this one's (0xFFFF: none)
        bool panel = false;      // it has the two below
        uint32_t status = 0, display = 0;  // the status panel's functions, as UnitLooks has them (0: not known)
    };

    // False: `error` says why, and nothing changed. No content of a file can make it read past the end.
    bool load(const Bytes& file, std::string& error);

    const std::string& version() const { return version_; }  // the game's version that it is for: "1.16.1"
    const std::vector<Unit>& units() const { return units_; }
    const std::map<int, std::vector<Button>>& sets() const { return sets_; }  // the changed sets only
    // Kind `k` (Requirements::kind), by the entry. All the lists of the kind, not only the changed ones; an entry that has a
    // list here with used = false is switched off, which is the same as an entry that is not here.
    const std::map<int, RequirementList>& requirements(int k) const { return requirements_[size_t(k)]; }
    int exeEdits() const { return exeEdits_; }  // how many changes of the program it has: Samase does not take these

    // The lists of kind `k` for a .dat with this many entries, with the two lists that Samase's default files add to
    // orders.dat. False: the file has a list for an entry that is not there.
    bool requirementLists(int k, int entries, std::vector<RequirementList>& lists, std::string& error) const;
    // The game's button sets with the file's, and for each unit of Samase's default units.dat its set and its linked unit.
    bool buttonSets(ButtonSets& sets, std::vector<int>& unitSets, std::vector<int>& linked, std::string& error) const;
    // The units with another status panel than the game's. The .dat files have no place for it.
    std::vector<int> panelUnits() const;

    // The requirements and buttons into extended tables (DatTable::makeExtended) and `sets`, in place of what is there.
    // False: nothing changed.
    bool into(DatTable& units, DatTable& upgrades, DatTable& techdata, DatTable& orders, ButtonSets& sets, std::string& error) const;

private:
    std::string version_;
    std::vector<Unit> units_;
    std::map<int, std::vector<Button>> sets_;
    std::array<std::map<int, RequirementList>, size_t(Requirements::kKinds)> requirements_;
    int exeEdits_ = 0;
};

}  // namespace stardraft
