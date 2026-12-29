#include "stardraft/ai_script.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <map>
#include <set>

#include "stardraft/game_data.h"

namespace stardraft::aiscript {

namespace {

uint32_t get16(const Bytes& b, size_t at) { return at + 2 <= b.size() ? uint32_t(b[at] | b[at + 1] << 8) : 0; }
uint32_t get32(const Bytes& b, size_t at) {
    return at + 4 <= b.size() ? uint32_t(b[at]) | uint32_t(b[at + 1]) << 8 | uint32_t(b[at + 2]) << 16 | uint32_t(b[at + 3]) << 24 : 0;
}
void put16(Bytes& b, uint32_t v) { b.push_back(uint8_t(v)), b.push_back(uint8_t(v >> 8)); }
void put32(Bytes& b, uint32_t v) { put16(b, v & 0xFFFF), put16(b, v >> 16); }
void set32(Bytes& b, size_t at, uint32_t v) {
    for (int i = 0; i < 4; ++i) b[at + size_t(i)] = uint8_t(v >> (8 * i));
}

size_t paramSize(Param p) {
    switch (p) {
    case Param::Choice:
    case Param::Byte:
    case Param::Compare:
    case Param::Then:
    case Param::Player:
    case Param::Priority:
    case Param::Order:
    case Param::Percent: return 1;
    case Param::Place:
    case Param::Dword: return 4;
    case Param::Players:
    case Param::Text: return 0;  // (its length)
    default: return 2;
    }
}
uint32_t paramMax(Param p) {
    if (p == Param::Players) {
        uint32_t all = 0;
        for (const auto& [n, words] : playerGroups()) all |= 1u << n;
        return all;
    }
    switch (paramSize(p)) {
    case 1: return p == Param::Compare ? 1 : p == Param::Then ? 2 : 0xFF;
    case 2: return 0xFFFF;
    default: return 0xFFFFFFFF;
    }
}

const Bytes kNoMore;
const Bytes& moreOf(const Command& c, size_t k) { return k < c.more.size() ? c.more[k] : kNoMore; }

// A value (not a Text) as the file has it.
void putArg(Bytes& out, Param p, uint32_t v, const Bytes& more) {
    if (hasMore(p, v, more)) {
        if (p == Param::IdleOptions) out.insert(out.end(), more.begin(), more.end()), put16(out, v);
        else put16(out, v), out.insert(out.end(), more.begin(), more.end());
    } else if (p == Param::Players) {
        const size_t from = out.size();
        for (const auto& [n, words] : playerGroups())
            if (v & 1u << n) out.push_back(uint8_t(n | 0x80));  // (0x80: one more follows)
        if (out.size() == from) out.push_back(13);
        else out.back() &= 0x7F;
    } else if (paramSize(p) == 1) out.push_back(uint8_t(v));
    else if (paramSize(p) == 2) put16(out, v);
    else put32(out, v);
}
void putTexts(Bytes& out, const CommandInfo& ci, const std::string& text, size_t k) {
    const std::string s = textPart(text, k, textCount(ci));
    out.insert(out.end(), s.begin(), s.end()), out.push_back(0);
}
bool hasBlock(const CommandInfo& ci) {
    return std::any_of(ci.params.begin(), ci.params.end(), [](const ParamInfo& p) { return p.type == Param::Block; });
}
size_t commandSize(const CommandInfo& ci, const Command& c) {
    size_t n = 1, texts = 0;
    for (size_t k = 0; k < ci.params.size(); ++k) {
        const Param p = ci.params[k].type;
        if (p == Param::Text) n += textPart(c.text, texts++, textCount(ci)).size() + 1;
        else if (p == Param::Players) n += std::max<size_t>(1, size_t(std::popcount(k < c.args.size() ? c.args[k] : 0)));
        else n += paramSize(p) + (hasMore(p, k < c.args.size() ? c.args[k] : 0, moreOf(c, k)) ? moreOf(c, k).size() : 0);
    }
    return n;
}
// In a long file: the command's jumps are u32 (aise reads these commands itself, and it replaces the game's goto).
bool wideJump(const CommandInfo& ci) { return ci.op == 0x00 || *ci.plugin; }

// Goes over the conditions of idle_orders (aise src/idle_orders.rs, parse_flags) from p to the options after them.
// each(self, word, the data's place and end); a self part's own options have kind 0.
template <class F>
bool walkIdle(const Bytes& f, size_t& p, F&& each) {
    bool self = false;
    for (;;) {
        if (p + 2 > f.size()) return false;
        const uint32_t w = get16(f, p);
        const uint32_t kind = (w & 0x2F00) >> 8, low = w & 0xFF;
        if (kind == 0 && !self) return true;
        p += 2;
        const size_t from = p;
        switch (kind) {
        case 0: break;
        case 1:
        case 2:
        case 5:
        case 7: break;
        case 3:
            if ((low & 0xF) > 3 || low >> 4 > 5) return false;
            p += 4;
            break;
        case 4:
            if (self || low) return false;
            self = true;
            continue;
        case 6:
        case 8: p += 4; break;
        case 9:
            p += 5;
            do
                if (p >= f.size()) return false;
            while (f[p++] & 0x80);
            break;
        case 10: p += 1; break;
        default: return false;
        }
        if (p > f.size()) return false;
        each(self, uint16_t(w), from, p);
        if (kind == 0) self = false;
    }
}

std::string idText(uint32_t v) {
    std::string s;
    for (int i = 0; i < 4; ++i) s += char(v >> (8 * i));
    return s;
}
uint32_t idValue(const std::string& s) {
    uint32_t v = 0;
    for (size_t i = 0; i < 4 && i < s.size(); ++i) v |= uint32_t(uint8_t(s[i])) << (8 * i);
    return v;
}

using P = Param;

std::vector<CommandInfo> makeCommands() {
    std::vector<CommandInfo> c;
    auto add = [&](uint8_t op, const char* name, const char* group, const char* sentence, std::vector<ParamInfo> params, const char* help,
                   bool ends = false, bool loc = false) {
        CommandInfo i;
        i.op = op, i.name = name, i.group = group, i.sentence = sentence, i.params = std::move(params), i.help = help, i.endsFlow = ends, i.location = loc;
        c.push_back(std::move(i));
    };
    const char* F = "Flow";
    const char* T = "Town";
    const char* B = "Build and research";
    const char* A = "Attack";
    const char* D = "Defense";
    const char* L = "At the location";
    const char* O = "Other";
    add(0x00, "goto", F, "Go to {block}", {{P::Block, "block"}}, "Go on with the block.", true);
    add(0x01, "notowns_jump", F, "If it has no {unit}, go to {block}", {{P::Unit, "unit"}, {P::Block, "block"}}, "Go to the block when the AI has no unit of that type.");
    add(0x02, "wait", F, "Wait {time}", {{P::Frames, "time"}}, "Wait. The time is in game frames. At Fastest speed, 1 second is about 23.81 frames.");
    add(0x03, "start_town", T, "Start the town", {}, "Start the town management (workers, buildings). Run the script with Run AI script at location, with a location over the computer's base: the town's center is the location's.");
    add(0x04, "start_areatown", T, "Start the area town", {}, "Start the town management for an area town.");
    add(0x05, "expand", T, "Expand {number}, with {block}", {{P::Byte, "number"}, {P::Block, "block"}}, "Run the block for expansion number N.");
    add(0x06, "build", B, "Build {count} {building}, priority {priority}", {{P::Byte, "count"}, {P::Building, "building"}, {P::Priority, "priority"}},
        "Add a request to the town: have that count in all. The request stays, so the town builds a unit again when one dies. The script goes on immediately.");
    add(0x07, "upgrade", B, "Upgrade {upgrade} to level {level}, priority {priority}", {{P::Byte, "level"}, {P::Upgrade, "upgrade"}, {P::Priority, "priority"}},
        "Research the upgrade up to the level.");
    add(0x08, "tech", B, "Research {tech}, priority {priority}", {{P::Tech, "tech"}, {P::Priority, "priority"}}, "Research the technology.");
    add(0x09, "wait_build", B, "Wait for {count} {building}", {{P::Byte, "count"}, {P::Building, "building"}}, "Wait until the town has that count, finished.");
    add(0x0A, "wait_buildstart", B, "Wait for {count} {unit} started", {{P::Byte, "count"}, {P::Unit, "unit"}}, "Wait until the town has that count, started or finished.");
    add(0x0B, "attack_clear", A, "Clear the attack group", {}, "Clear the attack data.");
    add(0x0C, "attack_add", A, "Add {count} {unit} to the attack", {{P::Byte, "count"}, {P::Military, "unit"}}, "Add units to the attack group (at most 64 in one attack).");
    add(0x0D, "attack_prepare", A, "Prepare the attack", {}, "Train and gather the attack group, then attack. The script goes on immediately. Not in the first 16 frames of the game.");
    add(0x0E, "attack_do", A, "Attack", {}, "Train and gather the attack group, then attack. The script waits until the group attacks.");
    add(0x0F, "wait_secure", D, "Wait for a defense unit", {}, "Wait for a unit from the defense build lists.");
    add(0x10, "capt_expand", T, "Defend the regions around the base", {}, "Mark the regions around the base for defense.");
    add(0x11, "build_bunkers", D, "Build Bunkers", {}, "Build up to 3 Bunkers around the base.");
    add(0x12, "wait_bunkers", D, "Wait for the Bunkers", {}, "Wait for build_bunkers.");
    const char* sides[4] = {"_gg", "_ag", "_ga", "_aa"};
    const char* sideText[4] = {"ground attacks on ground", "air attacks on ground", "ground attacks on air", "air attacks on air"};
    static std::string names[12], sentences[12], helps[12];
    for (int k = 0; k < 4; ++k) {
        names[k] = std::string("defensebuild") + sides[k], sentences[k] = std::string("Defense against ") + sideText[k] + ": build {count} {unit}";
        names[4 + k] = std::string("defenseuse") + sides[k], sentences[4 + k] = std::string("Defense against ") + sideText[k] + ": use {count} {unit}";
        names[8 + k] = std::string("defenseclear") + sides[k], sentences[8 + k] = std::string("Clear the defense against ") + sideText[k];
        helps[k] = "The units to train for this defense.";
        helps[4 + k] = "The units to send to this defense.";
        helps[8 + k] = "Clear this defense list.";
    }
    for (int k = 0; k < 4; ++k) add(uint8_t(0x13 + k), names[k].c_str(), D, sentences[k].c_str(), {{P::Byte, "count"}, {P::Military, "unit"}}, helps[k].c_str());
    for (int k = 0; k < 4; ++k) add(uint8_t(0x17 + k), names[4 + k].c_str(), D, sentences[4 + k].c_str(), {{P::Byte, "count"}, {P::Military, "unit"}}, helps[4 + k].c_str());
    for (int k = 0; k < 4; ++k) add(uint8_t(0x1B + k), names[8 + k].c_str(), D, sentences[8 + k].c_str(), {}, helps[8 + k].c_str());
    add(0x1F, "send_suicide", A, "Send all units to attack ({kind})", {{P::Byte, "kind"}}, "Send all units to attack: 0 strategic, 1 random.");
    add(0x20, "player_enemy", L, "Players at the location become enemies", {}, "The players in the location become enemies.", false, true);
    add(0x21, "player_ally", L, "Players at the location become allies", {}, "The players in the location become allies.", false, true);
    add(0x22, "default_min", D, "Default defense force {number}", {{P::Byte, "number"}}, "The default force for defended regions.");
    add(0x23, "defaultbuild_off", B, "Stop the default build", {}, "Turn off default_build.");
    add(0x24, "stop", F, "Stop", {}, "End this thread.", true);
    add(0x25, "switch_rescue", O, "Become rescuable", {}, "The AI becomes a rescuable, passive player.");
    add(0x26, "move_dt", L, "Move the Dark Templar to the location", {}, "Move all Dark Templar to the location.", false, true);
    add(0x27, "debug", F, "Show {text}, then go to {block}", {{P::Block, "block"}, {P::Text, "text"}}, "Show the text, then go on with the block.", true);
    add(0x28, "fatal_error", O, "Stop the game with an error", {}, "Stops the game: \"Illegal AI script executed\".");
    add(0x29, "enter_bunker", L, "Units at the location enter Bunkers", {}, "The infantry in the location enter Bunkers.", false, true);
    add(0x2A, "value_area", L, "Defend the location's region", {}, "Defend the region of the location.", false, true);
    add(0x2B, "transports_off", T, "Stop managing transports", {}, "Do not manage transports.");
    add(0x2C, "check_transports", T, "Manage transports", {}, "Manage transports (their count from define_max).");
    add(0x2D, "nuke_rate", A, "Launch a nuke every {minutes} minutes", {{P::Byte, "minutes"}}, "Launch a nuke every N minutes.");
    add(0x2E, "max_force", D, "Max force {number} for each defended region", {{P::Word, "number"}}, "The largest force for a defended region.");
    add(0x2F, "clear_combatdata", A, "Clear the combat data", {}, "Clear the combat data.");
    add(0x30, "random_jump", F, "With chance {chance}/256, go to {block}", {{P::Percent, "chance"}, {P::Block, "block"}}, "Go to the block with a chance of N in 256.");
    add(0x31, "time_jump", F, "After {minutes} minutes, go to {block}", {{P::Byte, "minutes"}, {P::Block, "block"}}, "Go to the block when N game minutes have passed.");
    add(0x32, "farms_notiming", T, "Supply buildings at the cap only", {}, "Build supply buildings only at the supply cap.");
    add(0x33, "farms_timing", T, "Supply buildings in time", {}, "Build supply buildings before the supply cap.");
    add(0x34, "build_turrets", D, "Build Missile Turrets", {}, "Build up to 6 Missile Turrets around the base.");
    add(0x35, "wait_turrets", D, "Wait for the Missile Turrets", {}, "Wait for build_turrets.");
    add(0x36, "default_build", B, "Default build", {}, "Train the race's units when rich and idle.");
    add(0x37, "harass_factor", A, "Harass factor {number}", {{P::Word, "number"}}, "Scale the attacks by the enemy's strength.");
    add(0x38, "start_campaign", T, "Start the campaign AI", {}, "Start the campaign AI.");
    add(0x39, "race_jump", F, "Enemy Terran: {terran}, Zerg: {zerg}, Protoss: {protoss}", {{P::Block, "terran"}, {P::Block, "zerg"}, {P::Block, "protoss"}},
        "Go to a block by the enemy's race.", true);
    add(0x3A, "region_size", F, "If the town has fewer than {number} × 32 regions, go to {block}", {{P::Byte, "number"}, {P::Block, "block"}},
        "Go to the block when the town is small.");
    add(0x3B, "get_oldpeons", T, "Take {count} workers from the main base", {{P::Byte, "count"}}, "Move workers from the main base to this town.");
    add(0x3C, "groundmap_jump", F, "If the enemy is reachable by ground, go to {block}", {{P::Block, "block"}}, "Go to the block when the enemy can be reached by ground.");
    add(0x3D, "place_guard", D, "Guard with {unit} at place {place}", {{P::Unit, "unit"}, {P::Byte, "place"}}, "Guard: 0 the town center, 1 the mineral line, 2 and up a geyser.");
    add(0x3E, "wait_force", B, "Train and wait for {count} {unit}", {{P::Byte, "count"}, {P::Military, "unit"}}, "Train until the AI has that count, and wait.");
    add(0x3F, "guard_resources", D, "Guard the resources with {unit}", {{P::Military, "unit"}}, "Guard the resource places.");
    add(0x40, "call", F, "Run {block} and come back", {{P::Block, "block"}}, "Run the block until return, then go on here. The game has one return place for all threads and players: another call replaces it.");
    add(0x41, "return", F, "Return", {}, "Go back to after the call.", true);
    add(0x42, "eval_harass", A, "Attack; if stronger, go to {block}", {{P::Block, "block"}}, "Start an attack. Go to the block when it is stronger.");
    add(0x43, "creep", D, "Tower placement {number}", {{P::Byte, "number"}}, "The placement of towers (the game uses 3 or 4).");
    add(0x44, "panic", T, "When minerals get low, expand with {block}", {{P::Block, "block"}}, "Expand with the block when the minerals get low.");
    add(0x45, "player_need", B, "Need {count} {building}", {{P::Byte, "count"}, {P::Building, "building"}}, "Build again in this town when it has fewer.");
    add(0x46, "do_morph", B, "Train {unit} up to {count}", {{P::Byte, "count"}, {P::Military, "unit"}}, "Train when the AI has fewer than N.");
    add(0x47, "wait_upgrades", B, "Wait for the upgrades to start", {}, "Wait until the upgrade requests have started.");
    add(0x48, "multirun", F, "Also run {block}", {{P::Block, "block"}}, "Start a new thread at the block. This one goes on too. The game has room for about 100 threads.");
    add(0x49, "rush", F, "If rush {kind} is seen, go to {block}", {{P::Byte, "kind"}, {P::Block, "block"}}, "Go to the block when that rush combination is seen.");
    add(0x4A, "scout_with", O, "Scout with {unit}", {{P::Military, "unit"}}, "Not used by the game.");
    add(0x4B, "define_max", B, "At most {count} {unit}", {{P::Byte, "count"}, {P::Unit, "unit"}}, "The largest count of the unit that the AI makes.");
    add(0x4C, "train", B, "Train {count} {unit}", {{P::Byte, "count"}, {P::Military, "unit"}}, "Train until the AI has that count, and wait until they exist (finished or not). The building that trains them, and what it needs, must be there or built before it.");
    add(0x4D, "target_expansion", A, "Attack an expansion", {}, "Attack an expansion.");
    add(0x4E, "wait_train", B, "Wait for {count} {unit}", {{P::Byte, "count"}, {P::Unit, "unit"}}, "Wait until the AI has that count.");
    add(0x4F, "set_attacks", A, "Expansion attacks {number}", {{P::Byte, "number"}}, "The number of target_expansion attacks.");
    add(0x50, "set_gencmd", L, "Set the location as the patrol target", {}, "The location is the target of make_patrol.", false, true);
    add(0x51, "make_patrol", L, "Units at the location patrol", {}, "The units in the location patrol to the set_gencmd location.", false, true);
    add(0x52, "give_money", O, "Give money when low", {}, "Give 2000 minerals and gas when low (campaign).");
    add(0x53, "prep_down", A, "Add all {unit} but {keep} (at least {min}) to the attack", {{P::Byte, "keep"}, {P::Byte, "min"}, {P::Military, "unit"}},
        "Add all of the units but the number to keep to the attack, and train at least the minimum.");
    add(0x54, "resources_jump", F, "If it has {minerals} minerals and {gas} gas, go to {block}", {{P::Word, "minerals"}, {P::Word, "gas"}, {P::Block, "block"}},
        "Go to the block when the AI has the resources.");
    add(0x55, "enter_transport", L, "Units at the location board transports", {}, "The units in the location board transports.", false, true);
    add(0x56, "exit_transport", L, "Transports at the location unload", {}, "The transports in the location unload.", false, true);
    add(0x57, "sharedvision_on", O, "Get the vision of {player}", {{P::Player, "player"}}, "That player shares vision with the AI.");
    add(0x58, "sharedvision_off", O, "Stop the vision of {player}", {{P::Player, "player"}}, "That player stops sharing vision with the AI.");
    add(0x59, "nuke_location", L, "Nuke the location", {}, "Nuke the location.", false, true);
    add(0x5A, "harass_location", L, "Harass the location", {}, "Harass the location.", false, true);
    add(0x5B, "implode", D, "Implode", {}, "Change the region states (dead ends).");
    add(0x5C, "guard_all", D, "Guard all regions with units", {}, "Guard the regions that have the AI's units.");
    add(0x5D, "enemyowns_jump", F, "If the enemy has {unit}, go to {block}", {{P::Unit, "unit"}, {P::Block, "block"}}, "Go to the block when the enemy has the unit.");
    add(0x5E, "enemyresources_jump", F, "If the enemy has {minerals} minerals and {gas} gas, go to {block}",
        {{P::Word, "minerals"}, {P::Word, "gas"}, {P::Block, "block"}}, "Go to the block when the enemy has the resources.");
    add(0x5F, "if_dif", F, "If the difficulty is {compare} {number}, go to {block}", {{P::Compare, "compare"}, {P::Byte, "number"}, {P::Block, "block"}},
        "Go to the block by the AI difficulty.");
    add(0x60, "easy_attack", A, "On easy, add {count} {unit} to the attack", {{P::Byte, "count"}, {P::Military, "unit"}}, "attack_add at difficulty 0 only.");
    add(0x61, "kill_thread", F, "End the threads that let it", {}, "Stop every thread (all players) that ran Let other threads end this one. This thread goes on.");
    add(0x62, "killable", F, "Let other threads end this one", {}, "Other threads can end this thread.");
    add(0x63, "wait_finishattack", A, "Wait for the attack to end", {}, "Wait until the attack ends.");
    add(0x64, "quick_attack", A, "Quick attack", {}, "The attack starts within 5 seconds.");
    add(0x65, "junkyard_dog", L, "Units at the location wander", {}, "The units in the location junkyard-dog.", false, true);
    add(0x66, "fake_nuke", A, "Reset the nuke timer", {}, "Reset the nuke timer.");
    add(0x67, "disruption_web", L, "Disruption Web at the location", {}, "Cast Disruption Web at the location.", false, true);
    add(0x68, "recall_location", L, "Recall the units at the location", {}, "An Arbiter of the AI recalls the AI's units at the location to itself.", false, true);
    add(0x69, "set_randomseed", O, "Random seed {number}", {{P::Dword, "number"}}, "Set the random seed.");
    add(0x6A, "if_owned", F, "If it has {unit}, go to {block}", {{P::Unit, "unit"}, {P::Block, "block"}}, "Go to the block when the AI has the unit (also unfinished).");
    add(0x6B, "create_nuke", A, "Make a nuke", {}, "Put a nuke in a free silo (campaign).");
    add(0x6C, "create_unit", O, "Make {unit} at ({x}, {y})", {{P::Unit, "unit"}, {P::Word, "x"}, {P::Word, "y"}}, "Make a unit at a pixel position (campaign).");
    add(0x6D, "nuke_pos", A, "Nuke ({x}, {y})", {{P::Word, "x"}, {P::Word, "y"}}, "Nuke a pixel position (campaign).");
    add(0x6E, "help_iftrouble", D, "Ask allies for help", {}, "Ask the allies for help when attacked.");
    add(0x6F, "allies_watch", T, "Expand at resource area {area} with {block}", {{P::Byte, "area"}, {P::Block, "block"}},
        "Expand at that resource area (below 9: a start location).");
    add(0x70, "try_townpoint", T, "If exactly {count} expansions, go to {block}", {{P::Byte, "count"}, {P::Block, "block"}}, "Go to the block when the AI has exactly that number of expansions.");

    // The aise plugin's (github.com/neivv/aise 2.42.1, src/aiscript.rs). Not here: the ones that do nothing in Remastered
    // (player_jump, remove_creep, ping, unit_name, lift_land), and those that a newer one replaces (0x8A, 0x96, 0xA3).
    const char* V = "aise: values and banks";
    const char* U = "aise: units";
    const char* W = "aise: towns";
    const char* S = "aise: flow and game";
    const auto more = [&](uint8_t op, const char* name, const char* group, const char* sentence, std::vector<ParamInfo> params, const char* help) {
        add(op, name, group, sentence, std::move(params), help);
        c.back().plugin = "aise";
    };
    // (the modes: what a compare does, then what a change does. aise's bytes: 0x40 wait, 0x80 call)
#define SD_AISE_IF "0=if at least|1=if at most|10=if exactly|64=wait until at least|65=wait until at most|74=wait until exactly|128=call if at least|129=call if at most|138=call if exactly"
    static const char* const test = SD_AISE_IF;
    static const char* const change = SD_AISE_IF "|7=set to|8=add|9=subtract|11=set to a random number below";
    static const char* const setOnly = SD_AISE_IF "|7=set to";
#undef SD_AISE_IF
    static const char* const town = "255=this town|#";
    static const char* const onOff = "0=off|1=on";
    more(0x98, "bank_data", V, "Bank value {label} in {category}: {mode} {amount}, {block}",
         {{P::Choice, "mode", change}, {P::Dword, "amount"}, {P::Text, "category"}, {P::Text, "label"}, {P::Block, "block"}},
         "Compare or change a bank value. Save the bank keeps the values for the next game.");
    more(0x95, "load_bank", V, "Load the bank {file}", {{P::Text, "file"}},
         "Load the bank values from a file. In a multiplayer game, each player has a separate file. Different values drop players from the game.");
    more(0x94, "save_bank", V, "Save the bank as {file}", {{P::Text, "file"}}, "Save the bank values to a file in Documents\\StarCraft\\save.");
    more(0x74, "deaths", V, "Deaths of {players}, {units}: {mode} {amount}, {block}",
         {{P::Players, "players"}, {P::Choice, "mode", change}, {P::Dword, "amount"}, {P::Units, "units"}, {P::Block, "block"}},
         "Compare or change deaths. Map triggers use the same counters.");
    more(0x7E, "kills_command", V, "Kills by {players} of {victims}, {units}: {mode} {amount}, {block}",
         {{P::Players, "players"}, {P::Players, "victims"}, {P::Choice, "mode", change}, {P::Dword, "amount"}, {P::Units, "units"}, {P::Block, "block"}},
         "Compare or change the aise kill counters for each pair of players.");
    more(0xA0, "bw_kills", V, "Kills of {players}, {units}: {mode} {amount}, {block}",
         {{P::Players, "players"}, {P::Choice, "mode", change}, {P::Dword, "amount"}, {P::Units, "units"}, {P::Block, "block"}}, "Compare or change the game kill counters.");
    more(0x86, "resources", V, "{resource} of {players}: {mode} {amount}, {block}",
         {{P::Players, "players"}, {P::Choice, "mode", change}, {P::Choice, "resource", "0=Minerals|1=Gas|2=Minerals and gas"}, {P::Dword, "amount"}, {P::Block, "block"}},
         "Compare or change minerals and gas.");
    more(0x84, "supply", V, "Supply of {players} ({kind}, {race}, {units}): {mode} {amount}, {block}",
         {{P::Players, "players"}, {P::Choice, "mode", change}, {P::Word, "amount"}, {P::Choice, "kind", "0=provided|1=used|2=maximum|3=in units"}, {P::Units, "units"},
          {P::Choice, "race", "0=Zerg|1=Terran|2=Protoss|16=all races|17=the race with the most"}, {P::Block, "block"}},
         "Compare supply, or change the maximum supply. The unit list applies only to the supply in units.");
    more(0x85, "time", V, "Game time: {mode} {amount} {unit}, {block}",
         {{P::Choice, "mode", test}, {P::Dword, "amount"}, {P::Choice, "unit", "0=frames|1=game minutes"}, {P::Block, "block"}}, "Compare the time since the game started.");
    more(0x80, "upgrade_jump", V, "{upgrade} of {players}: level {mode} {level}, {block}",
         {{P::Players, "players"}, {P::Choice, "mode", change}, {P::Upgrade, "upgrade"}, {P::Byte, "level"}, {P::Block, "block"}}, "Compare or change an upgrade level.");
    more(0x81, "tech_jump", V, "{tech} of {players}: {mode} {level}, {block}",
         {{P::Players, "players"}, {P::Choice, "mode", change}, {P::Tech, "tech"}, {P::Byte, "level"}, {P::Block, "block"}}, "Compare or change the research state of a technology: 1 is researched, 0 is not.");
    more(0x92, "tech_avail", V, "{tech} is available for {players}: {mode} {level}, {block}",
         {{P::Players, "players"}, {P::Choice, "mode", change}, {P::Tech, "tech"}, {P::Byte, "level"}, {P::Block, "block"}}, "Compare or change the availability of a technology: 1 is available, 0 is not.");
    more(0x8E, "unit_avail", V, "{unit} is available for {players}: {mode} {state}, {block}",
         {{P::Players, "players"}, {P::Choice, "mode", setOnly}, {P::Choice, "state", onOff}, {P::Unit, "unit"}, {P::Block, "block"}}, "Compare or change the availability of a unit.");
    more(0x7B, "bring_jump", U, "{players} brings {units} to {place} (and {radius} pixels around): {mode} {amount}, {block}",
         {{P::Players, "players"}, {P::Choice, "mode", test}, {P::Dword, "amount"}, {P::Units, "units"}, {P::Place, "place"}, {P::Word, "radius"}, {P::Block, "block"}},
         "Compare the number of units at a place.");
    more(0x73, "issue_order", U, "Order {order} to {count} {units} at {place} (and {radius} pixels around), target {target} (and {target_radius} pixels around), {target_units}, {options}",
         {{P::Order, "order"}, {P::Word, "count"}, {P::Units, "units"}, {P::Place, "place"}, {P::Word, "radius"}, {P::Place, "target"}, {P::Word, "target_radius"}, {P::Units, "target_units"},
          {P::Choice16, "options", "0=at the point|1=at enemies|2=at its own units|4=at allies|7=at each unit|8=at one unit|9=at one enemy|#"}},
         "Give an order from orders.dat to units of the script player.");
    more(0x75, "idle_orders", U, "Idle order {order}, every {rate} frames, {count} at a time: {units}, within {radius} pixels of {target_units}, priority {priority}, {options}",
         {{P::Order, "order"}, {P::Word, "rate"}, {P::Word, "count"}, {P::Units, "units"}, {P::Word, "radius"}, {P::Units, "target_units"}, {P::Byte, "priority"},
          {P::IdleOptions, "options",
           "0=at enemies|1=not at enemies|2=at enemies and its own units|3=at its own units|4=at enemies and allies|5=at allies|16=at enemies, cloaked ones too|32=at enemies in combat|64=at enemies when it dies|"
           "16384=remove this idle order|#"}},
         "AI units use this order, such as a spell, when a target is near. Remove the order to stop it.");
    more(0x8F, "load_bunkers", U, "Load {count} {units} into each of {bunkers} {bunker} at {place} (and {radius} pixels around), priority {priority}",
         {{P::Place, "place"}, {P::Word, "radius"}, {P::Units, "units"}, {P::Byte, "count"}, {P::Units, "bunker"}, {P::Byte, "bunkers"}, {P::Priority, "priority"}},
         "Keep units in the bunkers at a place.");
    more(0x89, "guard", U, "Guard {place} with {count} {unit}, rebuilt {deaths} times, priority {priority}",
         {{P::Unit, "unit"}, {P::Place, "place"}, {P::Byte, "count"}, {P::Choice, "deaths", "255=any number of|#"}, {P::Priority, "priority"}}, "Keep guards at a place. The AI replaces dead guards.");
    more(0x9D, "defense", U, "Defense, {kind}: {count} {unit}, {from} units against {against} units",
         {{P::Word, "count"}, {P::Unit, "unit"}, {P::Choice, "kind", "0=build|1=use"}, {P::Choice, "from", "0=ground|1=air"}, {P::Choice, "against", "0=ground|1=air"}},
         "Set the game defense lists in one command. Units above 255 are allowed.");
    more(0x83, "attack_rand", U, "Add {low} to {high} {unit} to the attack", {{P::Byte, "low"}, {P::Byte, "high"}, {P::Unit, "unit"}}, "attack_add with a random count.");
    more(0x9C, "replace_requests", U, "Replace {first} with {second}", {{P::Unit, "first"}, {P::Unit, "second"}}, "All later requests for the first unit build the second unit.");
    more(0x8D, "base_layout", W, "Base layout, {mode}: {count} {unit} at {place} (and {radius} pixels around), town {town}, priority {priority}",
         {{P::Unit, "unit"}, {P::Choice, "mode", "0=set|1=remove"}, {P::Place, "place"}, {P::Word, "radius"}, {P::Byte, "count"}, {P::Choice, "town", town}, {P::Priority, "priority"}},
         "Set the place for town buildings of this type.");
    more(0xA1, "build_at", W, "The town builds {units} at {place}, {options}", {{P::Units, "units"}, {P::Place, "place"}, {P::Dword, "options"}},
         "Set the exact place for a town building. Options: 0, or 2147483648 to remove the place.");
    more(0x9A, "queue", W, "Queue {count} {unit} in {factory}, {scope}, town {town}, at {place} (and {radius} pixels around), priority {priority}",
         {{P::Byte, "count"}, {P::Unit, "unit"}, {P::Unit, "factory"}, {P::Choice, "town", town}, {P::Choice, "scope", "0=in the town|1=anywhere"}, {P::Place, "place"}, {P::Word, "radius"},
          {P::Priority, "priority"}},
         "Train units in selected buildings.");
    more(0x87, "set_id", W, "This town is town {number}", {{P::Byte, "number"}}, "Set the town number for the other town commands. 255 is not allowed.");
    more(0x88, "remove_build", W, "Remove {count} {units} from the requests of town {town}", {{P::Byte, "count"}, {P::Units, "units"}, {P::Choice, "town", town}}, "Remove build requests.");
    more(0x9E, "max_build", W, "Limit town {town} to {count} {unit}", {{P::Choice, "town", town}, {P::Unit, "unit"}, {P::Word, "count"}}, "Limit a building in one town.");
    more(0x78, "max_workers", W, "Limit this town to {count} workers", {{P::Choice, "count", "255=the usual number of|#"}}, "Limit the workers of the script town.");
    more(0x71, "attack_to", S, "Attack: gather at {place}, then go to {target}", {{P::Place, "place"}, {P::Place, "target"}}, "attack_prepare with selected places.");
    more(0x9F, "attack_to_deaths", S, "Attack: gather at x {x_unit} {x_player}, y {y_unit} {y_player}, go to x {tx_unit} {tx_player}, y {ty_unit} {ty_player}",
         {{P::Unit, "x_unit"}, {P::Word, "x_player"}, {P::Unit, "y_unit"}, {P::Word, "y_player"}, {P::Unit, "tx_unit"}, {P::Word, "tx_player"}, {P::Unit, "ty_unit"}, {P::Word, "ty_player"}},
         "attack_to with places from death counters. Each number uses a unit and a player (0 is Player 1).");
    more(0x72, "attack_timeout", S, "End attacks after {frames} frames", {{P::Dword, "frames"}}, "The attack units are free after this time.");
    more(0x76, "if_attacking", S, "If the AI attacks, go to {block}", {{P::Block, "block"}}, "Go to the block during an attack.");
    more(0x8C, "attacking", S, "The AI {mode}, {block}",
         {{P::Choice, "mode", "1=if it attacks|0=if it does not attack|65=waits until it attacks|64=waits while it attacks|129=call if it attacks|128=call if it does not attack"}, {P::Block, "block"}},
         "Check for an active attack.");
    more(0x79, "under_attack", S, "Defend: {mode}", {{P::Choice, "mode", "0=never|1=as the game|2=always"}}, "Set when the AI acts as under attack.");
    more(0x7A, "aicontrol", S, "AI setting: {setting}",
         {{P::Choice, "setting",
           "0=wait for resources|1=do not wait for resources|2=build gas|3=do not build gas|4=attack back|5=do not attack back|6=attack disabled units|7=do not attack disabled units|"
           "8=attack spellcasters first|9=do not attack spellcasters first|10=attack units with acid spores first|11=do not attack units with acid spores first|12=attack Carriers first|13=do not attack Carriers first"}},
         "Change an AI setting. The target priority settings affect all players.");
    more(0x77, "unstart_campaign", S, "End the campaign AI", {}, "Undo start_campaign.");
    more(0x7C, "create_script", S, "Start a script at {block} for {player}, at {place} (and {radius} pixels around), town {town}, resource area {area}",
         {{P::Block, "block"}, {P::Choice, "player", "255=this player|0=Player 1|1=Player 2|2=Player 3|3=Player 4|4=Player 5|5=Player 6|6=Player 7|7=Player 8"}, {P::Place, "place"}, {P::Word, "radius"},
          {P::Choice, "town", "255=this town|0=none"}, {P::Choice, "area", "255=this one|#"}},
         "Start a thread for this or another player.");
    more(0x82, "random_call", S, "With chance {chance}/256, run {block} and return", {{P::Percent, "chance"}, {P::Block, "block"}}, "call with a chance of N in 256.");
    more(0x7F, "wait_rand", S, "Wait {low} to {high} frames", {{P::Dword, "low"}, {P::Dword, "high"}}, "Wait a random time.");
    more(0x91, "reveal_area", S, "Show {place} (and {radius} pixels around) to {players} for {time} frames, {kind}",
         {{P::Players, "players"}, {P::Place, "place"}, {P::Word, "radius"}, {P::Word, "time"}, {P::Choice, "kind", "0=as explored|1=as seen"}}, "Reveal a map area.");
    more(0x8B, "print", S, "Show text {text}", {{P::Text, "text"}}, "Show text on the screen.");
    more(0xA2, "debug_name", S, "Name this thread {text}", {{P::Text, "text"}}, "Set the thread name in aise messages.");
    more(0x9B, "aise_debug", S, "Debug: {text}", {{P::Text, "text"}}, "An aise debug command.");
    more(0xA4, "autosave", S, "Save the game as {file}, keep {count}", {{P::Text, "file"}, {P::Byte, "count"}}, "Save a single-player game. Above this count, the oldest file is deleted.");
    return c;
}
// The commands of aise that commands() leaves out: they do nothing in Remastered, or a newer one replaces them. A mod's file
// can have them, so they read, show and go back into the file.
std::vector<CommandInfo> makeOldCommands() {
    std::vector<CommandInfo> c;
    const auto add = [&](uint8_t op, const char* name, const char* sentence, std::vector<ParamInfo> params, const char* help) {
        CommandInfo i;
        i.op = op, i.name = name, i.group = "aise: old", i.sentence = sentence, i.params = std::move(params), i.help = help, i.plugin = "aise";
        c.push_back(std::move(i));
    };
    static const char* const change = "0=if at least|1=if at most|10=if exactly|64=wait until at least|65=wait until at most|74=wait until exactly|128=call if at least|"
                                      "129=call if at most|138=call if exactly|7=set to|8=add|9=subtract|11=set to a random number below";
    static const char* const town = "255=this town|#";
    const char* nothing = "This command does nothing in Remastered.";
    add(0x7D, "player_jump", "If the player name is {name}, go to {block}", {{P::Text, "name"}, {P::Block, "block"}}, nothing);
    add(0x8A, "base_layout_old", "Base layout, {mode}: {count} {unit} at {place} (and {radius} pixels around), town {town}",
        {{P::Unit, "unit"}, {P::Choice, "mode", "0=set|1=remove"}, {P::Place, "place"}, {P::Word, "radius"}, {P::Byte, "count"}, {P::Choice, "town", town}},
        "An older base_layout, with no priority.");
    add(0x90, "ping", "Ping the minimap at ({x}, {y}), color {color}", {{P::Word, "x"}, {P::Word, "y"}, {P::Byte, "color"}}, nothing);
    add(0x93, "remove_creep", "Remove the creep at {place} (and {radius} pixels around)", {{P::Place, "place"}, {P::Word, "radius"}}, nothing);
    add(0x96, "bank_data_old", "Bank value {label} in {category}: {mode} {amount}, {block}",
        {{P::Choice, "mode", change}, {P::Text, "category"}, {P::Text, "label"}, {P::Dword, "amount"}, {P::Block, "block"}}, "An older bank_data.");
    add(0x97, "unit_name", "Name {unit} of {players} at {place} (and {radius} pixels around) {text}, {mode}",
        {{P::Players, "players"}, {P::Unit, "unit"}, {P::Place, "place"}, {P::Word, "radius"}, {P::Text, "text"}, {P::Byte, "mode"}}, nothing);
    add(0x99, "lift_land", "Lift {count} {unit} at {place} (and {radius} pixels around) and land at {target} (and {target_radius} pixels around), town {town}, new town {target_town}, below {hp}% hit points return",
        {{P::Unit, "unit"}, {P::Byte, "count"}, {P::Place, "place"}, {P::Word, "radius"}, {P::Place, "target"}, {P::Word, "target_radius"}, {P::Choice, "town", town},
         {P::Choice, "target_town", town}, {P::Byte, "hp"}},
        nothing);
    add(0xA3, "command_a3", "Command A3 with {block}", {{P::Block, "block"}}, "aise reads this command and does nothing with it.");
    return c;
}
const std::vector<CommandInfo>& oldCommands() {
    static const std::vector<CommandInfo> c = makeOldCommands();
    return c;
}

// (one command in a file)
struct Raw {
    Command cmd;
    std::vector<uint32_t> targets;  // the block parameters' file offsets, in order
    size_t size = 0;
};

// (the form of a file, and in a long one the end of the gotos at its start)
struct Form {
    bool isLong = false;
    size_t gotos = 4;
    explicit Form(const Bytes& f) : isLong(hasLongJumps(f)) {
        if (isLong)
            while (gotos + 5 <= f.size() && f[gotos] == 0x00) gotos += 5;
    }
    // Where a jump to t goes: past the gotos at the start.
    uint32_t follow(const Bytes& f, uint32_t t) const {
        for (int n = 0; n < 16 && isLong && t >= 4 && t < gotos && (t - 4) % 5 == 0; ++n) t = get32(f, t + 1);
        return t;
    }
};

bool readAt(const Bytes& f, const Form& form, size_t at, Raw& out) {
    if (at >= f.size()) return false;
    const CommandInfo* ci = command(f[at]);
    if (!ci) return false;
    out = {};
    out.cmd.op = f[at];
    size_t p = at + 1, texts = 0;
    for (const ParamInfo& pi : ci->params) {
        if (pi.type == Param::Players) {
            uint32_t set = 0;
            do {
                if (p >= f.size() || (f[p] & 0x7F) > 31 || !(paramMax(pi.type) & 1u << (f[p] & 0x7F))) return false;
                set |= 1u << (f[p] & 0x7F);
            } while (f[p++] & 0x80);
            out.cmd.args.push_back(set);
            continue;
        }
        if (pi.type == Param::Text) {
            const size_t s = p;
            while (p < f.size() && f[p]) ++p;
            if (p >= f.size()) return false;
            if (texts++) out.cmd.text += '\n';
            out.cmd.text.append(f.begin() + std::ptrdiff_t(s), f.begin() + std::ptrdiff_t(p));
            ++p;
            out.cmd.args.push_back(0);
            continue;
        }
        const size_t k = out.cmd.args.size();
        const auto more = [&](size_t from, size_t to) {
            if (from != to) out.cmd.more.resize(k + 1), out.cmd.more[k].assign(f.begin() + std::ptrdiff_t(from), f.begin() + std::ptrdiff_t(to));
        };
        if (pi.type == Param::IdleOptions) {
            const size_t from = p;
            if (!walkIdle(f, p, [](bool, uint16_t, size_t, size_t) {})) return false;
            more(from, p);
        }
        const size_t n = pi.type == Param::Block && form.isLong && wideJump(*ci) ? 4 : paramSize(pi.type);
        if (p + n > f.size()) return false;
        uint32_t v = n == 1 ? f[p] : n == 2 ? get16(f, p) : get32(f, p);
        p += n;
        if (pi.type == Param::Units && v >= 0x1000) {
            const size_t bytes = 2 * (v & 0xFF);
            if (v <= kUnitList || p + bytes > f.size()) return false;
            more(p, p + bytes);
            p += bytes;
        }
        if (pi.type == Param::Block) v = form.follow(f, v);
        if (pi.type == Param::Block) out.targets.push_back(v);
        out.cmd.args.push_back(v);
    }
    out.size = p - at;
    return true;
}

// Reads the commands that a script reaches from `start`, into `at` by their offsets (the ones there are done).
bool readFrom(const Bytes& f, const Form& form, const std::string& id, uint32_t start, std::map<uint32_t, Raw>& at, std::set<uint32_t>* labels, std::string& err) {
    std::vector<uint32_t> todo{start};
    while (!todo.empty()) {
        uint32_t p = todo.back();
        todo.pop_back();
        while (!at.count(p)) {
            Raw r;
            if (!readAt(f, form, p, r)) return err = id + ": an unknown command at " + std::to_string(p), false;
            for (uint32_t t : r.targets) {
                if (t >= f.size()) return err = id + ": a jump out of the file at " + std::to_string(p), false;
                if (labels) labels->insert(t);
                todo.push_back(t);
            }
            const bool ends = command(r.cmd.op)->endsFlow;
            const uint32_t next = p + uint32_t(r.size);
            at[p] = std::move(r);
            if (ends) break;
            p = next;
        }
    }
    return true;
}

}  // namespace

bool hasLongJumps(const Bytes& file) { return get32(file, 0) > kReach; }

bool hasMore(Param p, uint32_t v, const Bytes& more) { return p == Param::Units ? v > kUnitList : p == Param::IdleOptions && !more.empty(); }
std::vector<uint32_t> unitList(uint32_t v, const Bytes& more) {
    if (v <= kUnitList) return {v};
    std::vector<uint32_t> out;
    for (size_t at = 0; at + 2 <= more.size(); at += 2) out.push_back(get16(more, at));
    return out;
}
uint32_t unitListValue(const std::vector<uint32_t>& units, Bytes& more) {
    more.clear();
    if (units.empty()) return 229;  // (any unit)
    if (units.size() == 1) return units[0];
    const size_t n = std::min<size_t>(units.size(), 0xFF);
    for (size_t i = 0; i < n; ++i) put16(more, units[i]);
    return kUnitList + uint32_t(n);
}
bool idleConditions(const Bytes& more, std::vector<IdleCondition>& out, uint32_t& selfOptions) {
    out.clear(), selfOptions = 0;
    Bytes f = more;
    put16(f, 0);
    size_t p = 0;
    const bool ok = walkIdle(f, p, [&](bool self, uint16_t w, size_t from, size_t to) {
        if ((w & 0x2F00) == 0) selfOptions = w;
        else out.push_back({self, w, Bytes(f.begin() + std::ptrdiff_t(from), f.begin() + std::ptrdiff_t(to))});
    });
    return ok && p == more.size();
}
Bytes idleBytes(const std::vector<IdleCondition>& conditions, uint32_t selfOptions) {
    Bytes out;
    const auto put = [&](const IdleCondition& c) { put16(out, c.word), out.insert(out.end(), c.data.begin(), c.data.end()); };
    bool self = selfOptions != 0;
    for (const IdleCondition& c : conditions)
        if (c.self) self = true;
        else put(c);
    if (!self) return out;
    put16(out, 0x0400);
    for (const IdleCondition& c : conditions)
        if (c.self) put(c);
    put16(out, selfOptions);
    return out;
}
std::string valueText(Param p, uint32_t v, const Bytes& more) {
    if (!hasMore(p, v, more)) return std::to_string(v);
    std::string t;
    if (p == Param::Units) {
        const std::vector<uint32_t> units = unitList(v, more);
        for (size_t i = 0; i < units.size(); ++i) t += (i ? "," : "") + std::to_string(units[i]);
        return units.size() == 1 ? t + "," : t;
    }
    t = std::to_string(v) + ":";
    for (uint8_t b : more) t += "0123456789abcdef"[b >> 4], t += "0123456789abcdef"[b & 15];
    return t;
}
bool valueFrom(Param p, const std::string& text, uint32_t& v, Bytes& more) {
    more.clear();
    const auto number = [](const std::string& s, uint32_t& n) {
        if (s.empty() || s.size() > 10 || s.find_first_not_of("0123456789") != std::string::npos) return false;
        const unsigned long long x = std::strtoull(s.c_str(), nullptr, 10);
        return n = uint32_t(x), x <= 0xFFFFFFFFull;
    };
    if (p == Param::Units && text.find(',') != std::string::npos) {
        size_t count = 0;
        for (size_t from = 0; from < text.size(); ++count) {
            const size_t end = std::min(text.find(',', from), text.size());
            uint32_t one = 0;
            if (!number(text.substr(from, end - from), one) || one > 0xFFFF) return false;
            put16(more, one);
            from = end + 1;
        }
        return v = kUnitList + uint32_t(count), count >= 1 && count <= 0xFF;
    }
    if (const size_t colon = text.find(':'); p == Param::IdleOptions && colon != std::string::npos) {
        const auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
        if ((text.size() - colon) % 2 != 1) return false;
        for (size_t i = colon + 1; i + 1 < text.size(); i += 2) {
            const int a = digit(text[i]), b = digit(text[i + 1]);
            if (a < 0 || b < 0) return false;
            more.push_back(uint8_t(a << 4 | b));
        }
        return number(text.substr(0, colon), v);
    }
    return number(text, v);
}

const std::vector<CommandInfo>& commands() {
    static const std::vector<CommandInfo> c = makeCommands();
    return c;
}
const CommandInfo* command(uint8_t op) {
    static const std::vector<const CommandInfo*> at = [] {
        std::vector<const CommandInfo*> t(256, nullptr);
        for (const CommandInfo& c : commands()) t[c.op] = &c;
        for (const CommandInfo& c : oldCommands()) t[c.op] = &c;
        return t;
    }();
    return at[op];
}
const std::vector<std::pair<uint8_t, const char*>>& playerGroups() {
    static const std::vector<std::pair<uint8_t, const char*>> g = {
        {0, "Player 1"}, {1, "Player 2"},       {2, "Player 3"}, {3, "Player 4"}, {4, "Player 5"},     {5, "Player 6"}, {6, "Player 7"}, {7, "Player 8"}, {8, "Player 9"}, {9, "Player 10"},
        {10, "Player 11"}, {11, "Player 12"}, {13, "this player"}, {14, "enemies"}, {15, "allies"}, {17, "all players"}, {18, "Force 1"},  {19, "Force 2"},  {20, "Force 3"},  {21, "Force 4"}};
    return g;
}
std::vector<std::pair<uint32_t, std::string>> choices(const ParamInfo& p, bool* typed) {
    std::vector<std::pair<uint32_t, std::string>> out;
    if (typed) *typed = false;
    std::string_view s = p.options ? p.options : "";
    while (!s.empty()) {
        const std::string_view one = s.substr(0, s.find('|'));
        if (one == "#") {
            if (typed) *typed = true;
        } else out.push_back({uint32_t(std::strtoul(std::string(one).c_str(), nullptr, 10)), std::string(one.substr(one.find('=') + 1))});
        s.remove_prefix(std::min(s.size(), one.size() + 1));
    }
    return out;
}
size_t textCount(const CommandInfo& ci) {
    return size_t(std::count_if(ci.params.begin(), ci.params.end(), [](const ParamInfo& p) { return p.type == Param::Text; }));
}
std::string textPart(const std::string& text, size_t k, size_t count) {
    if (count < 2) return text;
    size_t from = 0;
    for (; k; --k) {
        const size_t nl = text.find('\n', from);
        if (nl == std::string::npos) return {};
        from = nl + 1;
    }
    return text.substr(from, text.find('\n', from) - from);
}
bool usesBlock(const CommandInfo& ci, const std::vector<uint32_t>& args) {
    if (!*ci.plugin) return true;
    for (size_t k = 0; k < ci.params.size() && k < args.size(); ++k)
        if (std::string_view(ci.params[k].name) == "mode") return !((args[k] & 0x1F) >= 7 && (args[k] & 0x1F) != 10) && !(args[k] & 0x40);
    return true;
}
const CommandInfo* commandByName(std::string_view name) {
    for (const std::vector<CommandInfo>* l : {&commands(), &oldCommands()})
        for (const CommandInfo& c : *l)
            if (name == c.name) return &c;
    return nullptr;
}

std::vector<Entry> readEntries(const Bytes& ai, const Bytes* bw) {
    std::vector<Entry> out;
    std::map<std::string, uint32_t> bwAt;
    if (bw && bw->size() >= 4)
        for (size_t at = get32(*bw, 0); at + 8 <= bw->size(); at += 8) {
            const uint32_t id = get32(*bw, at);
            if (!id) break;
            bwAt[idText(id)] = get32(*bw, at + 4);
        }
    if (ai.size() < 4) return out;
    for (size_t at = get32(ai, 0); at + 16 <= ai.size(); at += 16) {
        const uint32_t id = get32(ai, at);
        if (!id) break;
        Entry e;
        e.id = idText(id), e.offset = get32(ai, at + 4), e.nameString = get32(ai, at + 8), e.flags = get32(ai, at + 12);
        if (e.offset == 0)
            if (const auto it = bwAt.find(e.id); it != bwAt.end()) e.offset = it->second, e.bw = true;
        out.push_back(std::move(e));
    }
    return out;
}

std::vector<Entry> gameEntries(const GameData& data) {
    Bytes ai, bw, tbl;
    std::string err;
    if (!data.readFile("scripts\\aiscript.bin", ai, err)) return {};
    const bool haveBw = data.readFile("scripts\\bwscript.bin", bw, err);
    std::vector<Entry> out = readEntries(ai, haveBw ? &bw : nullptr);
    if (!data.readFile("rez\\stat_txt.tbl", tbl, err)) tbl.clear();
    nameEntries(out, tbl);
    return out;
}

void nameEntries(std::vector<Entry>& out, const Bytes& tbl) {
    if (tbl.size() >= 2) {
        const size_t n = get16(tbl, 0);
        for (Entry& e : out) {
            if (e.nameString < 1 || e.nameString > n) continue;
            size_t at = get16(tbl, 2 * e.nameString), end = at;
            while (end < tbl.size() && tbl[end]) ++end;
            if (at < tbl.size()) e.name.assign(tbl.begin() + std::ptrdiff_t(at), tbl.begin() + std::ptrdiff_t(end));
        }
    }
    for (Entry& e : out)
        if (e.name.empty()) e.name = e.id;
}

bool decode(const Bytes& f, const Entry& e, Script& out, std::string& err) {
    out = {};
    out.id = e.id, out.name = e.name, out.flags = e.flags;
    if (e.offset == 0 || e.offset >= f.size()) return err = e.id + ": no code", false;
    std::map<uint32_t, Raw> at;  // (each command reached, by its offset)
    std::set<uint32_t> labels{e.offset};
    if (!readFrom(f, Form(f), e.id, e.offset, at, &labels, err)) return false;
    // (blocks: from each label (and each place after a flow end) to the next one; a block that runs into the next
    // gets a goto to it)
    std::vector<uint32_t> starts;
    std::map<uint32_t, size_t> blockAt;
    {
        uint32_t expect = 0xFFFFFFFF;
        for (const auto& [p, r] : at) {
            if (labels.count(p) || p != expect) starts.push_back(p);
            expect = command(r.cmd.op)->endsFlow ? 0xFFFFFFFF : p + uint32_t(r.size);
        }
    }
    // (the start first, then by offset)
    std::stable_partition(starts.begin(), starts.end(), [&](uint32_t s) { return s == e.offset; });
    for (size_t i = 0; i < starts.size(); ++i) blockAt[starts[i]] = i;
    out.blocks.resize(starts.size());
    for (size_t i = 0; i < starts.size(); ++i) {
        Block& b = out.blocks[i];
        b.label = i == 0 ? "start" : "block " + std::to_string(i);
        uint32_t p = starts[i];
        for (;;) {
            const Raw& r = at.at(p);
            Command c = r.cmd;
            const CommandInfo* ci = command(c.op);
            for (size_t k = 0; k < ci->params.size(); ++k)
                if (ci->params[k].type == Param::Block) c.args[k] = uint32_t(blockAt.at(c.args[k]));
            b.commands.push_back(std::move(c));
            if (ci->endsFlow) break;
            p += uint32_t(r.size);
            if (const auto it = blockAt.find(p); it != blockAt.end()) {
                if (it->second != i + 1) b.commands.push_back({0x00, {uint32_t(it->second)}, {}});
                break;
            }
        }
    }
    return true;
}

bool decodeGame(const GameData& data, const Entry& e, Script& out, std::string& err) {
    Bytes f;
    if (!data.readFile(e.bw ? "scripts\\bwscript.bin" : "scripts\\aiscript.bin", f, err)) return false;
    return decode(f, e, out, err);
}

size_t codeSize(const Script& s) {
    size_t n = 0;
    for (const Block& b : s.blocks)
        for (const Command& c : b.commands) {
            const CommandInfo* ci = command(c.op);
            n += ci ? commandSize(*ci, c) : 1;
        }
    return n;
}

namespace {
// (the options after the conditions must be the end of them, and the conditions must read)
bool idleReadable(uint32_t options, const Bytes& more) {
    std::vector<IdleCondition> c;
    uint32_t self = 0;
    return !(options & 0x2F00) && idleConditions(more, c, self);
}
}  // namespace

std::vector<std::string> check(const std::vector<Script>& scripts) {
    std::vector<std::string> out;
    std::set<std::string> ids;
    for (const Script& s : scripts) {
        const std::string who = s.id.empty() ? std::string("(no id)") : s.id;
        if (s.id.size() != 4) out.push_back(who + ": the id must have 4 characters");
        else if (std::any_of(s.id.begin(), s.id.end(), [](char c) { return c < 32 || c > 126; })) out.push_back(who + ": the id must be letters, digits or signs");
        else if (!ids.insert(s.id).second) out.push_back(who + ": two scripts have this id");
        if (s.blocks.empty()) out.push_back(who + ": the script has no blocks");
        std::set<std::string> labels;
        for (const Block& b : s.blocks)
            if (!labels.insert(b.label).second) out.push_back(who + ": two blocks are named \"" + b.label + "\"");
        for (const Block& b : s.blocks)
            for (const Command& c : b.commands) {
                const CommandInfo* ci = command(c.op);
                if (!ci) {
                    out.push_back(who + ": block \"" + b.label + "\": unknown command " + std::to_string(c.op));
                    continue;
                }
                if (c.args.size() != ci->params.size()) {
                    out.push_back(who + ": block \"" + b.label + "\": " + ci->name + " has the wrong number of values");
                    continue;
                }
                for (size_t k = 0; k < ci->params.size(); ++k) {
                    const Param p = ci->params[k].type;
                    if (p == Param::Block && c.args[k] >= s.blocks.size()) out.push_back(who + ": block \"" + b.label + "\": " + ci->name + " goes to no block");
                    else if (const Bytes& more = moreOf(c, k); (p == Param::Units && (c.args[k] >= 0x1000 && (c.args[k] <= kUnitList || more.size() != 2 * (c.args[k] & 0xFF)))) ||
                                                               (p == Param::IdleOptions && !idleReadable(c.args[k], more)))
                        out.push_back(who + ": block \"" + b.label + "\": " + ci->name + ": " + ci->params[k].name + " does not read");
                    else if (p != Param::Block && p != Param::Text && c.args[k] > paramMax(p))
                        out.push_back(who + ": block \"" + b.label + "\": " + ci->name + ": " + ci->params[k].name + " is too large (at most " +
                                      std::to_string(paramMax(p)) + ")");
                }
            }
    }
    return out;
}

std::vector<std::string> waitlessLoops(const Script& s) {
    // (a graph of the commands: each goes on to the next (when the flow does not end) and to its blocks. A wait is not
    // in it: a circle in it has no wait)
    auto waits = [](const Command& c) {
        if (c.op == 0x02) return !c.args.empty() && c.args[0] > 0;
        if (c.op == 0x0E || c.op == 0x4C) return true;  // (attack_do: waits until the group attacks; train: until the units are there)
        const CommandInfo* ci = command(c.op);
        if (!ci) return false;
        if (*ci->plugin)  // (aise: "wait until at least")
            for (size_t k = 0; k < ci->params.size() && k < c.args.size(); ++k)
                if (std::string_view(ci->params[k].name) == "mode" && hasBlock(*ci)) return (c.args[k] & 0xC0) == 0x40;
        return std::string_view(ci->name).rfind("wait_", 0) == 0;
    };
    const auto goes = [](const Command& c) {
        const CommandInfo* ci = command(c.op);
        return ci && c.op != 0xA3 && usesBlock(*ci, c.args);  // (0xA3: aise reads it and does nothing)
    };
    std::vector<size_t> first(s.blocks.size() + 1, 0);
    for (size_t b = 0; b < s.blocks.size(); ++b) first[b + 1] = first[b] + s.blocks[b].commands.size();
    const size_t n = first.back();
    std::vector<std::vector<size_t>> next(n);
    std::vector<char> skip(n, 0);
    // (from command `from`: a return can be reached with no wait on the way (the flow, the jumps; calls in it count as
    // coming back))
    auto returnsWithoutWait = [&](size_t from) {
        std::vector<char> seen(n, 0);
        std::vector<size_t> todo{from};
        while (!todo.empty()) {
            const size_t i = todo.back();
            todo.pop_back();
            if (i >= n || seen[i]) continue;
            seen[i] = 1;
            size_t b = 0;
            while (first[b + 1] <= i) ++b;
            const Command& c = s.blocks[b].commands[i - first[b]];
            if (waits(c)) continue;
            if (c.op == 0x41) return true;
            const CommandInfo* ci = command(c.op);
            if (!ci || !ci->endsFlow) todo.push_back(i + 1);
            if (ci && goes(c))
                for (size_t p = 0; p < ci->params.size() && p < c.args.size(); ++p)
                    if (ci->params[p].type == Param::Block && c.args[p] < s.blocks.size() && c.op != 0x40) todo.push_back(first[c.args[p]]);
        }
        return false;
    };
    std::vector<size_t> blockOf(n, 0);
    for (size_t b = 0; b < s.blocks.size(); ++b)
        for (size_t k = 0; k < s.blocks[b].commands.size(); ++k) {
            const size_t i = first[b] + k;
            const Command& c = s.blocks[b].commands[k];
            blockOf[i] = b;
            if (waits(c)) {
                skip[i] = 1;
                continue;
            }
            const CommandInfo* ci = command(c.op);
            // (the next command, in the next block too. A call: only when the part it runs can come back without a wait)
            if ((!ci || !ci->endsFlow) && i + 1 < n && (c.op != 0x40 || c.args.empty() || c.args[0] >= s.blocks.size() || returnsWithoutWait(first[c.args[0]])))
                next[i].push_back(i + 1);
            // (its blocks; an empty block: the next block's first command, as in the file)
            if (ci && goes(c))
                for (size_t p = 0; p < ci->params.size() && p < c.args.size(); ++p)
                    if (ci->params[p].type == Param::Block && c.args[p] < s.blocks.size() && first[c.args[p]] < n) next[i].push_back(first[c.args[p]]);
        }
    // (Tarjan: the strongly connected parts; a part of more than one command, or a command that goes to itself, is a circle)
    std::vector<int> index(n, -1), low(n, 0);
    std::vector<char> on(n, 0);
    std::vector<size_t> stack;
    int counter = 0;
    std::vector<std::string> out;
    std::vector<std::pair<size_t, size_t>> work;
    for (size_t root = 0; root < n; ++root) {
        if (skip[root] || index[root] >= 0) continue;
        work.push_back({root, 0});
        index[root] = low[root] = counter++, on[root] = 1, stack.push_back(root);
        while (!work.empty()) {
            auto& [v, e] = work.back();
            if (e < next[v].size()) {
                const size_t w = next[v][e++];
                if (skip[w]) continue;
                if (index[w] < 0) {
                    index[w] = low[w] = counter++, on[w] = 1, stack.push_back(w);
                    work.push_back({w, 0});
                } else if (on[w]) low[v] = std::min(low[v], index[w]);
                continue;
            }
            const size_t vv = v;
            work.pop_back();
            if (!work.empty()) low[work.back().first] = std::min(low[work.back().first], low[vv]);
            if (low[vv] != index[vv]) continue;
            std::vector<size_t> part;
            size_t w;
            do {
                w = stack.back();
                stack.pop_back();
                on[w] = 0;
                part.push_back(w);
            } while (w != vv);
            const bool self = part.size() == 1 && std::find(next[vv].begin(), next[vv].end(), vv) != next[vv].end();
            if (part.size() > 1 || self) {
                size_t b = blockOf[*std::min_element(part.begin(), part.end())];
                out.push_back(s.blocks[b].label);
            }
        }
    }
    return out;
}

namespace {
size_t baseCodeEnd(const Bytes& base) { return base.size() >= 4 ? std::min<size_t>(get32(base, 0), base.size()) : 4; }
}  // namespace

size_t spaceLeft(const Bytes& base, const std::vector<Script>& scripts, size_t limit) {
    size_t used = baseCodeEnd(base);
    for (const Script& s : scripts) used += codeSize(s);
    size_t left = used >= kReach ? 0 : kReach - used;
    if (limit) {  // (the file: the code, the header table (16 bytes a script, and the end mark))
        std::set<std::string> ids;
        for (const Entry& e : readEntries(base)) ids.insert(e.id);
        for (const Script& s : scripts) ids.insert(s.id);
        const size_t file = used + 16 * ids.size() + 4;
        left = std::min(left, file >= limit ? 0 : limit - file);
    }
    return left;
}

std::vector<ListingLine> listing(const Script& s) {
    std::vector<size_t> at(s.blocks.size());
    for (size_t bi = 0, p = 0; bi < s.blocks.size(); ++bi) {
        at[bi] = p;
        Script one;
        one.blocks.push_back(s.blocks[bi]);
        p += codeSize(one);
    }
    std::vector<ListingLine> out;
    size_t p = 0;
    for (size_t bi = 0; bi < s.blocks.size(); ++bi)
        for (const Command& c : s.blocks[bi].commands) {
            ListingLine l;
            l.offset = p, l.block = bi, l.command = &c;
            l.bytes.push_back(c.op);
            if (const CommandInfo* ci = command(c.op))
                for (size_t k = 0, texts = 0; k < ci->params.size(); ++k) {
                    const Param pt = ci->params[k].type;
                    const uint32_t a = k < c.args.size() ? c.args[k] : 0;
                    const uint32_t v = pt == Param::Block ? (a < at.size() ? uint32_t(at[a]) : 0) : a;
                    if (pt == Param::Text) putTexts(l.bytes, *ci, c.text, texts++);
                    else putArg(l.bytes, pt, v, moreOf(c, k));
                }
            p += l.bytes.size();
            out.push_back(std::move(l));
        }
    return out;
}

namespace {
// The code of a long file (hasLongJumps): the base's scripts that stay (`kept`), then the new ones. Each entry's new place.
bool buildLong(const Bytes& base, const std::vector<const Entry*>& kept, const std::vector<Script>& scripts, Bytes& out, std::vector<uint32_t>& keptAt, std::vector<uint32_t>& entry,
               std::string& err) {
    // (the commands in their order; `to`: the label of each of its jumps. A label is a place between two commands)
    struct Item {
        const Command* cmd;
        std::vector<uint32_t> to;
    };
    std::vector<Item> items;
    std::vector<size_t> labels;  // (the item that each label is before)
    std::map<uint32_t, Raw> at;
    {
        const Form form(base);
        for (const Entry* e : kept) {
            if (e->offset >= base.size()) return err = e->id + ": no code", false;
            if (!readFrom(base, form, e->id, e->offset, at, nullptr, err)) return false;
        }
    }
    static const Command go{0x00, {0}, {}, {}};
    std::map<uint32_t, uint32_t> labelAt;
    for (const auto& [p, r] : at) {
        const uint32_t l = uint32_t(labelAt.size());
        labelAt[p] = l;
    }
    labels.resize(labelAt.size());
    for (auto it = at.begin(); it != at.end(); ++it) {
        labels[labelAt.at(it->first)] = items.size();
        Item i{&it->second.cmd, {}};
        for (uint32_t t : it->second.targets) i.to.push_back(labelAt.at(t));
        items.push_back(std::move(i));
        // (the next command is not next in the file: a jump goes into the middle of a command)
        const uint32_t next = it->first + uint32_t(it->second.size);
        if (const auto after = std::next(it); !command(it->second.cmd.op)->endsFlow && (after == at.end() || after->first != next)) items.push_back({&go, {labelAt.at(next)}});
    }
    std::vector<uint32_t> start;  // (each new script's first label)
    for (const Script& s : scripts) {
        const uint32_t first = uint32_t(labels.size());
        start.push_back(first);
        for (const Block& b : s.blocks) {
            labels.push_back(items.size());
            for (const Command& c : b.commands) {
                Item i{&c, {}};
                const CommandInfo* ci = command(c.op);
                for (size_t k = 0; k < ci->params.size(); ++k)
                    if (ci->params[k].type == Param::Block) i.to.push_back(first + c.args[k]);
                items.push_back(std::move(i));
            }
        }
    }
    // (the places. A u16 jump to a far one goes through a goto at the start; more gotos move the code, so again until no
    // place gets far)
    std::vector<size_t> size, place(items.size() + 1);
    for (const Item& i : items) {
        const CommandInfo& ci = *command(i.cmd->op);
        size.push_back(commandSize(ci, *i.cmd) + (wideJump(ci) ? 2 * i.to.size() : 0));
    }
    std::vector<char> far(labels.size(), 0);
    size_t gotos = 0;
    for (bool again = true; again;) {
        again = false;
        place[0] = 4 + 5 * gotos;
        for (size_t i = 0; i < items.size(); ++i) place[i + 1] = place[i] + size[i];
        for (const Item& i : items)
            if (!wideJump(*command(i.cmd->op)))
                for (uint32_t l : i.to)
                    if (!far[l] && place[labels[l]] > kReach) far[l] = 1, ++gotos, again = true;
    }
    if (4 + 5 * gotos > kReach) return err = "the scripts are too large: the file has room for 13,106 far jumps of the game's commands", false;
    out.assign(4, 0);
    std::vector<uint32_t> through(labels.size(), 0);
    for (size_t l = 0; l < labels.size(); ++l)
        if (far[l]) through[l] = uint32_t(out.size()), out.push_back(0x00), put32(out, uint32_t(place[labels[l]]));
    for (const Item& i : items) {
        const CommandInfo& ci = *command(i.cmd->op);
        out.push_back(ci.op);
        for (size_t k = 0, texts = 0, jumps = 0; k < ci.params.size(); ++k) {
            const Param pt = ci.params[k].type;
            if (pt == Param::Text) putTexts(out, ci, i.cmd->text, texts++);
            else if (pt != Param::Block) putArg(out, pt, i.cmd->args[k], moreOf(*i.cmd, k));
            else {
                const uint32_t l = i.to[jumps++], to = uint32_t(place[labels[l]]);
                if (wideJump(ci)) put32(out, to);
                else put16(out, far[l] ? through[l] : to);
            }
        }
    }
    if (out.size() <= kReach) out.resize(kReach + 1, 0);  // (the header table's place says that the file is a long one)
    for (const Entry* e : kept) keptAt.push_back(uint32_t(place[labels[labelAt.at(e->offset)]]));
    for (uint32_t l : start) entry.push_back(uint32_t(place[labels[l]]));
    return true;
}
}  // namespace

bool build(const Bytes& base, const std::vector<Script>& scripts, Bytes& out, std::string& err, size_t limit, bool longJumps) {
    if (const auto problems = check(scripts); !problems.empty()) return err = problems.front(), false;
    const std::vector<Entry> baseEntries = readEntries(base);
    std::set<std::string> mine;
    for (const Script& s : scripts) mine.insert(s.id);
    if (hasLongJumps(base) && !longJumps) return err = "the file has long jumps", false;
    std::vector<uint32_t> longKept, longEntry;
    if (longJumps) {
        std::vector<const Entry*> kept;
        for (const Entry& e : baseEntries)
            if (e.offset && !mine.count(e.id)) kept.push_back(&e);
        if (!buildLong(base, kept, scripts, out, longKept, longEntry, err)) return false;
    }
    const size_t codeEnd = baseCodeEnd(base);
    if (!longJumps) {
        out.assign(base.begin(), base.begin() + std::ptrdiff_t(std::min(codeEnd, base.size())));
        if (out.size() < 4) out.assign(4, 0);
    }
    uint32_t nameString = 1;  // (new scripts: the name of the file's first script; only editors show it)
    if (!baseEntries.empty() && baseEntries.front().nameString) nameString = baseEntries.front().nameString;
    std::vector<uint32_t> entry = longEntry;
    entry.resize(scripts.size());
    for (size_t si = 0; si < scripts.size() && !longJumps; ++si) {
        const Script& s = scripts[si];
        std::vector<size_t> at(s.blocks.size());  // (each block's offset)
        size_t p = out.size();
        for (size_t bi = 0; bi < s.blocks.size(); ++bi) {
            at[bi] = p;
            Script one;
            one.blocks.push_back(s.blocks[bi]);
            p += codeSize(one);
        }
        if (p > kReach) return err = s.id + ": the scripts are too large: the file can have 65,535 bytes of code", false;
        entry[si] = uint32_t(at[0]);
        for (const Block& b : s.blocks)
            for (const Command& c : b.commands) {
                const CommandInfo* ci = command(c.op);
                out.push_back(c.op);
                for (size_t k = 0, texts = 0; k < ci->params.size(); ++k) {
                    const Param pt = ci->params[k].type;
                    const uint32_t v = pt == Param::Block ? uint32_t(at[c.args[k]]) : c.args[k];
                    if (pt == Param::Text) putTexts(out, *ci, c.text, texts++);
                    else putArg(out, pt, v, moreOf(c, k));
                }
            }
    }
    set32(out, 0, uint32_t(out.size()));
    size_t k = 0;
    for (const Entry& e : baseEntries) {
        if (mine.count(e.id)) continue;
        put32(out, idValue(e.id)), put32(out, longJumps && e.offset ? longKept[k++] : e.offset), put32(out, e.nameString), put32(out, e.flags);
    }
    for (size_t si = 0; si < scripts.size(); ++si) {
        uint32_t ns = nameString;
        for (const Entry& e : baseEntries)
            if (e.id == scripts[si].id) ns = e.nameString;
        put32(out, idValue(scripts[si].id)), put32(out, entry[si]), put32(out, ns), put32(out, scripts[si].flags);
    }
    put32(out, 0);
    if (limit && out.size() > limit)
        return err = "the scripts are " + std::to_string(out.size() - limit) + (out.size() - limit == 1 ? " byte" : " bytes") + " too large for the game's buffer", false;
    return true;
}

// --- Text ---------------------------------------------------------------------------------------------------

namespace {
std::string quote(const std::string& s) {
    std::string q = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') q += '\\', q += c;
        else if (c == '\n') q += "\\n";
        else q += c;
    }
    return q + "\"";
}
}  // namespace

