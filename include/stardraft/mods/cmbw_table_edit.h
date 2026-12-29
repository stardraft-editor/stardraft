#pragma once

// The Data workspace on a Cosmonarchy BW map: the mod's units, weapons and flingy tables with the values that the trigger
// comment command table_edit can change, and the map's changes to them. The changes are in the map as one trigger that
// StarDraft writes (all players, Always, first in the list): its Comment starts with a mark line and has a table_edit line
// for each change, so the game applies them when the map starts. The map keeps nothing else about them.

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "stardraft/dat_edit.h"

namespace stardraft {

class Editor;
class GameData;
struct UnitSettings;

namespace cmbw {

struct TableEdits {
    // Only the fields that table_edit has, and a unit's Sprite (the command unit_sprite); every entry of the mod's tables.
    DatTable units, weapons, flingy;
    // The units' new names (the command set_player_unit_name), with their color codes; one line, no quotation marks.
    std::map<int, std::string> names;
    // Lines of the trigger's Comment that StarDraft did not write (or cannot show as a value): they stay as they are.
    std::vector<std::string> other;
    // The entries of the tables that a value can point at: these three, "sprites", "sfxdata" and "portdata".
    std::map<std::string, int> counts;
    DatTable* table(const std::string& dat) { return dat == "units" ? &units : dat == "weapons" ? &weapons : dat == "flingy" ? &flingy : nullptr; }
    const DatTable* table(const std::string& dat) const { return const_cast<TableEdits*>(this)->table(dat); }
};

// The mod's tables with no changes. `map`: the map's unit settings (Map data), which the game puts into the tables before the
// triggers run: they are the values that a change starts from.
bool loadTableEdits(const GameData& data, const UnitSettings* map, TableEdits& out, std::string& error);
// The command's name for a field ("health" for Hit Points); "" for a field that it does not have.
std::string tableEditStat(const std::string& dat, const std::string& field);

// The Comment's text for the changes ("" when there are none), and the changes of such a text in `out` (which
// loadTableEdits made). A line that is not one that tableEditsText writes goes to `other`.
std::string tableEditsText(const TableEdits& t);
void readTableEditsText(const std::string& text, TableEdits& out);
// The sprites in such a text, for the map view: the units that have another sprite, and the flingy entries that have another
// one. The game makes the map's units before the triggers run and gives a unit another sprite only while its own is its
// flingy's, so a unit of a changed flingy keeps the sprite it has.
struct UnitSpriteEdits {
    std::map<uint16_t, uint16_t> units;
    std::set<int> flingy;
};
UnitSpriteEdits unitSpriteEdits(const std::string& text);
// The names in such a text, by unit; and a typed name as a line of the text can have it ("": none).
std::map<int, std::string> unitNameEdits(const std::string& text);
std::string unitNameText(const std::string& typed);
// The first line of that Comment.
extern const char* const kTableEditsMark;

// The text in the map ("" for none), and a new text into it: one undo step. Without a text the trigger goes, unless it has
// other actions. False: nothing changed.
std::string mapTableEdits(const Editor& ed);
bool setMapTableEdits(Editor& ed, const std::string& text);

// The names that the mod has for the entries of a table ("units", "weapons", "flingy", "sprites", "sfxdata", "portdata"), by id;
// "" for an entry with no name.
std::vector<std::string> tableEntryNames(const GameData& data, const std::string& dat);

}  // namespace cmbw
}  // namespace stardraft
