#pragma once

// The game's files with a mod's on top (stardraft/game_mod.h), for a map that is made for the mod: its units, also the
// new ones past the game's 228, with the names, sizes and graphics that they have in the mod.
//
// A file of the mod takes the place of the game's file with that path. Two kinds are read another way:
//   arr\*.dat              code that reads the game's own format gets that format (DatTable::classicBytes); `table` gives
//                          the mod's whole table, with the new entries. A file that does not load: the game's, and a note
//   rez\stat_txt.json      its unit names go on top of the game's
// Graphics: Remastered draws from .anim files. The mod's HD or HD2 file of an image shows in both of these qualities, and
// its SD\mainSD.anim in Standard definition. The game does not draw a .grp of the mod, so StarDraft does not.

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "stardraft/game_data.h"
#include "stardraft/mod_plugins.h"

namespace stardraft {
class DatTable;
}

namespace stardraft::mod_data {

// `out` becomes the game's data `base` with the files of the mod in `folder` on top. `base` must stay open and outlive it.
// Called again for the same `out`: the mod's files are read again (GameData::generation changes).
bool open(GameData& out, const GameData& base, const std::filesystem::path& folder, std::string& error);

// The mod's folder of such a data; empty: another kind.
std::filesystem::path folderOf(const GameData& data);
// What of the mod could not be used (a damaged .dat file), a line for each.
std::vector<std::string> notes(const GameData& data);
// The mod's table ("units"), or the game's where the mod has none; nullptr for another kind of data or an unknown name.
std::shared_ptr<const DatTable> table(const GameData& data, const std::string& name);

// mtl's lighting of the map (none: the mod has none).
std::optional<mod_plugins::Lighting> lighting(const GameData& data);
// The mod has the plugin mtl.
bool hasLighting(const GameData& data);
// The mod's mtl.ini changed: its lighting is read again, and nothing else of the mod (from the thread that calls `lighting`).
void readLighting(const GameData& data);

// The units that Samase's extended files keep for "none" and random units: [228, 261).
constexpr int kFirstNewUnit = 261;

}  // namespace stardraft::mod_data
