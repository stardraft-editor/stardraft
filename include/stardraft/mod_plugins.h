#pragma once

// The plugins of Samase in a mod (stardraft/game_mod.h): aise (AI script commands), mtl (settings, timers, upgrades, .dat
// files in maps) and aice (iscript as text), by Neive, Apache License 2.0. A mod loads the ones that its file samase\plugins
// names, one path on a line, from the .dll files beside it. The .dll files are in third_party/samase-plugins, built from the
// sources that its licence.txt names. docs/spec/game-mods.md SCR-33 to SCR-43.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "stardraft/game_mod.h"

namespace stardraft::mod_plugins {

struct Plugin {
    const char* id;       // "aise": the file is samase/aise.dll
    const char* title;    // what the user sees
    const char* source;   // where it is from
};
const std::vector<Plugin>& known();
const Plugin* find(const std::string& id);

// The lines of the mod's plugin list, as they are (none: no list).
std::vector<std::string> list(const GameMod& mod);
bool has(const GameMod& mod, const std::string& id);
// Adds a plugin: its file, its line in the list, its licence, and what it cannot start without: mtl a settings file, aice
// scripts\iscript.txt with the scripts of `iscript` (the mod's or the game's iscript.bin). A file that is there stays, but
// not the .dll.
bool add(const GameMod& mod, const std::string& id, const Bytes& dll, const Bytes& licence, const Bytes& iscript, std::string& error);
// Takes the plugin's line out of the list and removes its .dll. Its settings and scripts stay.
bool remove(const GameMod& mod, const std::string& id, std::string& error);

// --- mtl's settings (samase\mtl.ini) ---
std::filesystem::path settingsFile(const GameMod& mod);
bool readText(const std::filesystem::path& file, std::string& out);  // false: not there or not readable
bool writeText(const std::filesystem::path& file, const std::string& text, std::string& error);

enum class SettingType { Number, Switch, Color, Text };
struct Setting {
    const char* section;
    const char* key;
    SettingType type;
    const char* group;
    const char* name;
    const char* hint;  // what the game has with no value, or the form of the value
};
// The settings with one value each. The rest (upgrades, auras, tooltips, remaps) is text in the file.
const std::vector<Setting>& settings();

// A value in an .ini text; the last one counts, as in mtl. set keeps every other line; nullopt takes the value out.
std::optional<std::string> value(const std::string& ini, const std::string& section, const std::string& key);
std::string withValue(const std::string& ini, const std::string& section, const std::string& key, const std::optional<std::string>& value);

// The settings as sections with their lines, for the ones that can be there more than once (upgrades, auras, tooltips, sound numbers).
struct SettingLine {
    std::string key, value;
    int line = 0;  // from 0
};
struct SettingSection {
    std::string name;  // "upgrade.7.level.1"
    int line = 0;
    std::vector<SettingLine> lines;
};
std::vector<SettingSection> sections(const std::string& ini);
// Each change writes only its own lines: the rest, comments too, stays.
std::string withLineValue(const std::string& ini, int line, const std::string& value);
std::string withoutLine(const std::string& ini, int line);
std::string withNewLine(const std::string& ini, const SettingSection& in, const std::string& key, const std::string& value);  // after its last value
std::string withSectionName(const std::string& ini, const SettingSection& s, const std::string& name);
std::string withNewSection(const std::string& ini, const std::string& name, const std::vector<std::pair<std::string, std::string>>& values, int after = -1);  // after the values of the section at that line (-1: at the end)
std::string withoutSection(const std::string& ini, const SettingSection& s);  // its header and values; comments stay
std::string lineProblemOf(const std::string& section, const std::string& key, const std::string& value);  // (empty: none)

struct Problem {
    int line = 0;  // 1-based
    std::string text;
};
// What mtl stops the game for: a section, key or value that it does not know.
std::vector<Problem> checkSettings(const std::string& ini);
// The problem of one value (empty: none).
std::string valueProblem(const Setting& s, const std::string& value);

// mtl's light over the whole map ([lighting]), as the game has it from the start: the colors between which it goes, in
// `cycle` game frames there and back (0: the end color all the time). Glows and life bars have none of it.
struct Lighting {
    std::array<float, 3> start{1, 1, 1}, end{1, 1, 1};
    uint32_t cycle = 0;
    bool waits = false;  // it moves only while a death count is not 0 ("death"): the first color until then
    std::array<float, 3> at(uint32_t frame) const;
};
std::optional<Lighting> lighting(const std::string& ini);  // none: no such section, or settings that mtl does not take

// --- aice's scripts (scripts\iscript.txt) ---
std::filesystem::path scriptFile(const GameMod& mod, const std::string& name);  // scripts\<name>, in the mod's case of letters
std::filesystem::path iscriptFile(const GameMod& mod);
// iscript.bin as the text that aice reads. False: a command or a header that the text form does not have.
bool iscriptText(const Bytes& iscriptBin, std::string& out, std::string& error);

// --- .dat files in maps (mtl) ---
// The mod's .dat files that mtl takes from a map, with their paths in the map.
std::vector<std::pair<std::string, Bytes>> mapDatFiles(const GameMod& mod);

// Why the game would not start with the mod's plugins: a missing .dll, a problem in the settings, no iscript.txt.
std::vector<std::string> problems(const GameMod& mod);

}  // namespace stardraft::mod_plugins