std::string toText(const std::vector<Script>& scripts) {
    std::string t = "# StarDraft AI scripts 1\n";
    for (const Script& s : scripts) {
        t += "\nscript " + quote(s.id) + " flags " + std::to_string(s.flags) + " " + quote(s.name) + "\n";
        for (const Block& b : s.blocks) {
            t += "block " + quote(b.label) + "\n";
            for (const Command& c : b.commands) {
                const CommandInfo* ci = command(c.op);
                t += "  ";
                t += ci ? ci->name : ("op" + std::to_string(c.op)).c_str();
                if (ci)
                    for (size_t k = 0, texts = 0; k < ci->params.size() && k < c.args.size(); ++k) {
                        t += ' ';
                        if (ci->params[k].type == Param::Block) t += c.args[k] < s.blocks.size() ? quote(s.blocks[c.args[k]].label) : quote("");
                        else if (ci->params[k].type == Param::Text) t += quote(textPart(c.text, texts++, textCount(*ci)));
                        else t += valueText(ci->params[k].type, c.args[k], moreOf(c, k));
                    }
                t += '\n';
            }
        }
    }
    return t;
}

bool fromText(std::string_view text, std::vector<Script>& out, std::string& err) {
    out.clear();
    struct Tok {
        std::string s;
        bool quoted = false;
    };
    // (blocks are named before they are known: each script's jumps are resolved at its end)
    struct Pending {
        size_t block, cmd, arg;
        std::string label;
        int line;
    };
    std::vector<Pending> pending;
    auto finish = [&]() -> bool {
        if (out.empty()) return true;
        Script& s = out.back();
        for (const Pending& p : pending) {
            size_t i = 0;
            while (i < s.blocks.size() && s.blocks[i].label != p.label) ++i;
            if (i == s.blocks.size()) return err = "line " + std::to_string(p.line) + ": no block \"" + p.label + "\"", false;
            s.blocks[p.block].commands[p.cmd].args[p.arg] = uint32_t(i);
        }
        pending.clear();
        return true;
    };
    int lineNo = 0;
    size_t pos = 0;
    while (pos <= text.size()) {
        const size_t nl = text.find('\n', pos);
        std::string_view line = text.substr(pos, nl == std::string_view::npos ? std::string_view::npos : nl - pos);
        pos = nl == std::string_view::npos ? text.size() + 1 : nl + 1;
        ++lineNo;
        std::vector<Tok> toks;
        for (size_t i = 0; i < line.size();) {
            const char c = line[i];
            if (c == ' ' || c == '\t' || c == '\r') {
                ++i;
                continue;
            }
            if (c == '#') break;
            Tok t;
            if (c == '"') {
                t.quoted = true;
                ++i;
                while (i < line.size() && line[i] != '"') {
                    if (line[i] == '\\' && i + 1 < line.size()) {
                        ++i;
                        t.s += line[i] == 'n' ? '\n' : line[i];
                    } else t.s += line[i];
                    ++i;
                }
                if (i >= line.size()) return err = "line " + std::to_string(lineNo) + ": a text with no end quote", false;
                ++i;
            } else
                while (i < line.size() && line[i] != ' ' && line[i] != '\t' && line[i] != '\r') t.s += line[i++];
            toks.push_back(std::move(t));
        }
        if (toks.empty()) continue;
        const std::string where = "line " + std::to_string(lineNo) + ": ";
        if (!toks[0].quoted && toks[0].s == "script") {
            if (!finish()) return false;
            if (toks.size() < 2) return err = where + "a script needs an id", false;
            Script s;
            s.id = toks[1].s;
            for (size_t k = 2; k < toks.size(); ++k)
                if (!toks[k].quoted && toks[k].s == "flags" && k + 1 < toks.size()) s.flags = uint32_t(std::strtoul(toks[++k].s.c_str(), nullptr, 10));
                else if (toks[k].quoted) s.name = toks[k].s;
            out.push_back(std::move(s));
            continue;
        }
        if (out.empty()) return err = where + "a command before the first script", false;
        Script& s = out.back();
        if (!toks[0].quoted && toks[0].s == "block") {
            s.blocks.push_back({toks.size() > 1 ? toks[1].s : std::string(), {}});
            continue;
        }
        if (s.blocks.empty()) return err = where + "a command before the first block", false;
        const CommandInfo* ci = commandByName(toks[0].s);
        if (!ci) return err = where + "unknown command \"" + toks[0].s + "\"", false;
        if (toks.size() != ci->params.size() + 1) return err = where + ci->name + " needs " + std::to_string(ci->params.size()) + " values", false;
        Command c;
        c.op = ci->op;
        for (size_t k = 0, texts = 0; k < ci->params.size(); ++k) {
            const Tok& t = toks[k + 1];
            if (ci->params[k].type == Param::Block) {
                pending.push_back({s.blocks.size() - 1, s.blocks.back().commands.size(), k, t.s, lineNo});
                c.args.push_back(0);
            } else if (ci->params[k].type == Param::Text) c.text += (texts++ ? "\n" : "") + t.s, c.args.push_back(0);
            else {
                uint32_t v = 0;
                Bytes more;
                if (!valueFrom(ci->params[k].type, t.s, v, more)) return err = where + "\"" + t.s + "\" is not a number", false;
                if (!more.empty()) c.more.resize(k + 1), c.more[k] = std::move(more);
                c.args.push_back(v);
            }
        }
        s.blocks.back().commands.push_back(std::move(c));
    }
    return finish();
}

std::string dataDumperLine(const std::string& file) { return file + " : 0x68C104, copy"; }

}  // namespace stardraft::aiscript
