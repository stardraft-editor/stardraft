#pragma once

// The plugins of Samase in a mod (stardraft/game_mod.h): aise (AI script commands), mtl (settings, timers, upgrades, .dat
// files in maps) and aice (iscript as text), by Neive, Apache License 2.0. A mod loads the ones that its file samase\plugins
// names, one path on a line, from the .dll files beside it. The .dll files are in third_party/samase-plugins, built from the
// sources that its licence.txt names. docs/spec/game-mods.md SCR-33 to SCR-43.

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <map>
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
std::string withoutLineAndEmpty(const std::string& ini, int line);  // the line, and its section when it has nothing more then
std::string withLine(const std::string& ini, int line, const std::string& key, const std::string& value);
std::string withoutLine(const std::string& ini, int line);
std::string withTuplePart(const std::string& value, size_t part, const std::string& now);  // "(16, 252, 24)": one of its parts; the same text when it has no such part
std::string withNewLine(const std::string& ini, const SettingSection& in, const std::string& key, const std::string& value);  // after its last value
std::string withSectionName(const std::string& ini, const SettingSection& s, const std::string& name);
std::string withNewSection(const std::string& ini, const std::string& name, const std::vector<std::pair<std::string, std::string>>& values, int after = -1);  // after the values of the section at that line (-1: at the end)
std::string withoutSection(const std::string& ini, const SettingSection& s);  // its header and values; comments stay
std::string lineProblemOf(const std::string& section, const std::string& key, const std::string& value);  // (empty: none)

// --- Unit effects ([upgrade.N.level.M]) ---
// A section gives its units values: at level 0 always, or while the player has the upgrade N at a level. One effect with a value for each
// level is in as many sections; those are one card. Sections that only look alike (the same level twice, other units) stay apart.
struct EffectCard {
    int upgrade = 0;
    std::vector<size_t> at;  // its sections (their places in the list), from the lowest level
};
bool effectName(const std::string& section, int& upgrade, int& level);  // "upgrade.7.level.1"; false: another section
std::vector<EffectCard> effectCards(const std::vector<SettingSection>& all);  // in the order of their first sections
// The levels of its upgrade at which a section counts. mtl takes the highest level up to the player's that has the unit, for each set of
// states, so a section ends where a higher one with one of its units starts.
struct EffectLevels {
    bool always = false;  // from level 0, with no end
    int from = 0;
    int to = -1;  // the last one (-1: no end)
};
EffectLevels effectLevels(const std::vector<SettingSection>& all, size_t at);
std::set<int> upgradesIn(const std::vector<SettingSection>& all);  // the ones that values, conditions and tooltips read: "upgrade(player, 7)"
// The units of an effect that "set_unit_id" cannot change: mtl stops the game when the new unit has another size. `fits`: a unit, or a group
// of units (229 to 232), and the new one.
std::vector<std::pair<int, int>> wrongUnitChanges(const SettingSection& s, const std::function<bool(int unit, int into)>& fits);
// A mission's settings take the place of all levels of an upgrade: `mission` with the mod's levels, when it has none of its own.
std::string withUpgradeOf(const std::string& mod, const std::string& mission, int upgrade);

// A condition or a number of mtl (`hitpoints < 40 && !burrowed`) as its parts, each with its place in the text: an editor changes
// a part by the text of that part, and the rest stays byte for byte.
struct ExprPart {
    enum class Kind {
        Group,    // parts joined by && or || (`word`)
        Flag,     // a yes or no word (`word`; its values are in `parts`), also as "word == false"
        Compare,  // two numbers (`parts`) with a comparison (`word`)
        Number,   // `number`
        Word,     // a number that the game has (`word`; its values are in `parts`)
        Text,     // the rest: a calculation, or a form that has no other kind
        // Only in aice's scripts (stardraft/iscript.h):
        Default,  // a condition or a number (`parts`), and what counts when the unit that it names is gone
        Sum,      // a word and what is added to it or taken from it (`parts`), with + or - (`word`)
    };
    Kind kind = Kind::Text;
    size_t from = 0, to = 0;         // with its ( ) and its !
    size_t wordFrom = 0, wordTo = 0;  // Flag, Word: the word with its values; Compare: the comparison
    bool negated = false;            // Group, Flag, Compare: a condition that must not be there
    std::string word;
    long long number = 0;
    std::vector<ExprPart> parts;
    std::string of(const std::string& text) const { return text.substr(from, to - from); }
};
// None: mtl cannot read the text as a condition (as a number).
std::optional<ExprPart> conditionParts(const std::string& text);
std::optional<ExprPart> numberParts(const std::string& text);
// The changes. `group`, `part`: parts of the same text. `term`: a condition with no && or || of its own.
std::string withPart(const std::string& text, const ExprPart& part, const std::string& now);
std::string withPartWord(const std::string& text, const ExprPart& part, const std::string& now);  // (a comparison's operator)
std::string withTerm(const std::string& text, const ExprPart& group, const std::string& term);    // after the last part of the group (of what is no group: && and the term)
std::string withoutTerm(const std::string& text, const ExprPart& group, size_t part);
std::string withJoin(const std::string& text, const ExprPart& group, bool all);                   // && (all) or || between all its parts
std::string withNegated(const std::string& text, const ExprPart& part, bool negated);
std::string withAlternative(const std::string& text, const ExprPart& part, const std::string& term, bool all);  // ( part && term ), or with ||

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

// --- The settings of one mission (samase\mtl_map.ini in the folder of its map) ---
// mtl reads them at the start of the map, on top of the mod's own. A key takes the place of the mod's, but [lighting] takes the place of
// the whole section, an upgrade that of all its levels, and auras, timed units and bunkers are added to the mod's.
std::string missionSettingsName(const std::string& map);  // of "campaign\terran\terran01\staredit\scenario.chk"
// The mission's value counts: some keys are only read at the start of the game, and some only when the mod has them too.
bool missionTakes(const std::string& mod, const std::string& section, const std::string& key);
struct MissionValue {
    std::optional<std::string> value;  // the one that the game takes (none: its default)
    bool own = false;                  // the mission sets it; false: it is the mod's
};
// `mod`, `mission`: the texts of the two files.
MissionValue missionValue(const std::string& mod, const std::string& mission, const std::string& section, const std::string& key);
// nullopt: the mod's value again (a section with nothing left goes).
std::string withMissionValue(const std::string& mod, const std::string& mission, const std::string& section, const std::string& key, const std::optional<std::string>& value);
// The mission's text and after it the mod's upgrades, tooltips, sounds and messages that count in the mission, to change them there with the
// functions above: missionOf takes out again what is still the mod's. A changed one stays: it is the mission's from then on.
struct MissionText {
    std::string text;
    int own = 0;  // the first line that is the mod's
    std::vector<std::string> blocks;
    std::string mission;
    std::map<int, int> place;  // of the lines of these sections and rows: their order in the lists. What takes the place of one of the mod's is where that was.
};
MissionText missionText(const std::string& mod, const std::string& mission);
std::string missionOf(const MissionText& was, const std::string& now);
// What a mission sets. An upgrade is one change (its key is empty), and so are an aura and a tooltip.
struct MissionChange {
    std::string section, key;
    std::optional<std::string> was, now;  // the mod's value, and the mission's
    int line = 0;                         // in the mission's text, from 0
};
std::vector<MissionChange> missionChanges(const std::string& mod, const std::string& mission);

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
